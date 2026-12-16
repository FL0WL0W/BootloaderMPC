#include "Mpc5674fClock.hpp"

namespace mpc {
namespace {
class BoardSupportGPEC2A final : public IBoardSupport {
public:
    void Initialize(Word& referenceClockHz, Word& systemClockHz) override
    {
        core.Initialize();
        referenceClockHz = 16000000u;
        systemClockHz = InitializeMpc5674fClock(referenceClockHz);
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

IBoardSupport& BoardSupport()
{
    return board;
}
}
