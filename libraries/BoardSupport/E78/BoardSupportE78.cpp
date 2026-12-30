#include "C90Timing.hpp"
#include "DspiWatchdog.hpp"

namespace mpc {
namespace {
Word InitializeClock()
{
    constexpr Word SynthesisFields = 0x7fb80000;
    constexpr Word FailureResets = 0x00030000;
    constexpr Word ModulationDepth = 0x00000c00;
    constexpr Word Multiplier = 12u << 23; // 8 MHz * (12 + 4)

    c90::PrepareClockChange();
    const Word original = Register(Fmpll);
    const Word settings = (original & ~(SynthesisFields | FailureResets | ModulationDepth)) |
        Multiplier;
    Register(Fmpll) = settings | (1u << 19); // Divide by two while relocking.
    BusBarrier();
    if (!WaitForPll()) {
        return 0;
    }
    Register(Fmpll) = settings | (original & FailureResets);
    BusBarrier();
    if (!WaitForPll()) return 0;
    c90::EnableFlashReads128MHz();
    return 128000000u;
}

class BoardSupportE78 final : public MPC5xxxBoardSupport {
public:
    void Initialize(Word& referenceClockHz, Word& systemClockHz) override
    {
        core.Initialize();
        referenceClockHz = BoardReferenceHz;
        timeBaseHz = systemClockHz = InitializeClock();
        if (systemClockHz != 0) {
            dspi.SetPad(98, 0x0a04);  // SCKD
            dspi.SetPad(99, 0x0914);  // SIND
            dspi.SetPad(100, 0x0a14); // SOUTD
            dspi.SetPad(106, 0x0a04); // PCSD0
            dspi.Initialize();
            externalReady = true;
            lastFeed = Now() - FeedPeriodTicks;
        }
    }

    void ServiceWatchdogs() override
    {
        core.Service();
        if (!externalReady || !dspi.Poll()) {
            return;
        }
        const Word now = Now();
        if (now - lastFeed >= FeedPeriodTicks) {
            lastFeed = now;
            command ^= 0x3e00; // Invert the five watchdog bits from the E78 seed.
            dspi.Start(command);
        }
    }

    void ConfigureApplicationWatchdog(unsigned short rchw) override
    {
        dspi.Finish();
        core.Configure(rchw, 24);
    }

private:
    static constexpr Word FeedPeriodTicks = 400000;
    E200Watchdog core;
    DspiWatchdog dspi;
    Word lastFeed = 0;
    unsigned short command = 0x6a2c;
    bool externalReady = false;
};

constinit BoardSupportE78 board;
}

constinit const BoardSupportHeader __board_support{.instance = &board};
}
