#pragma once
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
    void Operations();
    void Inventory(uint32_t now, uint32_t timerHz);
    bool HashSlice(unsigned index);
    bool Read(uint32_t address, uint8_t* data, unsigned size);
    void Negative(uint8_t sid, uint8_t reason);
    void EraseResponse(unsigned block, uint8_t status);
    bool Writable(uint32_t address, uint32_t size) const;

    IsoTp& transport;
    const KernelSupport& board;
    size_t blockCount;
    const FlashBlock* blocks;
    Transfer transfer;
    uint8_t response[IsoTp::Capacity], uploadReplay[IsoTp::Capacity];
    alignas(4) uint8_t scratch[4096];
#ifdef MPC56x
    // Buffer a full 64 KiB sector even with 4088-byte raw transfers.
    static constexpr unsigned WriteSlots = 17;
#else
    static constexpr unsigned WriteSlots = 2;
#endif
    uint8_t writes[WriteSlots][4096];
    bool writeInUse[WriteSlots] = {};
    Operation queue[30];
    unsigned head = 0, count = 0, pendingWrites = 0;
    bool operationStarted = false;
    bool inventoryActive = false, resetRequested = false;
    unsigned inventoryBlock = 0, hashOffset = 0, hashBlock = 0;
    uint32_t lastPending = 0;
    bool hashValid[46] = {};
    bool hashQueued[46] = {}, rewriteTracking[46] = {};
    uint32_t rewriteThrough[46] = {};
    uint8_t hashes[46][32];
    Kernel::SHA256 hash;
};
}
