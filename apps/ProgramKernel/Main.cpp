#include "BoardSupportApi.hpp"
#include "BootContract.hpp"
#include "Diagnostics.hpp"

extern "C" void ClearKernelBootContract();

namespace mpc {
volatile ProgrammingReason KernelProgrammingReason;
}

inline void* operator new(size_t, void* address) noexcept { return address; }
namespace {
mpc::Word Now()
{
    mpc::Word time;
    asm volatile("mftb %0" : "=r"(time));
    return time;
}
}

extern "C" [[noreturn]] void ProgramKernelMain(mpc::Word bootloaderAddress, mpc::Word bootloaderSize)
{
    const auto* board = mpc::GetBoardSupportApi();
    const auto* api = mpc::GetBootApi();
    const auto referenceClockHz = api ? api->referenceClockHz : 0;
    const auto systemClockHz = api ? api->systemClockHz : 0;
    mpc::KernelProgrammingReason = api ? mpc::Contract().programmingReason :
        mpc::ProgrammingReason::None;
    ClearKernelBootContract();

    if (board && referenceClockHz && systemClockHz) {
        const auto support = mpc::InitializeKernelSupport(referenceClockHz,
            bootloaderAddress, bootloaderSize);
        if (support.ready) {
            // Keep large transport buffers out of the stack. Startup cleared BSS.
            alignas(mpc::IsoTp) static unsigned char transportStorage[sizeof(mpc::IsoTp)];
            alignas(mpc::Diagnostics) static unsigned char diagnosticsStorage[sizeof(mpc::Diagnostics)];
            auto& transport = *new (transportStorage) mpc::IsoTp(support.can, systemClockHz);
            auto& diagnostics = *new (diagnosticsStorage) mpc::Diagnostics(transport, support);
            const uint8_t ready[] = {0x99};
            transport.Send(ready, sizeof(ready));
            for (;;) {
                board->serviceWatchdogs();
                const auto now = Now();
                transport.Service(now);
                diagnostics.Service(now, systemClockHz);
                if (diagnostics.ReadyToReset()) mpc::ResetFromProgrammingKernel();
            }
        }
    }
    for (;;) {
        if (board) board->serviceWatchdogs();
    }
}
