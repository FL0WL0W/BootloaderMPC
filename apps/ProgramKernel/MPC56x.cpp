#include "KernelSupport.hpp"
#include "TouCANDriver.hpp"

namespace mpc {
namespace {
constexpr FlashBlock Calram[] = {{0x003f8000, 0x8000}};
}
KernelSupport InitializeKernelSupport(uint32_t)
{
    auto& can = TouCAN();
    auto& flash = FlashDriver();
    const bool canReady = can.Initialize({40000000, 500000, {0x7e0, 0x7ff, false}});
    const bool flashReady = flash.Initialize();
    return {can, flash, 0x20000, Calram, 1, canReady && flashReady};
}
[[noreturn]] void ResetFromProgrammingKernel()
{
    // The software watchdog is enabled at reset and remains enabled throughout boot.
    for (;;) asm volatile("" ::: "memory");
}
}
