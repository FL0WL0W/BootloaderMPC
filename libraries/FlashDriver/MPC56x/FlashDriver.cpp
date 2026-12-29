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
void Unlock(uint32_t command, uint32_t sector = 0)
{
    Store(0x1554, 0xaa);
    Store(0xaa8, 0x55);
    Store(sector + 0x1554, command);
}
bool SelectDevice(uint32_t sector)
{
    Unlock(0x90, sector);
    const auto manufacturer = Load(sector) & 0xffff;
    const auto device = Load(sector + 4) & 0xffff;
    return manufacturer == 1 && device == 0x7e;
}
bool ReadPpb(uint32_t base, bool& set)
{
    // Confirm autoselect before interpreting a zero in the array as a clear PPB.
    const bool identified = SelectDevice(base);
    const auto ppb = Load(base + 8) & 0xff;
    Store(0, 0xf0);
    set = ppb == 1;
    return identified && ppb <= 1;
}
uint32_t ProtectionStatus(uint32_t sector)
{
    Unlock(0x58, sector);
    // DQ0 is the DYB. DQ1 reports the independent PPB lock.
    const auto status = Load(sector) & 0xff;
    Store(0, 0xf0);
    return status;
}
bool SetDynamicProtection(uint32_t sector, bool protect)
{
    Unlock(0x48, sector);
    Store(sector, protect);
    Store(0, 0xf0);
    return (ProtectionStatus(sector) & ~2u) == protect;
}

class Driver final : public IFlashDriver {
public:
    bool Initialize() override
    {
        if (state != State::Idle) return false;
        board = GetBoardSupport();
        if (!board || !board->TimerHz()) return false;
        // Wait 100 microseconds before polling the erase status.
        eraseDelayTicks = board->TimerHz() / 10000u;
        Open();
        const bool identified = SelectDevice(0);
        const auto extended = Load(0x38) & 0xff;
        const auto boot = Load(0x3c) & 0xff;
        upperBank = boot == 1 ? 0x180000u : 0x80000u;
        supported = identified && extended == 8 && boot <= 1;
        if (!Close()) supported = false;
        return supported;
    }
    const FlashBlock* GetBlockLayout(size_t& count) const override
    {
        count = BlockCount;
        return layout.blocks;
    }
    bool CanWrite(uint32_t address, uint32_t size) const override
    {
        return supported && size && !((address | size) & 3) &&
               address < FlashEnd && size <= FlashEnd - address;
    }
    bool StartErase(size_t index) override
    {
        if (state != State::Idle || index >= BlockCount) return false;
        const auto block = layout.blocks[index];
        if (!CanWrite(block.address, block.size)) return false;
        if (!Prepare(block.address, block.size, State::Erase)) return false;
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
        if (state != State::Idle || !bytes || !CanWrite(target, size)) return false;
        if (!Prepare(target, size, State::Program)) return false;
        data = bytes;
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
    // Am29BDD160G table 20, x32 bus. WP is word address 111X10,
    // A6 selects the bulk erase operation. These are PPB commands only.
    bool ChangePpb(uint32_t base, bool erase)
    {
        const uint32_t wp = base + (0x3a + (erase ? 0x40 : 0)) * 4;
        if (ProtectionStatus(base) > 1) return false;
        Unlock(0x60);
        Store(wp, erase ? 0x60 : 0x68);
        const auto start = board->Now();
        // On the bench E67 a lower-bank PPB program returned ordinary
        // array data at WP while DQ6 toggled in the upper bank.
        while (Toggling(0) || Toggling(upperBank)) {
            board->ServiceWatchdogs();
            if (board->Now() - start >= board->TimerHz() * 5u) {
                Store(0, 0xf0);
                return false;
            }
        }
        Store(wp, erase ? 0x40 : 0x48);
        const auto result = Load(wp) & 0xff;
        Store(0, 0xf0);
        // The bench E67 returns 1 after both operations, including a bulk
        // erase that reads clear across reset. Verify erase by autoselect
        // on every sector below. Never repeat a bulk erase based on DQ0.
        return erase ? result <= 1 : result == 1;
    }
    bool PpbsMatch(bool expectedSet)
    {
        for (const auto& block : layout.blocks) {
            bool set;
            if (!ReadPpb(block.address, set) || set != expectedSet) return false;
        }
        return true;
    }
    bool ClearPpbs()
    {
        // The chip only supports bulk PPB erase. Preprogram every group
        // first to avoid over-erasure. Adjacent sectors can share a PPB.
        for (const auto& block : layout.blocks) {
            board->ServiceWatchdogs();
            bool set;
            if (!ReadPpb(block.address, set)) return false;
            if (!set && !ChangePpb(block.address, false)) return false;
        }
        return PpbsMatch(true) && ChangePpb(0, true) && PpbsMatch(false);
    }
    bool PrepareSector(unsigned index, State operation)
    {
        const auto base = layout.blocks[index].address;
        bool set;
        if (!ReadPpb(base, set)) return false;
        // Only an erase of a protected target can clear persistent bits.
        // They stay clear across subsequent writes and resets.
        if (set && (operation != State::Erase || ProtectionStatus(base) > 1 || !ClearPpbs()))
            return false;

        const auto dyb = ProtectionStatus(base) & ~2u;
        if (!dyb) return true;
        if (dyb != 1) return false;
        // A clear may take effect even if its readback subsequently fails.
        restoreDyb[index] = true;
        return SetDynamicProtection(base, false);
    }
    bool Prepare(uint32_t target, uint32_t size, State operation)
    {
        address = target;
        length = size;
        offset = 0;
        Open();
        // A program request can straddle a sector boundary. Check the entire
        // range before issuing the first erase or word program command.
        for (unsigned i = 0; i < BlockCount; ++i) {
            const auto [base, size] = layout.blocks[i];
            if (base >= address + length) break;
            if (base + size <= address) continue;
            if (!PrepareSector(i, operation)) {
                Finish(false);
                return false;
            }
        }
        return true;
    }
    bool Close()
    {
        // A reset command alone cannot leave AM29BDD160G unlock bypass.
        if (unlockBypass) {
            Store(0, 0x90);
            Store(0, 0x00);
            unlockBypass = false;
        }
        Store(0, 0xf0);
        bool restored = true;
        for (unsigned i = 0; i < BlockCount; ++i) {
            if (!restoreDyb[i]) continue;
            if (supported && SetDynamicProtection(layout.blocks[i].address, true)) restoreDyb[i] = false;
            else restored = false;
        }
        Store(Br0, savedBr);
        *reinterpret_cast<volatile uint8_t*>(Gpio) = savedGpio;
        asm volatile("sync" ::: "memory");
        return restored;
    }
    FlashStatus Finish(bool success)
    {
        if (!Close()) success = false;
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
    bool restoreDyb[BlockCount]{};
    uint32_t address = 0, length = 0, offset = 0, expected = 0, started = 0, polls = 0;
    uint32_t savedBr = 0;
    uint8_t savedGpio = 0;
    const uint8_t* data = nullptr;
};
constinit Driver driver;
}
IFlashDriver& FlashDriver() { return driver; }
}
