#include "KernelSupport.hpp"
#include "TouCANDriver.hpp"

namespace mpc {
namespace {
constexpr MemoryRange Calram[] = {{0x003f8000, 0x8000}};
}
KernelSupport InitializeKernelSupport(uint32_t)
{
    auto& can = TouCAN();
    auto& flash = FlashDriver();
    const bool canReady = can.Initialize({40000000, 500000, {0x7e0, 0x7ff, false}});
    const bool flashReady = flash.Initialize();
    return {.can = can, .flash = flash, .ready = canReady && flashReady,
            .sram = {0x00240000, 0x20000}, .ramDownloads = KernelScratch(),
            .shadowRegions = Calram, .shadowRegionCount = 1,
            .probeWord = KernelReadWord, .directFlashHash = true};
}
[[noreturn]] void ResetFromProgrammingKernel()
{
    // The software watchdog is enabled at reset and remains enabled throughout boot.
    for (;;) asm volatile("" ::: "memory");
}
}
