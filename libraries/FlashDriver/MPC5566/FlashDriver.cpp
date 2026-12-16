#include "C90Flash.hpp"

namespace mpc {
namespace {
constexpr FlashBlock Blocks[] = {
    {0x00000000U, 0x00004000U},
    {0x00004000U, 0x0000C000U},
    {0x00010000U, 0x0000C000U},
    {0x0001C000U, 0x00004000U},
    {0x00020000U, 0x00010000U},
    {0x00030000U, 0x00010000U},
    {0x00040000U, 0x00020000U},
    {0x00060000U, 0x00020000U},
    {0x00080000U, 0x00020000U},
    {0x000A0000U, 0x00020000U},
    {0x000C0000U, 0x00020000U},
    {0x000E0000U, 0x00020000U},
    {0x00100000U, 0x00020000U},
    {0x00120000U, 0x00020000U},
    {0x00140000U, 0x00020000U},
    {0x00160000U, 0x00020000U},
    {0x00180000U, 0x00020000U},
    {0x001A0000U, 0x00020000U},
    {0x001C0000U, 0x00020000U},
    {0x001E0000U, 0x00020000U},
    {0x00200000U, 0x00020000U},
    {0x00220000U, 0x00020000U},
    {0x00240000U, 0x00020000U},
    {0x00260000U, 0x00020000U},
    {0x00280000U, 0x00020000U},
    {0x002A0000U, 0x00020000U},
    {0x002C0000U, 0x00020000U},
    {0x002E0000U, 0x00020000U},
};
constexpr BlockController Mapping[] = {
    {Area::Low, 0, 0},
    {Area::Low, 1, 0},
    {Area::Low, 2, 0},
    {Area::Low, 3, 0},
    {Area::Low, 4, 0},
    {Area::Low, 5, 0},
    {Area::Mid, 0, 0},
    {Area::Mid, 1, 0},
    {Area::High, 0, 0},
    {Area::High, 1, 0},
    {Area::High, 2, 0},
    {Area::High, 3, 0},
    {Area::High, 4, 0},
    {Area::High, 5, 0},
    {Area::High, 6, 0},
    {Area::High, 7, 0},
    {Area::High, 8, 0},
    {Area::High, 9, 0},
    {Area::High, 10, 0},
    {Area::High, 11, 0},
    {Area::High, 12, 0},
    {Area::High, 13, 0},
    {Area::High, 14, 0},
    {Area::High, 15, 0},
    {Area::High, 16, 0},
    {Area::High, 17, 0},
    {Area::High, 18, 0},
    {Area::High, 19, 0},
};
constinit C90Flash driver(Blocks, Mapping, 28, false);
}

IFlashDriver& FlashDriver()
{
    return driver;
}
}
