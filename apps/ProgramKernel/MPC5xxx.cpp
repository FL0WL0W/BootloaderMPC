#include "KernelSupport.hpp"
#include "FlexCANDriver.hpp"

namespace mpc {
namespace {
constinit FlexCANDriver can(FlexCANModule::A);
struct DeviceProfile {
    uint32_t sramSize;
    unsigned tlbEntries;
    const MemoryRange* shadowRegions;
    size_t shadowRegionCount;
};

#if defined(MPC5566)
constexpr MemoryRange ShadowRegions[] = {{0x00fffc00, 0x400}};
constexpr DeviceProfile Profile{0x20000, 32, ShadowRegions, 1};
#elif defined(MPC5674F) || defined(MPC5676R)
constexpr MemoryRange ShadowRegions[] = {{0x00efc000, 0x4000}, {0x00ffc000, 0x4000}};
#ifdef MPC5676R
// Both launch paths guarantee the first 256 KiB of the 384 KiB SRAM.
constexpr DeviceProfile Profile{0x40000, 32, ShadowRegions, 2};
#else
constexpr DeviceProfile Profile{0x40000, 64, ShadowRegions, 2};
#endif
#else
#error "Unsupported MPC5xxx MCU"
#endif

#ifdef MPC5676R
void MapE82Flash()
{
    // Running in SRAM. Replace the BAM flash page or the loader's PID-specific
    // calibration and flash mappings. Leave SRAM and peripheral mappings intact.
    for (uint32_t i = 0; i < Profile.tlbEntries; ++i) {
        const uint32_t mas0 = 0x10000000u | (i << 16);
        uint32_t mas1, mas2;
        asm volatile("mtspr 624,%2; isync; tlbre; mfspr %0,625; mfspr %1,626"
            : "=r"(mas1), "=r"(mas2) : "r"(mas0) : "memory");
        if ((mas1 & 0x80000000u) && mas2 < 0x01000000u)
            asm volatile("mtspr 625,%0; msync; tlbwe; isync" :: "r"(0u) : "memory");
    }

    // Entries 11-18 hold flash or are unused in both incoming layouts.
    // Expose the split array in file order, cache inhibited, supervisor R/W.
    struct Page { uint32_t offset, physical, sizeCode; };
    constexpr Page pages[] = {
        {0, 0, 8}, {0x40000, 0x840000, 8}, {0x80000, 0x880000, 9},
        {0x100000, 0x900000, 10}, {0x200000, 0xa00000, 11}, {0x400000, 0xc00000, 11},
        {0xefc000, 0xefc000, 4}, {0xffc000, 0xffc000, 4}
    };
    unsigned index = 11;
    for (const auto& page : pages) {
        const uint32_t access = page.offset < 0x600000 ? 5u : 1u;
        asm volatile("mtspr 624,%0; mtspr 625,%1; mtspr 626,%2; mtspr 627,%3; msync; tlbwe; isync"
            :: "r"(0x10000000u | (index++ << 16)), "r"(0x80000000u | (page.sizeCode << 7)),
               "r"(page.offset | 0x0au), "r"(page.physical | access) : "memory");
    }
}
#else
void EnableFlashStores(uint32_t end)
{
    // Add supervisor-write permission to the existing identity-mapped flash TLB entries.
    for (uint32_t i = 0; i < Profile.tlbEntries; ++i) {
        const uint32_t mas0 = 0x10000000u | (i << 16);
        uint32_t mas1, mas2, mas3;
        asm volatile("mtspr 624,%3; isync; tlbre; mfspr %0,625; mfspr %1,626; mfspr %2,627"
            : "=r"(mas1), "=r"(mas2), "=r"(mas3) : "r"(mas0) : "memory");
        if ((mas1 & 0x80000000u) && (mas2 & 0xfffff000u) < end &&
            (mas2 & 0xfffff000u) == (mas3 & 0xfffff000u) && (mas3 & 1u)) {
            asm volatile("mtspr 627,%0; tlbwe; isync" :: "r"(mas3 | 4u) : "memory");
        }
    }
}

void MapShadowRegions()
{
    constexpr uint32_t Valid = 0x80000000u;
    constexpr uint32_t PageMask = 0xfffff000u;
    for (size_t region = 0; region < Profile.shadowRegionCount; ++region) {
        const auto& range = Profile.shadowRegions[region];
        const uint32_t end = range.address + range.size;
        for (uint32_t page = range.address & PageMask; page < end; page += 4096) {
            uint32_t mas1;
            asm volatile("tlbsx 0,%1; mfspr %0,625" : "=r"(mas1) : "r"(page) : "memory");
            if (mas1 & Valid) continue;
            for (unsigned i = 0; i < Profile.tlbEntries; ++i) {
                const uint32_t mas0 = 0x10000000u | (i << 16);
                asm volatile("mtspr 624,%1; isync; tlbre; mfspr %0,625"
                    : "=r"(mas1) : "r"(mas0) : "memory");
                if (mas1 & Valid) continue;
                asm volatile("mtspr 625,%0; mtspr 626,%1; mtspr 627,%2; tlbwe; isync"
                    :: "r"(Valid | 0x100u), "r"(page | 8u), "r"(page | 1u) : "memory");
                break;
            }
        }
    }
}
#endif
}

KernelSupport InitializeKernelSupport(uint32_t referenceClockHz)
{
    auto* pads = reinterpret_cast<volatile uint16_t*>(0xc3f90040);
    auto& flash = FlashDriver();
#ifdef MPC5676R
    pads[83] = 0x06c4;
    pads[84] = 0x05c0;
    MapE82Flash();
#else
    pads[83] = 0x060c;
    pads[84] = 0x0500;
    size_t count;
    const auto* map = flash.GetBlockLayout(count);
    EnableFlashStores(map[count - 1].address + map[count - 1].size);
    MapShadowRegions();
#endif
    const bool canReady = can.Initialize({referenceClockHz, 500000, {0x7e0, 0x7ff, false}});
    const bool flashReady = flash.Initialize();
    return {.can = can, .flash = flash, .ready = canReady && flashReady,
            .sram = {0x40000000, Profile.sramSize}, .ramDownloads = KernelScratch(),
            .shadowRegions = Profile.shadowRegions, .shadowRegionCount = Profile.shadowRegionCount,
            .probeWord = KernelReadWord};
}

[[noreturn]] void ResetFromProgrammingKernel()
{
    constexpr uintptr_t ResetControl = 0xc3f90010;
    constexpr uint32_t SoftwareSystemReset = 0x80000000u;
    asm volatile("sync" ::: "memory");
    *reinterpret_cast<volatile uint32_t*>(ResetControl) = SoftwareSystemReset;
    asm volatile("sync" ::: "memory");
    for (;;) {
        asm volatile("" ::: "memory");
    }
}
}
