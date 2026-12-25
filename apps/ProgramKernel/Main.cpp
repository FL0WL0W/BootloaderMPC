#include "IBoardSupport.hpp"
#include "BootContract.hpp"
#include "Diagnostics.hpp"

extern "C" void ClearKernelBootContract();

namespace mpc {
volatile ProgrammingReason KernelProgrammingReason;
}

inline void* operator new(size_t, void* address) noexcept { return address; }

extern "C" [[noreturn]] void ProgramKernelMain(mpc::Word, mpc::Word)
{
    auto* board = mpc::GetBoardSupport();
    const auto* api = mpc::GetBootApi();
    const auto referenceClockHz = api ? api->referenceClockHz : 0;
    const auto systemClockHz = api ? api->systemClockHz : 0;
    mpc::KernelProgrammingReason = api ? mpc::Contract().programmingReason :
        mpc::ProgrammingReason::None;
    ClearKernelBootContract();

    const auto timerHz = board ? board->TimerHz() : 0;
    if (board && referenceClockHz && systemClockHz && timerHz) {
        const auto support = mpc::InitializeKernelSupport(referenceClockHz);
        if (support.ready) {
            // Keep large transport buffers out of the stack. Startup cleared BSS.
            alignas(mpc::IsoTp) static unsigned char transportStorage[sizeof(mpc::IsoTp)];
            alignas(mpc::Diagnostics) static unsigned char diagnosticsStorage[sizeof(mpc::Diagnostics)];
            auto& transport = *new (transportStorage) mpc::IsoTp(support.can, timerHz);
            auto& diagnostics = *new (diagnosticsStorage) mpc::Diagnostics(transport, support);
            const uint8_t ready[] = {0x99};
            transport.Send(ready, sizeof(ready));
            for (;;) {
                board->ServiceWatchdogs();
                const auto now = board->Now();
                transport.Service(now);
                diagnostics.Service(now, timerHz);
                if (diagnostics.ReadyToReset()) mpc::ResetFromProgrammingKernel();
            }
        }
    }
    for (;;) {
        if (board) board->ServiceWatchdogs();
    }
}
