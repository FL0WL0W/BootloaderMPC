#include "BoardHardware.hpp"

namespace mpc {
namespace {
struct E67 {
    static constexpr uint8_t QspiPins = 0x3b;
    static constexpr uint8_t WatchdogSelect = 0x0e;

    static void InitializeOutputs();
};

void E67::InitializeOutputs()
{
    // ROM 0x2718 sets pad drive and pull configuration.
    Reg<uint32_t>(0x002fc038) = 0;
    Reg<uint32_t>(0x002fc03c) = 0xf3580000;

    ConfigureMios();
    // ROM table at 0x0f50 selects 0x6467 for MPWM17 on E67.
    ConfigurePwmOutputs(0x6467);

    // ROM 0x0c38: B5 and B7-B10 low. Preload data before enabling outputs.
    Reg<uint16_t>(0x00306100) = 0;
    Reg<uint16_t>(0x00306102) = 0x07a0;

    // ROM 0x2548-0x257c sets C4 high and C5 low, preserving the other ports.
    auto& direction = Reg<uint32_t>(0x002fc02c);
    auto& portC = Reg<uint8_t>(0x002fc028);
    direction = (direction & 0x00ffffffu) | (MPC_FLASH_WRITE_MASK << 24);
    portC = (portC | 0x08u) & ~0x04u;
}

constinit MPC56xBoardSupport<E67> board;
}

constinit const BoardSupportHeader __board_support{.instance = &board};
}
