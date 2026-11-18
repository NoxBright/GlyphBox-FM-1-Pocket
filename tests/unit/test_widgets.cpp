#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/test_screen.hpp"
#include "tracker/ui/widgets.hpp"

#include <doctest.h>

#include <algorithm>
#include <array>
#include <cstdint>

using namespace tracker::ui;

namespace {

long countColour(const Framebuffer& fb, Colour c)
{
    const auto px = fb.pixels();
    return static_cast<long>(std::count(px.begin(), px.end(), index(c)));
}

bool usesOnlyRoles(const Framebuffer& fb)
{
    const auto px = fb.pixels();
    return std::all_of(px.begin(), px.end(), [](std::uint8_t i) { return i < kColourRoleCount; });
}

} // namespace

TEST_CASE("value bar length is proportional and rounds")
{
    CHECK(valueBarLength(0x00, 48) == 0);
    CHECK(valueBarLength(0xFF, 48) == 48);
    CHECK(valueBarLength(0x80, 48) == 24);
    CHECK(valueBarLength(0x40, 48) == 12);
    CHECK(valueBarLength(0xFF, 0) == 0);
    for (int v = 0; v < 256; ++v) {
        const int len = valueBarLength(static_cast<std::uint8_t>(v), 48);
        CHECK(len >= 0);
        CHECK(len <= 48);
    }
}

TEST_CASE("value bar draws a 3-px bar, or a tick for tiny values")
{
    Framebuffer fb;
    fb.clear(Colour::Panel);
    drawValueBar(fb, 10, 20, 0xFF, 48, Colour::Scope);
    CHECK(countColour(fb, Colour::Scope) == 48 * kValueBarHeight);
    CHECK(fb.at(10, 20 + kValueBarTop) == Colour::Scope);
    CHECK(fb.at(10, 20 + kValueBarTop - 1) == Colour::Panel);
    CHECK(fb.at(10 + 48, 20 + kValueBarTop) == Colour::Panel);

    fb.clear(Colour::Panel);
    drawValueBar(fb, 10, 20, 0x00, 48, Colour::Scope);
    CHECK(countColour(fb, Colour::Scope) == 2); // the tick: "zero" is visible
}

TEST_CASE("horizontal meter uses low, mid and peak colours by position")
{
    Framebuffer fb;
    fb.clear(Colour::Void);
    drawHMeter(fb, 0, 0, 40, 3, 40);
    CHECK(fb.at(0, 0) == Colour::Meter);
    CHECK(fb.at(30, 0) == Colour::MeterMid);
    CHECK(fb.at(39, 0) == Colour::MeterPeak);

    fb.clear(Colour::Void);
    drawHMeter(fb, 0, 0, 40, 3, 10);
    CHECK(fb.at(9, 1) == Colour::Meter);
    CHECK(fb.at(10, 1) == Colour::Panel); // unlit part of the meter
    CHECK(countColour(fb, Colour::MeterPeak) == 0);
}

TEST_CASE("scope trace is continuous: every column has at least one pixel")
{
    Framebuffer fb;
    fb.clear(Colour::Void);
    const std::array<std::int8_t, 4> samples = {127, -128, 127, -128};
    drawScope(fb, 0, 50, 40, 20, samples, Colour::Scope);
    for (int x = 0; x < 40; ++x) {
        bool any = false;
        for (int y = 0; y < 100; ++y) {
            any = any || fb.at(x, y) == Colour::Scope;
        }
        CHECK_MESSAGE(any, "column ", x, " is empty");
    }
}

TEST_CASE("mini-map highlights the current screen and shows its neighbours")
{
    Framebuffer fb;
    fb.clear(Colour::Void);
    drawMiniMap(fb, 0, 0, MiniMap{"SCPIT", 2, 'F', 'R'});
    CHECK(countColour(fb, Colour::Title) > 0);
    CHECK(countColour(fb, Colour::Label) > 0);

    // Nothing drawn above or below columns other than the current one.
    for (int y = 0; y < 7; ++y) {
        for (int x = 0; x < 12; ++x) {
            CHECK(fb.at(x, y) == Colour::Void);
        }
    }
}

TEST_CASE("mock screens use only defined colour roles")
{
    Framebuffer fb;
    drawMockPhraseScreen(fb);
    CHECK(usesOnlyRoles(fb));
    CHECK(countColour(fb, Colour::Cursor) > 0);
    CHECK(countColour(fb, Colour::Play) > 0);

    drawMockSongScreen(fb);
    CHECK(usesOnlyRoles(fb));
    CHECK(countColour(fb, Colour::Selection) > 0);

    drawLayoutTestScreen(fb);
    CHECK(usesOnlyRoles(fb));
}
