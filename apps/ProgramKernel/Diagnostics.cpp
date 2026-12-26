#include "Diagnostics.hpp"
#include "LZ4.h"

extern "C" bool KernelReadWord(uint32_t address, uint32_t* value);

namespace mpc {
namespace {
#ifdef MPC56x
constexpr uint32_t Sram = 0x00240000;
constexpr uint32_t FlashAlignment = 4;
#else
constexpr uint32_t Sram = 0x40000000;
constexpr uint32_t FlashAlignment = 8;
#endif
extern "C" unsigned char __kernel_scratch_start[], __kernel_scratch_end[];
const auto ScratchStart = reinterpret_cast<uintptr_t>(__kernel_scratch_start);
const auto ScratchEnd = reinterpret_cast<uintptr_t>(__kernel_scratch_end);

bool InRange(uint32_t address, uint32_t size, uint32_t start, uint32_t length)
{
    return size && address >= start && address - start < length && size <= length - (address - start);
}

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
    for (unsigned i = 0; i < blockCount; ++i) hashQueued[i] = true;
}

void Diagnostics::Negative(uint8_t sid, uint8_t reason)
{
    const uint8_t data[] = {0x7f, sid, reason};
    transport.Send(data, sizeof(data));
}

bool Diagnostics::Writable(uint32_t address, uint32_t size) const
{
    return InRange(address, size, ScratchStart, ScratchEnd - ScratchStart) ||
        (((address | size) & (FlashAlignment - 1)) == 0 && board.flash.CanWrite(address, size));
}

bool Diagnostics::Read(uint32_t address, uint8_t* data, unsigned size)
{
    if (address + size < address) return false;
    if (count) return false;
    const uint32_t flashEnd = blocks[blockCount - 1].address + blocks[blockCount - 1].size;
    if (!InRange(address, size, 0, flashEnd) || !board.flash.Read(address, data, size)) {
        uint32_t word = 0xffffffffu;
        for (unsigned i = 0; i < size; ++i) {
            const uint32_t current = address + i;
            if (i == 0 || !(current & 3)) {
                word = 0xffffffffu;
                bool readable = InRange(current, 1, Sram, board.sramSize) ||
                    InRange(current, 1, 0, flashEnd);
                for (size_t j = 0; !readable && j < board.shadowRegionCount; ++j) {
                    const auto& region = board.shadowRegions[j];
                    readable = InRange(current, 1, region.address, region.size);
                }
                if (readable) {
                    if (!KernelReadWord(current & ~3u, &word)) word = 0xffffffffu;
                }
            }
            data[i] = static_cast<uint8_t>(word >> (24 - (current & 3) * 8));
        }
    }
    return true;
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
        if (count) return Negative(0x36, 0x21);
        const unsigned capacity = transfer.format ? 4096 : IsoTp::Capacity - 2;
        size = left < capacity ? left : capacity;
        uploadReplay[0] = 0x76;
        uploadReplay[1] = sequence;
        if (transfer.format) {
            if (!Read(address, scratch, size)) return Negative(0x36, 0x31);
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
            if (!Read(address, uploadReplay + 2, size)) return Negative(0x36, 0x31);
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
        if (InRange(address, size, ScratchStart, ScratchEnd - ScratchStart)) {
            auto* destination = reinterpret_cast<volatile uint8_t*>(address);
            for (unsigned i = 0; i < size; ++i) destination[i] = source[i];
        } else {
            if (pendingWrites == WriteSlots || count == 30) return Negative(0x36, 0x21);
            unsigned slot = 0;
            while (writeInUse[slot]) ++slot;
            for (unsigned i = 0; i < size; ++i) writes[slot][i] = source[i];
            writeInUse[slot] = true;
            queue[(head + count++) % 30] = {address, uint16_t(size), uint8_t(slot), false};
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
    if (data[3] == 0 && length == 4 && !inventoryActive) {
        inventoryActive = true;
        inventoryBlock = 0;
        lastPending = 0;
        return;
    }
    if (data[3] != 1 || length != 5 || data[4] >= blockCount) return Negative(0x31, 0x31);
    const unsigned index = data[4];
    if (!board.flash.CanWrite(blocks[index].address, blocks[index].size)) return Negative(0x31, 0x31);
    for (unsigned i = 0; i < count; ++i) {
        const auto& op = queue[(head + i) % 30];
        if (op.erase && op.index == index) {
            EraseResponse(index, i == 0 && operationStarted ? 1 : 0);
            return;
        }
    }
    if (count == 30) return Negative(0x31, 0x21);
    queue[(head + count++) % 30] = {0, 0, static_cast<uint8_t>(index), true};
    EraseResponse(index, 0);
}

void Diagnostics::Operations()
{
    if (!count) return;
#ifdef MPC56x
    // TouCAN needs prompt service during consecutive frames. An issued
    // flash command continues in hardware until we can poll it again.
    if (transport.HasPendingMessage()) return;
#endif
    const auto& op = queue[head];
    if (!operationStarted) {
        if (op.erase && !transport.Ready()) return;
        const bool started = op.erase ? board.flash.StartErase(op.index) :
            board.flash.StartProgram(op.address, writes[op.index], op.length);
        if (started) {
            operationStarted = true;
            if (op.erase) EraseResponse(op.index, 1);
            return;
        }
    }
    const auto result = operationStarted ? board.flash.Poll() : FlashStatus::Failed;
    if (result == FlashStatus::Busy || (op.erase && !transport.Ready())) return;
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
    head = (head + 1) % 30;
    --count;
}

bool Diagnostics::HashSlice(unsigned index)
{
    if (hashValid[index]) return true;
    // The flash array only returns data outside program/erase command mode.
    if (count) return false;
    if (!hashOffset || hashBlock != index) {
        hash.Reset();
        hashBlock = index;
        hashOffset = 0;
    }
    const auto& block = blocks[index];
    const unsigned left = block.size - hashOffset;
    const unsigned slice = left < 256 ? left : 256;
    const auto address = block.address + hashOffset;
#ifdef MPC56x
    // Keep explicit word loads for the first SHA block at address zero.
    unsigned prefix = 0;
    if (address == 0) {
        prefix = slice < 64 ? slice : 64;
        if (!board.flash.Read(0, scratch, prefix)) return false;
        hash.Update(scratch, prefix);
    }
    if (slice > prefix) {
        hash.Update(reinterpret_cast<const volatile uint8_t*>(address + prefix), slice - prefix);
    }
#else
    // MPC5xxx flash reads use the ECC-guarded word probe in the flash driver.
    if (!Read(address, scratch, slice)) return false;
    hash.Update(scratch, slice);
#endif
    hashOffset += slice;
    if (hashOffset != block.size) return false;
    hash.Final(hashes[index]);
    hashValid[index] = true;
    hashQueued[index] = false;
    hashOffset = 0;
    return true;
}

void Diagnostics::Inventory(uint32_t now, uint32_t timerHz)
{
    if (!inventoryActive) {
        // Leave time for consecutive frames, but don't wait for a peer to ACK 0x99.
        if (count || transport.HasPendingMessage()) return;
        // Descending writes can queue a lower block while this one is unfinished.
        if (hashOffset && hashQueued[hashBlock]) {
            HashSlice(hashBlock);
            return;
        }
        for (unsigned i = 0; i < blockCount; ++i) {
            if (hashQueued[i]) {
                HashSlice(i);
                break;
            }
        }
        return;
    }
    if (count || !HashSlice(inventoryBlock)) {
        if (transport.Ready() && now - lastPending >= timerHz / 16) {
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
        if (count) return Negative(sid, 0x21);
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
        if (count) return Negative(sid, 0x21);
        if (!Read(address, response + 1, size)) return Negative(sid, 0x31);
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
    Operations();
    Inventory(now, timerHz);
}
}
