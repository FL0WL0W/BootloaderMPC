#include "BoardHardware.hpp"
#include "C90Timing.hpp"

namespace mpc {
namespace {
constexpr Word CrystalHz = 40000000;
constexpr Word CoreHz = 180000000;
constexpr Word Sysdiv = 0xc3f909a0;
constexpr Word PllClocks = 0x2110;
constexpr Word Synth1 = Fmpll + 8, Synth2 = Fmpll + 12;
constexpr Word PllSettings = 0x7009004a; // 40 MHz / 10 * (74 + 16) = 360 MHz VCO
constexpr Word Locked = 8;

class BoardSupportE82 final : public MPC5xxxBoardSupport {
    E200Watchdog core;

    bool WaitForLock()
    {
        for (Word i = 0; i < 1000000; ++i) {
            if (Register(FmpllStatus) & Locked) return true;
            if (!(i & 255)) ServiceWatchdogs();
        }
        return false;
    }

    bool InitializeClock()
    {
        const Word clocks = Register(Sysdiv);
        // A RAM launch normally inherits this locked configuration from GM.
        if ((clocks & 0x331c) == PllClocks &&
            (Register(Synth1) & 0x700f00ff) == PllSettings &&
            (Register(Synth2) & 0x3f) == 1) return WaitForLock();

        // Internal boot starts on IRC. Switch away from the PLL before changing it.
        if (clocks & 0x80000000u) Register(Sysdiv) = clocks & 0x7fffffffu;
        Register(Sysdiv) = 0x10;
        BusBarrier();
        if ((Register(Sysdiv) & 0x331c) != 0x10) return false;
        Register(Synth2) = 15;
        Register(Synth1) = PllSettings;
        BusBarrier();
        if (!WaitForLock()) return false;
        Register(Sysdiv) = PllClocks;
        BusBarrier();
        if ((Register(Sysdiv) & 0x331c) != PllClocks) return false;
        // Match the stock /16, /8, /4, /2 ramp with 200 us at each step.
        for (Word divider = 16; divider > 2; divider >>= 1) {
            const Word start = Now();
            for (Word attempts = 0; Now() - start < 72000u / divider; ++attempts) {
                if (attempts == 1000000) return false;
                ServiceWatchdogs();
            }
            Register(Synth2) = (divider >> 1) - 1;
            BusBarrier();
            if (!WaitForLock()) return false;
        }
        Register(Sysdiv) = 0x80000000u | PllClocks;
        return true;
    }

public:
    void Initialize(Word& reference, Word& system) override
    {
        core.Initialize();
        ServiceWatchdogs();
        reference = CrystalHz;
        timeBaseHz = system = 0;
        // The stock reset entry drives GPIO4 high before setting up the clocks.
        *reinterpret_cast<volatile unsigned char*>(0xc3f90604) = 1;
        *reinterpret_cast<volatile unsigned short*>(0xc3f90048) = 0x0200;
        c90::PrepareClockChange();
        // Only core 0 runs. Quiesce the second flash read port before erase.
        auto& port1 = Register(0xc3f88028);
        port1 = port1 & ~c90::Prefetch;
        BusBarrier();
        port1 = 0;
        BusBarrier();
        if (!InitializeClock()) return;
        c90::EnableFlashReads();
        timeBaseHz = system = CoreHz;
    }

    void ServiceWatchdogs() override
    {
        core.Service();
        // The active E82 table selects the core-local SWT, fixed service mode.
        auto* swt = reinterpret_cast<volatile Word*>(0xfff38000);
        if (swt[0] & 1) {
            swt[4] = 0xa602;
            swt[4] = 0xb480;
        }
    }

    void ConfigureApplicationWatchdog(unsigned short rchw) override { core.Configure(rchw, 45); }
};

constinit BoardSupportE82 board;
}
constinit const BoardSupportHeader __board_support{.instance = &board};
}
