#include "BoardHardware.hpp"

namespace mpc {
namespace {
constexpr Word CrystalHz = 20000000;
constexpr Word ResetStatus = 0xc3f9000c, XoscStable = 0x80;
constexpr Word Sysdiv = 0xc3f909a0, ClockLock = 0x80000000, PcsEnabled = 1;
constexpr Word PeripheralSource = 0x01000000, PeripheralDividers = 0x00330000;
constexpr Word CanFromPeripheral = 0x8000, SystemSource = 0x3000, SystemDivider = 0x1c;
constexpr Word Xosc = 0x1000, DivideByOne = 0x10;
constexpr Word PcsStatus = 0xc3f909dc, PcsSource = 6, PcsXosc = 2;
constexpr Word Can0Control = 0xffe30018, Can1Control = 0xffe38018, Init = 1;
constexpr Word Halt2 = 0xc3f909bc, HaltAck2 = 0xc3f909c0, BothCan = 3;

void ServiceSwt(Word address)
{
    auto* swt = reinterpret_cast<volatile Word*>(address);
    const Word control = swt[0];
    if (!(control & 1)) return;
    if (control & 0x600) {
        const Word key = (17 * swt[6] + 3) & 0xffff;
        swt[4] = key;
        swt[4] = (17 * key + 3) & 0xffff;
    } else {
        swt[4] = 0xa602;
        swt[4] = 0xb480;
    }
}

class BoardSupportE90 final : public MPC5xxxBoardSupport {
    E200Watchdog core;

    bool WaitFor(Word address, Word mask, Word expected)
    {
        for (Word i = 0; i < 1000000; ++i) {
            if ((Register(address) & mask) == expected) return true;
            if (!(i & 255)) ServiceWatchdogs();
        }
        return false;
    }

    bool InitializeClocks()
    {
        // Serial BAM selects XOSC, internal BAM starts on IRC, and the stock
        // loader can leave PLL1 selected with SYSDIV locked. Leave both PLLs alone.
        if (!WaitFor(ResetStatus, XoscStable, XoscStable)) return false;
        const Word previous = Register(Sysdiv);
        // SYSCLK = XOSC / 1. Both M_CAN engines and their host run at SYSCLK / 2.
        constexpr Word fields = PeripheralSource | PeripheralDividers | CanFromPeripheral |
                                SystemSource | SystemDivider;
        constexpr Word clocks = CanFromPeripheral | Xosc | DivideByOne;
        // SIU clock gating blocks register access. Once ungated, hold both
        // engines in INIT across the shared mux change and pad setup.
        Register(Halt2) = Register(Halt2) & ~BothCan;
        if (!WaitFor(HaltAck2, BothCan, 0)) return false;
        Register(Can0Control) = Register(Can0Control) | Init;
        Register(Can1Control) = Register(Can1Control) | Init;
        if (!WaitFor(Can0Control, Init, Init) || !WaitFor(Can1Control, Init, Init)) return false;
        if ((previous & fields) != clocks) {
            if (previous & ClockLock) Register(Sysdiv) = previous & ~ClockLock;
            Register(Sysdiv) = (previous & ~(fields | ClockLock)) | clocks;
            BusBarrier();
            const bool selected = (Register(Sysdiv) & fields) == clocks;
            if (previous & ClockLock) Register(Sysdiv) = Register(Sysdiv) | ClockLock;
            if (!selected) return false;
        }
        return !(previous & PcsEnabled) || WaitFor(PcsStatus, PcsSource, PcsXosc);
    }

public:
    void Initialize(Word& reference, Word& system) override
    {
        core.Initialize();
        reference = CrystalHz;
        timeBaseHz = system = InitializeClocks() ? CrystalHz : 0;
    }
    void ServiceWatchdogs() override
    {
        core.Service();
        ServiceSwt(0xfff38000);
        ServiceSwt(0xfff34000);
    }
    void ConfigureApplicationWatchdog(unsigned short rchw) override { core.Configure(rchw, 45); }
};
constinit BoardSupportE90 board;
}
constinit const BoardSupportHeader __board_support{.instance = &board};
}
