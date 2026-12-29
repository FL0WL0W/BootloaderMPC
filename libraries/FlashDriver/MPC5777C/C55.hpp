#pragma once
#include "IFlashDriver.hpp"

namespace mpc::c55 {
constexpr unsigned BlockCount = 38;
constexpr unsigned LargeStart = 6;
constexpr uint32_t LargeSize = 0x40000;

struct Layout {
    FlashBlock blocks[BlockCount]{};
    constexpr Layout()
    {
        for (unsigned i = 0; i < 4; ++i) blocks[i] = {i * 0x10000, 0x10000};
        blocks[4] = {0x600000, 0x4000};
        blocks[5] = {0x604000, 0x4000};
        for (unsigned i = LargeStart; i < BlockCount; ++i)
            blocks[i] = {0x800000 + (i - LargeStart) * LargeSize, LargeSize};
    }
};
inline constexpr Layout Map{};

constexpr bool DataRange(uint32_t address, uint32_t size)
{
    if (!size || address >= 0x1000000) return false;
    if (address < 0x40000) return size <= 0x40000 - address;
    return address >= 0x800000 && size <= 0x1000000 - address;
}

constexpr unsigned BlockIndex(uint32_t address)
{
    if (address < 0x40000) return address >> 16;
    if (address >= 0x600000 && address < 0x608000) return 4 + (address - 0x600000) / 0x4000;
    if (address >= 0x800000 && address < 0x1000000) return LargeStart + (address - 0x800000) / LargeSize;
    return BlockCount;
}

struct Selection { unsigned bank; uint32_t mask; };
constexpr Selection Select(unsigned block)
{
    if (block < 2) return {0, 1u << (16 + block)};
    if (block < 4) return {0, 1u << (block - 2)};
    if (block < 6) return {1, 1u << (block - 4)};
    return {2, 1u << (block - 6)};
}

bool MapBlock(uint32_t address, bool writing);
uint32_t SubmitPassword(unsigned group, const uint8_t* password);
}
