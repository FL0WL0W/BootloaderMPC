#pragma once

#include "BoardHardware.hpp"

namespace mpc {
class DspiWatchdog {
public:
    static void SetPad(unsigned index, unsigned short value)
    {
        auto* const pads = reinterpret_cast<volatile unsigned short*>(0xc3f90040);
        pads[index] = value;
    }

    void Initialize()
    {
        Register(ModuleConfig) = MasterConfig | Halt;
        Register(RequestSelect) = 0;
        Register(ModuleConfig) = MasterConfig | Halt | ClearFifos;
        Register(Status) = StatusFlags;
        // 128 MHz DSPI clock, nearest 4.8 MHz baud (128 MHz / 28).
        // 16-bit mode 0, MSB first. Delays round to 500 ns, 1.5 us, 3 us.
        constexpr Word FrameSize = 15u << 27;
        constexpr Word Baud = (3u << 16) | 1u; // PBR = 7, BR = 4
        constexpr Word Delays = (1u << 20) | (1u << 18) | (5u << 12) | (5u << 8) | (6u << 4);
        Register(TransferAttributes) = FrameSize | Baud | Delays;
    }

    bool Poll()
    {
        if (!active) {
            return true;
        }
        if ((Register(Status) & EndOfQueueFlag) == 0) {
            return false;
        }
        Register(Status) = EndOfQueueFlag;
        for (unsigned frame = 0; frame < 3; ++frame) {
            const Word received = Register(PopReceive);
            static_cast<void>(received);
        }
        active = false;
        return true;
    }

    bool Finish()
    {
        for (Word retries = 10000; retries != 0; --retries) {
            if (Poll()) {
                return true;
            }
        }
        return false;
    }

    void Start(unsigned short command)
    {
        // All three frames fit in the FIFO. PCS0 stays low until the last frame.
        Register(ModuleConfig) = MasterConfig | Halt;
        Register(Status) = StatusFlags;
        Register(PushTransmit) = 0x80010000u | command;
        Register(PushTransmit) = 0x80010000u;
        Register(PushTransmit) = 0x08010000u;
        active = true;
        BusBarrier();
        Register(ModuleConfig) = MasterConfig;
    }

private:
    static constexpr Word DspiD = 0xfff9c000;
    static constexpr Word ModuleConfig = DspiD;
    static constexpr Word TransferAttributes = DspiD + 0x0c;
    static constexpr Word Status = DspiD + 0x2c;
    static constexpr Word RequestSelect = DspiD + 0x30;
    static constexpr Word PushTransmit = DspiD + 0x34;
    static constexpr Word PopReceive = DspiD + 0x38;
    static constexpr Word MasterConfig = 0x813f0000;
    static constexpr Word Halt = 1;
    static constexpr Word ClearFifos = 0x00000c00;
    static constexpr Word StatusFlags = 0x9a0a0000;
    static constexpr Word EndOfQueueFlag = 0x10000000;

    bool active = false;
};
}
