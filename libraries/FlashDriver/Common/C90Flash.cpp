#include "C90Flash.hpp"

extern "C" bool KernelProbeWord(uint32_t address, uint32_t* value);

namespace mpc {
namespace {
constexpr uint32_t ProgramMode = 0x10, EraseMode = 4, HighVoltage = 1;
constexpr uint32_t Done = 0x400, Good = 0x200;
constexpr unsigned Mcr = 0, LowLock = 1, HighLock = 2, SecondaryLock = 3;
constexpr unsigned LowSelect = 4, HighSelect = 5, Timing = 7;
volatile uint32_t* Registers(unsigned controller)
{
    return reinterpret_cast<volatile uint32_t*>(0xc3f88000u + controller * 0x4000u);
}
void Barrier() { asm volatile("msync" ::: "memory"); }
void Store(uint32_t address, uint32_t value)
{
    asm volatile("stw %0, 0(%1)" :: "r"(value), "r"(address) : "memory");
}
uint32_t BigEndian(const uint8_t* bytes)
{
    return uint32_t(bytes[0]) << 24 | uint32_t(bytes[1]) << 16 |
           uint32_t(bytes[2]) << 8 | bytes[3];
}
}

// Both MPC5566 and MPC5674F latch a 64-bit flash bus transaction in ECSM.
// Keep normal reads cheap and only enable reporting for a failed flash probe.
extern "C" bool KernelReadWord(uint32_t address, uint32_t* value)
{
    if (KernelProbeWord(address, value)) return true;
    if (address >= 0x01000000u) return false; // SRAM faults have no flash capture.

    auto& config = *reinterpret_cast<volatile uint8_t*>(0xfff40043u); // ECR
    auto& flags = *reinterpret_cast<volatile uint8_t*>(0xfff40047u);  // ESR
    auto& faultAddress = *reinterpret_cast<volatile uint32_t*>(0xfff40050u); // FEAR
    auto* captured = reinterpret_cast<volatile uint32_t*>(0xfff40058u); // FEDRH/L
    constexpr uint8_t FlashNoncorrectable = 1;

    const uint8_t previous = config;
    flags = FlashNoncorrectable; // Write one to clear stale FNCE only.
    config = previous | FlashNoncorrectable;
    Barrier();
    bool valid = KernelProbeWord(address, value);
    Barrier();
    const uint8_t status = flags;
    if (status & FlashNoncorrectable) {
        const uint32_t fault = faultAddress;
        const uint32_t word = captured[(address >> 2) & 1u];
        if (!valid && (fault >> 3) == (address >> 3) && flags == status) {
            *value = word;
            valid = true;
        }
        flags = FlashNoncorrectable;
    }
    config = previous;
    Barrier();
    return valid;
}

bool C90Flash::Initialize()
{
    initialized = count != 0;
    return initialized;
}

const FlashBlock* C90Flash::GetBlockLayout(size_t& length) const
{
    length = count;
    return blocks;
}

size_t C90Flash::FindBlock(uint32_t target) const
{
    for (size_t i = 0; i < count; ++i) {
        if (target >= blocks[i].address && target - blocks[i].address < blocks[i].size)
            return i;
    }
    return count;
}

bool C90Flash::CanWrite(uint32_t target, uint32_t size) const
{
    const uint32_t end = target + size;
    if (!initialized || !size || end < target) return false;
    return FindBlock(target) != count && FindBlock(end - 1) != count;
}

uint32_t C90Flash::Selection(size_t index) const
{
    return 1u << (mapping[index].index + (mapping[index].area == Area::Mid ? 16 : 0));
}

bool C90Flash::Open(unsigned c, size_t index)
{
    auto* const r = Registers(c);
    if ((r[Mcr] & (ProgramMode | EraseMode | HighVoltage | Done)) != Done) return false;
    // BIUCR is shared by both arrays. Offset 0x401c is reserved on MPC5674F.
    if (!openControllers) {
        savedTiming = Registers(0)[Timing];
        Registers(0)[Timing] = savedTiming & ~0xf0u;
    }
    saved[c] = {r[LowLock], r[SecondaryLock], r[HighLock]};
    openControllers |= 1u << c;
    const uint32_t mask = Selection(index);
    if (mapping[index].area == Area::High) {
        r[HighLock] = 0xb2b22222;
        r[HighLock] = (saved[c].high & 0x0fffffffu) & ~mask;
        return (r[HighLock] & mask) == 0;
    }
    r[LowLock] = 0xa1a11111;
    r[SecondaryLock] = 0xc3c33333;
    r[LowLock] = (saved[c].low & 0x001fffffu) & ~mask;
    r[SecondaryLock] = (saved[c].secondary & 0x001fffffu) & ~mask;
    return ((r[LowLock] | r[SecondaryLock]) & mask) == 0;
}

void C90Flash::Close(unsigned c)
{
    auto* const r = Registers(c);
    r[Mcr] = r[Mcr] & ~HighVoltage;
    Barrier();
    r[Mcr] = r[Mcr] & ~(ProgramMode | EraseMode);
    r[LowSelect] = 0;
    r[HighSelect] = 0;
    r[LowLock] = 0xa1a11111;
    r[LowLock] = saved[c].low & 0x001fffffu;
    r[SecondaryLock] = 0xc3c33333;
    r[SecondaryLock] = saved[c].secondary & 0x001fffffu;
    r[HighLock] = 0xb2b22222;
    r[HighLock] = saved[c].high & 0x0fffffffu;
    openControllers &= ~(1u << c);
}

void C90Flash::Finish(bool success)
{
    if (openControllers) {
        for (unsigned c = 0; c < 2; ++c) if (openControllers & (1u << c)) Close(c);
        Registers(0)[Timing] = Registers(0)[Timing] & ~1u;
        Barrier();
        Registers(0)[Timing] = savedTiming;
        Barrier();
    }
    status = success ? FlashStatus::Success : FlashStatus::Failed;
    activePulse = false;
}

bool C90Flash::StartErase(size_t index)
{
    if (status == FlashStatus::Busy || index >= count ||
        !CanWrite(blocks[index].address, blocks[index].size)) return false;
    writing = false;
    block = index;
    erased[block] = false;
    const bool both = interleaved && mapping[block].area == Area::High;
    const unsigned first = mapping[block].controller;
    for (unsigned c = first; c <= (both ? 1u : first); ++c) {
        if (!Open(c, block)) {
            Finish(false);
            return false;
        }
        auto* const r = Registers(c);
        r[Mcr] = r[Mcr] | EraseMode;
        r[mapping[block].area == Area::High ? HighSelect : LowSelect] = Selection(block);
        Store(blocks[block].address + (both && c == 1 ? 16u : 0u), 0xffffffff);
        Barrier();
    }
    for (unsigned c = first; c <= (both ? 1u : first); ++c) {
        auto* const r = Registers(c);
        r[Mcr] = r[Mcr] | HighVoltage;
        Barrier();
    }
    activePulse = true;
    status = FlashStatus::Busy;
    return true;
}

bool C90Flash::StartProgram(uint32_t target, const uint8_t* source, uint32_t size)
{
    if (status == FlashStatus::Busy || !source || ((target | size) & 7u) ||
        !CanWrite(target, size)) return false;
    address = target;
    data = source;
    remaining = size;
    writing = true;
    status = FlashStatus::Busy;
    return true;
}

FlashStatus C90Flash::Poll()
{
    if (status != FlashStatus::Busy) return status;
    if (activePulse) {
        bool good = true;
        for (unsigned c = 0; c < 2; ++c) {
            if (!(openControllers & (1u << c))) continue;
            const uint32_t mcr = Registers(c)[Mcr];
            if (!(mcr & Done)) return status;
            good = good && (mcr & Good);
        }
        Finish(good);
        if (!writing) {
            erased[block] = good;
            rewritten[block] = blocks[block].address;
            return status;
        }
        if (!good) {
            erased[block] = false;
            return status;
        }
        rewritten[block] = address + pulseBytes;
        address += pulseBytes;
        data += pulseBytes;
        remaining -= pulseBytes;
        status = remaining ? FlashStatus::Busy : FlashStatus::Success;
        return status;
    }

    block = FindBlock(address);
    // MPC5674F high flash pairs one 16-byte page per array in each 32-byte line.
    const bool paired = interleaved && mapping[block].area == Area::High;
    const uint32_t pageSize = interleaved && !paired ? 16u : 32u;
    const uint32_t pageLeft = pageSize - (address & (pageSize - 1));
    pulseBytes = remaining < pageLeft ? remaining : pageLeft;
    unsigned programMask = 0, controllers = 0;
    for (uint32_t offset = 0; offset < pulseBytes; offset += 8) {
        const uint32_t target = address + offset;
        const uint32_t high = BigEndian(data + offset);
        const uint32_t low = BigEndian(data + offset + 4);
        if (erased[block] && target >= rewritten[block]) {
            if ((high & low) != 0xffffffffu) {
                programMask |= 1u << (offset / 8);
                const unsigned c = paired ? ((target >> 4) & 1u) : mapping[block].controller;
                controllers |= 1u << c;
            }
        } else {
            uint32_t existingHigh, existingLow;
            if (!KernelProbeWord(target, &existingHigh) || !KernelProbeWord(target + 4, &existingLow) ||
                existingHigh != high || existingLow != low) {
                Finish(false);
                return status;
            }
        }
    }
    if (programMask) {
        // Prepare every participating array before issuing any interlock writes.
        for (unsigned c = 0; c < 2; ++c) {
            if (!(controllers & (1u << c))) continue;
            if (!Open(c, block)) {
                Finish(false);
                return status;
            }
            auto* const r = Registers(c);
            r[Mcr] = r[Mcr] | ProgramMode;
        }
        Barrier();
        for (uint32_t offset = 0; offset < pulseBytes; offset += 8) {
            if (programMask & (1u << (offset / 8))) {
                Store(address + offset, BigEndian(data + offset));
                Store(address + offset + 4, BigEndian(data + offset + 4));
            }
        }
        Barrier();
        for (unsigned c = 0; c < 2; ++c) {
            if (!(controllers & (1u << c))) continue;
            auto* const r = Registers(c);
            r[Mcr] = r[Mcr] | HighVoltage;
        }
        Barrier();
        activePulse = true;
        return status;
    }
    address += pulseBytes;
    data += pulseBytes;
    remaining -= pulseBytes;
    if (!remaining) Finish(true);
    return status;
}

bool C90Flash::Read(uint32_t source, uint8_t* destination, uint32_t size) const
{
    if (!size || !destination || status == FlashStatus::Busy ||
        source + size < source || FindBlock(source) == count ||
        FindBlock(source + size - 1) == count) return false;
    while (size != 0) {
        uint32_t value = 0xffffffffu;
        if (!KernelReadWord(source & ~3u, &value)) value = 0xffffffffu;
        for (unsigned i = source & 3u; i < 4 && size; ++i) {
            *destination++ = static_cast<uint8_t>(value >> (24 - i * 8));
            --size;
            ++source;
        }
    }
    return true;
}
}
