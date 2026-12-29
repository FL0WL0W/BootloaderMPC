#include "C55.hpp"

// 0: bus/storage fault, 1: read succeeded, 2: data TLB miss.
extern "C" unsigned KernelProbeWord(uint32_t address, uint32_t* value);

namespace mpc::c55 {
namespace {
struct Entry { uint32_t mas0, mas1, mas2, mas3; };
constexpr uint32_t Valid = 0x80000000, SupervisorWrite = 4;

bool Lookup(uint32_t address, Entry& e)
{
    asm volatile("mtspr 630,%4; tlbsx 0,%5; isync; mfspr %0,624; mfspr %1,625;"
                 "mfspr %2,626; mfspr %3,627"
        : "=r"(e.mas0), "=r"(e.mas1), "=r"(e.mas2), "=r"(e.mas3)
        : "r"(0), "r"(address) : "memory");
    return e.mas1 & Valid;
}

void Write(const Entry& e)
{
    asm volatile("mtspr 624,%0; mtspr 625,%1; mtspr 626,%2; mtspr 627,%3;"
                 "isync; tlbwe; isync; msync"
        :: "r"(e.mas0), "r"(e.mas1), "r"(e.mas2), "r"(e.mas3) : "memory");
}

bool Install(uint32_t address)
{
    const uint32_t base = address & ~(LargeSize - 1);
    for (unsigned i = 0; i < 32; ++i) {
        const uint32_t slot = 0x10000000 | (i << 16);
        uint32_t mas1;
        asm volatile("mtspr 624,%1; isync; tlbre; mfspr %0,625"
            : "=r"(mas1) : "r"(slot) : "memory");
        if (mas1 & Valid) continue;
        // Match the loader's 256 KiB identity maps, cache inhibited and guarded.
        Write({slot, Valid | 0x400, base | 0xa, base | 5});
        uint32_t word;
        return KernelProbeWord(address, &word) != 2;
    }
    return false;
}
}

bool MapBlock(uint32_t address, bool writing)
{
    uint32_t word;
    if (KernelProbeWord(address, &word) == 2 && !Install(address)) return false;
    if (!writing) return true;
    Entry entry;
    // The loader can use translations outside PID 0. A successful probe is
    // authoritative when tlbsx with the global search context finds nothing.
    if (!Lookup(address, entry) || (entry.mas3 & SupervisorWrite)) return true;
    entry.mas3 |= SupervisorWrite;
    Write(entry);
    return Lookup(address, entry) && (entry.mas3 & SupervisorWrite);
}
}
