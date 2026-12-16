#pragma once

#include "BoardHardware.hpp"

namespace mpc {
inline Word InitializeMpc5674fClock(Word referenceHz)
{
    constexpr Word FlashA = 0xc3f88000;
    constexpr Word FlashB = 0xc3f8c000;
    constexpr Word SystemDivider = 0xc3f909a0;
    constexpr Word EnhancedSynthesizer1 = Fmpll + 8;
    constexpr Word EnhancedSynthesizer2 = Fmpll + 12;
    constexpr Word FailureResets = 0x00600000;
    constexpr Word ModulationDepth = 0x00000700;
    constexpr Word OutputDivider = 0x3f;

    SetConservativeFlashTiming(FlashA);
    SetConservativeFlashTiming(FlashB);
    BusBarrier();

    const Word original = Register(EnhancedSynthesizer2);
    const Word base = original & ~(FailureResets | ModulationDepth | OutputDivider);
    // ERFD encodes divisor minus one. Use /4 while relocking, then /2.
    Register(EnhancedSynthesizer2) = base | 3u;
    BusBarrier();
    // Feed the PLL 8 MHz on both boards. A multiplier of 64 gives 512 MHz.
    const Word predivider = referenceHz / 8000000u - 1u;
    auto& synthesizer = Register(EnhancedSynthesizer1);
    synthesizer = (synthesizer & ~0x000f00ffu) | (predivider << 16) | 48u;
    BusBarrier();
    if (!WaitForPll()) {
        return 0;
    }

    // Enhanced mode gives a 256 MHz core and a 128 MHz platform clock.
    auto& divider = Register(SystemDivider);
    divider = (divider & ~0x0000031cu) | 0x10u;
    BusBarrier();
    Register(EnhancedSynthesizer2) = base | (original & FailureResets) | 1u;
    BusBarrier();
    return WaitForPll() ? 256000000u : 0u;
}
}
