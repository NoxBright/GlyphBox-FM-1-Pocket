#include "tracker/platform/window.hpp"

#include <doctest.h>

using tracker::platform::bestIntegerScale;

TEST_CASE("best integer scale for common displays")
{
    CHECK(bestIntegerScale(1280, 720, 320, 180) == 4);
    CHECK(bestIntegerScale(1920, 1080, 320, 180) == 6);
    CHECK(bestIntegerScale(2560, 1440, 320, 180) == 8);
    CHECK(bestIntegerScale(3840, 2160, 320, 180) == 12);
    CHECK(bestIntegerScale(1366, 768, 320, 180) == 4);
    CHECK(bestIntegerScale(1280, 800, 320, 180) == 4);  // Steam Deck
    CHECK(bestIntegerScale(5120, 2880, 320, 180) == 16); // 5K iMac, native pixels
}

TEST_CASE("best integer scale is limited by the tighter axis")
{
    CHECK(bestIntegerScale(1920, 400, 320, 180) == 2);
    CHECK(bestIntegerScale(700, 2000, 320, 180) == 2);
}

TEST_CASE("best integer scale never drops below 1")
{
    CHECK(bestIntegerScale(100, 100, 320, 180) == 1);
    CHECK(bestIntegerScale(0, 0, 320, 180) == 1);
    CHECK(bestIntegerScale(1920, 1080, 0, 0) == 1);
}
