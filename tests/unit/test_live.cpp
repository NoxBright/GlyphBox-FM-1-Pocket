// M4.4: live mode, per-track chain queueing (decision 0036).

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sequencer.hpp"
#include "tracker/ui/input/pad_grammar.hpp"
#include "tracker/ui/shell/app_shell.hpp"

#include <doctest.h>

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;
using Action = StepEvent::NoteAction;

namespace {

constexpr int kRate = 48000;
constexpr std::uint64_t kPhrase = 96000; // 120 BPM: 6000 frames a step, 16 steps

struct Abs {
    std::uint64_t frame;
    StepEvent e;
};

// Rows: 0 = {chain 0, chain 1}, 1 = {chain 2, -}, 2 = {chain 1, -}.
// Chain 0 = phrase 0 (notes 48+i), chain 1 = phrase 1 (notes 72+i), chain 2 = phrases 0, 1.
std::unique_ptr<Song> liveSong()
{
    auto s = std::make_unique<Song>();
    s->project.tempo = 120;
    s->rows[0].chain[0] = 0;
    s->rows[0].chain[1] = 1;
    s->rows[1].chain[0] = 2;
    s->rows[2].chain[0] = 1;
    s->chains[0].steps[0].phrase = 0;
    s->chains[1].steps[0].phrase = 1;
    s->chains[2].steps[0].phrase = 0;
    s->chains[2].steps[1].phrase = 1;
    for (int i = 0; i < kPhraseSteps; ++i) {
        s->phrases[0].steps[static_cast<std::size_t>(i)].note = static_cast<std::uint8_t>(48 + i);
        s->phrases[0].steps[static_cast<std::size_t>(i)].instrument = 0;
        s->phrases[1].steps[static_cast<std::size_t>(i)].note = static_cast<std::uint8_t>(72 + i);
        s->phrases[1].steps[static_cast<std::size_t>(i)].instrument = 0;
    }
    return s;
}

struct Run {
    Sequencer seq{kRate};
    std::unique_ptr<Song> song = liveSong();
    std::uint64_t pos = 0;
    std::vector<Abs> events;

    void advance(std::uint64_t frames)
    {
        std::array<StepEvent, 64> buf{};
        const std::uint64_t end = pos + frames;
        while (pos < end) {
            const int n = static_cast<int>(std::min<std::uint64_t>(256, end - pos));
            const int count = seq.advance(*song, n, buf);
            for (int i = 0; i < count; ++i) {
                events.push_back({pos + buf[static_cast<std::size_t>(i)].frame, buf[static_cast<std::size_t>(i)]});
            }
            pos += static_cast<std::uint64_t>(n);
        }
    }
    // The note a track starts at `frame`, or -1.
    int noteAt(int track, std::uint64_t frame) const
    {
        for (const Abs& a : events) {
            if (a.frame == frame && a.e.track == track && a.e.action == Action::NoteOn) {
                return a.e.note;
            }
        }
        return -1;
    }
    int noteOns(int track, std::uint64_t from, std::uint64_t to) const
    {
        int n = 0;
        for (const Abs& a : events) {
            n += a.e.track == track && a.e.action == Action::NoteOn && a.frame >= from && a.frame < to ? 1 : 0;
        }
        return n;
    }
};

} // namespace

TEST_CASE("live: queueing while stopped starts live play at once; a track loops its chain")
{
    Run r;
    r.seq.queueLive(*r.song, 0, 0);
    CHECK(r.seq.mode() == PlayMode::Live);
    r.advance(3 * kPhrase);
    CHECK(r.noteAt(0, 0) == 48);
    CHECK(r.noteAt(0, kPhrase) == 48); // chain 0 again, not the next song row
    CHECK(r.noteAt(0, 2 * kPhrase) == 48);
    CHECK(r.noteOns(1, 0, 3 * kPhrase) == 0); // nothing queued on track 2: idle
    CHECK(r.seq.position(0).songRow == 0);
    CHECK(r.seq.position(0).queued == kLiveNone);
}

TEST_CASE("live: an idle track starts on the lead track's next phrase start")
{
    Run r;
    r.seq.queueLive(*r.song, 0, 0);
    r.advance(10000);
    r.seq.queueLive(*r.song, 1, 0);
    CHECK(r.seq.position(1).queued == 0);
    r.advance(2 * kPhrase);
    CHECK(r.noteOns(1, 0, kPhrase) == 0);
    CHECK(r.noteAt(1, kPhrase) == 72); // with track 1's phrase 00
    CHECK(r.seq.position(1).playing);
    CHECK(r.seq.position(1).queued == kLiveNone);
}

TEST_CASE("live: a playing track changes at the end of its chain, then loops the new one")
{
    Run r;
    r.seq.queueLive(*r.song, 0, 0);
    r.advance(10000);
    r.seq.queueLive(*r.song, 0, 1); // chain 2: phrases 0 and 1
    r.advance(4 * kPhrase);
    CHECK(r.noteAt(0, 6000) == 49); // chain 0 plays on
    CHECK(r.noteAt(0, kPhrase) == 48);      // chain 2, phrase 0
    CHECK(r.noteAt(0, 2 * kPhrase) == 72);  // chain 2, phrase 1
    CHECK(r.noteAt(0, 3 * kPhrase) == 48);  // chain 2 loops
    CHECK(r.seq.position(0).songRow == 1);

    // Queued during a two-phrase chain: waits for the chain's end, not the phrase's.
    r.seq.queueLive(*r.song, 0, 2);
    r.advance(2 * kPhrase);
    CHECK(r.noteAt(0, 4 * kPhrase) == 72); // still chain 2 (phrase 1)
    CHECK(r.noteAt(0, 5 * kPhrase) == 72); // now chain 1 (row 2)
    CHECK(r.seq.position(0).songRow == 2);
}

TEST_CASE("live: a change queued at the phrase happens at the end of the current phrase (decision 0043)")
{
    Run r;
    r.seq.queueLive(*r.song, 0, 1); // chain 2: two phrases
    r.advance(10000);
    // Asked during the first phrase of the two-phrase chain: row 2 (chain 1) at the phrase's end, not the chain's.
    r.seq.queueLive(*r.song, 0, 2, true);
    CHECK(r.seq.position(0).queuedAtPhrase);
    r.advance(kPhrase); // to just past the first phrase's end: the chain's end would be a phrase later
    CHECK(r.noteAt(0, kPhrase) == 72); // chain 1's phrase
    CHECK(r.seq.position(0).songRow == 2);
    CHECK(r.seq.position(0).queued == kLiveNone);
    CHECK_FALSE(r.seq.position(0).queuedAtPhrase);

    // A stop queued at the phrase ends the track there; asking at the chain's end is unchanged.
    Run s;
    s.seq.queueLive(*s.song, 0, 1);
    s.advance(10000);
    s.seq.queueLive(*s.song, 0, kLiveStop, true);
    s.advance(kPhrase);
    CHECK(s.noteOns(0, kPhrase, 2 * kPhrase) == 0); // stopped a phrase before the chain's end
    CHECK_FALSE(s.seq.position(0).playing);
}

TEST_CASE("live: a queued stop ends the track at its chain's end; a row queues every track")
{
    Run r;
    r.seq.queueLiveRow(*r.song, 0); // both tracks at once
    r.advance(10000);
    CHECK(r.noteAt(0, 0) == 48);
    CHECK(r.noteAt(1, 0) == 72);
    r.seq.queueLiveRow(*r.song, 1); // track 1: chain 2; track 2: empty -> stop
    CHECK(r.seq.position(1).queued == kLiveStop);
    r.advance(2 * kPhrase);
    CHECK(r.noteAt(0, kPhrase) == 48);
    CHECK(r.noteOns(1, kPhrase, 3 * kPhrase) == 0);
    bool released = false;
    for (const Abs& a : r.events) {
        released = released || (a.e.track == 1 && a.e.action == Action::NoteOff && a.frame == kPhrase);
    }
    CHECK(released); // its last note does not hang
    CHECK_FALSE(r.seq.position(1).playing);

    // Cancelling: queue, then take it back.
    r.seq.queueLive(*r.song, 0, 2);
    r.seq.queueLive(*r.song, 0, kLiveNone);
    r.advance(2 * kPhrase);
    CHECK(r.seq.position(0).songRow == 1);
    // A stop for an idle track means nothing.
    r.seq.queueLive(*r.song, 1, kLiveStop);
    CHECK(r.seq.position(1).queued == kLiveNone);
}

TEST_CASE("live: the engine starts live play from a command and sends MIDI clock for it")
{
    auto engine = std::make_unique<Engine>(kRate);
    Document doc{engine.get()};
    REQUIRE(doc.edit(setTempo(doc.song(), 120)));
    REQUIRE(doc.edit(setChainStep(doc.song(), 0, 0, ChainStep{0, 0})));
    REQUIRE(doc.edit(setSongCell(doc.song(), 3, 2, 0)));
    while (doc.pending() > 0) {
        doc.flush();
        engine->process(nullptr, 0);
    }
    engine->setClockOut(true);
    std::vector<float> buf(512);
    Command c{Command::Type::LiveQueue, 3.0f};
    c.track = 2;
    engine->post(c);
    for (int i = 0; i < 8; ++i) {
        engine->process(buf.data(), 256);
    }
    CHECK(engine->playMode() == PlayMode::Live);
    CHECK(engine->playPosition(2).playing);
    CHECK(engine->playPosition(2).songRow == 3);
    MidiOutEvent e;
    REQUIRE(engine->popMidiOut(e));
    CHECK(e.kind == MidiOutEvent::Kind::Start);
}

// --- Controls ----------------------------------------------------------------------

namespace {

struct Recorder : ui::Transport {
    std::vector<int> songs;
    std::vector<std::pair<int, int>> queued;
    std::vector<int> rows;
    int stops = 0;
    void playSong(int row) override { songs.push_back(row); }
    void playPhrase(int, int) override {}
    void stop() override { ++stops; }
    std::vector<bool> atPhrase;
    void queueLive(int track, int row, bool phrase) override
    {
        queued.emplace_back(track, row);
        atPhrase.push_back(phrase);
    }
    void queueLiveRow(int row) override { rows.push_back(row); }
};

struct Rig {
    Document doc;
    Recorder transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry};
    ui::AppShell shell;
    Rig()
    {
        REQUIRE(doc.edit(setSongCell(doc.song(), 0, 0, 0)));
        REQUIRE(doc.edit(setSongCell(doc.song(), 1, 0, 1)));
        shell.setScreen(ui::AppShell::Song);
    }
    void act(ui::ActionType type, ui::Direction dir = ui::Direction::Up)
    {
        ui::ActionList l;
        l.push({type, dir});
        shell.update(l, 0, ctx);
    }
};

} // namespace

TEST_CASE("live controls: L/R switch the Song screen to LIVE; START queues, again moves it to the phrase, again cancels")
{
    Rig r;
    r.act(ui::ActionType::PlayStop);
    CHECK(r.transport.songs == std::vector<int>{0}); // SONG mode: plays the song
    r.act(ui::ActionType::NextItem);
    REQUIRE(r.shell.songScreen().live());

    r.act(ui::ActionType::PlayStop); // stopped: queue row 00 on track 1
    REQUIRE(r.transport.queued.size() == 1);
    CHECK(r.transport.queued[0] == std::pair{0, 0});

    // Track 1 now plays row 00 live; START on that cell queues a stop, on another its chain.
    r.telemetry.mode = PlayMode::Live;
    r.telemetry.tracks[0].playing = true;
    r.telemetry.tracks[0].songRow = 0;
    r.act(ui::ActionType::PlayStop);
    CHECK(r.transport.queued.back() == std::pair{0, int{kLiveStop}});
    r.act(ui::ActionType::Move, ui::Direction::Down);
    r.act(ui::ActionType::PlayStop);
    CHECK(r.transport.queued.back() == std::pair{0, 1});
    CHECK_FALSE(r.transport.atPhrase.back());
    r.telemetry.tracks[0].queued = 1;
    r.act(ui::ActionType::PlayStop); // asked again: the same chain, at the next phrase (decision 0043)
    CHECK(r.transport.queued.back() == std::pair{0, 1});
    CHECK(r.transport.atPhrase.back());
    r.telemetry.tracks[0].queuedAtPhrase = true;
    r.act(ui::ActionType::PlayStop); // a third time: cancel
    CHECK(r.transport.queued.back() == std::pair{0, int{kLiveNone}});
    r.telemetry.tracks[0].queued = kLiveNone;
    r.telemetry.tracks[0].queuedAtPhrase = false;
    r.act(ui::ActionType::Move, ui::Direction::Right); // an empty cell: stop
    r.act(ui::ActionType::PlayStop);
    CHECK(r.transport.queued.back() == std::pair{1, int{kLiveStop}});
    CHECK(r.transport.stops == 0); // START never stops in LIVE mode

    r.act(ui::ActionType::PlayRow);
    CHECK(r.transport.rows == std::vector<int>{1});
    r.act(ui::ActionType::PlaySong); // SELECT + START: everything stops at once
    CHECK(r.transport.stops == 1);

    r.act(ui::ActionType::PrevItem);
    CHECK_FALSE(r.shell.songScreen().live());
}

TEST_CASE("live controls: B + START is its own action, and B's release is then not Back")
{
    ui::PadGrammar g;
    const auto bit = [](PadButton b) { return padBit(b); };
    g.update(bit(PadButton::B));
    const ui::ActionList l = g.update(static_cast<PadBits>(bit(PadButton::B) | bit(PadButton::Start)));
    REQUIRE(l.size() == 1);
    CHECK(l[0].type == ui::ActionType::PlayRow);
    const ui::ActionList up = g.update(0);
    CHECK(up.size() == 0);
}
