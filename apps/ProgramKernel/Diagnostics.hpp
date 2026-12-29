#pragma once
#include "DiagnosticProfile.hpp"
#include "IsoTp.hpp"
#include "KernelSupport.hpp"
#include "SHA256.h"

namespace mpc {
class Diagnostics {
public:
    Diagnostics(IsoTp& transport, const KernelSupport& support);
    void Service(uint32_t now, uint32_t timerHz);
    bool ReadyToReset() const { return resetRequested && transport.Ready(); }

private:
    struct Transfer {
        uint32_t address = 0, length = 0, offset = 0;
        unsigned previousLength = 0;
        uint8_t sequence = 1, format = 0;
        bool active = false, previous = false, upload = false, failed = false;
    };
    struct Operation { uint32_t address; uint16_t length; uint8_t index; bool erase; };
    void Request(const uint8_t* request, unsigned length);
    void TransferData(const uint8_t* request, unsigned length);
    void Routine(const uint8_t* request, unsigned length);
    void StartInventory(unsigned length);
    void QueueErase(unsigned index);
    void Operations(uint32_t now, uint32_t timerHz);
    void Inventory(uint32_t now, uint32_t timerHz);
    bool HashSlice(unsigned index);
    bool ReadBusy(uint32_t address, unsigned size) const;
    bool ExclusiveInventory() const;
    void BackgroundHash();
    void Negative(uint8_t sid, uint8_t reason);
    void EraseResponse(unsigned block, uint8_t status);
    bool Writable(uint32_t address, uint32_t size) const;

    IsoTp& transport;
    const KernelSupport& board;
    size_t blockCount;
    const FlashBlock* blocks;
    Transfer transfer;
    uint8_t response[IsoTp::Capacity];
    alignas(4) uint8_t uploadReplay[IsoTp::Capacity];
    alignas(4) uint8_t scratch[4096];
    static constexpr unsigned WriteSlots = DiagnosticsConfig.writeSlots;
    static constexpr unsigned QueueSize = DiagnosticsConfig.queueSize;
    alignas(4) uint8_t writes[WriteSlots][4096];
    bool writeInUse[WriteSlots] = {};
    uint32_t lastEraseStatus = 0;
    Operation queue[QueueSize];
    unsigned head = 0, count = 0, pendingWrites = 0;
    bool operationStarted = false;
    bool inventoryActive = false, resetRequested = false;
    unsigned inventoryBlock = 0, hashOffset = 0, hashBlock = 0;
    uint32_t lastPending = 0;
    static constexpr unsigned MaxBlocks = 46; // Largest supported flash layout.
    bool hashValid[MaxBlocks] = {};
    bool hashQueued[MaxBlocks] = {}, rewriteTracking[MaxBlocks] = {};
    uint32_t rewriteThrough[MaxBlocks] = {};
    uint8_t hashes[MaxBlocks][32];
    Kernel::SHA256 hash;
};
}
