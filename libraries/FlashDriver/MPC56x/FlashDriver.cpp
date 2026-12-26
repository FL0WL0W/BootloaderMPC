#include "IFlashDriver.hpp"
#include "IBoardSupport.hpp"

namespace mpc {
namespace {
constexpr unsigned BlockCount = 46;
struct Layout {
    FlashBlock blocks[BlockCount]{};
    constexpr Layout()
    {
        for (unsigned i = 0; i < BlockCount; ++i) {
            if (i < 8) blocks[i] = {i * 0x2000, 0x2000};
            else if (i < 38) blocks[i] = {0x10000 + (i - 8) * 0x10000, 0x10000};
            else blocks[i] = {0x1f0000 + (i - 38) * 0x2000, 0x2000};
        }
    }
};
constexpr Layout layout;
constexpr uint32_t FlashEnd = 0x200000;
constexpr uint32_t Br0 = 0x002fc100;
constexpr uint32_t Gpio = 0x002fc028;
constexpr unsigned PollsPerPass = 64;

uint32_t Load(uint32_t address)
{
    uint32_t value;
    asm volatile("lwz %0,0(%1)" : "=r"(value) : "r"(address) : "memory");
    return value;
}
void Store(uint32_t address, uint32_t value)
{
    asm volatile("stw %0,0(%1); sync" :: "r"(value), "r"(address) : "memory");
}
bool Toggling(uint32_t address)
{
    const auto first = Load(address);
    return (first ^ Load(address)) & 0x40;
}
void Unlock(uint32_t command)
{
    Store(0x1554, 0xaa);
    Store(0xaa8, 0x55);
    Store(0x1554, command);
}
class Driver final : public IFlashDriver {
public:
    bool Initialize() override
    {
        board = GetBoardSupport();
        if (!board || !board->TimerHz()) return false;
        // Wait 100 microseconds before polling the erase status.
        eraseDelayTicks = board->TimerHz() / 10000u;
        Open();
        Unlock(0x90);
        const auto manufacturer = Load(0) & 0xffff;
        const auto device = Load(4) & 0xffff;
        const auto extended = Load(0x38) & 0xff;
        const auto boot = Load(0x3c) & 0xff;
        Close();
        upperBank = boot == 1 ? 0x180000u : 0x80000u;
        supported = manufacturer == 1 && device == 0x7e && extended == 8 && boot <= 1;
        return supported;
    }
    const FlashBlock* GetBlockLayout(size_t& count) const override
    {
        count = BlockCount;
        return layout.blocks;
    }
    bool CanWrite(uint32_t address, uint32_t size) const override
    {
        return supported && size && address < FlashEnd && size <= FlashEnd - address;
    }
    bool StartErase(size_t index) override
    {
        if (state != State::Idle || index >= BlockCount) return false;
        const auto block = layout.blocks[index];
        if (!CanWrite(block.address, block.size)) return false;
        address = block.address;
        length = block.size;
        offset = 0;
        Open();
        Unlock(0x80);
        Store(0x1554, 0xaa);
        Store(0xaa8, 0x55);
        Store(address, 0x30);
        // A blank sector could pass verification even if the other bank
        // accepted the erase. Cancel during the sector selection window.
        const uint32_t other = address < upperBank ? upperBank : 0;
        if (!Toggling(address) && Toggling(other)) {
            Store(other, 0xf0);
            Finish(false);
            return false;
        }
        started = board->Now();
        polls = 5000000;
        state = State::Erase;
        return true;
    }
    bool StartProgram(uint32_t target, const uint8_t* bytes, uint32_t size) override
    {
        if (state != State::Idle || !bytes || ((target | size) & 3) || !CanWrite(target, size)) return false;
        address = target;
        length = size;
        data = bytes;
        offset = 0;
        Open();
        state = State::Program;
        return true;
    }
    FlashStatus Poll() override
    {
        switch (state) {
        case State::Idle: return terminal;
        case State::Erase: {
            if (board->Now() - started < eraseDelayTicks) return FlashStatus::Busy;
            for (unsigned i = 0; i < PollsPerPass; ++i) {
                const auto first = Load(address), second = Load(address);
                if ((first ^ second) & 0x40) {
                    if (!(second & 0x20)) {
                        if (!--polls) return Finish(false);
                        continue;
                    }
                    // DQ6 may stop toggling just as DQ5 is asserted.
                    if (Toggling(address)) return Finish(false);
                }
                Store(0, 0xf0);
                state = State::VerifyErase;
                break;
            }
            if (state == State::Erase) return FlashStatus::Busy;
            [[fallthrough]];
        }
        case State::VerifyErase:
            for (unsigned i = 0; i < 256 && offset < length; ++i, offset += 4)
                if (Load(address + offset) != 0xffffffff) return Finish(false);
            return offset == length ? Finish(true) : FlashStatus::Busy;
        case State::VerifyWord: {
            // Keep the target, expected value and timeout in registers between reads.
            const auto target = address + offset;
            const auto word = expected;
            auto remaining = polls;
            unsigned budget = PollsPerPass;
            while (Load(target) != word) {
                if (!--remaining) return Finish(false);
                if (!--budget) {
                    polls = remaining;
                    return FlashStatus::Busy;
                }
            }
            offset += 4;
            if (offset == length) return Finish(true);
            // Issue the next command now so CAN service overlaps programming.
            state = State::Program;
            [[fallthrough]];
        }
        case State::Program:
            // Skip runs of matching words without starving CAN or the watchdog.
            for (unsigned i = 0; i < PollsPerPass; ++i) {
                const auto target = address + offset;
                const auto word = uint32_t(data[offset]) << 24 | uint32_t(data[offset + 1]) << 16 |
                    uint32_t(data[offset + 2]) << 8 | data[offset + 3];
                const auto old = Load(target);
                if ((old & word) != word) return Finish(false);
                if (old == word) {
                    offset += 4;
                    if (offset == length) return Finish(true);
                    continue;
                }
                // Enter unlock bypass once per request, on the first changed word.
                if (!unlockBypass) {
                    Unlock(0x20);
                    unlockBypass = true;
                }
                Store(0, 0xa0);
                Store(target, word);
                expected = word;
                polls = 100000;
                state = State::VerifyWord;
                return FlashStatus::Busy;
            }
            return FlashStatus::Busy;
        }
        return Finish(false);
    }
    bool Read(uint32_t address, uint8_t* destination, uint32_t size) const override
    {
        if (state != State::Idle || address >= FlashEnd || size > FlashEnd - address) return false;
        // Inventory reads whole words. Keep Load() for the flash mapped at address zero.
        if (((address | uintptr_t(destination) | size) & 3u) == 0) {
            for (uint32_t i = 0; i < size; i += 4) {
                const auto value = Load(address + i);
                __builtin_memcpy(destination + i, &value, sizeof(value));
            }
            return true;
        }
        uint32_t word = 0;
        for (uint32_t i = 0; i < size; ++i) {
            const uint32_t target = address + i;
            if (!i || !(target & 3)) word = Load(target & ~3u);
            destination[i] = uint8_t(word >> (24 - (target & 3) * 8));
        }
        return true;
    }
private:
    enum class State { Idle, Erase, VerifyErase, Program, VerifyWord };
    void Open()
    {
        savedBr = Load(Br0);
        savedGpio = *reinterpret_cast<volatile uint8_t*>(Gpio);
        Store(Br0, savedBr & ~0x100u);
        *reinterpret_cast<volatile uint8_t*>(Gpio) = savedGpio | MPC_FLASH_WRITE_MASK;
        asm volatile("sync" ::: "memory");
    }
    void Close()
    {
        // A reset command alone cannot leave AM29BDD160G unlock bypass.
        if (unlockBypass) {
            Store(0, 0x90);
            Store(0, 0x00);
            unlockBypass = false;
        }
        Store(0, 0xf0);
        Store(Br0, savedBr);
        *reinterpret_cast<volatile uint8_t*>(Gpio) = savedGpio;
        asm volatile("sync" ::: "memory");
    }
    FlashStatus Finish(bool success)
    {
        Close();
        // Block queued programs after a failed erase until reinitialization.
        if (!success) supported = false;
        state = State::Idle;
        terminal = success ? FlashStatus::Success : FlashStatus::Failed;
        return terminal;
    }
    State state = State::Idle;
    FlashStatus terminal = FlashStatus::Idle;
    IBoardSupport* board = nullptr;
    uint32_t eraseDelayTicks = 0, upperBank = 0;
    bool supported = false;
    bool unlockBypass = false;
    uint32_t address = 0, length = 0, offset = 0, expected = 0, started = 0, polls = 0;
    uint32_t savedBr = 0;
    uint8_t savedGpio = 0;
    const uint8_t* data = nullptr;
};
constinit Driver driver;
}
IFlashDriver& FlashDriver() { return driver; }
}
