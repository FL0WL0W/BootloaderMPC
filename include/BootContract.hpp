#pragma once

#include "BootApi.hpp"

namespace mpc {

enum class ProgrammingReason : Word {
    None,
    ApplicationRequest,
    RepeatedFailure,
    NoApplication,
    UnsupportedApplication,
    ClockInitializationFailed,
    ProgrammingKernelInvalid,
    BoardRecovery
};

struct ProgressRecord {
    Word sequence;
    Word count;
    Word check;
};

struct FailureRecord {
    Word sequence;
    Word reference;
    Word failures;
    Word consumedAttempt;
    Word check;
};

struct alignas(8) BootContract {
    BootApi api;
    Word attempt;
    Word applicationRunning;
    Word request;
    ProgressRecord progress[2];
    FailureRecord history[2];
    Word lastProgress;
    Word resetStatus;
    ProgrammingReason programmingReason;
};
static_assert(sizeof(BootContract) <= 128);
static_assert(__builtin_offsetof(BootContract, api) == 0);

inline volatile BootContract& Contract()
{
    return *reinterpret_cast<volatile BootContract*>(__boot_contract);
}

inline void Sync()
{
    asm volatile("sync" ::: "memory");
}

constexpr Word ProgressCheck(Word attempt, Word sequence, Word count)
{
    return ~(attempt ^ (sequence * 0x9e3779b9u) ^ count);
}

inline bool IsNewer(Word sequence, Word previous)
{
    return sequence != previous && (sequence - previous) < 0x80000000u;
}

inline constexpr Word ProgrammingRequest = 0x5052474Du;
}
