#pragma once

#include "BootApi.hpp"

namespace mpc {
inline constexpr Word BoardSupportSignature = 0x42535032; // BSP2

struct BoardSupportApi {
    Word signature;
    Word tableSize;
    void (*initialize)(Word& referenceClockHz, Word& systemClockHz);
    void (*serviceWatchdogs)();
    void (*configureApplicationWatchdog)(unsigned short rchw);
    bool (*bootRecovery)();
};
static_assert(sizeof(BoardSupportApi) == 24);

extern "C" const BoardSupportApi __board_support;

inline const BoardSupportApi* GetBoardSupportApi()
{
    // Loads must observe the image installed by startup.
    const volatile auto& api = __board_support;
    if (api.signature != BoardSupportSignature || api.tableSize != sizeof(BoardSupportApi)) {
        return nullptr;
    }
    return &__board_support;
}
}
