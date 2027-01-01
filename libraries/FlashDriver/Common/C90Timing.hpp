#pragma once

#include <stdint.h>

namespace mpc::c90 {
// The bootloader installs board support in SRAM before calling it. Like the
// programming kernel, it must execute all BIUCR changes outside flash.
// Both MPC5674F arrays share this register. 0xc3f8c01c is reserved.
inline volatile uint32_t& Biucr()
{
    return *reinterpret_cast<volatile uint32_t*>(0xc3f8801cu);
}

inline void WriteTiming(uint32_t value)
{
    Biucr() = value;
    asm volatile("msync" ::: "memory");
}

constexpr uint32_t CorePrefetch = 1u << 16;
constexpr uint32_t BufferEnable = 1u;
constexpr uint32_t ResetTiming = 0xff00u;

#if defined(MPC5566)
// MPC5566 RM table 13-15, 128 MHz. APC=2, WWSC=1, RWSC=3.
// Enable all CPU data/instruction reads and unlimited sequential prefetch.
constexpr uint32_t WaitStates = (2u << 13) | (1u << 11) | (3u << 8);
constexpr uint32_t Prefetch = (3u << 6) | (3u << 4);
constexpr uint32_t PrefetchLimit = 6u << 1;
#elif defined(MPC5674F)
// MPC5674F data sheet table 27, enhanced mode, 256/128 MHz.
// APC must equal RWSC. DPFEN and IPFEN are single bits on this part.
constexpr uint32_t WaitStates = (3u << 13) | (1u << 11) | (3u << 8);
constexpr uint32_t Prefetch = (1u << 6) | (1u << 4);
constexpr uint32_t PrefetchLimit = 2u << 1;
#elif defined(MPC5676R)
// E82 uses the stock 90 MHz platform timings. Port 1 stays unbuffered.
constexpr uint32_t WaitStates = (2u << 13) | (1u << 11) | (2u << 8);
constexpr uint32_t Prefetch = (1u << 6) | (1u << 4);
constexpr uint32_t PrefetchLimit = 3u << 1;
#endif

inline uint32_t DisablePrefetch()
{
    const uint32_t saved = Biucr();
    WriteTiming(saved & ~Prefetch);
    return saved;
}

inline void PrepareClockChange()
{
    // The stock loader may have left prefetch active. Stop it before
    // invalidating the line buffers and keep reset timing until PLL lock.
    DisablePrefetch();
    WriteTiming(ResetTiming);
}

inline void EnableFlashReads()
{
    constexpr uint32_t settings = WaitStates | CorePrefetch | PrefetchLimit | BufferEnable;
    WriteTiming(settings);
    WriteTiming(settings | Prefetch);
    asm volatile("isync" ::: "memory");
}

inline void RestoreAfterProgramming(uint32_t saved)
{
    // Drop stale lines and restore BFEN before allowing another prefetch.
    WriteTiming(saved & ~(Prefetch | BufferEnable));
    if (saved & BufferEnable) WriteTiming(saved & ~Prefetch);
    WriteTiming(saved);
}
}
