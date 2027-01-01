#include "C90Flash.hpp"

namespace mpc {
namespace {
constexpr FlashBlock Blocks[] = {
    {0x00000000U, 0x00004000U},
    {0x00004000U, 0x00004000U},
    {0x00008000U, 0x00004000U},
    {0x0000C000U, 0x00004000U},
    {0x00010000U, 0x00004000U},
    {0x00014000U, 0x00004000U},
    {0x00018000U, 0x00004000U},
    {0x0001C000U, 0x00004000U},
    {0x00020000U, 0x00010000U},
    {0x00030000U, 0x00010000U},
    {0x00040000U, 0x00020000U},
    {0x00060000U, 0x00020000U},
    {0x00080000U, 0x00040000U},
    {0x000C0000U, 0x00040000U},
    {0x00100000U, 0x00080000U},
    {0x00180000U, 0x00080000U},
    {0x00200000U, 0x00080000U},
    {0x00280000U, 0x00080000U},
    {0x00300000U, 0x00080000U},
    {0x00380000U, 0x00080000U},
#ifdef MPC5676R
    {0x00400000U, 0x00080000U},
    {0x00480000U, 0x00080000U},
    {0x00500000U, 0x00080000U},
    {0x00580000U, 0x00080000U},
#endif
};
constexpr BlockController Mapping[] = {
    {Area::Low, 0, 0},
    {Area::Low, 1, 0},
    {Area::Low, 2, 0},
    {Area::Low, 3, 0},
    {Area::Low, 4, 0},
    {Area::Low, 5, 0},
    {Area::Low, 6, 0},
    {Area::Low, 7, 0},
    {Area::Low, 8, 0},
    {Area::Low, 9, 0},
    {Area::Mid, 0, 0},
    {Area::Mid, 1, 0},
    {Area::Low, 0, 1},
    {Area::Mid, 0, 1},
    {Area::High, 0, 0},
    {Area::High, 1, 0},
    {Area::High, 2, 0},
    {Area::High, 3, 0},
    {Area::High, 4, 0},
    {Area::High, 5, 0},
#ifdef MPC5676R
    {Area::High, 6, 0},
    {Area::High, 7, 0},
    {Area::High, 8, 0},
    {Area::High, 9, 0},
#endif
};
constexpr size_t BlockCount = sizeof(Blocks) / sizeof(Blocks[0]);
static_assert(BlockCount == sizeof(Mapping) / sizeof(Mapping[0]));
constinit C90Flash driver(Blocks, Mapping, BlockCount, true);
}

IFlashDriver& FlashDriver()
{
    return driver;
}
}
