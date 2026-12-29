// Host tests exercise the production ISO-TP and UDS polling loop.
#include "Diagnostics.hpp"
#include <algorithm>
#include <cassert>
#include <cstring>
#include <string_view>
#include <vector>

using namespace mpc;
using Bytes = std::vector<uint8_t>;

extern "C" {
unsigned char __kernel_scratch_start[1], __kernel_scratch_end[1];
bool KernelReadWord(uint32_t, uint32_t* word)
{
    *word = 0x5a5a5a5a;
    return true;
}
}

struct Can : ICANDriver {
    Bytes incoming, outgoing;
    bool Initialize(const CANConfiguration&) override { return true; }
    void Service() override {}
    bool IsBusOff() const override { return false; }
    bool TransmitPending() const override { return false; }
    CANReceiveResult TryReceive(CANFrame& frame) override
    {
        if (incoming.empty()) return CANReceiveResult::NoFrame;
        frame = {0x7e0, 8, false, {}};
        std::copy(incoming.begin(), incoming.end(), frame.data);
        incoming.clear();
        return CANReceiveResult::Frame;
    }
    bool TryTransmit(const CANFrame& frame) override
    {
        assert(frame.id == 0x7e8 && frame.length == 8 && outgoing.empty());
        outgoing.assign(frame.data, frame.data + frame.length);
        return true;
    }
};

struct Flash : IFlashDriver {
    FlashBlock block{0, 64};
    unsigned alignment = 8, erases = 0;
    bool sparse = false;
    mutable unsigned reads = 0;
    FlashStatus status = FlashStatus::Busy;
    bool Initialize() override { return true; }
    const FlashBlock* GetBlockLayout(size_t& count) const override { count = 1; return &block; }
    bool CanWrite(uint32_t address, uint32_t size) const override
    {
        return address + size <= block.size && (address | size) % alignment == 0;
    }
    bool StartErase(size_t index) override { assert(index == 0); ++erases; return true; }
    bool StartProgram(uint32_t, const uint8_t*, uint32_t) override { return false; }
    FlashStatus Poll() override { return status; }
    bool Read(uint32_t address, uint8_t* data, uint32_t size) const override
    {
        if (!sparse && address + size > block.size) return false;
        ++reads;
        std::memset(data, address >= 0x40000000 ? 0x5a : 0, size);
        return true;
    }
};

int main(int argc, char** argv)
{
    assert(argc == 2);
    const std::string_view mcu(argv[1]);
    const bool external = mcu == "MPC56x", c55 = mcu == "MPC5777C";
    Can can;
    Flash flash;
    flash.alignment = external ? 4 : 8;
    flash.sparse = c55;
    KernelSupport support{.can = can, .flash = flash, .ready = true,
                          .sram = {external ? 0x00240000u : 0x40000000u, 0x80000},
                          .ramDownloads = {}, .directFlashHash = external};
    if (!c55) support.probeWord = KernelReadWord;
    if (c55) support.submitPassword = [](unsigned, const uint8_t*) { return 0u; };

    constexpr unsigned hz = 16000;
    uint32_t now = 0;
    IsoTp transport(can, hz);
    assert(reinterpret_cast<uintptr_t>(transport.Request() + 2) % 4 == 0);
    Diagnostics diagnostics(transport, support);
    auto tick = [&](Bytes input = {}) {
        can.incoming = input;
        can.outgoing.clear();
        transport.Service(++now);
        diagnostics.Service(now, hz);
        return can.outgoing;
    };
    auto expect = [&](Bytes frame) {
        if (!frame.empty()) frame.resize(8);
        assert(tick() == frame);
    };
    auto request = [&](Bytes input, Bytes reply) {
        assert(tick(input).empty());
        expect(reply);
    };

    expect({});
    assert(flash.reads == (c55 ? 0u : 1u));
    request({2, 0x10, 2}, c55 ? Bytes{3, 0x7f, 0x10, 0x22} : Bytes{1, 0x50});
    request({4, 0x31, 1, 0xff, 3}, c55 ? Bytes{3, 0x7f, 0x31, 0x13} : Bytes{3, 0x7f, 0x31, 0x31});
    request({5, 0x34, 0, 0x11, 0, 4}, external ? Bytes{4, 0x74, 0x20, 0x0f, 0xfa} : Bytes{3, 0x7f, 0x34, 0x31});
    request({5, 0x31, 1, 0xff, 1, 1}, {3, 0x7f, 0x31, 0x31});

    const Bytes readRam = external ? Bytes{7, 0x23, 0x14, 0, 0x24, 0, 0, 1}
                                   : Bytes{7, 0x23, 0x14, 0x40, 0, 0, 0, 1};
    request(readRam, {2, 0x63, 0x5a});
    request({5, 0x35, 0, 0x11, 0, 1}, {4, 0x75, 0x20, 0x0f, 0xff});
    request({2, 0x36, 1}, {3, 0x76, 1, 0});
    request({2, 0x36, 1}, {3, 0x76, 1, 0});
    request({1, 0x37}, {1, 0x77});

    // Only exclusive inventory sends an immediate response-pending frame.
    const Bytes inventory{4, 0x31, 1, 0xff, 0};
    assert(tick(inventory).empty());
    if (c55) expect({3, 0x7f, 0x31, 0x78});
    expect({0x10, 46, 0x71, 1, 0xff, 0, 1, 0});
    assert(tick({0x30, 0, 0}).at(0) == 0x21);
    for (unsigned i = 2; i <= 6; ++i) assert(tick().at(0) == 0x20 + i);

    // Duplicate erase requests report progress without starting a second erase.
    const Bytes erase{5, 0x31, 1, 0xff, 1, 0};
    request(erase, {6, 0x71, 1, 0xff, 1, 0, 0});
    expect({6, 0x71, 1, 0xff, 1, 0, 1});
    request(erase, {6, 0x71, 1, 0xff, 1, 0, 1});
    assert(flash.erases == 1);
    request({2, 0x11, 3}, {3, 0x7f, 0x11, 0x21});
    request({4, 0x23, 0x11, 0, 1}, {3, 0x7f, 0x23, 0x21});
    request(readRam, c55 ? Bytes{2, 0x63, 0x5a} : Bytes{3, 0x7f, 0x23, 0x21});
    request({5, 0x35, 0, 0x11, 0, 1}, {4, 0x75, 0x20, 0x0f, 0xff});
    request({2, 0x36, 1}, {3, 0x7f, 0x36, 0x21});
    now += hz;
    expect({});
    if (c55) expect({6, 0x71, 1, 0xff, 1, 0, 1});
    request(inventory, {3, 0x7f, 0x31, static_cast<uint8_t>(c55 ? 0x21 : 0x78)});
    flash.status = FlashStatus::Success;
    expect({});
    expect({6, 0x71, 1, 0xff, 1, 0, 2});
    if (!c55) expect({0x10, 46, 0x71, 1, 0xff, 0, 1, 0});
}
