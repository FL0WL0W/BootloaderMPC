#pragma once

#include "IBoardSupport.hpp"
#include <stdint.h>

namespace mpc {
namespace {
template<class T> volatile T& Reg(uint32_t address) { return *reinterpret_cast<volatile T*>(address); }

class MPC56xBoardSupport : public IBoardSupport {
public:
    Word Now() const final
    {
        register Word value asm("r3");
        asm volatile(".long 0x7c6c42e6" : "=r"(value));
        return value;
    }

    Word TimerHz() const final { return 1000000u; }

    void ConfigureApplicationWatchdog(unsigned short) final
    {
        for (unsigned timeout = 100000; timeout && (Reg<uint16_t>(Qspi + 0x1a) & 0x8000); --timeout) {
            FeedInternal();
            if (Reg<uint8_t>(Qspi + 0x1f) & 0x80) Reg<uint16_t>(Qspi + 0x1a) = 0;
        }
    }

protected:
    static constexpr uint32_t Qspi = 0x00305000;

    static void ConfigureFlashChipSelect()
    {
        Reg<uint32_t>(0x002fc104) = 0xffe00020; // OR0: 2 MiB flash window
        Reg<uint32_t>(0x002fc100) = 0x109;      // BR0: write-protected at zero
        asm volatile("sync; isync" ::: "memory");
    }

    static void StartPll(Word& reference, Word& system)
    {
        reference = 4000000;
        system = 0;
        FeedInternal();
        // PLL x10 and the 1 MHz time base match the E38 and E67 ROM settings.
        Reg<uint32_t>(0x002fc384) = 0x55ccaa33;
        Reg<uint32_t>(0x002fc284) = 0x00900040;
        Reg<uint32_t>(0x002fc380) = 0x55ccaa33;
        Reg<uint32_t>(0x002fc280) = 0x00105300;
        asm volatile("sync; isync" ::: "memory");
    }

    // Each board sets up its outputs while the PLL locks.
    static void WaitForPllAndStartTimebase(Word& system)
    {
        for (unsigned timeout = 100000; timeout; --timeout) {
            if ((Reg<uint32_t>(0x002fc284) & 0xfff10000u) == 0x00910000u) {
                system = 40000000;
                break;
            }
            FeedInternal();
        }
        // TBE resets low. Start the service clock with reference interrupts masked.
        Reg<uint16_t>(0x002fc200) = 0x0001;
        asm volatile("sync; isync" ::: "memory");
    }

    void StartWatchdogService()
    {
        ConfigureApplicationWatchdog(0);
        last = Now() - ServicePeriod;
        ServiceWatchdogs();
    }

    // Feed the CPU on every pass, even while the external QSPI queue is busy.
    bool WatchdogDue()
    {
        FeedInternal();
        if (Reg<uint16_t>(Qspi + 0x1a) & 0x8000) {
            if (!(Reg<uint8_t>(Qspi + 0x1f) & 0x80)) return false;
            Reg<uint16_t>(Qspi + 0x1a) = 0;
        }
        const auto now = Now();
        if (now - last < ServicePeriod) return false;
        last = now;
        return true;
    }

private:
    static constexpr Word ServicePeriod = 3000; // 3 ms at 1 MHz
    Word last = 0;

    static void FeedInternal()
    {
        Reg<uint16_t>(0x002fc00e) = 0x556c;
        Reg<uint16_t>(0x002fc00e) = 0xaa39;
    }
};
}
}
