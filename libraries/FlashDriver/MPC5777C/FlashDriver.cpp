#include "C55.hpp"
#include "IBoardSupport.hpp"

extern "C" unsigned KernelProbeWord(uint32_t address, uint32_t* value);

extern "C" unsigned KernelProbeByte(uint32_t address, uint8_t* value);

namespace mpc::c55 {
namespace {
constexpr uintptr_t C55 = 0xfffe8000, PFlash = 0xfff68000, Pass = 0xffff4000;
constexpr uint32_t Program = 0x10, Erase = 4, HighVoltage = 1, Done = 0x400, Good = 0x200;
constexpr uint32_t ReadErrors = 0xe000, Prefetch = 0x50, BufferEnable = 1;
constexpr unsigned NoBlock = BlockCount;
volatile uint32_t& Reg(uintptr_t address) { return *reinterpret_cast<volatile uint32_t*>(address); }
volatile uint32_t& Mcr() { return Reg(C55); }
volatile uint32_t& Lock(unsigned bank) { return Reg(C55 + 0x10 + 4 * bank); }
volatile uint32_t& GroupLock(unsigned group, unsigned bank)
{
    return Reg(Pass + 0x100 + 16 * group + 4 * bank);
}
void Barrier() { asm volatile("msync" ::: "memory"); }
void Store(uint32_t address, uint32_t value)
{
    // Block 0 starts at physical address zero.
    asm volatile("stw %0,0(%1)" :: "r"(value), "b"(address) : "memory");
}
uint32_t BigEndian(const uint8_t* p)
{
    return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3];
}

unsigned submittedGroups;
}

uint32_t SubmitPassword(unsigned group, const uint8_t* password)
{
    // Only the hardware evaluates a supplied PASS credential. The group
    // mask tracks submissions, never authorization. Verify LOCK on each open.
    Reg(Pass + 8) = group;
    for (unsigned i = 0; i < 8; ++i)
        Reg(Pass + 0x20 + 4 * i) = BigEndian(password + 4 * i);
    Barrier();
    submittedGroups |= 1u << group;
    return Reg(Pass + 0x10);
}

static bool ReadWord(uint32_t address, uint32_t* value)
{
    if (KernelProbeWord(address, value) == 1) return true;
    if (address < 0x1000000) {
        Mcr() = Mcr() | ReadErrors;
        Barrier();
    }
    return false;
}

namespace {
class Driver final : public IFlashDriver {
    IBoardSupport* board = nullptr;
    bool verified = false;
    FlashStatus status = FlashStatus::Idle;
    unsigned current = NoBlock;
    uint32_t savedLock = 0, savedGroupLock[4]{}, savedPfcr[2]{};
    uint32_t started = 0, timeout = 0;
    bool erasing = false, waiting = false;
    const uint8_t* source = nullptr;
    uint32_t cursor = 0, end = 0, pageEnd = 0;
    // After a successful erase, addresses before
    // nextBlank have already been consumed and must never be pulsed twice.
    uint32_t nextBlank[BlockCount]{};
    bool erased[BlockCount]{};

    void Close()
    {
        if (current == NoBlock) return;
        Mcr() = Mcr() & ~HighVoltage;
        Barrier();
        if (erasing) {
            for (unsigned i = 0; i < 4; ++i) Reg(C55 + 0x38 + 4 * i) = 0;
        }
        Mcr() = Mcr() & ~(Erase | Program);
        Barrier();
        const auto selection = Select(current);
        Lock(selection.bank) = savedLock;
        for (unsigned i = 0; i < 4; ++i)
            if (submittedGroups & (1u << i)) GroupLock(i, selection.bank) = savedGroupLock[i];
        Barrier();
        // Discard stale line buffers before reinstating both ports.
        for (unsigned i = 0; i < 2; ++i)
            Reg(PFlash + 4 * i) = Reg(PFlash + 4 * i) & ~BufferEnable;
        Barrier();
        for (unsigned i = 0; i < 2; ++i) Reg(PFlash + 4 * i) = savedPfcr[i];
        Barrier();
        current = NoBlock;
    }

    bool Open(unsigned index)
    {
        if (current == index) return true;
        Close();
        if ((Mcr() & (Program | Erase | HighVoltage | Done)) != Done ||
            !MapBlock(Map.blocks[index].address, true)) return false;
        const auto selection = Select(index);
        current = index;
        savedLock = Lock(selection.bank);
        for (unsigned i = 0; i < 2; ++i) {
            savedPfcr[i] = Reg(PFlash + 4 * i);
            Reg(PFlash + 4 * i) = savedPfcr[i] & ~Prefetch;
        }
        Barrier();
        for (unsigned i = 0; i < 4; ++i) {
            if (!(submittedGroups & (1u << i))) continue;
            savedGroupLock[i] = GroupLock(i, selection.bank);
            GroupLock(i, selection.bank) = savedGroupLock[i] & ~selection.mask;
        }
        Barrier();
        Lock(selection.bank) = savedLock & ~selection.mask;
        Barrier();
        if (!(Lock(selection.bank) & selection.mask)) return true;
        Close();
        return false;
    }

    void Pulse()
    {
        Barrier();
        Mcr() = Mcr() | HighVoltage;
        Barrier();
        // DONE may still be high briefly immediately after EHV is set.
        for (unsigned i = 0; i < 10000 && (Mcr() & Done); ++i) {}
        started = board->Now();
        timeout = board->TimerHz() * (erasing ? 30u : 1u);
        waiting = true;
    }

    FlashStatus Finish(bool success)
    {
        if (current != NoBlock && !success) erased[current] = false;
        Close();
        waiting = false;
        status = success ? FlashStatus::Success : FlashStatus::Failed;
        return status;
    }

    FlashStatus Advance()
    {
        if (erased[current] && pageEnd > nextBlank[current]) nextBlank[current] = pageEnd;
        source += pageEnd - cursor;
        cursor = pageEnd;
        return cursor == end ? Finish(true) : FlashStatus::Busy;
    }

    FlashStatus ProgramPage()
    {
        if (!Open(BlockIndex(cursor))) return Finish(false);
        pageEnd = (cursor & ~15u) + 16;
        if (pageEnd > end) pageEnd = end;
        unsigned mask = 0;
        for (uint32_t address = cursor; address < pageEnd; address += 8) {
            const auto* data = source + (address - cursor);
            if (erased[current] && address >= nextBlank[current]) {
                if ((BigEndian(data) & BigEndian(data + 4)) != 0xffffffff)
                    mask |= 1u << ((address - cursor) / 8);
            } else {
                uint32_t high, low;
                if (!ReadWord(address, &high) || !ReadWord(address + 4, &low) ||
                    high != BigEndian(data) || low != BigEndian(data + 4)) return Finish(false);
            }
        }
        if (!mask) return Advance();
        Mcr() = Mcr() | Program;
        Barrier();
        for (unsigned offset = 0; mask; offset += 8, mask >>= 1) {
            if (!(mask & 1)) continue;
            Store(cursor + offset, BigEndian(source + offset));
            Store(cursor + offset + 4, BigEndian(source + offset + 4));
        }
        Pulse();
        return FlashStatus::Busy;
    }

public:
    EraseAccess CheckErase(size_t index) const override
    {
        // The physical layout includes erase-only blocks 4 and 5.
        if (index >= BlockCount) return EraseAccess::OutOfRange;
        return verified ? EraseAccess::Allowed : EraseAccess::NotReady;
    }

    void BeginInventory() override
    {
        // Inventory ends the erase/rewrite session, as in the contributed kernel.
        for (auto& known : erased) known = false;
    }

    bool Initialize() override
    {
        board = GetBoardSupport();
        // MCRE block-count fields only. Leave readback available on mismatch.
        verified = (Reg(C55 + 8) & 0x1fffffff) == 0x10012020;
        for (unsigned i = LargeStart; i < BlockCount; ++i) {
            board->ServiceWatchdogs();
            MapBlock(Map.blocks[i].address, false);
        }
        return true;
    }

    const FlashBlock* GetBlockLayout(size_t& count) const override
    {
        count = BlockCount;
        return Map.blocks;
    }

    bool CanWrite(uint32_t address, uint32_t size) const override
    {
        return verified && DataRange(address, size) && !((address | size) & 7);
    }

    bool Read(uint32_t address, uint8_t* destination, uint32_t size) const override
    {
        if (status == FlashStatus::Busy &&
            (address < 0x40000000 || address >= 0x40080000 || size > 0x40080000 - address))
            return false;
        uint32_t word = 0;
        bool retryBytes = false;
        for (unsigned i = 0; i < size; ++i, ++address) {
            if (!i || !(address & 3)) {
                const bool sram = address >= 0x40000000 && address < 0x40080000;
                word = 0xffffffff;
                retryBytes = (sram || DataRange(address, 1)) && !ReadWord(address & ~3u, &word);
            }
            if (!retryBytes) {
                destination[i] = word >> (24 - 8 * (address & 3));
            } else if (KernelProbeByte(address, destination + i) != 1) {
                destination[i] = 0xff;
                if (address < 0x1000000) {
                    Mcr() = Mcr() | ReadErrors;
                    Barrier();
                }
            }
        }
        return true;
    }

    bool StartErase(size_t index) override
    {
        if (CheckErase(index) != EraseAccess::Allowed || status == FlashStatus::Busy) return false;
        erased[index] = false;
        erasing = true;
        if (!Open(index)) return false;
        const auto selection = Select(index);
        Mcr() = Mcr() | Erase;
        for (unsigned i = 0; i < 4; ++i)
            Reg(C55 + 0x38 + 4 * i) = i == selection.bank ? selection.mask : 0;
        Barrier();
        Store(Map.blocks[index].address, 0xffffffff);
        Pulse();
        status = FlashStatus::Busy;
        return true;
    }

    bool StartProgram(uint32_t address, const uint8_t* data, uint32_t size) override
    {
        if (!data || status == FlashStatus::Busy || !CanWrite(address, size)) return false;
        erasing = waiting = false;
        source = data;
        cursor = address;
        end = address + size;
        status = FlashStatus::Busy;
        return true;
    }

    FlashStatus Poll() override
    {
        if (status != FlashStatus::Busy) return status;
        if (!waiting) return ProgramPage();
        const auto mcr = Mcr();
        if (!(mcr & Done)) {
            if (board->Now() - started >= timeout) return Finish(false);
            return FlashStatus::Busy;
        }
        if (!(mcr & Good)) return Finish(false);
        if (erasing) {
            erased[current] = true;
            nextBlank[current] = Map.blocks[current].address;
            return Finish(true);
        }
        Mcr() = mcr & ~HighVoltage;
        Barrier();
        Mcr() = Mcr() & ~Program;
        Barrier();
        waiting = false;
        return Advance();
    }
};
constinit Driver driver;
}
}

namespace mpc {
IFlashDriver& FlashDriver() { return c55::driver; }
}
