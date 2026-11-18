#include "tracker/ui/palette.hpp"

#include <doctest.h>

using namespace tracker::ui;

TEST_CASE("default palette defines every colour role, opaque")
{
    const Palette p = defaultPalette();
    for (int i = 0; i < kColourRoleCount; ++i) {
        const std::uint32_t c = p.argb[static_cast<std::size_t>(i)];
        CHECK((c >> 24) == 0xFFu);
        CHECK(c != 0xFFFF00FFu);
    }
}

TEST_CASE("unused palette indices are magenta")
{
    const Palette p = defaultPalette();
    CHECK(p.argb[kColourRoleCount] == 0xFFFF00FFu);
    CHECK(p.argb[255] == 0xFFFF00FFu);
}
