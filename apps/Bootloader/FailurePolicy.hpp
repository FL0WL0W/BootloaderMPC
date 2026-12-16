#pragma once

#include "BootContract.hpp"

namespace mpc {
constexpr void CountFailure(FailureRecord& history, Word progress, Word threshold, Word limit)
{
    const Word distance = progress >= history.reference ?
        progress - history.reference : history.reference - progress;
    if (history.failures == 0 || distance > threshold) {
        history.reference = progress;
        history.failures = 1;
    } else if (history.failures < limit) {
        ++history.failures;
    }
}
}
