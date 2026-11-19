// M1.6b: Song and Chain screens, and moving between screens in context.

#include "tracker/engine/document.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/ui/framebuffer.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <algorithm>
#include <vector>

using namespace tracker;
using namespace tracker::ui;
using namespace tracker::engine::model;

namespace {

struct Recorder : Transport {
    std::vector<int> songs;
    std::vector<std::pair<int, int>> phrases;
    int stops = 0;
    void playSong(int row) override { songs.push_back(row); }
    std::vector<std::pair<int, int>> chains;
    void playChain(int track, int chain) override { chains.emplace_back(track, chain); }
    void playPhrase(int track, int phrase) override { phrases.emplace_back(track, phrase); }
    void stop() override { ++stops; }
};

struct Rig {
    engine::Document doc;
    Recorder transport;
    Telemetry telemetry;
    ScreenContext ctx{doc, transport, telemetry};
    AppShell shell;

    explicit Rig(int screen)
    {
        for (const EditOp& op : engine::starterProjectEdits(doc.song())) {
            REQUIRE(doc.edit(op));
        }
        shell.setScreen(screen);
    }

    void act(ActionType type, Direction dir = Direction::Up, int times = 1)
    {
        for (int i = 0; i < times; ++i) {
            ActionList l;
            l.push({type, dir});
            shell.update(l, 0, ctx);
        }
    }
    void move(Direction d, int times = 1) { act(ActionType::Move, d, times); }
    void value(Direction d, int times = 1) { act(ActionType::ValueChange, d, times); }
    void a() { act(ActionType::Confirm); }
    void cut() { act(ActionType::Cut); }
    void nav(Direction d) { act(ActionType::NavScreen, d); }

    std::uint8_t cell(int row, int track) const
    {
        return doc.song().rows[static_cast<std::size_t>(row)].chain[static_cast<std::size_t>(track)];
    }
    const ChainStep& chainStep(int chain, int step) const
    {
        return doc.song().chains[static_cast<std::size_t>(chain)].steps[static_cast<std::size_t>(step)];
    }
};

long count(const Framebuffer& fb, Colour c)
{
    const auto px = fb.pixels();
    return static_cast<long>(std::count(px.begin(), px.end(), index(c)));
}

} // namespace

// --- Song ------------------------------------------------------------------------

TEST_CASE("song: A inserts the last chain, A + D-pad changes it, B + A clears")
{
    Rig r(AppShell::Song);
    r.a();
    CHECK(r.cell(0, 0) == 0x00);
    r.value(Direction::Right, 3);
    CHECK(r.cell(0, 0) == 0x03);
    r.value(Direction::Up);
    CHECK(r.cell(0, 0) == 0x13);
    r.value(Direction::Up, 20);
    CHECK(r.cell(0, 0) == 0xFE); // the last chain, never FF (empty)

    r.move(Direction::Right);
    r.a(); // remembers FE
    CHECK(r.cell(0, 1) == 0xFE);
    r.cut();
    CHECK(r.cell(0, 1) == kEmpty);
    r.value(Direction::Right); // empty: nothing to change
    CHECK(r.cell(0, 1) == kEmpty);
}

TEST_CASE("song: the window scrolls with the cursor over all 256 rows")
{
    Rig r(AppShell::Song);
    SongScreen& s = r.shell.songScreen();
    r.move(Direction::Down, 20);
    CHECK(s.row() == 20);
    CHECK(s.top() == 20 - SongScreen::kVisibleRows + 1);
    r.act(ActionType::PageJump, Direction::Down, 20);
    CHECK(s.row() == 255);
    CHECK(s.top() == 255 - SongScreen::kVisibleRows + 1);
    r.move(Direction::Up, 300);
    CHECK(s.row() == 0);
    CHECK(s.top() == 0);
    r.act(ActionType::PageJump, Direction::Right);
    CHECK(s.track() == 7);
}

TEST_CASE("song: START plays from the cursor row")
{
    Rig r(AppShell::Song);
    r.move(Direction::Down, 5);
    r.act(ActionType::PlayStop);
    REQUIRE(r.transport.songs.size() == 1);
    CHECK(r.transport.songs[0] == 5);
}

TEST_CASE("song: every track draws its own play marker")
{
    Rig r(AppShell::Song);
    Framebuffer fb;
    r.shell.draw(fb, r.ctx);
    CHECK(count(fb, Colour::Play) == 0);
    r.telemetry.mode = tracker::engine::PlayMode::Song;
    r.telemetry.tracks[2].playing = true;
    r.telemetry.tracks[2].songRow = 3;
    r.shell.draw(fb, r.ctx);
    const long one = count(fb, Colour::Play);
    CHECK(one > 0);
    r.telemetry.tracks[6].playing = true;
    r.telemetry.tracks[6].songRow = 9;
    r.shell.draw(fb, r.ctx);
    const long two = count(fb, Colour::Play);
    CHECK(two > one);
    // Previewing a chain or phrase: no song-row markers (the T and mode stay in the play colour).
    r.telemetry.mode = tracker::engine::PlayMode::Chain;
    r.shell.draw(fb, r.ctx);
    CHECK(count(fb, Colour::Play) < two); // "CHAIN" replaces "SONG"; both markers are gone
}

// --- Chain -------------------------------------------------------------------------

TEST_CASE("chain: phrase insert and change; transpose by semitone and octave")
{
    Rig r(AppShell::Chain);
    r.a();
    CHECK(r.chainStep(0, 0).phrase == 0x00);
    r.value(Direction::Right, 2);
    CHECK(r.chainStep(0, 0).phrase == 0x02);

    r.move(Direction::Right); // transpose
    r.value(Direction::Up);
    CHECK(r.chainStep(0, 0).transpose == 12);
    r.value(Direction::Left, 13);
    CHECK(r.chainStep(0, 0).transpose == -1);

    r.cut();
    CHECK(r.chainStep(0, 0) == ChainStep{}); // phrase empty, transpose 0

    r.move(Direction::Down);
    r.move(Direction::Left);
    r.a(); // remembers phrase 02
    CHECK(r.chainStep(0, 1).phrase == 0x02);
}

TEST_CASE("chain: an empty step cannot be transposed; L/R change chain")
{
    Rig r(AppShell::Chain);
    r.move(Direction::Right);
    r.value(Direction::Up);
    CHECK(r.chainStep(0, 0).transpose == 0);
    r.act(ActionType::NextItem, Direction::Up, 3);
    CHECK(r.shell.chainScreen().chain() == 3);
    r.act(ActionType::PrevItem, Direction::Up, 9);
    CHECK(r.shell.chainScreen().chain() == 0);
}

// --- Context ---------------------------------------------------------------------

TEST_CASE("moving right follows the cursor: song cell -> chain -> phrase, keeping the track")
{
    Rig r(AppShell::Song);
    r.move(Direction::Down, 2);
    r.move(Direction::Right, 3); // row 02, track 4
    r.a();
    r.value(Direction::Right, 5); // chain 05
    r.nav(Direction::Right);
    CHECK(r.shell.screen() == AppShell::Chain);
    CHECK(r.shell.chainScreen().chain() == 0x05);
    CHECK(r.shell.chainScreen().currentTrack() == 3);

    r.a();
    r.value(Direction::Right, 7); // chain 05 step 0 -> phrase 07
    r.nav(Direction::Right);
    CHECK(r.shell.screen() == AppShell::Phrase);
    CHECK(r.shell.phraseScreen().phrase() == 0x07);
    CHECK(r.shell.phraseScreen().currentTrack() == 3);

    // START on the phrase previews it on the track it came from.
    r.act(ActionType::PlayStop);
    REQUIRE(r.transport.phrases.size() == 1);
    CHECK(r.transport.phrases[0] == std::pair<int, int>{3, 7});

    // Back on the chain, START loops the chain on its track (M2.6);
    // SELECT+START plays the song from the row the chain was opened from.
    r.nav(Direction::Left);
    r.act(ActionType::PlayStop);
    REQUIRE(r.transport.chains.size() == 1);
    CHECK(r.transport.chains[0] == std::pair<int, int>{3, 0x05});
    r.act(ActionType::PlaySong);
    REQUIRE(r.transport.songs.size() == 1);
    CHECK(r.transport.songs[0] == 2);
}

TEST_CASE("moving right from an empty cell keeps what the next screen showed")
{
    Rig r(AppShell::Chain);
    r.act(ActionType::NextItem, Direction::Up, 4); // chain 04
    r.nav(Direction::Left);                        // to Song, cursor on an empty cell
    r.nav(Direction::Right);
    CHECK(r.shell.chainScreen().chain() == 4);
}

TEST_CASE("chain play markers come from each track's chain and chain step")
{
    Rig r(AppShell::Song);
    r.a(); // row 0 track 1 -> chain 00
    r.nav(Direction::Right);
    Framebuffer fb;
    r.shell.draw(fb, r.ctx);
    CHECK(count(fb, Colour::Play) == 0);
    r.telemetry.tracks[0].playing = true;
    r.telemetry.tracks[0].songRow = 0;
    r.telemetry.tracks[0].chain = 0x00;
    r.telemetry.tracks[0].chainStep = 2;
    r.shell.draw(fb, r.ctx);
    const long withMarker = count(fb, Colour::Play);
    CHECK(withMarker > 0);
    // A track playing a different chain draws no marker here (only the side
    // panel's T▶ stays in the play colour).
    r.telemetry.tracks[0].chain = 0x05; // another chain
    r.shell.draw(fb, r.ctx);
    const long withoutMarker = count(fb, Colour::Play);
    CHECK(withoutMarker < withMarker);
    CHECK(withoutMarker > 0); // the T▶
}
