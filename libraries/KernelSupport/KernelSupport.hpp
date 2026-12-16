#pragma once

#include "ICANDriver.hpp"
#include "IFlashDriver.hpp"

namespace mpc {
struct KernelSupport {
    ICANDriver& can;
    IFlashDriver& flash;
    uint32_t sramSize;
    const FlashBlock* shadowRegions;
    size_t shadowRegionCount;
    const FlashBlock* readHoles;
    size_t readHoleCount;
    bool ready;
};

KernelSupport InitializeKernelSupport(uint32_t referenceClockHz,
                                     uint32_t protectedAddress, uint32_t protectedSize);

[[noreturn]] void ResetFromProgrammingKernel();
}
