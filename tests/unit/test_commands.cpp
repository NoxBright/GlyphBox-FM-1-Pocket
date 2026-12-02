// M2.1: the CMD column — command table and what each command does, tick by tick.

#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/sample_voice.hpp"
#include "tracker/engine/sequencer.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/ui/command_text.hpp"

#include <doctest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <set>
#include <string>
#include <vector>

using namespace tracker::engine;
using namespace tracker::engine::model;
using Action = StepEvent::NoteAction;

namespace {

constexpr int kRate = 48000;
constexpr int kTick = 960; // samples per tick at 125 BPM: 48000 * 60 / (125 * 24)

struct Tick {
    int tick;
    StepEvent e;
};

PhraseStep step(int note, int cmd = kCmdNone, int value = 0)
{
    PhraseStep s;
    s.note = static_cast<std::uint8_t>(note);
    s.instrument = 0x00;
    s.cmd = static_cast<std::uint8_t>(cmd);
    s.cmdValue = static_cast<std::uint8_t>(value);
    return s;
}

// Track 0 plays phrase 00 (looping chain 00 in song row 0) at 125 BPM.
std::unique_ptr<Song> song()
{
    auto s = std::make_unique<Song>();
    s->project.tempo = 125;
    s->rows[0].chain[0] = 0x00;
    s->chains[0].steps[0].phrase = 0x00;
    return s;
}

void set(Song& s, int index, const PhraseStep& p) { s.phrases[0].steps[static_cast<std::size_t>(index)] = p; }

// Every event of the first `ticks` ticks, labelled with its tick.
std::vector<Tick> run(const Song& s, int ticks)
{
    Sequencer seq(kRate);
    seq.play(s, 0);
    std::vector<Tick> out;
    std::array<StepEvent, 64> buf{};
    for (int t = 0; t < ticks; ++t) {
        const int n = seq.advance(s, kTick, buf);
        for (int i = 0; i < n; ++i) {
            out.push_back({t, buf[static_cast<std::size_t>(i)]});
        }
    }
    return out;
}

// The pitch / level the voice has at each tick (events change them; ticks without one keep them).
std::vector<int> pitchPerTick(const std::vector<Tick>& events, int ticks)
{
    std::vector<int> p(static_cast<std::size_t>(ticks), 0);
    int current = 0;
    std::size_t k = 0;
    for (int t = 0; t < ticks; ++t) {
        while (k < events.size() && events[k].tick == t) {
            current = events[k++].e.pitch;
        }
        p[static_cast<std::size_t>(t)] = current;
    }
    return p;
}

std::vector<int> levelPerTick(const std::vector<Tick>& events, int ticks)
{
    std::vector<int> p(static_cast<std::size_t>(ticks), 0xFF);
    int current = 0xFF;
    std::size_t k = 0;
    for (int t = 0; t < ticks; ++t) {
        while (k < events.size() && events[k].tick == t) {
            current = events[k++].e.level;
        }
        p[static_cast<std::size_t>(t)] = current;
    }
    return p;
}

std::vector<int> ticksWith(const std::vector<Tick>& events, Action a)
{
    std::vector<int> r;
    for (const Tick& t : events) {
        if (t.e.action == a) {
            r.push_back(t.tick);
        }
    }
    return r;
}

using V = std::vector<int>;

} // namespace

TEST_CASE("command table: unique ids and codes, sorted by code, names fit the decode line")
{
    std::set<int> ids;
    std::set<std::string> codes;
    for (std::size_t i = 0; i < kCommands.size(); ++i) {
        const CommandInfo& c = kCommands[i];
        CHECK(c.id != kCmdNone);
        CHECK(ids.insert(c.id).second);
        CHECK(codes.insert(c.code).second);
        CHECK(c.name.size() <= 12);
        // The chooser's description (M5.D2): every command has one, and it fits the decode line after the code.
        CHECK_FALSE(tracker::ui::commandHelp(c.id).empty());
        CHECK(tracker::ui::commandHelp(c.id).size() <= 36);
        CHECK(commandInfo(c.id) == &c);
        CHECK(commandIndex(c.id) == static_cast<int>(i));
        if (i > 0) {
            CHECK(std::string(kCommands[i - 1].code) < std::string(c.code));
        }
    }
    CHECK(commandInfo(kCmdNone) == nullptr);
    CHECK(commandInfo(0x7F) == nullptr);
    CHECK(commandIndex(0x7F) == -1);
}

TEST_CASE("0A arpeggio cycles note, +x, +y each tick until the next note; 0A00 stops it")
{
    auto s = song();
    set(*s, 0, step(48, kCmdArpeggio, 0x37));
    set(*s, 2, step(50));
    const auto ev = run(*s, 18);
    CHECK(pitchPerTick(ev, 18) == V{0, 48, 112, 0, 48, 112, 0, 48, 112, 0, 48, 112, 0, 0, 0, 0, 0, 0});

    set(*s, 1, step(kNoteEmpty, kCmdArpeggio, 0x00));
    CHECK(pitchPerTick(run(*s, 12), 12) == V{0, 48, 112, 0, 48, 112, 0, 0, 0, 0, 0, 0});
}

TEST_CASE("0U / 0D slide during their step; the pitch stays there until the next note")
{
    auto s = song();
    set(*s, 0, step(48, kCmdSlideUp, 0x10)); // one semitone per tick
    set(*s, 2, step(48));
    CHECK(pitchPerTick(run(*s, 13), 13) == V{0, 16, 32, 48, 64, 80, 80, 80, 80, 80, 80, 80, 0});

    set(*s, 0, step(48, kCmdSlideDown, 0x08));
    CHECK(pitchPerTick(run(*s, 6), 6) == V{0, -8, -16, -24, -32, -40});
}

TEST_CASE("0G glides to the new note without retriggering")
{
    auto s = song();
    set(*s, 0, step(48));
    set(*s, 1, step(52, kCmdGlide, 0x20)); // 2 semitones per tick
    const auto ev = run(*s, 12);
    CHECK(ticksWith(ev, Action::NoteOn) == V{0, 6});
    for (const Tick& t : ev) {
        if (t.tick == 6) {
            CHECK(t.e.legato);
            CHECK(t.e.note == 52);
        }
    }
    CHECK(pitchPerTick(ev, 12) == V{0, 0, 0, 0, 0, 0, -64, -32, 0, 0, 0, 0});

    // Nothing sounding: an ordinary note.
    set(*s, 0, PhraseStep{});
    for (const Tick& t : run(*s, 12)) {
        CHECK_FALSE(t.e.legato);
    }
}

TEST_CASE("0V vibrato and 0T tremolo stay within their depth and keep going until the next note")
{
    auto s = song();
    set(*s, 0, step(48, kCmdVibrato, 0x44));
    set(*s, 0x0F, step(48));
    const auto p = pitchPerTick(run(*s, 92), 92);
    const int lo = *std::min_element(p.begin(), p.begin() + 89);
    const int hi = *std::max_element(p.begin(), p.begin() + 89);
    CHECK(lo < 0);
    CHECK(hi > 0);
    CHECK(hi <= 127 * 4 / 64);
    CHECK(lo >= -127 * 4 / 64);
    CHECK(p[90] == 0); // step F (tick 90) has a new note: vibrato over
    CHECK(p[91] == 0);

    set(*s, 0, step(48, kCmdTremolo, 0x4F));
    const auto l = levelPerTick(run(*s, 30), 30);
    CHECK(*std::max_element(l.begin(), l.end()) <= 0xFF);
    CHECK(*std::min_element(l.begin(), l.end()) <= 0xFF - 100);
}

TEST_CASE("0I / 0O fade the level during their step; a new note restores it")
{
    auto s = song();
    set(*s, 0, step(48, kCmdFadeOut, 0x20));
    set(*s, 1, step(kNoteEmpty, kCmdFadeIn, 0x10));
    set(*s, 2, step(48));
    CHECK(levelPerTick(run(*s, 13), 13) ==
          V{0xFF, 0xDF, 0xBF, 0x9F, 0x7F, 0x5F, 0x5F, 0x6F, 0x7F, 0x8F, 0x9F, 0xAF, 0xFF});
}

TEST_CASE("0I on a new note starts it silent and rises past its step to full (decision 0076)")
{
    auto s = song();
    set(*s, 0, step(48, kCmdFadeIn, 0x20));
    CHECK(levelPerTick(run(*s, 13), 13) ==
          V{0x00, 0x20, 0x40, 0x60, 0x80, 0xA0, 0xC0, 0xE0, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF});
    // a fade out on a later step stops the rise; a new note starts full again
    set(*s, 0, step(48, kCmdFadeIn, 0x08));
    set(*s, 1, step(kNoteEmpty, kCmdFadeOut, 0x10));
    set(*s, 2, step(48));
    CHECK(levelPerTick(run(*s, 13), 13) ==
          V{0x00, 0x08, 0x10, 0x18, 0x20, 0x28, 0x28, 0x18, 0x08, 0x00, 0x00, 0x00, 0xFF});
}

TEST_CASE("0Q delays the step; past the step's end it never plays")
{
    auto s = song();
    set(*s, 0, step(48, kCmdDelay, 0x03));
    CHECK(ticksWith(run(*s, 6), Action::NoteOn) == V{3});
    set(*s, 0, step(48, kCmdDelay, 0x06));
    CHECK(ticksWith(run(*s, 6), Action::NoteOn).empty());
}

TEST_CASE("0R retriggers every y ticks, x lowering the level each time")
{
    auto s = song();
    set(*s, 0, step(48, kCmdRetrigger, 0x42));
    const auto ev = run(*s, 6);
    CHECK(ticksWith(ev, Action::NoteOn) == V{0, 2, 4});
    CHECK(levelPerTick(ev, 6) == V{0xFF, 0xFF, 0xBF, 0xBF, 0x7F, 0x7F});
}

TEST_CASE("0R keeps the step's volume: a quiet note retriggers quietly")
{
    auto s = song();
    PhraseStep quiet = step(48, kCmdRetrigger, 0x02);
    quiet.volume = 0x20;
    quiet.flags = kStepHasVolume;
    set(*s, 0, quiet);
    const auto ev = run(*s, 6);
    int ons = 0;
    for (const Tick& t : ev) {
        if (t.e.action == Action::NoteOn) {
            ++ons;
            CHECK(t.e.hasVolume);
            CHECK(t.e.volume == 0x20);
        }
    }
    CHECK(ons == 3); // ticks 0, 2, 4

    // A volume change on a later step carries into that note's retriggers too.
    PhraseStep louder;
    louder.volume = 0x60;
    louder.flags = kStepHasVolume;
    louder.cmd = kCmdRetrigger;
    louder.cmdValue = 0x03;
    set(*s, 1, louder);
    for (const Tick& t : run(*s, 12)) {
        if (t.tick >= 6 && t.e.action == Action::NoteOn) {
            CHECK(t.e.volume == 0x60);
        }
    }

    // No volume column: retriggers stay at full volume, as before.
    set(*s, 0, step(48, kCmdRetrigger, 0x02));
    set(*s, 1, PhraseStep{});
    for (const Tick& t : run(*s, 6)) {
        if (t.e.action == Action::NoteOn) {
            CHECK_FALSE(t.e.hasVolume);
        }
    }
}

TEST_CASE("song play: a track an edit leaves with nothing to play releases its note")
{
    auto s = song();
    set(*s, 0, step(48)); // one long note: nothing else releases it
    Sequencer seq(kRate);
    seq.play(*s, 0);
    std::array<StepEvent, 64> buf{};
    std::vector<StepEvent> out;
    for (int t = 0; t < 200; ++t) {
        if (t == 10) {
            s->rows[0].chain[0] = kEmpty; // the song row is cleared while the note sounds
        }
        const int n = seq.advance(*s, kTick, buf);
        out.insert(out.end(), buf.begin(), buf.begin() + n);
    }
    REQUIRE_FALSE(out.empty());
    CHECK(out.front().action == Action::NoteOn);
    CHECK(out.back().action == Action::NoteOff); // at the chain's end, the track stops and lets go
    CHECK(std::count_if(out.begin(), out.end(), [](const StepEvent& e) { return e.action == Action::NoteOff; }) == 1);
}

TEST_CASE("0C cuts at tick y to level x; 0X kills the note at tick xx")
{
    auto s = song();
    set(*s, 0, step(48, kCmdCut, 0x02));
    CHECK(ticksWith(run(*s, 6), Action::NoteOff) == V{2});
    set(*s, 0, step(48, kCmdCut, 0x82));
    CHECK(levelPerTick(run(*s, 4), 4) == V{0xFF, 0xFF, 0x88, 0x88});
    set(*s, 0, step(48, kCmdKill, 0x01));
    CHECK(ticksWith(run(*s, 6), Action::NoteOff) == V{1});
}

TEST_CASE("0Y plays notes by chance, the same way on every run of the same project")
{
    auto s = song();
    for (int i = 0; i < kPhraseSteps; ++i) {
        set(*s, i, step(48, kCmdChance, 0x80));
    }
    const int ticks = 6 * 16 * 8; // 128 steps
    const auto a = ticksWith(run(*s, ticks), Action::NoteOn);
    CHECK(a.size() > 128 * 3 / 10);
    CHECK(a.size() < 128 * 7 / 10);
    CHECK(ticksWith(run(*s, ticks), Action::NoteOn) == a);
    s->project.randomSeed = 1234;
    CHECK(ticksWith(run(*s, ticks), Action::NoteOn) != a);

    for (int i = 0; i < kPhraseSteps; ++i) {
        set(*s, i, step(48, kCmdChance, 0xFF));
    }
    CHECK(ticksWith(run(*s, 96), Action::NoteOn).size() == 16);
    for (int i = 0; i < kPhraseSteps; ++i) {
        set(*s, i, step(48, kCmdChance, 0x00));
    }
    CHECK(ticksWith(run(*s, 96), Action::NoteOn).empty());
}

TEST_CASE("0S passes the sample start with the note")
{
    auto s = song();
    set(*s, 0, step(48, kCmdOffset, 0x80));
    const auto ev = run(*s, 1);
    REQUIRE(ev.size() == 1);
    CHECK(ev[0].e.sampleOffset == 0x80);
}

TEST_CASE("ZB hops to a step of the next phrase")
{
    auto s = song();
    for (int i = 0; i < kPhraseSteps; ++i) {
        set(*s, i, step(48 + i));
    }
    set(*s, 2, step(50, kCmdHop, 0x0C));
    const auto ev = run(*s, 6 * 8);
    std::vector<int> notes;
    for (const Tick& t : ev) {
        if (t.e.action == Action::NoteOn) {
            notes.push_back(t.e.note - 48);
        }
    }
    CHECK(notes == V{0, 1, 2, 12, 13, 14, 15, 0});
}

TEST_CASE("ZT changes the playback tempo; ZG switches the track's groove")
{
    auto s = song();
    set(*s, 0, step(48, kCmdTempo, 0x3C)); // 60 BPM: 2000 samples per tick
    set(*s, 1, step(48));
    Sequencer seq(kRate);
    seq.play(*s, 0);
    std::array<StepEvent, 64> buf{};
    std::vector<std::uint64_t> at;
    for (std::uint64_t pos = 0; pos < 48000; pos += 100) {
        const int n = seq.advance(*s, 100, buf);
        for (int i = 0; i < n; ++i) {
            if (buf[static_cast<std::size_t>(i)].action == Action::NoteOn) {
                at.push_back(pos + buf[static_cast<std::size_t>(i)].frame);
            }
        }
    }
    REQUIRE(at.size() >= 2);
    CHECK(at[1] == 960 + 5 * 2000); // tick 0 at 125 BPM, the rest of the step at 60
    CHECK(s->project.tempo == 125);  // the song is untouched

    auto g = song();
    g->grooves[1].ticks[0] = 3;
    set(*g, 0, step(48, kCmdGroove, 0x01));
    set(*g, 1, step(48));
    set(*g, 2, step(48));
    CHECK(ticksWith(run(*g, 12), Action::NoteOn) == V{0, 6, 9});
}

TEST_CASE("sample voice: pitch offset 0 is exact, +12 doubles the speed, setNote retunes, offset starts later")
{
    std::vector<float> pcm(1000);
    for (std::size_t i = 0; i < pcm.size(); ++i) {
        pcm[i] = static_cast<float>(i) / 1000.0f;
    }
    const auto data = makeSample(pcm, 1, 48000, "RAMP");
    SampleParams p;
    p.rootNote = 48;
    SampleVoice a;
    a.start(data.get(), p, 50, 1.0f, 48000);
    const double base = a.increment();
    a.setPitch(0.0);
    CHECK(a.increment() == base);
    a.setPitch(12.0);
    CHECK(a.increment() == doctest::Approx(base * 2.0));
    a.setPitch(0.0);
    a.setNote(62);
    CHECK(a.increment() == doctest::Approx(base * 2.0));

    SampleVoice b;
    b.start(data.get(), p, 48, 1.0f, 48000, 0x80);
    std::vector<float> out(2, 0.0f);
    b.render(out.data(), 1);
    CHECK(out[0] == doctest::Approx(0.5f).epsilon(0.01));
}

TEST_CASE("decode line text for each kind of command")
{
    using tracker::ui::commandCode;
    using tracker::ui::commandDetail;
    CHECK(commandCode(kCmdArpeggio) == "0A");
    CHECK(commandCode(kCmdTempo) == "ZT");
    CHECK(commandCode(0x7F) == "??");
    CHECK(commandDetail(kCmdArpeggio, 0x37) == "+3 +7");
    CHECK(commandDetail(kCmdArpeggio, 0x00) == "STOP");
    CHECK(commandDetail(kCmdSlideUp, 0x14) == "+1.25 ST/TICK");
    CHECK(commandDetail(kCmdCut, 0x03) == "OFF AT TICK 3");
    CHECK(commandDetail(kCmdCut, 0x83) == "TO 8/F AT TICK 3");
    CHECK(commandDetail(kCmdDelay, 0x02) == "2 TICKS LATE");
    CHECK(commandDetail(kCmdRetrigger, 0x23) == "EVERY 3, -2/16");
    CHECK(commandDetail(kCmdChance, 0x80) == "50%");
    CHECK(commandDetail(kCmdChance, 0xFF) == "ALWAYS");
    CHECK(commandDetail(kCmdOffset, 0x80) == "AT 50%");
    CHECK(commandDetail(kCmdTempo, 0x80) == "128 BPM");
    CHECK(commandDetail(kCmdTempo, 0x05) == "BELOW 20: NONE");
    CHECK(commandDetail(kCmdHop, 0x04) == "NEXT FROM STEP 4");
    for (const CommandInfo& c : kCommands) {
        for (int v = 0; v < 256; v += 17) {
            const std::string d = commandDetail(c.id, static_cast<std::uint8_t>(v));
            CHECK(!d.empty());
            CHECK(d.size() + c.name.size() + 10 <= 39); // fits the decode line after "CMD 0A37 "
        }
    }
}

TEST_CASE("engine: commands change the rendered sound, and a fade really gets quieter")
{
    auto make = [](int cmd, int value) {
        auto s = std::make_unique<Song>();
        for (const EditOp& op : starterProjectEdits(*s)) {
            apply(*s, op);
        }
        s->project.tempo = 125;
        s->rows[0].chain[0] = 0x00;
        s->chains[0].steps[0].phrase = 0x00;
        PhraseStep p = step(48, cmd, value);
        p.instrument = 0x04; // LEAD: a looping tone
        s->phrases[0].steps[0] = p;
        return s;
    };
    auto energy = [](const RenderResult& r, std::size_t from, std::size_t to) {
        double e = 0.0;
        for (std::size_t i = from * 2; i < to * 2; ++i) {
            e += static_cast<double>(r.stereo[i]) * r.stereo[i];
        }
        return e;
    };
    const auto plain = make(kCmdNone, 0);
    const SampleBank bank = kitSamplesFor(*plain, kRate);
    const RenderResult a = renderSong(*plain, bank, kRate, 5760);
    const RenderResult arp = renderSong(*make(kCmdArpeggio, 0x37), bank, kRate, 5760);
    const RenderResult fade = renderSong(*make(kCmdFadeOut, 0x30), bank, kRate, 5760);
    CHECK(a.peak > 0.05f);
    CHECK(std::memcmp(a.stereo.data(), arp.stereo.data(), a.stereo.size() * sizeof(float)) != 0);
    // Tick 0 is identical; by the last tick the fade has taken the level from FF to 0F.
    CHECK(energy(fade, 0, 900) == doctest::Approx(energy(a, 0, 900)));
    CHECK(energy(fade, 4900, 5760) < energy(a, 4900, 5760) * 0.05);
}

// --- M2.2: tables ---------------------------------------------------------------------

namespace {

void row(Song& s, int table, int index, int transpose, int cmd = kCmdNone, int value = 0, int volume = -1)
{
    TableStep& t = s.tables[static_cast<std::size_t>(table)].steps[static_cast<std::size_t>(index)];
    t.transpose = static_cast<std::int8_t>(transpose);
    t.cmd = static_cast<std::uint8_t>(cmd);
    t.cmdValue = static_cast<std::uint8_t>(value);
    if (volume >= 0) {
        t.volume = static_cast<std::uint8_t>(volume);
        t.flags = kStepHasVolume;
    }
}

} // namespace

TEST_CASE("0Z runs a table one row per tick: transpose joins the pitch, ZB loops it")
{
    auto s = song();
    row(*s, 3, 0, 0);
    row(*s, 3, 1, 12);
    row(*s, 3, 2, 7, kCmdHop, 0x00);
    set(*s, 0, step(48, kCmdTable, 0x03));
    set(*s, 2, step(48)); // a new note without 0Z ends the table
    const auto ev = run(*s, 14);
    CHECK(pitchPerTick(ev, 14) == V{0, 192, 112, 0, 192, 112, 0, 192, 112, 0, 192, 112, 0, 0});
}

TEST_CASE("without ZB a table plays all 16 rows and loops; table volume and FX go out with the events")
{
    auto s = song();
    for (int i = 0; i < kTableSteps; ++i) {
        row(*s, 0, i, i, kCmdNone, 0, 0x10 * i);
    }
    s->tables[0].steps[5].fxAddress = 0x01;
    s->tables[0].steps[5].fxValue = 0x40;
    set(*s, 0, step(48, kCmdTable, 0x00));
    const auto ev = run(*s, 18);
    const auto p = pitchPerTick(ev, 18);
    CHECK(p[15] == 15 * 16);
    CHECK(p[16] == 0);
    CHECK(p[17] == 16);
    int volumes = 0;
    for (const Tick& t : ev) {
        if (t.e.hasVolume) {
            CHECK(t.e.volume == ((t.tick % 16) * 0x10));
            ++volumes;
        }
        if (t.tick == 5) {
            CHECK(t.e.fxAddress == 0x01);
            CHECK(t.e.fxValue == 0x40);
        }
    }
    CHECK(volumes == 18);
}

TEST_CASE("table commands: slides and cuts act from the row; 0Z in a table switches tables")
{
    auto s = song();
    row(*s, 0, 0, 0, kCmdSlideUp, 0x10);
    row(*s, 0, 3, 0, kCmdCut, 0x00);
    set(*s, 0, step(48, kCmdTable, 0x00));
    const auto ev = run(*s, 6);
    CHECK(ticksWith(ev, Action::NoteOff) == V{3});
    CHECK(pitchPerTick(ev, 3) == V{0, 16, 32});

    auto w = song();
    row(*w, 0, 1, 0, kCmdTable, 0x01);
    row(*w, 1, 0, 5);
    row(*w, 1, 1, 9, kCmdHop, 0x00);
    set(*w, 0, step(48, kCmdTable, 0x00));
    CHECK(pitchPerTick(run(*w, 6), 6) == V{0, 0, 80, 144, 80, 144});
}

TEST_CASE("table preview plays one note with the table and reports the row")
{
    auto s = song();
    row(*s, 2, 0, 0);
    row(*s, 2, 1, 3, kCmdHop, 0x00);
    Sequencer seq(kRate);
    seq.playTable(*s, 4, 0x01, 60, 2);
    std::array<StepEvent, 64> buf{};
    std::vector<int> pitches;
    int noteOns = 0;
    for (int t = 0; t < 40; ++t) {
        const int n = seq.advance(*s, kTick, buf);
        for (int i = 0; i < n; ++i) {
            const StepEvent& e = buf[static_cast<std::size_t>(i)];
            CHECK(e.track == 4);
            if (e.action == Action::NoteOn) {
                ++noteOns;
                CHECK(e.note == 60);
                CHECK(e.instrument == 0x01);
            }
        }
        const TrackPosition p = seq.position(4);
        CHECK(p.playing);
        CHECK(p.table == 2);
        CHECK(p.tableRow == t % 2);
        CHECK(p.phrase == kEmpty);
    }
    CHECK(noteOns == 1);
    CHECK_FALSE(seq.position(0).playing);
}

TEST_CASE("an instrument table starts with every note; 0Z replaces it, 0Z with no such table skips it (decision 0042)")
{
    // Instrument 00 names table 03 (+0, +12, +7, looping). Step 0 is a plain note: the table runs.
    // Step 1 (tick 6) starts table 04 (+5) with 0Z instead; step 2 (tick 12) plays no table (0Z FF).
    // Step 3 (tick 18) is a plain note again: the instrument's table restarts from row 0.
    auto s = song();
    s->instruments[0].params[static_cast<std::size_t>(instrument_param::kTable)] = 0x04; // table 03
    row(*s, 3, 0, 0);
    row(*s, 3, 1, 12);
    row(*s, 3, 2, 7, kCmdHop, 0x00);
    row(*s, 4, 0, 5, kCmdHop, 0x00);
    set(*s, 0, step(48));
    set(*s, 1, step(48, kCmdTable, 0x04));
    set(*s, 2, step(48, kCmdTable, 0xFF));
    set(*s, 3, step(48));
    const auto ev = run(*s, 21);
    CHECK(pitchPerTick(ev, 21) == V{0, 192, 112, 0, 192, 112,   // instrument table 03
                                    80, 80, 80, 80, 80, 80,     // 0Z 04
                                    0, 0, 0, 0, 0, 0,           // 0Z FF: none
                                    0, 192, 112});              // table 03 again, from row 0

    // No table named (byte 00): nothing changes from before.
    auto plain = song();
    set(*plain, 0, step(48));
    CHECK(pitchPerTick(run(*plain, 6), 6) == V{0, 0, 0, 0, 0, 0});
    CHECK(instrumentTable(plain->instruments[0]) == -1);
}

TEST_CASE("a table's RATE holds each row for that many ticks; its volume and FX go out once per row (decision 0044)")
{
    auto s = song();
    row(*s, 3, 0, 0, kCmdNone, 0, 0x40);
    row(*s, 3, 1, 12, kCmdNone, 0, 0x80);
    row(*s, 3, 2, 7, kCmdHop, 0x00);
    s->tables[3].steps[0].rate = 2; // 3 ticks per row
    set(*s, 0, step(48, kCmdTable, 0x03));
    const auto ev = run(*s, 12);
    CHECK(pitchPerTick(ev, 12) == V{0, 0, 0, 192, 192, 192, 112, 112, 112, 0, 0, 0});
    int volumes = 0;
    for (const Tick& t : ev) {
        volumes += t.e.hasVolume ? 1 : 0;
    }
    CHECK(volumes == 3); // rows 0, 1 and 0 again: once each, not every tick
    CHECK(tableTicksPerRow(s->tables[3]) == 3);
    CHECK(tableTicksPerRow(s->tables[0]) == 1); // the default: every tick, as before
}

TEST_CASE("a 0Z with no such table, inside a table, leaves the running table alone (review fix)")
{
    auto s = song();
    row(*s, 3, 0, 0);
    row(*s, 3, 1, 12, kCmdTable, 0xFF); // table FF does not exist
    row(*s, 3, 2, 7, kCmdHop, 0x00);
    set(*s, 0, step(48, kCmdTable, 0x03));
    const auto ev = run(*s, 9);
    // Before the fix the bad 0Z threw the table to its last row, so row 2 (+7) never played.
    CHECK(pitchPerTick(ev, 9) == V{0, 192, 112, 0, 192, 112, 0, 192, 112});
}
