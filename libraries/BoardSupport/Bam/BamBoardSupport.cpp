#include "IBoardSupport.hpp"

namespace mpc {
namespace {
class BamBoardSupport final : public IBoardSupport {
public:
    void Initialize(Word& referenceClockHz, Word& systemClockHz) override
    {
        referenceClockHz = 0;
        systemClockHz = 0;

        // Retain BAM's timer configuration. TCR[WRC/WIE] indicate whether
        // the core watchdog is configured to reset or interrupt.
        Word timerControl;
        asm volatile("mfspr %0, 340" : "=r"(timerControl));
        coreWatchdogEnabled = (timerControl & 0x38000000u) != 0;
    }

    void ServiceWatchdogs() override
    {
        if (coreWatchdogEnabled) {
            asm volatile("mtspr 336, %0" :: "r"(0xc0000000u) : "memory");
        }
    }

    void ConfigureApplicationWatchdog(unsigned short) override
    {
        // A board clock and startup timeout are needed to arm a new watchdog.
    }

private:
    bool coreWatchdogEnabled = false;
};

constinit BamBoardSupport board;
}

IBoardSupport& BoardSupport()
{
    return board;
}
}
