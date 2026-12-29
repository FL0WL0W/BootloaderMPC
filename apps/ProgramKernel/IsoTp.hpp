#pragma once
#include "ICANDriver.hpp"

namespace mpc {
class IsoTp {
public:
    static constexpr unsigned Capacity = 4095;
    IsoTp(ICANDriver& can, uint32_t clockHz) : can(can), ticksPerMs(clockHz / 1000) {}
    void Service(uint32_t now);
    bool Send(const uint8_t* data, unsigned length);
    void StopReceiving() { receiveEnabled = false; flowPending = false; }
    bool Ready() const { return !txSize && !can.TransmitPending(); }
    // A frame already handed to the CAN controller needs no ISO-TP work.
    bool HasPendingMessage() const { return rxSize || txSize; }
    const uint8_t* Request() const { return rx; }
    unsigned RequestSize() const { return complete ? rxSize : 0; }
    void Consume() { rxSize = rxOffset = 0; complete = false; }

private:
    void Receive(const CANFrame& frame, uint32_t now);
    bool Transmit(const uint8_t* data, unsigned size);
    ICANDriver& can;
    uint32_t ticksPerMs;
    // Place the two-byte TransferData header before a word-aligned payload.
    bool receiveEnabled = true;
    bool complete = false;
    uint8_t rx[Capacity];
    alignas(4) uint8_t tx[Capacity];
    unsigned rxSize = 0, rxOffset = 0, txSize = 0, txOffset = 0;
    unsigned rxSequence = 0, txSequence = 0, txBlock = 0, txAllowance = 0;
    uint32_t rxTime = 0, txTime = 0, separation = 0;
    bool txInFlight = false;
    bool flowPending = false, waiting = false;
};
}
