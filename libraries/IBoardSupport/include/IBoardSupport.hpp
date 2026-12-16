#pragma once

#include "BootApi.hpp"

namespace mpc {
class IBoardSupport {
public:
    // Set both frequencies in Hz after configuring the handoff clock.
    // Zero for both indicates frequencies were not determined. A known
    // reference with zero system frequency signals clock initialization failure.
    virtual void Initialize(Word& referenceClockHz, Word& systemClockHz) = 0;
    virtual void ServiceWatchdogs() = 0;
    // Called after Initialize(). Boards can check a recovery pin or latch here.
    virtual bool BootRecovery() { return false; }
    // Apply the board's watchdog policy for the selected application RCHW.
    virtual void ConfigureApplicationWatchdog(unsigned short applicationRchw) = 0;

protected:
    ~IBoardSupport() = default;
};

// Return a statically initialized board instance.
IBoardSupport& BoardSupport();
}
