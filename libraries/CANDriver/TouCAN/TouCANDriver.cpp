#include "TouCANDriver.hpp"
#include <stddef.h>

namespace mpc {
namespace {
struct Mailbox {
    uint16_t control, high, low;
    uint8_t data[8];
    uint16_t reserved;
};
struct Registers {
    uint16_t mcr, test, interruptControl;
    uint8_t control0, control1, prescaler, control2;
    uint16_t timer;
    uint8_t reserved0[4];
    uint16_t maskHigh, maskLow, mask14High, mask14Low, mask15High, mask15Low;
    uint8_t reserved1[4];
    uint16_t errorStatus, interruptMask, interruptFlags, errorCounters;
    uint8_t reserved2[0x58];
    Mailbox buffers[16];
};
static_assert(offsetof(Registers, buffers) == 0x80);
static_assert(sizeof(Mailbox) == 16);
volatile Registers& Can() { return *reinterpret_cast<volatile Registers*>(0x00307080); }
void ClearFlag(unsigned index)
{
    (void)Can().interruptFlags;
    Can().interruptFlags = uint16_t(~(1u << index));
}
class Driver final : public ICANDriver {
public:
    bool Initialize(const CANConfiguration& config) override
    {
        constexpr unsigned quantaPerBit = 16;
        if (config.receiveFilter.extended || config.receiveFilter.id > 0x7ff ||
            config.receiveFilter.mask > 0x7ff || !config.bitrate || config.bitrate > 1000000 ||
            config.referenceClockHz % (quantaPerBit * config.bitrate)) return false;
        const auto divisor = config.referenceClockHz / (quantaPerBit * config.bitrate);
        if (!divisor || divisor > 256) return false;
        auto& can = Can();
        can.mcr = 0x5900; // Freeze and halt before configuring the controller.
        if (!Wait(true)) return false;
        can.interruptMask = 0;
        can.interruptControl = 0;
        can.control0 = 0; // Push-pull TX, normal polarity, error interrupts masked.
#ifdef MPC_BOARD_E38
        // E38 needs CAN B to release TX while idle, even when only A is used.
        auto& canB = *reinterpret_cast<volatile Registers*>(0x00307480);
        canB.mcr = 0x5900; // Stock freeze and halt configuration.
        canB.control0 = 0x02; // Open drain, error interrupts masked.
#endif
        // One sync quantum; sample at 13/16 and allow resync up to phase 2.
        constexpr unsigned phase2 = quantaPerBit * 3 / 16;
        constexpr unsigned phase1 = (quantaPerBit - 1 - phase2) / 2;
        constexpr unsigned propagation = quantaPerBit - 1 - phase1 - phase2;
        constexpr unsigned jumpWidth = phase2;
        can.control1 = propagation - 1;
        can.prescaler = uint8_t(divisor - 1);
        can.control2 = ((jumpWidth - 1) << 6) | ((phase1 - 1) << 3) | (phase2 - 1);
        can.maskHigh = uint16_t(config.receiveFilter.mask << 5);
        can.maskLow = 0;
        for (unsigned i = 0; i < 16; ++i) {
            auto& mb = can.buffers[i];
            mb.control = 0;
            mb.high = uint16_t(config.receiveFilter.id << 5);
            mb.low = 0;
            mb.control = i < 8 ? 0x40 : 0x80;
        }
        (void)can.interruptFlags;
        can.interruptFlags = 0;
        can.mcr = uint16_t(can.mcr & ~0x1000u);
        rxIndex = rxCount = 0;
        initialized = Wait(false);
        return initialized;
    }
    void Service() override
    {
        if (pending && (Can().interruptFlags & 0x100)) {
            ClearFlag(8);
            pending = false;
        }
    }
    bool TryTransmit(const CANFrame& frame) override
    {
        Service();
        if (!initialized || IsBusOff() || pending || frame.extended || frame.id > 0x7ff || frame.length > 8) return false;
        auto& mb = Can().buffers[8];
        mb.control = 0x80;
        mb.high = uint16_t(frame.id << 5);
        mb.low = 0;
        for (unsigned i = 0; i < frame.length; ++i) mb.data[i] = frame.data[i];
        ClearFlag(8);
        mb.control = uint16_t(0xc0 | frame.length);
        pending = true;
        return true;
    }
    CANReceiveResult TryReceive(CANFrame& frame) override
    {
        if (!initialized) return CANReceiveResult::NoFrame;
        if (rxIndex == rxCount) {
            // Snapshot once so a refilled low mailbox cannot jump ahead of this batch.
            const auto flags = Can().interruptFlags;
            if (!(flags & 0xffu)) return CANReceiveResult::NoFrame;
            DrainMailboxes(flags);
            if (!rxCount) return CANReceiveResult::NoFrame;
        }
        const auto& item = received[rxIndex++];
        if (item.overrun) return CANReceiveResult::Overrun;
        frame = item.frame;
        return CANReceiveResult::Frame;
    }
    bool TransmitPending() const override { return pending; }
    bool IsBusOff() const override { return (Can().errorStatus & 0x20) != 0; }
private:
    struct Received {
        CANFrame frame;
        bool overrun;
    };
    Received received[8]{};
    unsigned rxIndex = 0, rxCount = 0;

    // Keep the mailbox loop's register saves off the empty receive path.
    [[gnu::noinline]] void DrainMailboxes(uint16_t flags)
    {
        auto& can = Can();
        rxIndex = rxCount = 0;
        for (unsigned i = 0; i < 8; ++i) {
            if (!(flags & (1u << i))) continue;
            auto& mb = can.buffers[i];
            const auto status = mb.control; // Lock until the timer read.
            if (status & 0x10) {
                (void)can.timer;
                continue;
            }
            const auto id = mb.high;
            auto& item = received[rxCount];
            item.overrun = (status & 0xf0) == 0x60;
            item.frame.id = id >> 5;
            item.frame.extended = false;
            item.frame.length = uint8_t(status & 15);
            for (unsigned j = 0; j < 8; ++j) item.frame.data[j] = mb.data[j];
            ClearFlag(i);
            mb.control = 0x40;
            (void)can.timer;
            if (item.overrun || (!(id & 0x18) && item.frame.length <= 8)) ++rxCount;
        }
    }

    static bool Wait(bool frozen)
    {
        for (unsigned i = 0; i < 100000; ++i)
            if (((Can().mcr & 0x100) != 0) == frozen) return true;
        return false;
    }
    bool initialized = false;
    bool pending = false;
};
constinit Driver driver;
}
ICANDriver& TouCAN() { return driver; }
}
