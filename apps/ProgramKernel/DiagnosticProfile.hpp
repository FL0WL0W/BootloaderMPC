#pragma once

namespace mpc {
// Background inventory yields to queued flash work. Exclusive inventory
// starts only on request and finishes before the next flash operation.
enum class InventoryMode { Background, Exclusive };

struct DiagnosticProfile {
    unsigned writeSlots = 2;
    unsigned queueSize = 30;
    InventoryMode inventory = InventoryMode::Background;
    bool yieldToTransport = false;
    bool allowSessionRestart = true;
    bool ramReadsWhileBusy = false;
    bool reportEraseProgress = false;
};

// Select storage sizes at compile time so small targets never reserve the
// external-flash write buffers. All targets run the same UDS state machine.
#if defined(MPC56x)
inline constexpr DiagnosticProfile DiagnosticsConfig{
    .writeSlots = 17, // A full 64 KiB sector at 4088 bytes per transfer.
    .yieldToTransport = true,
};
#elif defined(MPC5777C)
inline constexpr DiagnosticProfile DiagnosticsConfig{
    .queueSize = 40, // All 38 erase requests plus two writes.
    .inventory = InventoryMode::Exclusive,
    .allowSessionRestart = false,
    .ramReadsWhileBusy = true,
    .reportEraseProgress = true,
};
#elif defined(MPC5566) || defined(MPC5674F) || defined(MPC5676R)
inline constexpr DiagnosticProfile DiagnosticsConfig{};
#else
#error Missing diagnostic profile
#endif
}
