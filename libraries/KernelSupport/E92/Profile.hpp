constexpr FlashBlock ShadowRegions[] = {{0x00efc000, 0x4000}, {0x00ffc000, 0x4000}};
constexpr FlashBlock ReadHoles[] = {{0x1fff8, 8}, {0x2fff8, 8}};
constexpr BoardProfile Profile{0x40000, 64, ShadowRegions, 2, ReadHoles, 2};
