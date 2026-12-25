#include "BoardHardware.hpp"

namespace mpc {
namespace {
void ConfigureZeroDuty(unsigned channel, uint16_t control)
{
    const uint32_t base = 0x00306000u + 8u * channel;
    Reg<uint16_t>(base) = 0;     // Period of 65536 clocks
    Reg<uint16_t>(base + 2) = 0; // Zero pulse width
    Reg<uint16_t>(base + 6) = control;
}

void InitializeOutputs()
{
    // Stock E38 PDMCR: SLRC1 covers TouCAN A/B and QSPI, PULL_DIS3 covers CAN RX.
    auto& pdmcr = Reg<uint32_t>(0x002fc03c);
    constexpr uint32_t SlewDisable = 0x40000000u;
    constexpr uint32_t CanPullDisable = 0x00080000u;
    pdmcr = pdmcr | SlewDisable | CanPullDisable;

    // Stock E38 MIOS14 module and shared PWM prescaler setup.
    Reg<uint16_t>(0x00306806) = 0x2007;
    Reg<uint16_t>(0x00306816) = 0xc004;

    // Preload B10 high and B5/B8/B9 low before enabling the drivers.
    Reg<uint16_t>(0x00306100) = 0x0400;
    Reg<uint16_t>(0x00306102) = 0x0720;

    for (unsigned channel = 0; channel < 4; ++channel) {
        ConfigureZeroDuty(channel, 0x64fe);
    }
    ConfigureZeroDuty(16, 0x64ff);
    ConfigureZeroDuty(17, 0x64b4);

    // Static output mode. MPWM20/21 take over B8/B9 at the same low level.
    Reg<uint16_t>(0x00306096) = 0x68fe; // MPWM18 high
    Reg<uint16_t>(0x0030609e) = 0x60fe; // MPWM19 low
    Reg<uint16_t>(0x003060a6) = 0x6067;
    Reg<uint16_t>(0x003060ae) = 0x60e0;
    auto& pads = Reg<uint32_t>(0x002fc038);
    // Keep B10 on GPIO instead of the PPM sync function.
    pads = (pads & ~0x001c0000u) | 0x01800000u;

    auto& direction = Reg<uint32_t>(0x002fc02c);
    auto& data = Reg<uint32_t>(0x002fc028);
    // Start with C4 low for flash write protection and leave C1 as an input.
    direction = (direction & 0x00ffffffu) | 0x08000000u;
    data = data & ~0x08000000u;
}

class BoardSupportE38 final : public MPC56xBoardSupport {
public:
    void Initialize(Word& reference, Word& system) override
    {
        StartPll(reference, system);
        // UMCR: run IMB3 at the full system clock for TouCAN and QSPI.
        // Keep the reset IRQ routing (8 levels). HSPEED resets to half speed.
        Reg<uint32_t>(0x00307f80) = 0;
        asm volatile("sync" ::: "memory");
        InitializeOutputs();
        WaitForPllAndStartTimebase(system);
        Reg<uint16_t>(Qspi) = 0x0080;
        // The stock reset routine sends this companion configuration word
        // before starting the rolling watchdog sequence.
        StartTransfer(0x85f0);
        StartWatchdogService();
        ConfigureApplicationWatchdog(0);
        WaitForStartupStatus();
        ServiceWatchdogs();
    }

    void ServiceWatchdogs() override
    {
        if (!WatchdogDue()) return;
        StartTransfer(0x6a00);
    }

private:
    void WaitForStartupStatus() const
    {
        auto& data = Reg<uint32_t>(0x002fc028);
        auto& direction = Reg<uint32_t>(0x002fc02c);
        constexpr uint32_t C1 = 0x40000000u;
        constexpr uint32_t C3 = 0x10000000u;
        if (!(data & C1)) return;

        // Stock E38 0x3518–0x353C: raise C1/C3, then clear the external byte.
        data = data | C1 | C3;
        direction = direction | C1 | C3;
        data = data | C1 | C3;
        asm volatile("sync" ::: "memory");
        auto& status = Reg<uint8_t>(0x00259e00);
        status = 0;
        asm volatile("sync" ::: "memory");

        // Stock 0x3550 shares one elapsed count across states and boots on timeout.
        for (unsigned elapsed = 0; ; ++elapsed) {
            const auto reply = status;
            if (reply == 0x22 || elapsed >= (reply == 0x11 ? 24u : 8u)) return;
            const auto start = Now();
            while (Now() - start < 1000u) {}
        }
    }

    static void StartTransfer(uint16_t command)
    {
        Reg<uint16_t>(Qspi + 0x180) = command;
        Reg<uint16_t>(Qspi + 0x182) = 0;
        // Stock startup and service queues at ROM 0x238 and 0x8c4.
        const bool startup = command == 0x85f0;
        Reg<uint16_t>(Qspi + 0x184) = startup ? 0 : 0x5400;
        Reg<uint8_t>(Qspi + 0x1c0) = 0xd1;
        Reg<uint8_t>(Qspi + 0x1c1) = startup ? 0xc1 : 0xff;
        Reg<uint8_t>(Qspi + 0x1c2) = 0xc1;
        if (!startup) {
            for (unsigned i = 3; i <= 6; ++i) {
                Reg<uint16_t>(Qspi + 0x180 + 2 * i) = 0;
                Reg<uint8_t>(Qspi + 0x1c0 + i) = i == 3 ? 0xff : 0xd1;
            }
        }
        auto& port = Reg<uint8_t>(Qspi + 0x15);
        port = (port & 0x80) | 0x78;
        Reg<uint8_t>(Qspi + 0x16) = 0x7b;
        Reg<uint8_t>(Qspi + 0x17) = 0xfe;
        Reg<uint16_t>(Qspi + 0x18) = 0x8004;
        Reg<uint8_t>(Qspi + 0x1e) = 0;
        Reg<uint16_t>(Qspi + 0x1c) = startup ? 0x0200 : 0x0600;
        auto& status = Reg<uint8_t>(Qspi + 0x1f);
        status = status & 0x7f;
        asm volatile("eieio" ::: "memory");
        Reg<uint16_t>(Qspi + 0x1a) = 0x8c01;
    }
};

constinit BoardSupportE38 board;
}

constinit const BoardSupportHeader __board_support{.instance = &board};
}
