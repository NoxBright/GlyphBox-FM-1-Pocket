#include "tracker/platform/input.hpp"
#include "tracker/engine/document.hpp"
#include "tracker/ui/shell/app_shell.hpp"
#include "tracker/ui/input/input_log.hpp"
#include "tracker/ui/input/pad_grammar.hpp"

#include <doctest.h>

#include <string>

using namespace tracker;
using namespace tracker::ui;

TEST_CASE("input log stores only changes and answers per frame")
{
    InputLog log;
    log.record(0);
    log.record(0);
    log.record(padBit(PadButton::Down));
    log.record(padBit(PadButton::Down));
    log.record(0);
    CHECK(log.length() == 5);
    REQUIRE(log.changes().size() == 3);
    CHECK(log.at(0) == 0);
    CHECK(log.at(2) == padBit(PadButton::Down));
    CHECK(log.at(3) == padBit(PadButton::Down));
    CHECK(log.at(4) == 0);
    CHECK(log.at(99) == 0);
}

TEST_CASE("input log round-trips through text")
{
    InputLog log;
    for (int i = 0; i < 50; ++i) {
        log.record(static_cast<PadBits>((i / 7) % 3 == 0 ? padBit(PadButton::A) : padBit(PadButton::Left)));
    }
    const std::string text = log.serialize();
    InputLog back;
    std::string error;
    REQUIRE_MESSAGE(InputLog::parse(text, back, error), error);
    CHECK(back.length() == log.length());
    CHECK(back.changes() == log.changes());
    CHECK(back.serialize() == text);
}

TEST_CASE("input log parse rejects malformed text with a line number")
{
    InputLog log;
    std::string error;
    CHECK_FALSE(InputLog::parse("0 0000\nend 5\n", log, error));
    CHECK(error.find("header") != std::string::npos);

    CHECK_FALSE(InputLog::parse("# tracker input log v1\n5 0001\n3 0000\nend 9\n", log, error));
    CHECK(error.find("line 3") != std::string::npos);

    CHECK_FALSE(InputLog::parse("# tracker input log v1\n0 FFFF\nend 2\n", log, error)); // bits beyond the pad
    CHECK_FALSE(InputLog::parse("# tracker input log v1\n0 0001\n", log, error));         // no end
    CHECK_FALSE(InputLog::parse("# tracker input log v1\n4 0001\nend 4\n", log, error));  // end not after change
}

TEST_CASE("replaying a log through grammar and shell is deterministic")
{
    InputLog log;
    auto hold = [&](PadBits b, int frames) {
        for (int i = 0; i < frames; ++i) {
            log.record(b);
        }
    };
    hold(0, 2);
    hold(padBit(PadButton::Down), 20); // on the Phrase screen: move with repeat
    hold(0, 2);
    hold(padBit(PadButton::Select), 2);
    hold(padBit(PadButton::Select) | padBit(PadButton::Left), 2); // to Chain
    hold(0, 2);
    hold(padBit(PadButton::Select), 2);
    hold(padBit(PadButton::Select) | padBit(PadButton::Start), 2); // play the song
    hold(0, 2);

    struct Recorder : Transport {
        int songPlays = 0;
        void playSong(int) override { ++songPlays; }
        void playPhrase(int, int) override {}
        void stop() override {}
    };
    struct Result {
        int screen;
        int row;
        int songPlays;
    };
    auto play = [&] {
        tracker::engine::Document doc;
        Recorder transport;
        Telemetry telemetry;
        ScreenContext ctx{doc, transport, telemetry};
        PadGrammar g;
        AppShell shell;
        for (std::uint32_t f = 0; f < log.length(); ++f) {
            const PadBits held = log.at(f);
            shell.update(g.update(held), held, ctx);
        }
        return Result{shell.screen(), shell.phraseScreen().row(), transport.songPlays};
    };
    const Result a = play();
    const Result b = play();
    CHECK(a.screen == AppShell::Chain);
    CHECK(a.row == 3); // press + repeats at 15 and 18 frames
    CHECK(a.songPlays == 1);
    CHECK(b.screen == a.screen);
    CHECK(b.row == a.row);
    CHECK(b.songPlays == a.songPlays);
}

TEST_CASE("face layout decides which button is A")
{
    using platform::FaceLayout;
    CHECK_FALSE(platform::eastIsA(FaceLayout::Xbox, true));
    CHECK(platform::eastIsA(FaceLayout::Nintendo, false));
    CHECK(platform::eastIsA(FaceLayout::ByLabel, true));
    CHECK_FALSE(platform::eastIsA(FaceLayout::ByLabel, false));
}

TEST_CASE("Y doubles as START and X as SELECT, by label")
{
    using platform::FaceLayout;
    CHECK(platform::northIsY(FaceLayout::Xbox, false));      // Xbox: Y on top
    CHECK_FALSE(platform::northIsY(FaceLayout::Nintendo, true)); // Nintendo: X on top
    CHECK(platform::northIsY(FaceLayout::ByLabel, true));
    CHECK_FALSE(platform::northIsY(FaceLayout::ByLabel, false));
}

TEST_CASE("default keyboard bindings cover every pad button")
{
    const platform::InputConfig c = platform::defaultInputConfig();
    PadBits covered = 0;
    for (const auto& k : c.keys) {
        covered |= padBit(k.button);
    }
    CHECK(covered == kAllPadBits);
}
