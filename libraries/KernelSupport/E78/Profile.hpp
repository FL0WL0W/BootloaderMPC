constexpr FlashBlock ShadowRegions[] = {{0x00fffc00, 0x400}};
constexpr FlashBlock ReadHoles[] = {{0x3fe0, 32}, {0x1ffe0, 32}};
constexpr BoardProfile Profile{0x20000, 32, ShadowRegions, 1, ReadHoles, 2};
