#pragma once

#include <stdint.h>

namespace mpc {
struct CANFrame {
    uint32_t id;
    uint8_t length;
    bool extended;
    uint8_t data[8];
};

struct CANReceiveFilter {
    uint32_t id = 0;
    uint32_t mask = 0; // A set bit must match. Zero accepts every ID of the chosen format.
    bool extended = false;
};

struct CANConfiguration {
    uint32_t referenceClockHz;
    uint32_t bitrate;
    CANReceiveFilter receiveFilter;
};

enum class CANReceiveResult {
    NoFrame,
    Frame,
    Overrun // At least one frame was lost. The output frame is unchanged.
};

class ICANDriver {
public:
    virtual bool Initialize(const CANConfiguration& configuration) = 0;
    // Advance transmit work from a single polling context.
    virtual void Service() = 0;
    // Success means the driver queued the frame. Call Service() until the queue drains.
    virtual bool TryTransmit(const CANFrame& frame) = 0;
    virtual CANReceiveResult TryReceive(CANFrame& frame) = 0;
    virtual bool TransmitPending() const = 0;
    virtual bool IsBusOff() const = 0;

protected:
    ~ICANDriver() = default;
};
}
