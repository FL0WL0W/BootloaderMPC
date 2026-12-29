#pragma once

#include "ICANDriver.hpp"
#include "IFlashDriver.hpp"

extern "C" bool KernelReadWord(uint32_t address, uint32_t* value);

namespace Kernel { class SHA256; }

namespace mpc {
struct MemoryRange {
    uint32_t address, size;

    bool Contains(uint32_t start, uint32_t length) const
    {
        return length && start >= address && start - address < size &&
               length <= size - (start - address);
    }
};

MemoryRange KernelScratch();

struct KernelSupport {
    ICANDriver& can;
    IFlashDriver& flash;
    bool ready;
    MemoryRange sram;
    MemoryRange ramDownloads;
    const MemoryRange* shadowRegions = nullptr;
    size_t shadowRegionCount = 0;
    // Drivers with a complete memory map handle reads without a fallback probe.
    bool (*probeWord)(uint32_t, uint32_t*) = nullptr;
    bool directFlashHash = false;
    uint32_t (*submitPassword)(unsigned group, const uint8_t* password) = nullptr;

    bool Read(uint32_t address, uint8_t* data, unsigned size) const;
    bool HashFlash(Kernel::SHA256& hash, uint32_t address, uint8_t* scratch, unsigned size) const;
};

KernelSupport InitializeKernelSupport(uint32_t referenceClockHz);

[[noreturn]] void ResetFromProgrammingKernel();
}
