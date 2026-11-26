// M3.4: FX value text, the FX decode, and the Rack screen.

#include "tracker/engine/document.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/fx_text.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/shell/app_shell.hpp"
#include "tracker/ui/text.hpp"

#include <algorithm>
#include <string_view>

#include <doctest.h>

using namespace tracker;
using namespace tracker::ui;
using namespace tracker::engine;
using namespace tracker::engine::model;

TEST_CASE("FX values read in their units")
{
    const EffectInfo& f = effectInfo(EffectType::Filter);
    CHECK(paramText(f.params[0], 0x00) == "LOW");
    CHECK(paramText(f.params[0], 0x80) == "HIGH");
    CHECK(paramText(f.params[0], 0xFF) == "BAND");
    CHECK(paramText(f.params[1], 0xFF) == "20KHZ");
    CHECK(paramText(f.params[1], 0x00) == "20HZ");
    CHECK(paramText(f.params[2], 0xFF) == "100%");
    const EffectInfo& s = stripInfo();
    CHECK(paramText(s.params[0], 0xFF) == "+0.0DB");
    CHECK(paramText(s.params[0], 0xC0) == "-4.9DB");
    CHECK(paramText(s.params[0], 0x00) == "-INF");
    CHECK(paramText(s.params[1], 0x80) == "C");
    CHECK(paramText(s.params[1], 0x00) == "L100");
    CHECK(paramText(s.params[1], 0xC0) == "R50");
    CHECK(paramText(effectInfo(EffectType::BitCrush).params[0], 0xFF) == "16");
    CHECK(paramText(effectInfo(EffectType::Compressor).params[1], 0x00) == "1.0:1");
    CHECK(paramText(effectInfo(EffectType::Delay).params[0], 0x00) == "10MS");
    CHECK(paramText(effectInfo(EffectType::Eq).params[0], 0x80) == "+0.0DB");
    for (EffectType t : kEffectTypes) {
        const EffectInfo& info = effectInfo(t);
        for (int p = 0; p < info.paramCount; ++p) {
            for (int v = 0; v < 256; v += 17) {
                CHECK(paramText(info.params[static_cast<std::size_t>(p)], static_cast<std::uint8_t>(v)).size() <= 8);
            }
        }
    }
}

namespace {

struct Rig {
    engine::Document doc;
    struct T : Transport {
        std::vector<std::pair<int, int>> phrases;
        int songs = 0;
        void playSong(int) override { ++songs; }
        void playPhrase(int t, int p) override { phrases.emplace_back(t, p); }
        void stop() override {}
    } transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry};
    AppShell shell;
    Framebuffer fb;

    Rig()
    {
        for (const EditOp& op : engine::starterProjectEdits(doc.song())) {
            REQUIRE(doc.edit(op));
        }
        doc.clearHistory();
    }
    void act(ActionType t, Direction d = Direction::Up, int times = 1)
    {
        for (int i = 0; i < times; ++i) {
            ActionList l;
            l.push({t, d});
            shell.update(l, 0, ctx);
            shell.draw(fb, ctx);
        }
    }
    const Rack& rack(int t) const { return doc.song().racks[static_cast<std::size_t>(t)]; }
};

long count(const Framebuffer& fb, Colour c)
{
    long n = 0;
    for (std::uint8_t px : fb.pixels()) {
        n += px == static_cast<std::uint8_t>(c) ? 1 : 0;
    }
    return n;
}

} // namespace

TEST_CASE("rack screen: SELECT+Right from the Mixer; add, change and empty effects; edit parameters")
{
    Rig r;
    r.shell.setScreen(AppShell::Mixer);
    r.act(ActionType::NavScreen, Direction::Right);
    REQUIRE(r.shell.screen() == AppShell::Rack);
    RackScreen& s = r.shell.rackScreen();
    CHECK(s.track() == 0);

    r.act(ActionType::Move, Direction::Down); // slot 1
    r.act(ActionType::Move, Direction::Right); // empty: stays on the list
    CHECK_FALSE(s.onParams());
    r.act(ActionType::Confirm); // FILTER with defaults
    CHECK(r.rack(0).slots[0] == defaultSlot(EffectType::Filter));
    r.act(ActionType::ValueChange, Direction::Right); // DRIVE, defaults again
    CHECK(r.rack(0).slots[0] == defaultSlot(EffectType::Drive));
    r.act(ActionType::Undo);
    CHECK(r.rack(0).slots[0] == defaultSlot(EffectType::Filter)); // one change, one undo step

    r.act(ActionType::Move, Direction::Right);
    REQUIRE(s.onParams());
    r.act(ActionType::Move, Direction::Down); // CUTOFF
    r.act(ActionType::ValueChange, Direction::Down);
    CHECK(r.rack(0).slots[0].params[1] == 0xEF);
    r.act(ActionType::Cut); // back to the default
    CHECK(r.rack(0).slots[0].params[1] == 0xFF);
    r.act(ActionType::Move, Direction::Down, 5); // only 3 parameters
    CHECK(s.param() == 2);

    r.act(ActionType::Move, Direction::Left);
    r.act(ActionType::Cut); // empty the slot
    CHECK(r.rack(0).slots[0].type == EffectType::None);
    r.act(ActionType::Confirm); // the last effect chosen comes back (DRIVE, chosen before the undo)
    CHECK(r.rack(0).slots[0].type == EffectType::Drive);

    // The strip: its type never changes; its parameters edit like any other.
    r.act(ActionType::Move, Direction::Up);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(r.rack(0).strip == Rack::defaultStrip());
    r.act(ActionType::Move, Direction::Right);
    r.act(ActionType::ValueChange, Direction::Left);
    CHECK(r.rack(0).strip.params[kStripVolume] == 0xBF);

    r.act(ActionType::NextItem, Direction::Up, 2);
    CHECK(s.track() == 2);
    r.act(ActionType::PlayStop); // START plays the song, like the Mixer
    CHECK(r.transport.songs == 1);
    CHECK(r.transport.phrases.empty());
    r.act(ActionType::NavScreen, Direction::Up);
    CHECK(r.shell.screen() == AppShell::Song);
}

TEST_CASE("rack screen: live values show beside stored ones when the FX column changed them")
{
    Rig r;
    REQUIRE(r.doc.edit(setRackEffect(r.doc.song(), 0, 1, EffectType::Drive)));
    r.shell.setScreen(AppShell::Mixer);
    r.act(ActionType::NavScreen, Direction::Right);
    r.act(ActionType::Move, Direction::Down);
    r.act(ActionType::Move, Direction::Right);
    r.telemetry.rack.valid = true;
    r.telemetry.rack.values[0][1] = r.rack(0).slots[0].params;
    r.shell.draw(r.fb, r.ctx);
    const long same = count(r.fb, Colour::Play);
    r.telemetry.rack.values[0][1][3] = 0x10; // the FX column moved OUTPUT
    r.shell.draw(r.fb, r.ctx);
    CHECK(count(r.fb, Colour::Play) > same);
}

TEST_CASE("FX addresses 9x, Ax and Bx decode as the mixer's parameters, not an empty rack slot")
{
    const Rack rack{}; // an empty rack: the mixer's parameters must still show
    constexpr std::string_view names[3] = {"DELAY", "REVERB", "MASTER"};
    for (int m = 0; m < 3; ++m) {
        const auto address = static_cast<std::uint8_t>((kFxSlotBusA + m) << 4); // parameter 0
        Framebuffer shown;
        drawFxDecode(shown, 5, address, 0x80, rack);
        const ParamInfo& p = mixerInfo(m).params[0];
        Framebuffer expected;
        drawTextAt(expected, 0, 5, names[m], Colour::Accent);
        drawTextAt(expected, 7, 5, p.name, Colour::Label);
        drawTextAt(expected, 17, 5, paramText(p, 0x80), Colour::Value);
        CHECK_MESSAGE(std::equal(shown.pixels().begin(), shown.pixels().end(), expected.pixels().begin()), names[m]);
    }
}

TEST_CASE("rack screen: after an undo empties the slot, or another track, the first press acts on what is there")
{
    Rig r;
    r.shell.setScreen(AppShell::Mixer);
    r.act(ActionType::NavScreen, Direction::Right);
    RackScreen& s = r.shell.rackScreen();
    r.act(ActionType::Move, Direction::Down); // slot 1
    r.act(ActionType::Confirm);               // FILTER
    r.act(ActionType::Move, Direction::Right);
    r.act(ActionType::Move, Direction::Down); // its second parameter
    REQUIRE(s.onParams());

    // Undo takes the filter away: the cursor is on the empty slot, and A adds an effect at once.
    r.act(ActionType::Undo);
    REQUIRE(r.rack(0).slots[0].type == EffectType::None);
    r.act(ActionType::Confirm);
    CHECK(r.rack(0).slots[0].type == EffectType::Filter);

    // Track 1's slot 1 is empty: A + Left/Right there changes its type at the first press.
    r.act(ActionType::Move, Direction::Right);
    REQUIRE(s.onParams());
    r.act(ActionType::NextItem);
    REQUIRE(s.track() == 1);
    REQUIRE(r.rack(1).slots[0].type == EffectType::None);
    r.act(ActionType::ValueChange, Direction::Right);
    CHECK(r.rack(1).slots[0].type != EffectType::None);
}

TEST_CASE("rack screen: A+Left/Right moves a stepped parameter a whole step (DUCK's SOURCE, one track a press)")
{
    Rig r;
    r.shell.setScreen(AppShell::Mixer);
    r.act(ActionType::NavScreen, Direction::Right); // the Rack, track 1
    r.act(ActionType::Move, Direction::Down);       // slot 1
    // A+Right through the effect types to DUCK.
    const auto duckAt = std::find(kEffectTypes.begin(), kEffectTypes.end(), EffectType::Duck) - kEffectTypes.begin();
    r.act(ActionType::ValueChange, Direction::Right, static_cast<int>(duckAt));
    REQUIRE(r.rack(0).slots[0].type == EffectType::Duck);
    r.act(ActionType::Move, Direction::Right); // its parameters: SOURCE
    const ParamInfo& source = effectInfo(EffectType::Duck).params[0];
    auto shown = [&] { return static_cast<int>(paramValue(source, r.rack(0).slots[0].params[0])); };
    CHECK(shown() == 1);
    for (int want = 2; want <= 8; ++want) {
        r.act(ActionType::ValueChange, Direction::Right);
        CHECK(shown() == want);
    }
    r.act(ActionType::ValueChange, Direction::Right); // stays at 8
    CHECK(shown() == 8);
    r.act(ActionType::ValueChange, Direction::Left);
    CHECK(shown() == 7);
}

TEST_CASE("rack screen: a smaller effect put in the slot between frames shows the cursor where A will edit")
{
    // A: RESO's last parameter (4), then the slot becomes a TREM (four parameters, 0-3) by
    // another route (an undo, a load). B: TREM's last parameter reached by hand. They must look
    // the same: the cursor on parameter 3, not back on the slot list.
    Rig r;
    auto press = [&](RackScreen& s, ActionType t, Direction d, int times = 1) {
        for (int i = 0; i < times; ++i) {
            s.handle({t, d}, r.ctx);
        }
    };
    RackScreen a;
    a.open(0);
    press(a, ActionType::Move, Direction::Down);
    REQUIRE(r.doc.edit(setRackEffect(r.doc.song(), 0, 1, EffectType::Resonator)));
    press(a, ActionType::Move, Direction::Right);
    press(a, ActionType::Move, Direction::Down, 4);
    REQUIRE(a.param() == 4);
    REQUIRE(r.doc.edit(setRackEffect(r.doc.song(), 0, 1, EffectType::Tremolo)));
    Framebuffer fa;
    a.draw(fa, r.ctx);

    RackScreen b;
    b.open(0);
    press(b, ActionType::Move, Direction::Down);
    press(b, ActionType::Move, Direction::Right);
    press(b, ActionType::Move, Direction::Down, 3);
    REQUIRE(b.param() == 3);
    Framebuffer fb;
    b.draw(fb, r.ctx);
    CHECK(std::equal(fa.pixels().begin(), fa.pixels().end(), fb.pixels().begin(), fb.pixels().end()));
}

TEST_CASE("the cursor bar ends at the centre panel's edge, as its text does")
{
    Framebuffer fb;
    drawCursor(fb, layout::kCols - 3, 2, "A NAME FAR TOO LONG TO FIT");
    const auto& px = fb.pixels();
    long outside = 0;
    for (int y = layout::kCentre.y; y < layout::kCentre.bottom(); ++y) {
        for (int x = layout::kCentre.right(); x < layout::kScreenW; ++x) {
            outside += px[static_cast<std::size_t>(y * layout::kScreenW + x)] == static_cast<std::uint8_t>(Colour::Cursor) ? 1 : 0;
        }
    }
    CHECK(outside == 0);
    CHECK(count(fb, Colour::Cursor) > 0);
}
