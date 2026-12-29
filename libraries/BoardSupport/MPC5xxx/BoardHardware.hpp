#pragma once

#include "IBoardSupport.hpp"

namespace mpc {
inline constexpr Word BoardReferenceHz = 8000000;
inline constexpr Word Fmpll = 0xc3f80000;
inline constexpr Word FmpllStatus = Fmpll + 4;
inline constexpr Word PllSelectedAndLocked = 0xc8;

inline volatile Word& Register(Word address)
{
    return *reinterpret_cast<volatile Word*>(address);
}

inline void BusBarrier()
{
    asm volatile("mbar 0" ::: "memory");
}

inline bool WaitForPll()
{
    for (Word retries = 1000000; retries != 0; --retries) {
        if ((Register(FmpllStatus) & PllSelectedAndLocked) == PllSelectedAndLocked) {
            return true;
        }
    }
    return false;
}

inline void SetConservativeFlashTiming(Word flashBase)
{
    auto& timing = Register(flashBase + 0x1c);
    // Restore the reset wait-state settings before raising the clock.
    constexpr Word MaximumWaitStates = 0xff00;
    const Word current = timing;
    if ((current & MaximumWaitStates) != MaximumWaitStates) {
        timing = current | MaximumWaitStates;
    }
}

// MPC5xxx startup selects the system clock as the time-base source.
class MPC5xxxBoardSupport : public IBoardSupport {
public:
    Word Now() const override
    {
        Word counter;
        asm volatile("mftb %0" : "=r"(counter));
        return counter;
    }

    Word TimerHz() const override { return timeBaseHz; }

protected:
    Word timeBaseHz = 0;
};

class E200Watchdog {
public:
    void Initialize()
    {
        coreEnabled = (ReadTimerControl() & 0x38000000u) != 0;
        Service();

        Word hid0;
        asm volatile("mfspr %0, 1008" : "=r"(hid0));
        constexpr Word TimeBaseEnable = 0x4000;
#if defined(MPC5674F) || defined(MPC5777C)
        constexpr Word AlternateTimeBaseClock = 0x2000;
        if (hid0 & AlternateTimeBaseClock) {
            asm volatile("mtspr 1008, %0; isync" ::
                "r"(hid0 & ~TimeBaseEnable) : "memory");
            hid0 &= ~AlternateTimeBaseClock;
#ifdef MPC5777C
            // Change the source with TBEN clear and start a fresh time base.
            asm volatile("mtspr 1008, %0; isync; mtspr 284, %1; mtspr 285, %1" ::
                "r"(hid0 & ~TimeBaseEnable), "r"(0u) : "memory");
#endif
        }
#endif
        asm volatile("mtspr 1008, %0; isync" :: "r"(hid0 | TimeBaseEnable) : "memory");
    }

    void Configure(unsigned short rchw, unsigned timeBaseBit)
    {
        constexpr unsigned WatchdogEnable = 0x0400;
        constexpr Word WatchdogFields = 0xf81e0000;
        constexpr Word ResetOnTimeout = 0x10000000;
        const Word bit = 63u - timeBaseBit;
        const Word period = ((bit & 3u) << 30) | ((bit >> 2) << 17);
        const Word control = ReadTimerControl() & ~WatchdogFields;
        ClearStatus();
        const Word enabledFields = rchw & WatchdogEnable ? ResetOnTimeout | period : 0;
        asm volatile("mtspr 340, %0; isync" :: "r"(control | enabledFields) : "memory");
        coreEnabled = (ReadTimerControl() & 0x38000000u) != 0;
    }

    void Service() const
    {
        if (coreEnabled) {
            ClearStatus();
        }
    }

private:
    static Word ReadTimerControl()
    {
        Word control;
        asm volatile("mfspr %0, 340" : "=r"(control));
        return control;
    }

    static void ClearStatus()
    {
        asm volatile("mtspr 336, %0" :: "r"(0xc0000000u) : "memory");
    }

    bool coreEnabled = false;
};
}
