#pragma once

#include <stddef.h>
#include <stdint.h>

namespace mpc {
struct FlashBlock { uint32_t address; uint32_t size; };
enum class EraseAccess { Allowed, OutOfRange, NotReady };
enum class FlashStatus { Idle, Busy, Success, Failed };

class IFlashDriver {
public:
    virtual bool Initialize() = 0;
    virtual const FlashBlock* GetBlockLayout(size_t& count) const = 0;
    // Validate the program range including device-specific alignment.
    virtual bool CanWrite(uint32_t address, uint32_t size) const = 0;
    // Erase-only blocks can have different permissions from program ranges.
    virtual EraseAccess CheckErase(size_t blockIndex) const
    {
        size_t count;
        const auto* blocks = GetBlockLayout(count);
        if (blockIndex >= count) return EraseAccess::OutOfRange;
        const auto& block = blocks[blockIndex];
        return CanWrite(block.address, block.size) ? EraseAccess::Allowed : EraseAccess::OutOfRange;
    }
    virtual void BeginInventory() {}
    virtual bool StartErase(size_t blockIndex) = 0;
    // The caller keeps data alive until Poll() reports completion.
    virtual bool StartProgram(uint32_t address, const uint8_t* data, uint32_t size) = 0;
    virtual FlashStatus Poll() = 0;
    virtual bool Read(uint32_t address, uint8_t* destination, uint32_t size) const = 0;

protected:
    ~IFlashDriver() = default;
};

IFlashDriver& FlashDriver();
}
