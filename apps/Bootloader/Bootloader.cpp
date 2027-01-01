#include "BootContract.hpp"
#include "FailurePolicy.hpp"
#include "IBoardSupport.hpp"

namespace {
using namespace mpc;
#ifdef MPC5777C
// BAM search order, MPC5777C reference manual table 51-6.
constexpr Word FlashCandidates[] = {0x800000, 0x20000, 0x30000, 0, 0x10000};
#elif defined(MPC5676R)
// MPC5676R RM table 6-5.
constexpr Word FlashCandidates[] = {0x20000, 0x30000, 0, 0x4000, 0x10000, 0x1c000};
#else
constexpr Word FlashCandidates[] = {0, 0x4000, 0x10000, 0x1c000, 0x20000, 0x30000};
#endif
#ifdef MPC56x
constexpr Word ResetStatusRegister = 0x002fc288;
constexpr Word PowerOnReset = 0x20;
#else
constexpr Word ResetStatusRegister = 0xc3f9000c;
constexpr Word PowerOnReset = 0x80000000;
#endif
constexpr Word FailureLimit = MPC_FAILURE_LIMIT;
constexpr Word ProgressThreshold = MPC_PROGRESS_THRESHOLD;
static_assert(MPC_FAILURE_LIMIT > 0);
static_assert(MPC_PROGRESS_THRESHOLD >= 0);

extern "C" bool ReadWord(Word address, void* result);
extern "C" void ClearContract();
extern "C" [[noreturn]] void LaunchProgrammingKernel(Word referenceClockHz, Word systemClockHz,
                                                     Word header, Word end);

bool ValidateProgrammingKernel(IBoardSupport& board, Word header, Word end)
{
    const Word start = header + 8;
    Word length, expected;
    if (!ReadWord(header, &length) || !ReadWord(header + 4, &expected) ||
        length != end - start) {
        return false;
    }
    Word crc = 0xffffffffu;
    for (Word address = start; address < end; address += 4) {
        Word word;
        if (!ReadWord(address, &word)) return false;
        crc ^= __builtin_bswap32(word);
        for (unsigned bit = 0; bit < 32; ++bit) {
            crc = (crc >> 1) ^ ((0u - (crc & 1u)) & 0xedb88320u);
        }
        if ((address & 0x1ffu) == 0) board.ServiceWatchdogs();
    }
    return ~crc == expected;
}

bool ReadRetained(Word resetStatus, BootContract& snapshot)
{
    if ((resetStatus & PowerOnReset) || !(resetStatus & MPC_WARM_RESET_MASK)) {
        return false;
    }
    auto* bytes = reinterpret_cast<unsigned char*>(&snapshot);
    const auto base = reinterpret_cast<Word>(__boot_contract);
    for (Word offset = 0; offset < sizeof(snapshot); offset += sizeof(Word)) {
        // ReadWord stores one word into the snapshot after a successful probe.
        if (!ReadWord(base + offset, bytes + offset)) {
            return false;
        }
        if (offset < sizeof(BootSignature)) {
            for (Word i = 0; i < sizeof(Word); ++i) {
                if (bytes[offset + i] != static_cast<unsigned char>(BootSignature[offset + i])) {
                    return false;
                }
            }
        }
    }
    return true;
}

Word HistoryCheck(const FailureRecord& history)
{
    return ~(history.sequence * 0x9e3779b9u ^ history.reference ^
        history.failures * 0x85ebca6bu ^ history.consumedAttempt);
}

const FailureRecord& LoadHistory(const BootContract& snapshot)
{
    const FailureRecord* latest = nullptr;
    for (const auto& candidate : snapshot.history) {
        if (candidate.sequence != 0 && candidate.check == HistoryCheck(candidate) &&
            (!latest || IsNewer(candidate.sequence, latest->sequence))) {
            latest = &candidate;
        }
    }
    static constexpr FailureRecord EmptyHistory{};
    return latest ? *latest : EmptyHistory;
}

Word LastProgress(const BootContract& snapshot)
{
    Word sequence = 0;
    Word count = 0;
    for (const auto& record : snapshot.progress) {
        if (record.sequence != 0 &&
            record.check == ProgressCheck(snapshot.attempt, record.sequence, record.count) &&
            (sequence == 0 || IsNewer(record.sequence, sequence))) {
            sequence = record.sequence;
            count = record.count;
        }
    }
    return count;
}

void RecordFailure(volatile BootContract& contract, FailureRecord& history,
                   Word attempt, Word progress)
{
    CountFailure(history, progress, ProgressThreshold, FailureLimit);
    history.consumedAttempt = attempt;
    ++history.sequence;
    if (history.sequence == 0) {
        history.sequence = 2;
    }
    auto& destination = contract.history[history.sequence & 1u];
    destination.sequence = 0;
    Sync();
    destination.reference = history.reference;
    destination.failures = history.failures;
    destination.consumedAttempt = history.consumedAttempt;
    destination.check = HistoryCheck(history);
    Sync();
    destination.sequence = history.sequence;
    Sync();
}

constexpr bool IsFlashEntry(Word entry)
{
#ifdef MPC5676R
    // Only the programming kernel translates packed offsets to the E82 flash window.
    return entry < 0x40000 || (entry >= 0x840000 && entry < 0xe00000);
#else
    return entry < MPC_FLASH_END;
#endif
}

struct Application {
    Word entry;
    unsigned short rchw;
};

Application FindApplication(IBoardSupport& board, ProgrammingReason& reason,
                            Word bootloaderRchw, Word imageSize)
{
    for (const Word candidate : FlashCandidates) {
        board.ServiceWatchdogs();
        if (candidate >= bootloaderRchw && candidate - bootloaderRchw < imageSize) {
            continue;
        }
        Word header;
        Word entry;
        if (!ReadWord(candidate, &header) || ((header >> 16) & 0xffu) != 0x5a ||
            !ReadWord(candidate + 4, &entry) || entry < 8 || !IsFlashEntry(entry) ||
            (entry >= bootloaderRchw && entry - bootloaderRchw < imageSize) || (entry & 1u)) {
            continue;
        }
#ifdef MPC5777C
        if (entry >= 0x40000 && entry < 0x800000) continue;
#endif
        if (header & 0x00010000u) {
            reason = ProgrammingReason::UnsupportedApplication;
            return {};
        }
        Word instruction;
        if ((entry & 3u) == 0 && ReadWord(entry, &instruction) && instruction != 0xffffffffu) {
            return {entry, static_cast<unsigned short>(header >> 16)};
        }
    }
    reason = ProgrammingReason::NoApplication;
    return {};
}
}

// Call from one application context with the retained slot cache-inhibited.
extern "C" void BootPublishProgress(mpc::Word count)
{
    using namespace mpc;
    auto& contract = Contract();
    auto& records = contract.progress;
    const Word attempt = contract.attempt;
    Word sequence = 0;
    for (unsigned i = 0; i < 2; ++i) {
        const Word candidate = records[i].sequence;
        if (candidate != 0 &&
            records[i].check == ProgressCheck(attempt, candidate, records[i].count) &&
            (sequence == 0 || IsNewer(candidate, sequence))) {
            sequence = candidate;
        }
    }
    ++sequence;
    if (sequence == 0) {
        sequence = 2; // Keep alternating across rollover.
    }
    auto& destination = records[sequence & 1u];
    destination.sequence = 0;
    Sync();
    destination.count = count;
    destination.check = ProgressCheck(attempt, sequence, count);
    Sync();
    destination.sequence = sequence;
    Sync();
}

extern "C" void BootRequestProgrammingMode()
{
    mpc::Contract().request = mpc::ProgrammingRequest;
    mpc::Sync();
}

extern "C" mpc::Word BootMain(mpc::Word bootloaderRchw, mpc::Word imageSize,
                             mpc::Word kernelHeader, mpc::Word kernelEnd,
                             mpc::PublishProgressFunction* publishProgress,
                             mpc::RequestProgrammingModeFunction* requestProgrammingMode)
{
    using namespace mpc;
#ifdef MPC56x
    const Word resetStatus = *reinterpret_cast<volatile unsigned short*>(ResetStatusRegister);
    *reinterpret_cast<volatile Word*>(0x002fc388) = 0x55ccaa33;
    *reinterpret_cast<volatile unsigned short*>(ResetStatusRegister) = static_cast<unsigned short>(resetStatus);
#else
    const Word resetStatus = *reinterpret_cast<volatile Word*>(ResetStatusRegister);
#endif
    auto& contract = Contract();
    auto* instance = GetBoardSupport();
    if (!instance) {
        for (;;) asm volatile("" ::: "memory");
    }
    auto& board = *instance;
    Word referenceClockHz;
    Word systemClockHz;
    board.Initialize(referenceClockHz, systemClockHz);
    board.ServiceWatchdogs();

    BootContract snapshot;
    const bool retained = ReadRetained(resetStatus, snapshot);
    if (!retained) {
        ClearContract();
        for (Word i = 0; i < sizeof(BootSignature); ++i) {
            contract.api.signature[i] = BootSignature[i];
        }
        Sync();
    }

    auto reason = ProgrammingReason::None;
    if (referenceClockHz != 0 && systemClockHz == 0) {
        reason = ProgrammingReason::ClockInitializationFailed;
    } else if (board.BootRecovery()) {
        reason = ProgrammingReason::BoardRecovery;
    } else if (retained && snapshot.request == ProgrammingRequest) {
        reason = ProgrammingReason::ApplicationRequest;
    } else if (retained) {
        const auto& previous = LoadHistory(snapshot);
        Word failures = previous.failures;
        if (snapshot.applicationRunning == 1 && snapshot.attempt != 0 &&
            snapshot.attempt != previous.consumedAttempt) {
            FailureRecord history{previous.sequence, previous.reference, previous.failures,
                                  previous.consumedAttempt, 0};
            const Word progress = LastProgress(snapshot);
            contract.lastProgress = progress;
            RecordFailure(contract, history, snapshot.attempt, progress);
            failures = history.failures;
        }
        if (failures >= FailureLimit) {
            reason = ProgrammingReason::RepeatedFailure;
        }
    }

    contract.resetStatus = resetStatus;
    contract.api.referenceClockHz = referenceClockHz;
    contract.api.systemClockHz = systemClockHz;
    contract.api.publishProgress = publishProgress;
    contract.api.requestProgrammingMode = requestProgrammingMode;
    contract.api.abiVersion = BootApiVersion;
    contract.api.tableSize = sizeof(BootApi);
    const Application application = reason == ProgrammingReason::None ?
        FindApplication(board, reason, bootloaderRchw, imageSize) : Application{};
    contract.programmingReason = reason;
    Sync();
    contract.applicationRunning = 0;
    Sync();
    contract.request = 0;
    if (application.entry != 0) {
        contract.progress[0].sequence = 0;
        contract.progress[1].sequence = 0;
        Sync();
        const Word next = contract.attempt + 1;
        contract.attempt = next == 0 ? 1 : next;
        Sync();
        board.ConfigureApplicationWatchdog(application.rchw);
        board.ServiceWatchdogs();
        contract.applicationRunning = 1;
        Sync();
        return application.entry;
    }
    if (systemClockHz != 0 && referenceClockHz != 0) {
        if (ValidateProgrammingKernel(board, kernelHeader, kernelEnd)) {
            board.ServiceWatchdogs();
            LaunchProgrammingKernel(referenceClockHz, systemClockHz, kernelHeader, kernelEnd);
        }
        contract.programmingReason = ProgrammingReason::ProgrammingKernelInvalid;
        Sync();
    }
    for (;;) {
        board.ServiceWatchdogs();
    }
}
