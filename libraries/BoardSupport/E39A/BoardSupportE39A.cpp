#include "DspiWatchdog.hpp"

namespace mpc {
namespace {
constexpr Word Dspi = 0xfff90000;
constexpr Word Master = 0x813f0000;
constexpr Word Flags = 0x9a0a0000;
constexpr Word Complete = 0x10000000;
constexpr Word Period = 400000;

constexpr unsigned short Command(unsigned short base, bool state)
{
    const unsigned word = base | unsigned(state);
    unsigned parity = word;
    parity ^= parity >> 8;
    parity ^= parity >> 4;
    parity ^= parity >> 2;
    parity ^= parity >> 1;
    return word | ((~parity & 1u) << 11);
}
static_assert(Command(0xd400, true) == 0xd401 && Command(0xd400, false) == 0xdc00);
static_assert(Command(0xd600, true) == 0xde01 && Command(0xd600, false) == 0xd600);

class BoardSupportE39A final : public MPC5xxxBoardSupport {
public:
    void Initialize(Word& referenceClockHz, Word& systemClockHz) override
    {
        core.Initialize();
        referenceClockHz = 16000000;
        SetConservativeFlashTiming(0xc3f88000);
        const Word original = Register(Fmpll);
        const Word settings = (original & ~0x7fbb0c00u) | (4u << 23);
        Register(Fmpll) = settings | (1u << 19);
        BusBarrier();
        timeBaseHz = systemClockHz = 0;
        if (!WaitForPll()) return;
        Register(Fmpll) = settings | (original & 0x00030000u);
        BusBarrier();
        if (!WaitForPll()) return;
        timeBaseHz = systemClockHz = 128000000;
        DspiWatchdog::SetPad(93, 0x0604);
        DspiWatchdog::SetPad(94, 0x0504);
        DspiWatchdog::SetPad(95, 0x0604);
        DspiWatchdog::SetPad(97, 0x0604);
        Register(Dspi) = Master | 1;
        Register(Dspi + 0x30) = 0;
        Register(Dspi) = Master | 0xc01;
        // 128 MHz / (2 * 128) = 500 kHz, 16-bit mode 1.
        Register(Dspi + 0x0c) = (15u << 27) | (1u << 25) | (5u << 12) | (5u << 8) | (7u << 4) | 7u;
        Start(0);
        phase = Phase::Probe;
    }

    void ServiceWatchdogs() override
    {
        core.Service();
        if (phase == Phase::Disabled) return;
        if (phase != Phase::Idle) {
            if (!(Register(Dspi + 0x2c) & Complete)) return;
            const Word received = Register(Dspi + 0x38);
            Register(Dspi + 0x2c) = Complete;
            if (phase == Phase::Probe) base = received & 0x8000 ? 0xd600 : 0xd400;
            if (phase == Phase::First) {
                Start(Command(base, false));
                phase = Phase::Second;
                return;
            }
            phase = Phase::Idle;
        }
        const Word now = Now();
        if (now - lastFeed >= Period) {
            lastFeed = now;
            Start(Command(base, true));
            phase = Phase::First;
        }
    }

    void ConfigureApplicationWatchdog(unsigned short rchw) override
    {
        for (Word retries = 100000; phase != Phase::Idle && phase != Phase::Disabled && retries; --retries)
            ServiceWatchdogs();
        core.Configure(rchw, 24);
    }
private:
    void Start(unsigned short command)
    {
        Register(Dspi) = Master | 1;
        Register(Dspi + 0x2c) = Flags;
        Register(Dspi + 0x34) = 0x08020000u | command;
        BusBarrier();
        Register(Dspi) = Master;
    }
    enum class Phase { Disabled, Probe, Idle, First, Second };
    E200Watchdog core;
    Word lastFeed = 0;
    unsigned short base = 0;
    Phase phase = Phase::Disabled;
};
constinit BoardSupportE39A board;
}
constinit const BoardSupportHeader __board_support{.instance = &board};
}
