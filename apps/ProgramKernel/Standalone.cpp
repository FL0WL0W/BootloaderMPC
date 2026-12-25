#include "IBoardSupport.hpp"

// Both launchers pass clocks in r3/r4. Kernel startup replaces this stack.
extern "C" [[noreturn]] void __kernel_entry(mpc::Word referenceHz, mpc::Word systemHz);

extern "C" [[noreturn]] void StandaloneMain()
{
    auto* board = mpc::GetBoardSupport();
    if (!board) {
        for (;;) asm volatile("" ::: "memory");
    }
    mpc::Word referenceHz, systemHz;
    board->Initialize(referenceHz, systemHz);
    board->ServiceWatchdogs();
    __kernel_entry(referenceHz, systemHz);
}
