#include "KernelSupport.hpp"
#include "SHA256.h"

namespace mpc {
extern "C" unsigned char __kernel_scratch_start[], __kernel_scratch_end[];

MemoryRange KernelScratch()
{
    const auto start = reinterpret_cast<uintptr_t>(__kernel_scratch_start);
    const auto end = reinterpret_cast<uintptr_t>(__kernel_scratch_end);
    return {uint32_t(start), uint32_t(end - start)};
}

bool KernelSupport::Read(uint32_t address, uint8_t* data, unsigned size) const
{
    if (!size || address + size < address) return false;
    if (flash.Read(address, data, size)) return true;
    if (!probeWord) return false;

    // A read can span flash, unmapped bytes, SRAM and shadow regions.
    size_t count;
    const auto* blocks = flash.GetBlockLayout(count);
    if (!count) return false;
    const auto& last = blocks[count - 1];
    const uint32_t flashEnd = last.address + last.size;
    uint32_t word = 0xffffffffu;
    for (unsigned i = 0; i < size; ++i) {
        const uint32_t current = address + i;
        if (!i || !(current & 3)) {
            bool readable = current < flashEnd || sram.Contains(current, 1);
            for (size_t j = 0; !readable && j < shadowRegionCount; ++j)
                readable = shadowRegions[j].Contains(current, 1);
            if (!readable || !probeWord(current & ~3u, &word)) word = 0xffffffffu;
        }
        data[i] = static_cast<uint8_t>(word >> (24 - (current & 3) * 8));
    }
    return true;
}

bool KernelSupport::HashFlash(Kernel::SHA256& hash, uint32_t address, uint8_t* scratch,
                              unsigned size) const
{
    if (!directFlashHash) {
        if (!Read(address, scratch, size)) return false;
        hash.Update(scratch, size);
        return true;
    }

    // Mapped external flash can feed SHA directly. At address zero the
    // first SHA block still needs explicit word loads via the driver.
    if (address == 0) {
        const unsigned prefix = size < 64 ? size : 64;
        if (!flash.Read(0, scratch, prefix)) return false;
        hash.Update(scratch, prefix);
        address += prefix;
        size -= prefix;
    }
    if (size) hash.Update(reinterpret_cast<const volatile uint8_t*>(address), size);
    return true;
}
}
