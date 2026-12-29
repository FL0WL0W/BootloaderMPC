#include "Diagnostics.hpp"
#include "LZ4.h"

namespace mpc {
namespace {
constexpr bool BackgroundHashing = DiagnosticsConfig.inventory == InventoryMode::Background;

bool ParseRange(const uint8_t* data, unsigned size, uint32_t& address, uint32_t& length)
{
    if (!size) return false;
    const unsigned al = data[0] & 15, sl = data[0] >> 4;
    if (!al || al > 4 || !sl || sl > 4 || size != al + sl + 1) return false;
    address = length = 0;
    for (unsigned i = 0; i < al; ++i) address = (address << 8) | data[1 + i];
    for (unsigned i = 0; i < sl; ++i) length = (length << 8) | data[1 + al + i];
    return true;
}

void Write32(uint8_t* data, uint32_t value)
{
    for (unsigned i = 0; i < 4; ++i) data[i] = static_cast<uint8_t>(value >> (24 - i * 8));
}
}

Diagnostics::Diagnostics(IsoTp& transport, const KernelSupport& support)
    : transport(transport), board(support), blockCount(0), blocks(board.flash.GetBlockLayout(blockCount))
{
    if (BackgroundHashing) {
        for (unsigned i = 0; i < blockCount; ++i) hashQueued[i] = true;
    }
}

void Diagnostics::Negative(uint8_t sid, uint8_t reason)
{
    const uint8_t data[] = {0x7f, sid, reason};
    transport.Send(data, sizeof(data));
}

bool Diagnostics::Writable(uint32_t address, uint32_t size) const
{
    return board.ramDownloads.Contains(address, size) || board.flash.CanWrite(address, size);
}

bool Diagnostics::ExclusiveInventory() const
{
    return !BackgroundHashing && inventoryActive;
}

bool Diagnostics::ReadBusy(uint32_t address, unsigned size) const
{
    if (!count && !ExclusiveInventory()) return false;
    return !DiagnosticsConfig.ramReadsWhileBusy || !board.sram.Contains(address, size);
}

void Diagnostics::TransferData(const uint8_t* request, unsigned length)
{
    if (!transfer.active) return Negative(0x36, 0x24);
    if (length < 2 || (transfer.upload && length != 2)) return Negative(0x36, 0x13);
    const uint8_t sequence = request[1];
    if (transfer.previous && sequence == uint8_t(transfer.sequence - 1)) {
        if (transfer.upload) transport.Send(uploadReplay, transfer.previousLength);
        else {
            const uint8_t reply[] = {0x76, sequence};
            transport.Send(reply, sizeof(reply));
        }
        return;
    }
    if (sequence != transfer.sequence) return Negative(0x36, 0x73);
    if (transfer.offset == transfer.length) return Negative(0x36, 0x24);
    const uint32_t address = transfer.address + transfer.offset;
    const uint32_t left = transfer.length - transfer.offset;
    unsigned size;
    if (transfer.upload) {
        const unsigned capacity = transfer.format ? 4096 : IsoTp::Capacity - 2;
        size = left < capacity ? left : capacity;
        if (ReadBusy(address, size)) return Negative(0x36, 0x21);
        uploadReplay[0] = 0x76;
        uploadReplay[1] = sequence;
        if (transfer.format) {
            if (!board.Read(address, scratch, size)) return Negative(0x36, 0x31);
            size_t encoded;
            Kernel::LZ4EncodeResult result;
            do {
                encoded = IsoTp::Capacity - 4;
                result = Kernel::EncodeLZ4Block(scratch, size, uploadReplay + 4, encoded);
                if (result == Kernel::LZ4EncodeResult::OutputTooSmall) size /= 2;
            } while (size && result == Kernel::LZ4EncodeResult::OutputTooSmall);
            if (result != Kernel::LZ4EncodeResult::Success) return Negative(0x36, 0x72);
            uploadReplay[2] = static_cast<uint8_t>(size >> 8);
            uploadReplay[3] = static_cast<uint8_t>(size);
            transfer.previousLength = encoded + 4;
        } else {
            if (!board.Read(address, uploadReplay + 2, size)) return Negative(0x36, 0x31);
            transfer.previousLength = size + 2;
        }
        transport.Send(uploadReplay, transfer.previousLength);
    } else {
        if (length > 4090) return Negative(0x36, 0x13);
        const uint8_t* source = request + 2;
        size = length - 2;
        if (transfer.format) {
            if (length < 5) return Negative(0x36, 0x13);
            size = (unsigned(request[2]) << 8) | request[3];
            if (!size || size > sizeof(scratch)) return Negative(0x36, 0x31);
            if (Kernel::DecodeLZ4Block(request + 4, length - 4, scratch, size) !=
                Kernel::LZ4DecodeResult::Success) return Negative(0x36, 0x72);
            source = scratch;
        }
        if (size > left) return Negative(0x36, 0x71);
        if (!Writable(address, size)) return Negative(0x36, 0x31);
        if (board.ramDownloads.Contains(address, size)) {
            auto* destination = reinterpret_cast<volatile uint8_t*>(address);
            for (unsigned i = 0; i < size; ++i) destination[i] = source[i];
        } else {
            if (pendingWrites == WriteSlots || count == QueueSize) return Negative(0x36, 0x21);
            unsigned slot = 0;
            while (writeInUse[slot]) ++slot;
            for (unsigned i = 0; i < size; ++i) writes[slot][i] = source[i];
            writeInUse[slot] = true;
            queue[(head + count++) % QueueSize] = {address, uint16_t(size), uint8_t(slot), false};
            ++pendingWrites;
        }
        const uint8_t reply[] = {0x76, sequence};
        transport.Send(reply, sizeof(reply));
    }
    transfer.offset += size;
    ++transfer.sequence;
    transfer.previous = true;
}

void Diagnostics::EraseResponse(unsigned block, uint8_t status)
{
    const uint8_t result[] = {0x71, 1, 0xff, 1, static_cast<uint8_t>(block), status};
    transport.Send(result, sizeof(result));
}

void Diagnostics::Routine(const uint8_t* data, unsigned length)
{
    if (length < 4) return Negative(0x31, 0x13);
    if (data[1] != 1 || data[2] != 0xff) return Negative(0x31, 0x31);
    if (data[3] == 3 && board.submitPassword) {
        if (length != 37 || data[4] > 3) return Negative(0x31, 0x13);
        if (count) return Negative(0x31, 0x21);
        const auto status = board.submitPassword(data[4], data + 5);
        uint8_t reply[9] = {0x71, 1, 0xff, 3, data[4]};
        Write32(reply + 5, status);
        transport.Send(reply, sizeof(reply));
        return;
    }
    if (data[3] == 0) return StartInventory(length);
    if (data[3] == 1 && length == 5) return QueueErase(data[4]);
    Negative(0x31, 0x31);
}

void Diagnostics::StartInventory(unsigned length)
{
    if (BackgroundHashing) {
        if (length != 4 || inventoryActive) return Negative(0x31, 0x31);
    } else {
        if (length != 4) return Negative(0x31, 0x13);
        if (inventoryActive || count) return Negative(0x31, 0x21);
        Negative(0x31, 0x78);
    }
    board.flash.BeginInventory();
    inventoryActive = true;
    inventoryBlock = 0;
    lastPending = 0;
}

void Diagnostics::QueueErase(unsigned index)
{
    const auto access = board.flash.CheckErase(index);
    if (access == EraseAccess::NotReady) return Negative(0x31, 0x22);
    if (access != EraseAccess::Allowed) return Negative(0x31, 0x31);
    for (unsigned i = 0; i < count; ++i) {
        const auto& op = queue[(head + i) % QueueSize];
        if (op.erase && op.index == index) {
            EraseResponse(index, i == 0 && operationStarted ? 1 : 0);
            return;
        }
    }
    if (count == QueueSize) return Negative(0x31, 0x21);
    queue[(head + count++) % QueueSize] = {0, 0, static_cast<uint8_t>(index), true};
    EraseResponse(index, 0);
}

void Diagnostics::Operations(uint32_t now, uint32_t timerHz)
{
    if (!count || ExclusiveInventory()) return;
    if (DiagnosticsConfig.yieldToTransport && transport.HasPendingMessage()) return;
    const auto& op = queue[head];
    if (!operationStarted) {
        if (op.erase && !transport.Ready()) return;
        const bool started = op.erase ? board.flash.StartErase(op.index) :
            board.flash.StartProgram(op.address, writes[op.index], op.length);
        if (started) {
            operationStarted = true;
            if (op.erase) {
                lastEraseStatus = now;
                EraseResponse(op.index, 1);
            }
            return;
        }
    }
    const auto result = operationStarted ? board.flash.Poll() : FlashStatus::Failed;
    if (op.erase && !transport.Ready()) return;
    if (result == FlashStatus::Busy) {
        if (DiagnosticsConfig.reportEraseProgress && op.erase && now - lastEraseStatus >= timerHz) {
            EraseResponse(op.index, 1);
            lastEraseStatus = now;
        }
        return;
    }
    if (op.erase) {
        if (hashBlock == op.index) hashOffset = 0;
        hashValid[op.index] = false;
        hashQueued[op.index] = false;
        rewriteTracking[op.index] = result == FlashStatus::Success;
        rewriteThrough[op.index] = blocks[op.index].address;
        EraseResponse(op.index, result == FlashStatus::Success ? 2 : 3);
    } else {
        for (unsigned i = 0; i < blockCount; ++i) {
            const auto& block = blocks[i];
            const uint32_t end = block.address + block.size;
            const uint32_t start = op.address > block.address ? op.address : block.address;
            const uint32_t writeEnd = op.address + op.length < end ? op.address + op.length : end;
            if (start >= writeEnd) continue;
            if (hashBlock == i) hashOffset = 0;
            hashValid[i] = false;
            if (rewriteTracking[i] && result == FlashStatus::Success && start == rewriteThrough[i]) {
                rewriteThrough[i] = writeEnd;
                hashQueued[i] = writeEnd == end;
                if (hashQueued[i]) rewriteTracking[i] = false;
            } else {
                rewriteTracking[i] = false;
                hashQueued[i] = false;
            }
        }
        writeInUse[op.index] = false;
        --pendingWrites;
        if (result != FlashStatus::Success) transfer.failed = true;
    }
    operationStarted = false;
    head = (head + 1) % QueueSize;
    --count;
}

bool Diagnostics::HashSlice(unsigned index)
{
    if (hashValid[index]) return true;
    if (!hashOffset || hashBlock != index) {
        hash.Reset();
        hashBlock = index;
        hashOffset = 0;
    }
    const auto& block = blocks[index];
    const unsigned left = block.size - hashOffset;
    const unsigned slice = left < 256 ? left : 256;
    if (!board.HashFlash(hash, block.address + hashOffset, scratch, slice)) return false;
    hashOffset += slice;
    if (hashOffset != block.size) return false;
    hash.Final(hashes[index]);
    hashValid[index] = true;
    hashQueued[index] = false;
    hashOffset = 0;
    return true;
}

void Diagnostics::BackgroundHash()
{
    // Leave time for consecutive frames without waiting for an ACK of 0x99.
    if (count || transport.HasPendingMessage()) return;
    // Descending writes can queue a lower block while this one is unfinished.
    if (hashOffset && hashQueued[hashBlock]) {
        HashSlice(hashBlock);
        return;
    }
    for (unsigned i = 0; i < blockCount; ++i) {
        if (hashQueued[i]) {
            HashSlice(i);
            return;
        }
    }
}

void Diagnostics::Inventory(uint32_t now, uint32_t timerHz)
{
    if (!inventoryActive) {
        if (BackgroundHashing) BackgroundHash();
        return;
    }
    if (!BackgroundHashing && !lastPending) lastPending = now;
    // An exclusive inventory may have jobs queued behind it. Background
    // inventory yields until flash returns to read mode.
    if ((BackgroundHashing && count) || !HashSlice(inventoryBlock)) {
        const auto interval = BackgroundHashing ? timerHz / 16 : timerHz;
        if (transport.Ready() && now - lastPending >= interval) {
            Negative(0x31, 0x78);
            lastPending = now;
        }
        return;
    }
    const auto& block = blocks[inventoryBlock];
    if (!transport.Ready()) return;
    response[0] = 0x71;
    response[1] = 1;
    response[2] = 0xff;
    response[3] = 0;
    response[4] = static_cast<uint8_t>(blockCount);
    response[5] = static_cast<uint8_t>(inventoryBlock);
    Write32(response + 6, block.address);
    Write32(response + 10, block.size);
    for (unsigned i = 0; i < 32; ++i) response[i + 14] = hashes[inventoryBlock][i];
    transport.Send(response, 46);
    if (!BackgroundHashing) lastPending = 0;
    if (++inventoryBlock == blockCount) inventoryActive = false;
}

void Diagnostics::Request(const uint8_t* data, unsigned length)
{
    const uint8_t sid = data[0];
    uint32_t address, size;
    switch (sid) {
    case 0x10: {
        if (length != 2) return Negative(sid, 0x13);
        if (data[1] != 2) return Negative(sid, 0x12);
        if (!DiagnosticsConfig.allowSessionRestart) return Negative(sid, 0x22);
        if (count) return Negative(sid, 0x21);
        transfer = {};
        inventoryActive = false;
        inventoryBlock = 0;
        const uint8_t reply[] = {0x50};
        transport.Send(reply, sizeof(reply));
        return;
    }
    case 0x11: {
        if (length != 2) return Negative(sid, 0x13);
        if (data[1] != 3) return Negative(sid, 0x12);
        if (count || ExclusiveInventory()) return Negative(sid, 0x21);
        const uint8_t reply[] = {0x51, 0x03};
        resetRequested = transport.Send(reply, sizeof(reply));
        if (resetRequested) transport.StopReceiving();
        return;
    }
    case 0x22: {
        if (length != 3) return Negative(sid, 0x13);
        if (data[1] != 0xf1 || data[2] != 0xa0) return Negative(sid, 0x31);
        // Project DID F1A0 identifies a running programming kernel.
        const uint8_t reply[] = {0x62, 0xf1, 0xa0, 'M', 'P', 'K', 1};
        transport.Send(reply, sizeof(reply));
        return;
    }
    case 0x23:
        if (!ParseRange(data + 1, length - 1, address, size)) return Negative(sid, 0x13);
        if (!size || size >= IsoTp::Capacity) return Negative(sid, 0x31);
        if (ReadBusy(address, size)) return Negative(sid, 0x21);
        if (!board.Read(address, response + 1, size)) return Negative(sid, 0x31);
        response[0] = 0x63;
        transport.Send(response, size + 1);
        return;
    case 0x34:
    case 0x35: {
        if (length < 3 || !ParseRange(data + 2, length - 2, address, size)) return Negative(sid, 0x13);
        const bool upload = sid == 0x35;
        if (pendingWrites) return Negative(sid, 0x21);
        if (!size || address + size < address || (data[1] != 0 && data[1] != 0x10) ||
            (!upload && !Writable(address, size))) return Negative(sid, 0x31);
        transfer = {};
        transfer.active = true;
        transfer.upload = upload;
        transfer.address = address;
        transfer.length = size;
        transfer.format = data[1];
        const uint8_t reply[] = {uint8_t(sid + 0x40), 0x20, 0x0f, uint8_t(upload ? 0xff : 0xfa)};
        transport.Send(reply, sizeof(reply));
        return;
    }
    case 0x36: return TransferData(data, length);
    case 0x37: {
        if (length != 1) return Negative(sid, 0x13);
        if (!transfer.active || transfer.offset != transfer.length) return Negative(sid, 0x24);
        if (pendingWrites) return Negative(sid, 0x21);
        transfer.active = false;
        if (transfer.failed) return Negative(sid, 0x72);
        const uint8_t reply[] = {0x77};
        transport.Send(reply, sizeof(reply));
        return;
    }
    case 0x31: return Routine(data, length);
    case 0x27: {
        if (length < 2 || data[1] != 1) return Negative(sid, 0x12);
        const uint8_t reply[] = {0x67, 1, 0, 0};
        transport.Send(reply, sizeof(reply));
        return;
    }
    default: return Negative(sid, 0x11);
    }
}

void Diagnostics::Service(uint32_t now, uint32_t timerHz)
{
    if (resetRequested) return;
    if (transport.RequestSize() && transport.Ready()) {
        Request(transport.Request(), transport.RequestSize());
        transport.Consume();
    }
    if (resetRequested) return;
    Operations(now, timerHz);
    Inventory(now, timerHz);
}
}
