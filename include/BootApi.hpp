#pragma once

namespace mpc {
using Word = unsigned int;
static_assert(sizeof(Word) == 4);

inline constexpr char BootSignature[16] = "MPCBOOT-SRAM-v3";
inline constexpr Word BootApiVersion = 1;

extern "C" {
    using PublishProgressFunction = void(Word);
    using RequestProgrammingModeFunction = void();
}

struct BootApi {
    char signature[16];
    PublishProgressFunction* publishProgress;
    RequestProgrammingModeFunction* requestProgrammingMode;
    Word referenceClockHz;
    Word systemClockHz;
    Word abiVersion;
    Word tableSize;
};

static_assert(sizeof(BootApi) == 40);
static_assert(__builtin_offsetof(BootApi, publishProgress) == 16);
static_assert(__builtin_offsetof(BootApi, referenceClockHz) == 24);

extern "C" unsigned char __boot_contract[];

inline const volatile BootApi* GetBootApi()
{
    const auto* api = reinterpret_cast<const volatile BootApi*>(__boot_contract);
    for (unsigned i = 0; i < sizeof(BootSignature); ++i) {
        if (api->signature[i] != BootSignature[i]) {
            return nullptr;
        }
    }
    if (api->abiVersion != BootApiVersion || api->tableSize < sizeof(BootApi) ||
        !api->publishProgress || !api->requestProgrammingMode) {
        return nullptr;
    }
    return api;
}
}
