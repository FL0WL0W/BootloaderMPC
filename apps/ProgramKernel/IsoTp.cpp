#include "IsoTp.hpp"

namespace mpc {
bool IsoTp::Transmit(const uint8_t* data, unsigned size)
{
    CANFrame frame{0x7e8, 8, false, {}};
    for (unsigned i = 0; i < size; ++i) frame.data[i] = data[i];
    return can.TryTransmit(frame);
}

bool IsoTp::Send(const uint8_t* data, unsigned length)
{
    if (!Ready() || !length || length > Capacity) return false;
    for (unsigned i = 0; i < length; ++i) tx[i] = data[i];
    txSize = length;
    txOffset = 0;
    txSequence = 1;
    txInFlight = false;
    waiting = false;
    return true;
}

void IsoTp::Receive(const CANFrame& frame, uint32_t now)
{
    if (!frame.length) return;
    const auto* p = frame.data;
    const unsigned type = p[0] >> 4;
    if (type == 3 && waiting && frame.length >= 3) {
        const unsigned status = p[0] & 15;
        txTime = now;
        if (status == 1) return;
        if (status != 0) {
            txSize = 0;
            waiting = false;
            return;
        }
        txBlock = p[1];
        txAllowance = txBlock;
        separation = p[2] <= 0x7f ? ticksPerMs * p[2] :
            p[2] >= 0xf1 && p[2] <= 0xf9 ? (ticksPerMs / 10) * (p[2] - 0xf0) : ticksPerMs * 127u;
        waiting = false;
        return;
    }
    if (complete) return;
    if (type == 0) {
        const unsigned size = p[0] & 15;
        if (size && size < frame.length) {
            rxSize = size;
            for (unsigned i = 0; i < size; ++i) rx[i] = p[i + 1];
            complete = true;
        }
    } else if (type == 1 && frame.length == 8) {
        const unsigned size = ((p[0] & 15u) << 8) | p[1];
        if (size <= 7) return;
        rxSize = size;
        rxOffset = 6;
        rxSequence = 1;
        rxBlock = 0;
        rxTime = now;
        for (unsigned i = 0; i < 6; ++i) rx[i] = p[i + 2];
        flowPending = true;
    } else if (type == 2 && rxOffset && rxOffset < rxSize) {
        const unsigned left = rxSize - rxOffset;
        const unsigned size = left < 7 ? left : 7;
        if ((p[0] & 15) != (rxSequence & 15) || frame.length < size + 1) {
            Consume();
            flowPending = false;
            return;
        }
        ++rxSequence;
        rxTime = now;
        for (unsigned i = 0; i < size; ++i) rx[rxOffset++] = p[i + 1];
        complete = rxOffset == rxSize;
        if (++rxBlock == 4 && !complete) {
            rxBlock = 0;
            flowPending = true;
        }
    }
}

void IsoTp::Service(uint32_t now)
{
    can.Service();
    if (waiting && now - txTime >= ticksPerMs * 1000u) {
        txSize = 0;
        waiting = false;
    }
    if (!complete && rxOffset && now - rxTime >= ticksPerMs * 1000u) {
        Consume();
        flowPending = false;
    }
    CANFrame frame;
    for (unsigned i = 0; receiveEnabled && i < 8; ++i) {
        const auto result = can.TryReceive(frame);
        if (result == CANReceiveResult::NoFrame) break;
        if (result == CANReceiveResult::Overrun) {
            if (!complete) Consume();
            flowPending = false;
            txSize = 0;
            waiting = false;
            break;
        }
        Receive(frame, now);
    }
    if (flowPending) {
        const uint8_t flow[] = {0x30, 4, 0};
        if (Transmit(flow, sizeof(flow))) flowPending = false;
    }
    if (!txSize || waiting) return;
    uint8_t packet[8];
    if (!txOffset) {
        if (txSize <= 7) {
            packet[0] = static_cast<uint8_t>(txSize);
            for (unsigned i = 0; i < txSize; ++i) packet[i + 1] = tx[i];
            if (Transmit(packet, txSize + 1)) txSize = 0;
        } else {
            packet[0] = static_cast<uint8_t>(0x10 | (txSize >> 8));
            packet[1] = static_cast<uint8_t>(txSize);
            for (unsigned i = 0; i < 6; ++i) packet[i + 2] = tx[i];
            if (Transmit(packet, 8)) {
                txOffset = 6;
                txTime = now;
                waiting = true;
            }
        }
        return;
    }
    if (separation) {
        if (can.TransmitPending()) return;
        if (txInFlight) {
            txTime = now;
            txInFlight = false;
        }
        if (now - txTime < separation) return;
    }
    const unsigned left = txSize - txOffset;
    const unsigned size = left < 7 ? left : 7;
    packet[0] = static_cast<uint8_t>(0x20 | (txSequence & 15));
    for (unsigned i = 0; i < size; ++i) packet[i + 1] = tx[txOffset + i];
    if (!Transmit(packet, size + 1)) return;
    txInFlight = true;
    ++txSequence;
    txOffset += size;
    txTime = now;
    if (txOffset == txSize) txSize = 0;
    else if (txBlock && --txAllowance == 0) waiting = true;
}
}
