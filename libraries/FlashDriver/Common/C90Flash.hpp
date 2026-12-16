#pragma once

#include "IFlashDriver.hpp"

namespace mpc {
enum class Area : uint8_t { Low, Mid, High };
struct BlockController { Area area; unsigned index; unsigned controller; };

class C90Flash final : public IFlashDriver {
public:
    constexpr C90Flash(const FlashBlock* blocks, const BlockController* mapping,
                       size_t count, bool interleaved)
        : blocks(blocks), mapping(mapping), count(count), interleaved(interleaved) {}
    bool Initialize(uint32_t protectedAddress, uint32_t protectedSize) override;
    const FlashBlock* GetBlockLayout(size_t& length) const override;
    bool CanWrite(uint32_t address, uint32_t size) const override;
    bool StartErase(size_t block) override;
    bool StartProgram(uint32_t address, const uint8_t* data, uint32_t size) override;
    FlashStatus Poll() override;
    bool Read(uint32_t address, uint8_t* destination, uint32_t size) const override;

private:
    struct Saved { uint32_t timing, low, secondary, high; };
    size_t FindBlock(uint32_t address) const;
    bool Open(unsigned c, size_t block);
    void Close(unsigned c);
    void Finish(bool success);
    uint32_t Selection(size_t block) const;

    const FlashBlock* blocks;
    const BlockController* mapping;
    size_t count;
    bool interleaved;
    uint32_t protectedStart = 0;
    uint32_t protectedEnd = 0;
    uint32_t rewritten[28] = {};
    bool erased[28] = {};
    Saved saved[2] = {};
    unsigned openControllers = 0;
    FlashStatus status = FlashStatus::Idle;
    bool writing = false;
    bool activePulse = false;
    size_t block = 0;
    uint32_t address = 0;
    uint32_t remaining = 0;
    uint32_t pulseBytes = 0;
    const uint8_t* data = nullptr;
};
}
