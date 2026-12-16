#include "KernelSupport.hpp"
#include "FlexCANDriver.hpp"

namespace mpc {
namespace {
constinit FlexCANDriver can(FlexCANModule::A);
struct BoardProfile {
    uint32_t sramSize;
    unsigned tlbEntries;
    const FlashBlock* shadowRegions;
    size_t shadowRegionCount;
    const FlashBlock* readHoles;
    size_t readHoleCount;
};
#include "Profile.hpp"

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
}

KernelSupport InitializeKernelSupport(uint32_t referenceClockHz, uint32_t address, uint32_t size)
{
    auto* pads = reinterpret_cast<volatile uint16_t*>(0xc3f90040);
    pads[83] = 0x060c;
    pads[84] = 0x0500;
    auto& flash = FlashDriver();
    size_t count;
    const auto* map = flash.GetBlockLayout(count);
    EnableFlashStores(map[count - 1].address + map[count - 1].size);
    MapShadowRegions();
    const bool canReady = can.Initialize({referenceClockHz, 500000, {0x7e0, 0x7ff, false}});
    const bool flashReady = flash.Initialize(address, size);
    return {can, flash, Profile.sramSize, Profile.shadowRegions, Profile.shadowRegionCount,
            Profile.readHoles, Profile.readHoleCount, canReady && flashReady};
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
