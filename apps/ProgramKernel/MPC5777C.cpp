#include "KernelSupport.hpp"
#include "MCANDriver.hpp"
#include "C55.hpp"

namespace mpc {
KernelSupport InitializeKernelSupport(uint32_t referenceClockHz)
{
    // E90 routes the 20 MHz crystal through SYSCLK and PERDIV / 2.
    const uint32_t canClock = referenceClockHz / 2;
    auto* pads = reinterpret_cast<volatile uint16_t*>(0xc3f90040);
    auto& imux1 = *reinterpret_cast<volatile uint32_t*>(0xc3f91204);
    pads[84] = 0x0dc0; // MCANRX0, alternate 2
    imux1 = (imux1 & ~3u) | 1; // MUXSEL0 selects PCR84
    pads[83] = 0x0ec4; // MCANTX0, alternate 2
    asm volatile("mbar 0" ::: "memory");

    auto& can = MCAN();
    auto& flash = FlashDriver();
    const bool ready = can.Initialize({canClock, 500000, {0x7e0, 0x7ff, false}}) && flash.Initialize();
    // The contributed protocol allows RAM transfers throughout SRAM.
    constexpr MemoryRange sram{0x40000000, 0x80000};
    return {.can = can, .flash = flash, .ready = ready, .sram = sram, .ramDownloads = sram,
            .submitPassword = c55::SubmitPassword};
}

[[noreturn]] void ResetFromProgrammingKernel()
{
    asm volatile("sync" ::: "memory");
    *reinterpret_cast<volatile uint32_t*>(0xc3f90010) = 0x80000000; // SIU.SRCR
    asm volatile("sync" ::: "memory");
    for (;;) asm volatile("" ::: "memory");
}
}
