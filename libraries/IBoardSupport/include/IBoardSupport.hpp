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

    // Free-running 32-bit ticks. Subtract unsigned samples to handle wraparound.
    virtual Word Now() const = 0;
    // Frequency of Now() after Initialize(), or zero if the clock is unknown.
    virtual Word TimerHz() const = 0;

protected:
    ~IBoardSupport() = default;
};

// The bootloader copies this header, the object and its vtable to fixed SRAM.
// Bump the signature when the interface layout changes.
inline constexpr Word BoardSupportSignature = 0x42535034; // BSP4
struct BoardSupportHeader {
    Word signature = BoardSupportSignature;
    Word headerSize = sizeof(BoardSupportHeader);
    IBoardSupport* instance;
};
static_assert(sizeof(BoardSupportHeader) == 12);

extern "C" const BoardSupportHeader __board_support __attribute__((section(".board_header")));

inline IBoardSupport* GetBoardSupport()
{
    const volatile auto& header = __board_support;
    if (header.signature != BoardSupportSignature || header.headerSize != sizeof(BoardSupportHeader)) {
        return nullptr;
    }
    return header.instance;
}
}
