#include "Mpc5674fClock.hpp"

namespace mpc {
namespace {
class BoardSupportGPEC2A final : public MPC5xxxBoardSupport {
public:
    void Initialize(Word& referenceClockHz, Word& systemClockHz) override
    {
        core.Initialize();
        referenceClockHz = BoardReferenceHz;
        timeBaseHz = systemClockHz = InitializeMpc5674fClock(referenceClockHz);
    }

    void ServiceWatchdogs() override
    {
        core.Service();
    }

    void ConfigureApplicationWatchdog(unsigned short rchw) override
    {
        core.Configure(rchw, 25);
    }

private:
    E200Watchdog core;
};

constinit BoardSupportGPEC2A board;
}

constinit const BoardSupportHeader __board_support{.instance = &board};
}
