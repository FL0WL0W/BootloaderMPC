#pragma once

#include "IBoardSupport.hpp"
#include <stdint.h>

namespace mpc {
namespace {
template<class T> volatile T& Reg(uint32_t address) { return *reinterpret_cast<volatile T*>(address); }

void ConfigureMios()
{
    // MIOS14 module and shared PWM prescaler.
    Reg<uint16_t>(0x00306806) = 0x2007;
    Reg<uint16_t>(0x00306816) = 0xc004;
}

void ConfigureZeroDuty(unsigned channel, uint16_t control)
{
    const uint32_t base = 0x00306000u + 8u * channel;
    Reg<uint16_t>(base) = 0;     // Period of 65536 clocks
    Reg<uint16_t>(base + 2) = 0; // Zero pulse width
    Reg<uint16_t>(base + 6) = control;
}

void ConfigurePwmOutputs(uint16_t channel17)
{
    for (unsigned channel = 0; channel < 4; ++channel) {
        ConfigureZeroDuty(channel, 0x64fe);
    }
    ConfigureZeroDuty(16, 0x64ff);
    ConfigureZeroDuty(17, channel17);

    // Static output mode. MPWM20/21 take over B8/B9 at the same low level.
    Reg<uint16_t>(0x00306096) = 0x68fe; // MPWM18 high
    Reg<uint16_t>(0x0030609e) = 0x60fe; // MPWM19 low
    Reg<uint16_t>(0x003060a6) = 0x6067;
    Reg<uint16_t>(0x003060ae) = 0x60e0;
}

template<class Board>
class MPC56xBoardSupport final : public IBoardSupport {
public:
    void Initialize(Word& reference, Word& system) override
    {
        ConfigureFlashChipSelect();
        StartPll(reference, system);
        // Run IMB3 at the full system clock for TouCAN and QSPI.
        Reg<uint32_t>(0x00307f80) = 0x20000000;
        asm volatile("sync" ::: "memory");
        Board::InitializeOutputs();
        WaitForPllAndStartTimebase(system);

        Reg<uint16_t>(Qspi) = 0x0080;
        auto& port = Reg<uint8_t>(Qspi + 0x15);
        port = (port & 0x80) | 0x78;
        Reg<uint8_t>(Qspi + 0x16) = Board::QspiPins;
        Reg<uint8_t>(Qspi + 0x17) = 0xfe;
        Reg<uint16_t>(Qspi + 0x18) = 0x8004;
        QueueWatchdog(/*startup=*/true);
        StartWatchdogService();
    }

    void ServiceWatchdogs() override
    {
        if (WatchdogDue()) QueueWatchdog(/*startup=*/false);
    }

    Word Now() const override
    {
        register Word value asm("r3");
        asm volatile(".long 0x7c6c42e6" : "=r"(value));
        return value;
    }

    Word TimerHz() const override { return 1000000u; }

    void ConfigureApplicationWatchdog(unsigned short) override
    {
        for (unsigned timeout = 100000; timeout && (Reg<uint16_t>(Qspi + 0x1a) & 0x8000); --timeout) {
            FeedInternal();
            if (Reg<uint8_t>(Qspi + 0x1f) & 0x80) Reg<uint16_t>(Qspi + 0x1a) = 0;
        }
    }

private:
    static constexpr uint32_t Qspi = 0x00305000;

    static void QueueWatchdog(bool startup)
    {
        constexpr uint8_t first = 0xd0 | Board::WatchdogSelect;
        constexpr uint8_t last = 0xc0 | Board::WatchdogSelect;
        Reg<uint16_t>(Qspi + 0x180) = startup ? 0x85f0 : 0x6a00;
        Reg<uint16_t>(Qspi + 0x182) = 0;
        // Three startup words or seven service words. The low nibble selects the companion.
        Reg<uint16_t>(Qspi + 0x184) = startup ? 0 : 0x5400;
        Reg<uint8_t>(Qspi + 0x1c0) = first;
        Reg<uint8_t>(Qspi + 0x1c1) = startup ? last : 0xff;
        Reg<uint8_t>(Qspi + 0x1c2) = last;
        if (!startup) {
            for (unsigned i = 3; i <= 6; ++i) {
                Reg<uint16_t>(Qspi + 0x180 + 2 * i) = 0;
                Reg<uint8_t>(Qspi + 0x1c0 + i) = i == 3 ? 0xff : first;
            }
        }
        Reg<uint8_t>(Qspi + 0x1e) = 0;
        Reg<uint16_t>(Qspi + 0x1c) = startup ? 0x0200 : 0x0600;
        auto& status = Reg<uint8_t>(Qspi + 0x1f);
        status = status & 0x7f;
        asm volatile("eieio" ::: "memory");
        Reg<uint16_t>(Qspi + 0x1a) = 0x8c01;
    }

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
