#include "tracker/ui/framebuffer.hpp"

#include <doctest.h>

#include <algorithm>

using tracker::ui::Colour;
using tracker::ui::Framebuffer;
using tracker::ui::Rect;

namespace {

long count(const Framebuffer& fb, Colour c)
{
    const auto px = fb.pixels();
    return static_cast<long>(std::count(px.begin(), px.end(), tracker::ui::index(c)));
}

} // namespace

TEST_CASE("framebuffer is 320x180")
{
    Framebuffer fb;
    CHECK(fb.pixels().size() == 320u * 180u);
}

TEST_CASE("clear fills every pixel")
{
    Framebuffer fb;
    fb.clear(Colour::Panel);
    CHECK(count(fb, Colour::Panel) == 320 * 180);
}

TEST_CASE("set and at round-trip; out of range is ignored")
{
    Framebuffer fb;
    fb.clear(Colour::Void);
    fb.set(10, 20, Colour::Accent);
    CHECK(fb.at(10, 20) == Colour::Accent);

    fb.set(-1, 0, Colour::Warn);
    fb.set(0, -1, Colour::Warn);
    fb.set(320, 0, Colour::Warn);
    fb.set(0, 180, Colour::Warn);
    CHECK(count(fb, Colour::Warn) == 0);
    CHECK(fb.at(-5, -5) == Colour::Void);
}

TEST_CASE("fillRect covers exactly its area")
{
    Framebuffer fb;
    fb.clear(Colour::Void);
    fb.fillRect({5, 6, 7, 8}, Colour::Text);
    CHECK(count(fb, Colour::Text) == 7 * 8);
    CHECK(fb.at(5, 6) == Colour::Text);
    CHECK(fb.at(11, 13) == Colour::Text);
    CHECK(fb.at(12, 13) == Colour::Void);
    CHECK(fb.at(11, 14) == Colour::Void);
}

TEST_CASE("fillRect clips to the screen")
{
    Framebuffer fb;
    fb.clear(Colour::Void);
    fb.fillRect({-10, -10, 20, 20}, Colour::Text);
    CHECK(count(fb, Colour::Text) == 10 * 10);

    fb.clear(Colour::Void);
    fb.fillRect({315, 175, 20, 20}, Colour::Text);
    CHECK(count(fb, Colour::Text) == 5 * 5);

    fb.clear(Colour::Void);
    fb.fillRect({400, 400, 5, 5}, Colour::Text);
    fb.fillRect({0, 0, 0, 5}, Colour::Text);
    fb.fillRect({0, 0, 5, -3}, Colour::Text);
    CHECK(count(fb, Colour::Text) == 0);
}

TEST_CASE("rectOutline draws only the border")
{
    Framebuffer fb;
    fb.clear(Colour::Void);
    fb.rectOutline({10, 10, 5, 4}, Colour::Accent);
    CHECK(count(fb, Colour::Accent) == 2 * 5 + 2 * (4 - 2));
    CHECK(fb.at(12, 11) == Colour::Void); // inside stays empty

    fb.clear(Colour::Void);
    fb.rectOutline({10, 10, 1, 1}, Colour::Accent);
    CHECK(count(fb, Colour::Accent) == 1);
}
