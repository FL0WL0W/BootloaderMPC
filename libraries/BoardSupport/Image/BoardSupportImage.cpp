#include "BoardSupportApi.hpp"
#include "IBoardSupport.hpp"

namespace {
void Initialize(mpc::Word& referenceClockHz, mpc::Word& systemClockHz)
{
    mpc::BoardSupport().Initialize(referenceClockHz, systemClockHz);
}

void ServiceWatchdogs()
{
    mpc::BoardSupport().ServiceWatchdogs();
}

void ConfigureApplicationWatchdog(unsigned short rchw)
{
    mpc::BoardSupport().ConfigureApplicationWatchdog(rchw);
}

bool BootRecovery()
{
    return mpc::BoardSupport().BootRecovery();
}
}

namespace mpc {
extern "C" constinit const BoardSupportApi BoardSupportTable
    __attribute__((section(".board_api"))) = {
        BoardSupportSignature,
        sizeof(BoardSupportApi),
        Initialize,
        ServiceWatchdogs,
        ConfigureApplicationWatchdog,
        BootRecovery
    };
}
