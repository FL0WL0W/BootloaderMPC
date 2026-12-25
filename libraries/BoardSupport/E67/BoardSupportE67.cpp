#include "BoardHardware.hpp"

namespace mpc {
namespace {
class BoardSupportE67 final : public MPC56xBoardSupport {
public:
    void Initialize(Word& reference, Word& system) override
    {
        ConfigureFlashChipSelect();
        StartPll(reference, system);
        // Set the flash write-enable GPIO direction before any flash command.
        Reg<uint32_t>(0x002fc02c) = 0x0c000000;
        Reg<uint8_t>(0x002fc028) = 0x08;
        WaitForPllAndStartTimebase(system);
        Reg<uint16_t>(Qspi) = Reg<uint16_t>(Qspi) & 0x7fff;
        Reg<uint16_t>(Qspi + 0x1a) = 0;
        Reg<uint16_t>(Qspi + 0x1c) = 0;
        Reg<uint8_t>(Qspi + 0x1e) = 0;
        Reg<uint16_t>(Qspi + 0x14) = 0x78;
        Reg<uint8_t>(Qspi + 0x16) = 0x3b;
        Reg<uint8_t>(Qspi + 0x17) = 0xfe;
        Reg<uint16_t>(Qspi + 0x18) = 0x8004;
        // The stock reset routine sends this companion configuration word
        // before starting the rolling watchdog sequence.
        StartTransfer(0x85f0);
        StartWatchdogService();
    }

    void ServiceWatchdogs() override
    {
        if (!WatchdogDue()) return;
        word ^= 0x3e00;
        StartTransfer(word);
    }

private:
    static constexpr uint8_t Select = 14;

    static void StartTransfer(uint16_t command)
    {
        Reg<uint16_t>(Qspi + 0x180) = command;
        Reg<uint16_t>(Qspi + 0x182) = 0;
        Reg<uint16_t>(Qspi + 0x184) = 0;
        Reg<uint8_t>(Qspi + 0x1c0) = 0xf0 | Select;
        Reg<uint8_t>(Qspi + 0x1c1) = 0xf0 | Select;
        Reg<uint8_t>(Qspi + 0x1c2) = 0x70 | Select;
        (void)Reg<uint8_t>(Qspi + 0x1f);
        Reg<uint8_t>(Qspi + 0x1f) = 0;
        Reg<uint16_t>(Qspi + 0x1c) = 0x200;
        asm volatile("eieio" ::: "memory");
        Reg<uint16_t>(Qspi + 0x1a) = 0x8c01;
    }

    uint16_t word = 0x5400;
};

constinit BoardSupportE67 board;
}

constinit const BoardSupportHeader __board_support{.instance = &board};
}
