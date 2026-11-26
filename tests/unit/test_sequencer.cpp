#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/sequencer.hpp"
#include "tracker/engine/tick_clock.hpp"

#include <doctest.h>

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

using namespace tracker::engine;
using namespace tracker::engine::model;
using Action = StepEvent::NoteAction;

namespace {

constexpr int kRate = 48000;

// An event with its absolute sample position.
struct Abs {
    std::uint64_t frame;
    StepEvent e;
};

// Runs the sequencer for `frames` samples in blocks of `block`.
std::vector<Abs> run(Sequencer& seq, const Song& song, std::uint64_t frames, int block = 256)
{
    std::vector<Abs> out;
    std::array<StepEvent, 64> buf{};
    std::uint64_t pos = 0;
    while (pos < frames) {
        const int n = static_cast<int>(std::min<std::uint64_t>(static_cast<std::uint64_t>(block), frames - pos));
        const int count = seq.advance(song, n, buf);
        for (int i = 0; i < count; ++i) {
            out.push_back({pos + buf[static_cast<std::size_t>(i)].frame, buf[static_cast<std::size_t>(i)]});
        }
        pos += static_cast<std::uint64_t>(n);
    }
    return out;
}

std::vector<Abs> noteOns(const std::vector<Abs>& events, int track = -1)
{
    std::vector<Abs> r;
    for (const Abs& a : events) {
        if (a.e.action == Action::NoteOn && (track < 0 || a.e.track == track)) {
            r.push_back(a);
        }
    }
    return r;
}

PhraseStep note(std::uint8_t n, std::uint8_t inst = kEmpty)
{
    PhraseStep s;
    s.note = n;
    s.instrument = inst;
    return s;
}

// Song with one chain (00 -> phrase 00) in row 0 of `track`, phrase 00 = a note on every step.
std::unique_ptr<Song> everyStepSong(int track = 0, std::uint16_t tempo = 125)
{
    auto s = std::make_unique<Song>();
    s->project.tempo = tempo;
    s->rows[0].chain[static_cast<std::size_t>(track)] = 0x00;
    s->chains[0].steps[0].phrase = 0x00;
    for (int i = 0; i < kPhraseSteps; ++i) {
        s->phrases[0].steps[static_cast<std::size_t>(i)] = note(static_cast<std::uint8_t>(48 + i), 0x01);
    }
    return s;
}

} // namespace

TEST_CASE("tick clock: whole-sample ticks at 125 BPM, exact fractions at 128 BPM")
{
    TickClock c(kRate, 125);
    c.startTick();
    CHECK(c.samplesUntilTick() == 960); // 48000 * 60 / (125 * 24)

    TickClock f(kRate, 128); // 937.5 samples per tick
    std::uint64_t total = 0;
    for (int k = 0; k < 10000; ++k) {
        f.startTick();
        const auto len = f.samplesUntilTick();
        CHECK((len == 937 || len == 938));
        total += len;
        f.advance(len);
    }
    // No drift: tick 10000 starts exactly at floor(10000 * 937.5).
    CHECK(total == 9375000);
}

TEST_CASE("a phrase plays one note per step, 6 ticks apart, then loops")
{
    auto song = everyStepSong();
    Sequencer seq(kRate);
    seq.play(*song, 0);
    const auto ons = noteOns(run(seq, *song, 2 * 92160 + 1));

    REQUIRE(ons.size() == 33);
    for (int i = 0; i < 33; ++i) {
        CHECK(ons[static_cast<std::size_t>(i)].frame == static_cast<std::uint64_t>(i) * 5760); // 6 ticks x 960
        CHECK(ons[static_cast<std::size_t>(i)].e.note == 48 + i % 16);
        CHECK(ons[static_cast<std::size_t>(i)].e.instrument == 0x01);
    }
}

TEST_CASE("events are identical whatever the block size")
{
    auto song = everyStepSong(0, 128); // fractional tick length
    song->rows[0].chain[3] = 0x00;     // a second track
    auto record = [&](int block) {
        Sequencer seq(kRate);
        seq.play(*song, 0);
        std::vector<std::pair<std::uint64_t, int>> r;
        for (const Abs& a : run(seq, *song, 10 * kRate, block)) {
            r.emplace_back(a.frame, a.e.track * 1000 + a.e.note);
        }
        return r;
    };
    const auto a = record(64);
    CHECK(a.size() == 2 * 86); // 10 s at 128 BPM = 85.3 steps per track, starting at 0
    CHECK(record(997) == a);
    CHECK(record(4096) == a);
    CHECK(record(1) == a);
}

TEST_CASE("a chain plays its phrases in order and ends at the first empty step")
{
    auto song = std::make_unique<Song>();
    song->project.tempo = 125;
    song->rows[0].chain[0] = 0x05;
    song->chains[5].steps[0].phrase = 0x10;
    song->chains[5].steps[1].phrase = 0x11;
    // step 2 empty: the chain ends, row 1 is empty, so it loops to row 0
    song->phrases[0x10].steps[0] = note(30);
    song->phrases[0x11].steps[0] = note(31);

    Sequencer seq(kRate);
    seq.play(*song, 0);
    const auto ons = noteOns(run(seq, *song, 4 * 92160 + 1));
    REQUIRE(ons.size() == 5);
    const int expected[] = {30, 31, 30, 31, 30};
    for (std::size_t i = 0; i < 5; ++i) {
        CHECK(ons[i].e.note == expected[i]);
        CHECK(ons[i].frame == i * 92160);
    }
}

TEST_CASE("notes are transposed by the chain step and the project, and clamped")
{
    auto song = everyStepSong();
    song->chains[0].steps[0].transpose = 12;
    song->project.transpose = -1;
    song->phrases[0].steps[1].note = 115; // 115 + 11 -> clamped to 119
    Sequencer seq(kRate);
    seq.play(*song, 0);
    const auto ons = noteOns(run(seq, *song, 5761 + 1));
    REQUIRE(ons.size() == 2);
    CHECK(ons[0].e.note == 48 + 11);
    CHECK(ons[1].e.note == 119);
}

TEST_CASE("instrument persists, OFF releases, empty steps are silent, volume-only steps report")
{
    auto song = std::make_unique<Song>();
    song->project.tempo = 125;
    song->rows[0].chain[0] = 0x00;
    song->chains[0].steps[0].phrase = 0x00;
    auto& p = song->phrases[0].steps;
    p[0] = note(40, 0x03);
    p[1] = note(41); // no instrument: keeps 03
    p[2].note = kNoteOff;
    // p[3] empty
    p[4].volume = 0x40;
    p[4].flags = kStepHasVolume;

    Sequencer seq(kRate);
    seq.play(*song, 0);
    const auto ev = run(seq, *song, 5 * 5760);
    REQUIRE(ev.size() == 4);
    CHECK((ev[0].e.action == Action::NoteOn && ev[0].e.instrument == 0x03));
    CHECK((ev[1].e.action == Action::NoteOn && ev[1].e.instrument == 0x03 && ev[1].e.note == 41));
    CHECK((ev[2].e.action == Action::NoteOff && ev[2].frame == 2 * 5760));
    CHECK((ev[3].e.action == Action::None && ev[3].e.hasVolume && ev[3].e.volume == 0x40 && ev[3].frame == 4 * 5760));
}

TEST_CASE("an empty song row loops back to the top of the track's block")
{
    auto song = std::make_unique<Song>();
    song->project.tempo = 125;
    for (int c = 0; c < 6; ++c) {
        song->chains[static_cast<std::size_t>(c)].steps[0].phrase = static_cast<std::uint8_t>(c);
        song->phrases[static_cast<std::size_t>(c)].steps[0] = note(static_cast<std::uint8_t>(60 + c));
    }
    // Block A: rows 0-1. Gap at row 2. Block B: rows 4-6.
    song->rows[0].chain[0] = 0;
    song->rows[1].chain[0] = 1;
    song->rows[4].chain[0] = 3;
    song->rows[5].chain[0] = 4;
    song->rows[6].chain[0] = 5;

    Sequencer a(kRate);
    a.play(*song, 0);
    std::vector<int> notesA;
    for (const Abs& x : noteOns(run(a, *song, 4 * 92160 + 1))) {
        notesA.push_back(x.e.note);
    }
    CHECK(notesA == std::vector<int>{60, 61, 60, 61, 60});

    Sequencer b(kRate);
    b.play(*song, 5); // start mid-block: loops to the block's top (row 4), not to row 5
    std::vector<int> notesB;
    for (const Abs& x : noteOns(run(b, *song, 4 * 92160 + 1))) {
        notesB.push_back(x.e.note);
    }
    CHECK(notesB == std::vector<int>{64, 65, 63, 64, 65});
}

TEST_CASE("tracks walk independently")
{
    auto song = std::make_unique<Song>();
    song->project.tempo = 125;
    song->rows[0].chain[0] = 0x00; // one-phrase chain
    song->rows[0].chain[1] = 0x01; // two-phrase chain
    song->rows[1].chain[1] = 0x00;
    song->chains[0].steps[0].phrase = 0x00;
    song->chains[1].steps[0].phrase = 0x00;
    song->chains[1].steps[1].phrase = 0x00;
    song->phrases[0].steps[0] = note(50);

    Sequencer seq(kRate);
    seq.play(*song, 0);
    run(seq, *song, 92160 + 5760 + 1); // one phrase plus one step
    const TrackPosition t0 = seq.position(0);
    const TrackPosition t1 = seq.position(1);
    CHECK(t0.playing);
    CHECK(t0.songRow == 0);   // looped back to its only row
    CHECK(t0.chainStep == 0);
    CHECK(t0.phraseStep == 1);
    CHECK(t1.songRow == 0);   // still in its two-phrase chain
    CHECK(t1.chainStep == 1);
    CHECK(t1.phraseStep == 1);
    CHECK_FALSE(seq.position(2).playing); // nothing in its row
}

TEST_CASE("groove 00 sets step lengths and restarts with each phrase")
{
    auto song = everyStepSong();
    song->grooves[0].ticks = {};
    song->grooves[0].ticks[0] = 8;
    song->grooves[0].ticks[1] = 4;
    song->grooves[0].ticks[2] = 2; // three-step groove over a 16-step phrase
    Sequencer seq(kRate);
    seq.play(*song, 0);
    const auto ons = noteOns(run(seq, *song, 300000));
    // Phrase 1: steps take 8,4,2,8,4,2,... ticks; phrase 2 restarts at 8.
    const int pattern[] = {8, 4, 2};
    std::uint64_t expected = 0;
    for (int i = 0; i < 16; ++i) {
        CHECK(ons[static_cast<std::size_t>(i)].frame == expected);
        expected += static_cast<std::uint64_t>(pattern[i % 3]) * 960;
    }
    CHECK(ons[16].frame == expected); // phrase 2 starts...
    CHECK(ons[17].frame == expected + 8 * 960); // ...with the groove's first entry again
}

TEST_CASE("a tempo edit applies from the next tick")
{
    auto song = everyStepSong(0, 125);
    Sequencer seq(kRate);
    seq.play(*song, 0);
    auto first = noteOns(run(seq, *song, 5760 + 1));
    REQUIRE(first.size() == 2);
    song->project.tempo = 250; // twice as fast
    auto later = noteOns(run(seq, *song, 10000));
    // Step 1 began at 5760 with a 960-sample tick already running; from 6720 on
    // ticks are 480 samples. So step 2 starts at 6720 + 5 x 480 = 9120 (here: 9120 - 5761),
    // and step 3 one fast step (6 x 480) later.
    REQUIRE(later.size() >= 2);
    CHECK(later[0].frame == 9120 - 5761);
    CHECK(later[1].frame - later[0].frame == 6 * 480);
}

TEST_CASE("stop releases sounding notes; restarting releases before the new note")
{
    auto song = everyStepSong();
    Sequencer seq(kRate);
    seq.play(*song, 0);
    run(seq, *song, 100);
    seq.stop();
    const auto ev = run(seq, *song, 100000);
    REQUIRE(ev.size() == 1);
    CHECK((ev[0].e.action == Action::NoteOff && ev[0].frame == 0));
    CHECK_FALSE(seq.position(0).playing);

    seq.play(*song, 0);
    run(seq, *song, 100);
    seq.play(*song, 0); // restart while a note sounds
    const auto restart = run(seq, *song, 10);
    REQUIRE(restart.size() == 2);
    CHECK(restart[0].e.action == Action::NoteOff);
    CHECK(restart[1].e.action == Action::NoteOn);
}

TEST_CASE("at the densest timing the engine's event buffer never overflows")
{
    auto song = std::make_unique<Song>();
    song->project.tempo = kMaxTempo;
    song->grooves[0].ticks[0] = 1; // a step on every tick
    for (int t = 0; t < kTrackCount; ++t) {
        song->rows[0].chain[static_cast<std::size_t>(t)] = 0x00;
    }
    song->chains[0].steps[0].phrase = 0x00;
    for (auto& s : song->phrases[0].steps) {
        s = note(60);
        s.cmd = 0x01; // also carry a command
    }
    Sequencer seq(kRate);
    seq.play(*song, 0);
    std::array<StepEvent, Engine::kMaxEventsPerSubBlock> buf{};
    for (int i = 0; i < 2000; ++i) {
        seq.advance(*song, Engine::kSubBlock, buf);
    }
    CHECK(seq.droppedEvents() == 0);
}

TEST_CASE("engine: play and stop through commands, positions published, no allocation")
{
    auto engine = std::make_unique<Engine>(kRate);
    Document doc(engine.get());
    doc.edit(setTempo(doc.song(), 125));
    doc.edit(setSongCell(doc.song(), 0, 0, 0x00));
    doc.edit(setChainStep(doc.song(), 0, 0, ChainStep{0x00, 0}));
    doc.edit(setPhraseStep(doc.song(), 0, 0, note(48, 0x00)));
    std::vector<float> buffer(512 * 2);

    REQUIRE(engine->post({Command::Type::Play, 0.0f}));
    const auto before = tracker::engine::rt::allocationsInRealtime();
    {
        tracker::engine::rt::ScopedRealtime realtime;
        for (int i = 0; i < 30; ++i) { // 15360 frames = 2 steps and a bit
            engine->process(buffer.data(), 512);
        }
    }
    CHECK(tracker::engine::rt::allocationsInRealtime() == before);
    const TrackPosition p = engine->playPosition(0);
    CHECK(p.playing);
    CHECK(p.phraseStep == 2);
    CHECK(engine->eventsTotal() == 1); // the note on step 0

    REQUIRE(engine->post({Command::Type::Stop}));
    engine->process(buffer.data(), 512);
    CHECK_FALSE(engine->playPosition(0).playing);
    CHECK(engine->eventsTotal() == 2); // + the release
}

// --- M2.6: play modes -------------------------------------------------------------------

TEST_CASE("chain preview loops one chain on one track, with its transposes; modes are reported")
{
    auto s = std::make_unique<Song>();
    s->project.tempo = 125;
    s->rows[0].chain[0] = 0x00; // the song plays chain 00 on track 0
    s->chains[0].steps[0] = ChainStep{0x00, 0};
    s->chains[3].steps[0] = ChainStep{0x00, 0};
    s->chains[3].steps[1] = ChainStep{0x01, 12};
    s->phrases[0].steps[0] = note(48, 0x01);
    s->phrases[1].steps[0] = note(50, 0x01);

    Sequencer seq(kRate);
    CHECK(seq.mode() == PlayMode::Stopped);
    seq.playChain(*s, 5, 3);
    CHECK(seq.mode() == PlayMode::Chain);
    const auto ons = noteOns(run(seq, *s, 5760 * 16 * 6)); // six phrases = three passes of the chain
    REQUIRE(ons.size() == 6);
    for (std::size_t i = 0; i < ons.size(); ++i) {
        CHECK(ons[i].e.track == 5);
        CHECK(ons[i].e.note == (i % 2 == 0 ? 48 : 62));
    }
    CHECK(seq.position(5).chain == 3);
    CHECK_FALSE(seq.position(0).playing);

    seq.playPhrase(*s, 2, 1);
    CHECK(seq.mode() == PlayMode::Phrase);
    run(seq, *s, 100);
    CHECK(seq.position(2).chain == kEmpty);
    seq.play(*s, 0);
    CHECK(seq.mode() == PlayMode::Song);
    run(seq, *s, 100);
    CHECK(seq.position(0).chain == 0x00);
    seq.stop();
    CHECK(seq.mode() == PlayMode::Stopped);

    // A chain without a phrase on its first step plays nothing.
    seq.playChain(*s, 0, 7);
    CHECK(seq.mode() == PlayMode::Stopped);
}

TEST_CASE("a phrase plays its LENGTH, then the chain moves on; a preview loops at it (decision 0060)")
{
    auto song = std::make_unique<Song>();
    song->project.tempo = 125;
    song->rows[0].chain[0] = 0x05;
    song->chains[5].steps[0].phrase = 0x10;
    song->chains[5].steps[1].phrase = 0x11;
    for (int i = 0; i < kPhraseSteps; ++i) {
        song->phrases[0x10].steps[static_cast<std::size_t>(i)] = note(static_cast<std::uint8_t>(30 + i));
    }
    song->phrases[0x11].steps[0] = note(90);
    apply(*song, setPhraseLength(*song, 0x10, 6));
    REQUIRE(song->phraseSettings[0x10].steps() == 6);

    Sequencer seq(kRate);
    seq.play(*song, 0);
    const auto ons = noteOns(run(seq, *song, 6 * 5760 + 92160 + 1));
    REQUIRE(ons.size() == 8);
    for (int i = 0; i < 6; ++i) {
        CHECK(ons[static_cast<std::size_t>(i)].e.note == 30 + i);
        CHECK(ons[static_cast<std::size_t>(i)].frame == static_cast<std::uint64_t>(i) * 5760);
    }
    CHECK(ons[6].e.note == 90); // the next chain step right after step 5
    CHECK(ons[6].frame == 6u * 5760u);
    CHECK(ons[7].e.note == 30); // phrase 11 plays its 16, then the chain loops
    CHECK(ons[7].frame == 6u * 5760u + 92160u);

    Sequencer preview(kRate);
    preview.playPhrase(*song, 0, 0x10);
    const auto loop = noteOns(run(preview, *song, 7 * 5760 + 1));
    REQUIRE(loop.size() == 8);
    CHECK(loop[5].e.note == 35);
    CHECK(loop[6].e.note == 30); // back to the top after 6 steps
    CHECK(loop[6].frame == 6u * 5760u);
}

TEST_CASE("the phrase's CMD plays on every note without its own; a hop past a shorter phrase lands on its last step (decision 0060)")
{
    auto song = everyStepSong();
    song->phrases[0].steps[1].cmd = kCmdTremolo; // its own command wins
    song->phrases[0].steps[1].cmdValue = 0x33;
    song->phrases[0].steps[2] = PhraseStep{}; // an empty step plays nothing
    apply(*song, setPhraseCommand(*song, 0, kCmdVibrato, 0x24));
    Sequencer seq(kRate);
    seq.play(*song, 0);
    const auto ons = noteOns(run(seq, *song, 4 * 5760));
    REQUIRE(ons.size() == 3);
    CHECK(ons[0].e.cmd == kCmdVibrato);
    CHECK(ons[0].e.cmdValue == 0x24);
    CHECK(ons[1].e.cmd == kCmdTremolo);
    CHECK(ons[1].e.cmdValue == 0x33);
    CHECK(ons[2].frame == 3u * 5760u); // step 2 had no note
    CHECK(ons[2].e.cmd == kCmdVibrato);

    // ZB 0A hops into a 4-step phrase: it starts on its last step, 3.
    auto hop = std::make_unique<Song>();
    hop->project.tempo = 125;
    hop->rows[0].chain[0] = 0x00;
    hop->chains[0].steps[0].phrase = 0x00;
    hop->chains[0].steps[1].phrase = 0x01;
    hop->phrases[0].steps[0] = note(40);
    hop->phrases[0].steps[0].cmd = kCmdHop;
    hop->phrases[0].steps[0].cmdValue = 0x0A;
    for (int i = 0; i < 4; ++i) {
        hop->phrases[1].steps[static_cast<std::size_t>(i)] = note(static_cast<std::uint8_t>(60 + i));
    }
    apply(*hop, setPhraseLength(*hop, 1, 4));
    Sequencer h(kRate);
    h.play(*hop, 0);
    const auto hops = noteOns(run(h, *hop, 2 * 5760 + 1));
    REQUIRE(hops.size() == 3);
    CHECK(hops[1].e.note == 63); // phrase 01's last step...
    CHECK(hops[2].e.note == 40); // ...and it ends there: the chain starts again
}
