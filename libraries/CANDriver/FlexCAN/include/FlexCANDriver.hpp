#pragma once

#include "ICANDriver.hpp"

namespace mpc {
enum class FlexCANModule : uintptr_t {
    A = 0xfffc0000,
    B = 0xfffc4000,
    C = 0xfffc8000,
    D = 0xfffcc000
};

// Configure the board's CAN pins and transceiver before initializing the module.
// Use one instance per module from a single polling context.
class FlexCANDriver final : public ICANDriver {
public:
    explicit constexpr FlexCANDriver(FlexCANModule module)
        : base(static_cast<uintptr_t>(module)) {}

    // Supported bitrates are 125, 250, 500 and 1000 kbit/s with an exact oscillator divisor.
    bool Initialize(const CANConfiguration& configuration) override;
    void Service() override;
    bool TryTransmit(const CANFrame& frame) override;
    CANReceiveResult TryReceive(CANFrame& frame) override;
    bool TransmitPending() const override;
    bool IsBusOff() const override;

private:
    void StartTransmitHead();
    volatile uint32_t& Register(uintptr_t offset) const;

    const uintptr_t base;
    bool initialized = false;
    CANReceiveFilter receiveFilter;
    unsigned transmitHead = 0;
    unsigned transmitCount = 0;
};
}
