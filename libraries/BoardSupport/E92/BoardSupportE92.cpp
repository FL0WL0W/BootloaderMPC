#include "DspiWatchdog.hpp"
#include "Mpc5674fClock.hpp"

namespace mpc {
namespace {
class BoardSupportE92 final : public MPC5xxxBoardSupport {
public:
    void Initialize(Word& referenceClockHz, Word& systemClockHz) override
    {
        core.Initialize();
        referenceClockHz = BoardReferenceHz;
        timeBaseHz = systemClockHz = InitializeMpc5674fClock(referenceClockHz);
        if (systemClockHz != 0) {
            dspi.SetPad(106, 0x0a04); // PCS0_D
            dspi.SetPad(470, 0x0a04); // SCK_D
            dspi.SetPad(471, 0x0a14); // SOUT_D
            dspi.SetPad(472, 0x0914); // SIN_D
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
        if (sendSecondCommand) {
            dspi.Start(0x6140);
            sendSecondCommand = false;
            return;
        }
        const Word now = Now();
        if (now - lastFeed >= FeedPeriodTicks) {
            lastFeed = now;
            dspi.Start(0x62a0);
            sendSecondCommand = true;
        }
    }

    void ConfigureApplicationWatchdog(unsigned short rchw) override
    {
        if (dspi.Finish() && sendSecondCommand) {
            dspi.Start(0x6140);
            sendSecondCommand = false;
            dspi.Finish();
        }
        core.Configure(rchw, 25);
    }

private:
    static constexpr Word FeedPeriodTicks = 3200000;
    E200Watchdog core;
    DspiWatchdog dspi;
    Word lastFeed = 0;
    bool externalReady = false;
    bool sendSecondCommand = false;
};

constinit BoardSupportE92 board;
}

constinit const BoardSupportHeader __board_support{.instance = &board};
}
