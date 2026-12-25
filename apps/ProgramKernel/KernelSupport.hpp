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
    bool ready;
};

KernelSupport InitializeKernelSupport(uint32_t referenceClockHz);

[[noreturn]] void ResetFromProgrammingKernel();
}
