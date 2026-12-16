#include "FlexCANDriver.hpp"

namespace mpc {
namespace {
constexpr uintptr_t ModuleControl = 0x00;
constexpr uintptr_t BitTiming = 0x04;
constexpr uintptr_t FreeRunningTimer = 0x08;
constexpr uintptr_t ErrorStatus = 0x20;
constexpr uintptr_t InterruptMaskHigh = 0x24;
constexpr uintptr_t InterruptMaskLow = 0x28;
constexpr uintptr_t InterruptFlagsHigh = 0x2c;
constexpr uintptr_t InterruptFlagsLow = 0x30;
constexpr uintptr_t MailboxBase = 0x80;
constexpr uintptr_t MailboxSize = 0x10;
constexpr uintptr_t ReceiveMask0 = 0x880;
constexpr uintptr_t MailboxId = 4;
constexpr uintptr_t MailboxData = 8;

constexpr uint32_t ModuleDisable = 0x80000000;
constexpr uint32_t FreezeHalt = 0x50000000;
constexpr uint32_t NotReady = 0x08000000;
constexpr uint32_t FreezeAcknowledged = 0x01000000;
constexpr uint32_t DisableAcknowledged = 0x00100000;
constexpr uint32_t IndividualMasksAndDisableSelfReception = 0x00030000;
constexpr unsigned ReceiveMailboxCount = 8;
constexpr unsigned TransmitMailboxCount = 4;
constexpr uint32_t LastMailbox = ReceiveMailboxCount + TransmitMailboxCount - 1;
constexpr uint32_t ReceiveFlags = (1u << ReceiveMailboxCount) - 1;

constexpr uintptr_t Mailbox(unsigned index)
{
    return MailboxBase + index * MailboxSize;
}
constexpr uint32_t ReceiveEmpty = 4u << 24;
constexpr uint32_t ReceiveOverrun = 6u << 24;
constexpr uint32_t ReceiveBusy = 1u << 24;
constexpr uint32_t MailboxCode = 0x0fu << 24;
constexpr uint32_t TransmitInactive = 8u << 24;
constexpr uint32_t TransmitData = 12u << 24;
constexpr uint32_t SubstituteRemoteRequest = 1u << 22;
constexpr uint32_t Extended = 1u << 21;
constexpr uint32_t Remote = 1u << 20;
constexpr uint32_t OscillatorClockSelectMask = 1u << 13;
constexpr uint32_t BusOffState = 1u << 5; // ESR[FLTCONF] = 1x.

bool WaitFor(volatile uint32_t& reg, uint32_t mask, uint32_t expected)
{
    for (unsigned i = 0; i < 100000; ++i) {
        if ((reg & mask) == expected) {
            return true;
        }
    }
    return false;
}

constexpr uint32_t MaxId(bool extended)
{
    return extended ? 0x1fffffffu : 0x7ffu;
}

constexpr uint32_t EncodeId(uint32_t id, bool extended)
{
    return extended ? id : id << 18;
}

// Match the EmbeddedIOServices timing. CLKSRC stays clear to select the oscillator.
constexpr bool CalculateTiming(uint32_t referenceHz, uint32_t bitrate, uint32_t& timing)
{
    switch (bitrate) {
    case 125000:
    case 250000:
    case 500000:
    case 1000000:
        break;
    default:
        return false;
    }

    const bool fast = bitrate == 1000000;
    const uint32_t quantumClockHz = bitrate * (fast ? 8u : 16u);
    const uint32_t prescaler = referenceHz / quantumClockHz;
    if (prescaler == 0 || prescaler > 256 || referenceHz % quantumClockHz != 0) {
        return false;
    }
    const uint32_t propSeg = fast ? 1u : 5u;
    const uint32_t phaseSeg1 = fast ? 2u : 5u;
    const uint32_t phaseSeg2 = fast ? 1u : 2u;
    timing = ((prescaler - 1u) << 24) | (1u << 22) | (phaseSeg1 << 19) |
        (phaseSeg2 << 16) | (1u << 7) | propSeg;
    return true;
}

static_assert([] {
    uint32_t timing;
    return CalculateTiming(8000000, 500000, timing) && timing == 0x006a0085u &&
           CalculateTiming(16000000, 500000, timing) && timing == 0x016a0085u &&
           !CalculateTiming(10000000, 500000, timing);
}());
}

volatile uint32_t& FlexCANDriver::Register(uintptr_t offset) const
{
    return *reinterpret_cast<volatile uint32_t*>(base + offset);
}

bool FlexCANDriver::Initialize(const CANConfiguration& configuration)
{
    uint32_t timing;
    const auto& filter = configuration.receiveFilter;
    if (!CalculateTiming(configuration.referenceClockHz, configuration.bitrate, timing) ||
        (filter.id | filter.mask) > MaxId(filter.extended)) {
        return false;
    }

    initialized = false;
    transmitHead = 0;
    transmitCount = 0;
    auto& control = Register(ModuleControl);
    // Select the protocol clock while disabled, then program mailboxes in freeze.
    control = ModuleDisable | FreezeHalt;
    if (!WaitFor(control, DisableAcknowledged, DisableAcknowledged)) {
        return false;
    }
    Register(BitTiming) = Register(BitTiming) & ~OscillatorClockSelectMask;
    control = FreezeHalt | IndividualMasksAndDisableSelfReception | LastMailbox;
    if (!WaitFor(control, FreezeAcknowledged, FreezeAcknowledged)) {
        return false;
    }

    Register(BitTiming) = timing;
    Register(InterruptMaskHigh) = 0;
    Register(InterruptMaskLow) = 0;
    for (unsigned i = 0; i < ReceiveMailboxCount; ++i) {
        Register(Mailbox(i)) = 0;
        Register(Mailbox(i) + MailboxId) = EncodeId(filter.id, filter.extended);
        Register(ReceiveMask0 + i * sizeof(uint32_t)) = EncodeId(filter.mask, filter.extended);
        Register(Mailbox(i)) = ReceiveEmpty | (filter.extended ? Extended : 0);
    }
    for (unsigned i = ReceiveMailboxCount; i <= LastMailbox; ++i) {
        Register(Mailbox(i)) = TransmitInactive;
    }
    Register(InterruptFlagsHigh) = 0xffffffffu;
    Register(InterruptFlagsLow) = 0xffffffffu;

    control = IndividualMasksAndDisableSelfReception | LastMailbox;
    initialized = WaitFor(control, FreezeAcknowledged | NotReady, 0);
    receiveFilter = filter;
    return initialized;
}

void FlexCANDriver::StartTransmitHead()
{
    const unsigned index = ReceiveMailboxCount + transmitHead;
    auto& status = Register(Mailbox(index));
    Register(InterruptFlagsLow) = 1u << index;
    status = (status & ~MailboxCode) | TransmitData;
}

void FlexCANDriver::Service()
{
    if (transmitCount == 0) {
        return;
    }
    const uint32_t flag = 1u << (ReceiveMailboxCount + transmitHead);
    if ((Register(InterruptFlagsLow) & flag) == 0) {
        return;
    }
    Register(InterruptFlagsLow) = flag;
    transmitHead = (transmitHead + 1) % TransmitMailboxCount;
    --transmitCount;
    if (transmitCount != 0) {
        StartTransmitHead();
    }
}

bool FlexCANDriver::TryTransmit(const CANFrame& frame)
{
    if (!initialized || frame.length > 8 || frame.id > MaxId(frame.extended) || IsBusOff()) {
        return false;
    }
    Service();
    if (transmitCount == TransmitMailboxCount) {
        return false;
    }
    const unsigned tail = (transmitHead + transmitCount) % TransmitMailboxCount;
    const uintptr_t mailbox = Mailbox(ReceiveMailboxCount + tail);
    Register(mailbox + MailboxId) = EncodeId(frame.id, frame.extended);
    auto* payload = reinterpret_cast<volatile uint8_t*>(base + mailbox + MailboxData);
    for (unsigned i = 0; i < frame.length; ++i) {
        payload[i] = frame.data[i];
    }
    Register(mailbox) = TransmitInactive | (static_cast<uint32_t>(frame.length) << 16) |
        (frame.extended ? Extended | SubstituteRemoteRequest : 0);
    if (transmitCount++ == 0) {
        StartTransmitHead();
    }
    return true;
}

CANReceiveResult FlexCANDriver::TryReceive(CANFrame& frame)
{
    Service();
    if (!initialized) {
        return CANReceiveResult::NoFrame;
    }
    uint32_t pending = Register(InterruptFlagsLow) & ReceiveFlags;
    const uint16_t now = static_cast<uint16_t>(Register(FreeRunningTimer));
    unsigned oldest = ReceiveMailboxCount;
    uint16_t oldestAge = 0;
    uint16_t oldestTimestamp = 0;
    while (pending != 0) {
        const unsigned index = static_cast<unsigned>(__builtin_ctz(pending));
        const uint32_t flag = 1u << index;
        pending &= ~flag;
        const uint32_t candidate = Register(Mailbox(index));
        if (candidate & ReceiveBusy) {
            return CANReceiveResult::NoFrame;
        }
        if ((candidate & MailboxCode) == ReceiveOverrun) {
            Register(InterruptFlagsLow) = flag;
            const uint32_t timer = Register(FreeRunningTimer);
            static_cast<void>(timer);
            return CANReceiveResult::Overrun;
        }
        const uint32_t timer = Register(FreeRunningTimer);
        static_cast<void>(timer);
        const uint16_t timestamp = static_cast<uint16_t>(candidate);
        const uint16_t age = static_cast<uint16_t>(now - timestamp);
        // A recently drained low-numbered mailbox can refill before older frames.
        if (oldest == ReceiveMailboxCount || age > oldestAge) {
            oldest = index;
            oldestAge = age;
            oldestTimestamp = timestamp;
        }
    }
    if (oldest == ReceiveMailboxCount) {
        return CANReceiveResult::NoFrame;
    }
    const uintptr_t mailbox = Mailbox(oldest);
    const uint32_t status = Register(mailbox); // Lock the selected mailbox again.
    if (status & ReceiveBusy) {
        return CANReceiveResult::NoFrame;
    }
    const bool extended = (status & Extended) != 0;
    const uint32_t rawId = Register(mailbox + MailboxId);
    const uint32_t id = extended ? rawId & MaxId(true) : (rawId >> 18) & MaxId(false);
    const bool matches = (status & Remote) == 0 && extended == receiveFilter.extended &&
        ((id ^ receiveFilter.id) & receiveFilter.mask) == 0;
    const bool overrun = (status & MailboxCode) == ReceiveOverrun ||
        static_cast<uint16_t>(status) != oldestTimestamp;
    if (matches && !overrun) {
        frame.id = id;
        frame.extended = extended;
        const unsigned dlc = (status >> 16) & 0xfu;
        frame.length = static_cast<uint8_t>(dlc <= 8 ? dlc : 8);
        const auto* payload = reinterpret_cast<const volatile uint8_t*>(base + mailbox + MailboxData);
        for (unsigned i = 0; i < frame.length; ++i) {
            frame.data[i] = payload[i];
        }
    }
    // Clear the event while locked, then unlock. Writing EMPTY would cancel matching.
    Register(InterruptFlagsLow) = 1u << oldest;
    const uint32_t timer = Register(FreeRunningTimer);
    static_cast<void>(timer);
    if (overrun) {
        return CANReceiveResult::Overrun;
    }
    return matches ? CANReceiveResult::Frame : CANReceiveResult::NoFrame;
}

bool FlexCANDriver::TransmitPending() const
{
    return transmitCount != 0;
}

bool FlexCANDriver::IsBusOff() const
{
    return initialized && (Register(ErrorStatus) & BusOffState) != 0;
}
}
