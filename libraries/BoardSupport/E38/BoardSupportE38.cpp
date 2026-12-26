#include "BoardHardware.hpp"

namespace mpc {
namespace {
struct E38 {
    static constexpr uint8_t QspiPins = 0x7b;
    static constexpr uint8_t WatchdogSelect = 0x01;

    static void InitializeOutputs();
};

void E38::InitializeOutputs()
{
    // Stock E38 PDMCR: SLRC1 covers TouCAN A/B and QSPI, PULL_DIS3 covers CAN RX.
    auto& pdmcr = Reg<uint32_t>(0x002fc03c);
    constexpr uint32_t SlewDisable = 0x40000000u;
    constexpr uint32_t CanPullDisable = 0x00080000u;
    pdmcr = pdmcr | SlewDisable | CanPullDisable;

    ConfigureMios();

    // Preload B10 high and B5/B8/B9 low before enabling the drivers.
    Reg<uint16_t>(0x00306100) = 0x0400;
    Reg<uint16_t>(0x00306102) = 0x0720;

    ConfigurePwmOutputs(0x64b4);
    auto& pads = Reg<uint32_t>(0x002fc038);
    // Keep B10 on GPIO instead of the PPM sync function.
    pads = (pads & ~0x001c0000u) | 0x01800000u;

    auto& direction = Reg<uint32_t>(0x002fc02c);
    auto& data = Reg<uint32_t>(0x002fc028);
    // Start with C4 low for flash write protection and leave C1 as an input.
    direction = (direction & 0x00ffffffu) | (MPC_FLASH_WRITE_MASK << 24);
    data = data & ~(MPC_FLASH_WRITE_MASK << 24);
}

constinit MPC56xBoardSupport<E38> board;
}

constinit const BoardSupportHeader __board_support{.instance = &board};
}
