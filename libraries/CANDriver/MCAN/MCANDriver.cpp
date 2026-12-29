#include "MCANDriver.hpp"

namespace mpc {
namespace {
constexpr uint32_t Module = 0xffe30000, MessageRam = 0xffe34000;
constexpr uint32_t MessageRamWords = 2432; // MPC5777C RM 41.1.1, shared by both instances
constexpr uint32_t Init = 1, ClockStopped = 8, ClockStopRequest = 16;
constexpr unsigned RxDepth = 16, TxDepth = 8, TxOffset = RxDepth * 16;
enum Register : unsigned {
    TEST = 0x10, RWD = 0x14, CCCR = 0x18, BitTiming = 0x1c, TSCC = 0x20, TOCC = 0x28,
    IR = 0x50, IE = 0x54, ILE = 0x5c, GFC = 0x80, SIDFC = 0x84, XIDFC = 0x88,
    XIDAM = 0x90, RXF0C = 0xa0, RXF0S = 0xa4, RXF0A = 0xa8, RXBC = 0xac,
    RXF1C = 0xb0, RXESC = 0xbc, TXBC = 0xc0, TXFQS = 0xc4, TXESC = 0xc8,
    TXBRP = 0xcc, TXBAR = 0xd0, TXBTO = 0xd8, TXEFC = 0xf0
};
volatile uint32_t& Reg(Register offset)
{
    return *reinterpret_cast<volatile uint32_t*>(Module + offset);
}

bool WaitFor(volatile uint32_t& reg, uint32_t mask, uint32_t value)
{
    for (unsigned i = 0; i < 1000000; ++i) {
        if ((reg & mask) == value) return true;
    }
    return false;
}

bool EnterInit(volatile uint32_t& control)
{
    // CCCR.INIT writes are ignored while the clock stop is acknowledged.
    if (control & (ClockStopRequest | ClockStopped)) {
        control = control & ~ClockStopRequest;
        if (!WaitFor(control, ClockStopped, 0)) return false;
    }
    control = control | Init;
    return WaitFor(control, Init, Init);
}

uint32_t Pack(const uint8_t* p)
{
    return p[0] | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24;
}

class MCANDriver final : public ICANDriver {
    CANReceiveFilter filter{};
    uint32_t timing = 0, pending = 0;
    unsigned remaining = 0, get = 0;
    bool running = false;

    bool Configure(bool initializeRam)
    {
        if (!EnterInit(Reg(CCCR))) return false;
        if (initializeRam) {
            // Seed ECC once on startup, with both controllers stopped.
            auto& other = *reinterpret_cast<volatile uint32_t*>(0xffe38000 + CCCR);
            if (!EnterInit(other)) return false;
            auto* ram = reinterpret_cast<volatile uint32_t*>(MessageRam);
            for (unsigned i = 0; i < MessageRamWords; ++i) ram[i] = 0;
            asm volatile("msync" ::: "memory");
        }
        Reg(CCCR) = Reg(CCCR) | 2;
        if (!WaitFor(Reg(CCCR), 3, 3)) return false;
        Reg(CCCR) = 3; // classic CAN, automatic retransmission
        Reg(TEST) = 0;
        Reg(BitTiming) = timing;
        if (Reg(BitTiming) != timing) return false;
        Reg(TSCC) = 0;
        Reg(RWD) = 0;
        Reg(TOCC) = 0;
        Reg(IE) = 0;
        Reg(ILE) = 0;
        Reg(IR) = 0xffffffff;
        Reg(GFC) = 0; // FIFO 0, filter in software
        Reg(SIDFC) = 0;
        Reg(XIDFC) = 0;
        Reg(XIDAM) = 0x1fffffff;
        Reg(RXF0C) = RxDepth << 16;
        Reg(RXF1C) = 0;
        Reg(RXBC) = 0;
        Reg(RXESC) = 0;
        Reg(TXBC) = (TxDepth << 24) | TxOffset;
        Reg(TXESC) = 0;
        Reg(TXEFC) = 0;
        pending = remaining = 0;
        Reg(CCCR) = 0;
        return WaitFor(Reg(CCCR), 1, 0);
    }

public:
    bool Initialize(const CANConfiguration& configuration) override
    {
        running = false;
        // 20 quanta per bit, 80% sample point, SJW = TSEG2 = 4.
        const auto clock = configuration.referenceClockHz;
        const auto bitrate = configuration.bitrate;
        if (!bitrate || bitrate > clock / 20) return false;
        const auto divisor = bitrate * 20;
        if (clock % divisor || clock / divisor > 512) return false;
        // SIU_MIDR mask major 0 uses BTP. Later masks use NBTP at the
        // same offset with TSEG2 and SJW in different fields.
        const uint32_t midr = *reinterpret_cast<volatile uint32_t*>(0xc3f90004);
        const bool legacy = (midr & 0xf0) == 0;
        timing = ((clock / divisor - 1) << 16) | (14 << 8) | 3;
        timing |= legacy ? (3u << 4) : (3u << 25);
        filter = configuration.receiveFilter;

        running = Configure(true);
        return running;
    }
    bool IsBusOff() const override { return !running || (Reg(CCCR) & 1); }
    bool TransmitPending() const override { return pending != 0; }
    void Service() override
    {
        if (IsBusOff()) {
            running = Configure(false);
            return;
        }
        pending &= ~(Reg(TXBTO) & ~Reg(TXBRP));
    }
    bool TryTransmit(const CANFrame& frame) override
    {
        if (!running || frame.length > 8) return false;
        const uint32_t status = Reg(TXFQS);
        const unsigned index = (status >> 16) & 31;
        if ((status & (1 << 21)) || index >= TxDepth || (pending & (1u << index))) return false;
        auto* element = reinterpret_cast<volatile uint32_t*>(MessageRam + TxOffset + 16 * index);
        element[0] = frame.extended ? (1u << 30) | frame.id : frame.id << 18;
        element[1] = uint32_t(frame.length) << 16;
        element[2] = Pack(frame.data);
        element[3] = Pack(frame.data + 4);
        asm volatile("msync" ::: "memory");
        pending |= 1u << index;
        Reg(TXBAR) = 1u << index;
        return true;
    }
    CANReceiveResult TryReceive(CANFrame& frame) override
    {
        if (!running) return CANReceiveResult::NoFrame;
        if (Reg(IR) & 8) {
            Reg(IR) = 8; // RF0L
            remaining = 0;
            return CANReceiveResult::Overrun;
        }
        if (!remaining) {
            // Snapshot fill and get index together. Acknowledgements can lag.
            const auto status = Reg(RXF0S);
            remaining = status & 0x7f;
            get = (status >> 8) & (RxDepth - 1);
        }
        while (remaining) {
            auto* element = reinterpret_cast<volatile uint32_t*>(MessageRam + 16 * get);
            const uint32_t header = element[0], dlc = (element[1] >> 16) & 15;
            const uint32_t lo = element[2], hi = element[3];
            Reg(RXF0A) = get;
            get = (get + 1) % RxDepth;
            --remaining;
            const bool extended = header & (1u << 30);
            const auto id = extended ? header & 0x1fffffffu : (header >> 18) & 0x7ffu;
            if ((header & (1u << 29)) || extended != filter.extended ||
                ((id ^ filter.id) & filter.mask)) continue;
            frame.id = id;
            frame.extended = extended;
            frame.length = dlc > 8 ? 8 : dlc;
            for (unsigned i = 0; i < 4; ++i) {
                frame.data[i] = lo >> (8 * i);
                frame.data[4 + i] = hi >> (8 * i);
            }
            return CANReceiveResult::Frame;
        }
        return CANReceiveResult::NoFrame;
    }
};
constinit MCANDriver driver;
}
ICANDriver& MCAN() { return driver; }
}
