#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/test_screen.hpp"

#include <doctest.h>

using namespace tracker::ui;
using namespace tracker::ui::layout;

TEST_CASE("layout matches DESIGN.md §2.3")
{
    CHECK(kCentre == Rect{43, 2, 234, 175});
    CHECK(kLeftPanel == Rect{0, 2, 43, 175});
    CHECK(kRightPanel == Rect{277, 2, 43, 175});
    CHECK(kTopBezel == Rect{0, 0, 320, 2});
    CHECK(kBottomBezel == Rect{0, 177, 320, 3});
}

TEST_CASE("layout regions do not overlap and cover every pixel")
{
    const Rect regions[] = {kTopBezel, kBottomBezel, kLeftPanel, kRightPanel, kCentre};
    for (int y = 0; y < kScreenH; ++y) {
        for (int x = 0; x < kScreenW; ++x) {
            int hits = 0;
            for (const Rect& r : regions) {
                hits += r.contains(x, y) ? 1 : 0;
            }
            REQUIRE_MESSAGE(hits == 1, "pixel ", x, ",", y, " is in ", hits, " regions");
        }
    }
}

TEST_CASE("cell grid fits the centre panel exactly")
{
    CHECK(cellX(0) == kCentre.x);
    CHECK(cellY(0) == kCentre.y);
    CHECK(cellX(kCols) == kCentre.right());
    CHECK(cellY(kRows) == kCentre.bottom());
}

TEST_CASE("layout test screen marks all four screen corners")
{
    Framebuffer fb;
    drawLayoutTestScreen(fb);
    CHECK(fb.at(0, 0) == Colour::Warn);
    CHECK(fb.at(kScreenW - 1, 0) == Colour::Warn);
    CHECK(fb.at(0, kScreenH - 1) == Colour::Warn);
    CHECK(fb.at(kScreenW - 1, kScreenH - 1) == Colour::Warn);
    CHECK(fb.at(kCentre.x, kCentre.y + 10) == Colour::Accent); // centre outline
}
