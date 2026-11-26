// M4.3: the MIDI out instrument (decision 0035).

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/synth/midi_params.hpp"

#include "midi_sync.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr int kRate = 48000;
constexpr int kBlock = 256;
constexpr std::uint64_t kStep = 6000; // 120 BPM: a tick is 1000 frames, a step 6 ticks

struct Msg {
    std::uint64_t frame;
    std::vector<std::uint8_t> bytes;
};

struct Rig {
    std::unique_ptr<Engine> engine = std::make_unique<Engine>(kRate);
    Document doc{engine.get()};
    std::vector<float> buf = std::vector<float>(kBlock * 2);
    float loudest = 0.0f;

    // Instrument 00 is MIDI on channel 2 with program 5; chain 00 = phrase 00 on track 1's song row 0.
    Rig()
    {
        edit(setTempo(doc.song(), 120));
        Instrument inst;
        inst.type = InstrumentType::MidiOut;
        MidiParams p;
        p.channel = 1;
        p.program = 6; // program 5
        writeMidiParams(inst, p);
        for (const EditOp& op : setInstrument(doc.song(), 0, inst)) {
            edit(op);
        }
        edit(setChainStep(doc.song(), 0, 0, ChainStep{0, 0}));
        edit(setSongCell(doc.song(), 0, 0, 0));
        engine->setMidiNotesOut(true);
    }
    void edit(const EditOp& op)
    {
        REQUIRE(doc.edit(op));
        while (doc.pending() > 0) {
            doc.flush();
            engine->process(nullptr, 0);
        }
    }
    void step(int index, std::uint8_t note, std::uint8_t cmd = kCmdNone, std::uint8_t value = 0, int volume = -1)
    {
        PhraseStep s;
        s.note = note;
        s.instrument = note < kNoteCount ? std::uint8_t{0} : kEmpty;
        s.cmd = cmd;
        s.cmdValue = value;
        if (volume >= 0) {
            s.volume = static_cast<std::uint8_t>(volume);
            s.flags = kStepHasVolume;
        }
        edit(setPhraseStep(doc.song(), 0, index, s));
    }
    void blocks(int n)
    {
        for (int i = 0; i < n; ++i) {
            engine->process(buf.data(), kBlock);
            for (float v : buf) {
                loudest = std::max(loudest, std::abs(v));
            }
        }
    }
    // Plays the song for `frames` (whole blocks), then stops. Returns the play's first frame.
    std::uint64_t play(std::uint64_t frames)
    {
        engine->post({Command::Type::Play, 0.0f});
        const std::uint64_t start = engine->framesOut();
        blocks(static_cast<int>(frames / kBlock));
        engine->post({Command::Type::Stop});
        blocks(1);
        return start;
    }
    std::vector<Msg> messages()
    {
        std::vector<Msg> out;
        MidiOutEvent e;
        while (engine->popMidiOut(e)) {
            if (e.kind == MidiOutEvent::Kind::Message) {
                out.push_back({e.frame, std::vector<std::uint8_t>(e.bytes.begin(), e.bytes.begin() + e.size)});
            }
        }
        return out;
    }
};

using B = std::vector<std::uint8_t>;

} // namespace

TEST_CASE("MIDI params: notes, velocities and pitch offsets as MIDI values")
{
    CHECK(midiNote(48) == 60); // C-4 is middle C
    CHECK(midiNote(0) == 12);
    CHECK(midiNote(119) == 127);
    const MidiParams d;
    CHECK(midiVelocity(false, 0, d) == 100);
    CHECK(midiVelocity(true, 0xFF, d) == 127);
    CHECK(midiVelocity(true, 0x80, d) == 64);
    CHECK(midiVelocity(true, 0x00, d) == 1); // velocity 0 would be a note off
    CHECK(midiLevel(0xFF, 0xFF) == 127);
    CHECK(midiLevel(0xFF, 0x00) == 0);

    // No bend range: whole semitones, rounded; a small vibrato changes nothing.
    CHECK(midiPitch(48, 7 * 16, 0) == MidiPitch{67, 0x2000});
    CHECK(midiPitch(48, 7, 0) == MidiPitch{60, 0x2000});
    CHECK(midiPitch(48, 8, 0) == MidiPitch{61, 0x2000});
    CHECK(midiPitch(48, -8, 0) == MidiPitch{59, 0x2000});
    // Within the range the bend carries it all; beyond, the note moves and the bend takes the rest.
    CHECK(midiPitch(48, 16, 2) == MidiPitch{60, 0x2000 + 0x1000});
    CHECK(midiPitch(48, -32, 2) == MidiPitch{60, 0});
    CHECK(midiPitch(48, 2 * 16, 2) == MidiPitch{60, 0x3FFF}); // the top of the range, clamped to 14 bits
    CHECK(midiPitch(48, 7 * 16 + 4, 2) == MidiPitch{67, 0x2000 + 0x0400});

    // A region written by hand or by a newer version is read into range.
    Instrument inst;
    inst.type = InstrumentType::MidiOut;
    inst.params[midi_param::kChannel] = 0x1F;
    inst.params[midi_param::kBendRange] = 0x99;
    const MidiParams p = readMidiParams(inst);
    CHECK(p.channel == 0x0F);
    CHECK(p.velocity == 1);
    CHECK(p.bendRange == midi_param::kMaxBendRange);
    CHECK(midiRegionEmpty(Instrument{}));
}

TEST_CASE("MIDI out: notes, program, offs and CC at their steps' frames; nothing sounds")
{
    Rig r;
    r.step(0, 48, kCmdNone, 0, 0x80); // C-4, volume 80
    r.step(2, kNoteOff);
    r.step(4, 52, kCmdMidiCc, 0x40); // E-4, 0M40
    const std::uint64_t p = r.play(6 * kStep);
    const auto m = r.messages();
    REQUIRE(m.size() == 6);
    CHECK(m[0].frame == p);
    CHECK(m[0].bytes == B{0xC1, 5}); // program 5 on channel 2, before the first note
    CHECK(m[1].frame == p);
    CHECK(m[1].bytes == B{0x91, 60, 64}); // volume 80: velocity 40h
    CHECK(m[2].frame == p + 2 * kStep);
    CHECK(m[2].bytes == B{0x81, 60, 0x40});
    CHECK(m[3].frame == p + 4 * kStep);
    CHECK(m[3].bytes == B{0xB1, 1, 0x40}); // 0M: the instrument's CC (01) set to 40
    CHECK(m[4].bytes == B{0x91, 64, 100}); // no volume: the instrument's velocity; program not resent
    CHECK(m[5].bytes == B{0x81, 64, 0x40}); // Stop ends it
    CHECK(m[5].frame == p + 6 * kStep / kBlock * kBlock); // at the Stop, after the whole blocks played
    CHECK(r.loudest == 0.0f);
}

TEST_CASE("MIDI out: one track's note-off never cuts the same note another track still holds (M5.D4)")
{
    // Track 1 holds C-4; track 2 plays C-4 on the same channel and releases it at step 2.
    // Before the fix that release sent the note-off and the synth stopped track 1's note too.
    Rig r;
    r.step(0, 48);
    r.edit(setChainStep(r.doc.song(), 1, 0, ChainStep{1, 0}));
    r.edit(setSongCell(r.doc.song(), 0, 1, 1));
    PhraseStep on;
    on.note = 48;
    on.instrument = 0;
    PhraseStep off;
    off.note = kNoteOff;
    r.edit(setPhraseStep(r.doc.song(), 1, 0, on));
    r.edit(setPhraseStep(r.doc.song(), 1, 2, off));
    const std::uint64_t p = r.play(6 * kStep);
    int ons = 0;
    std::vector<std::uint64_t> offs;
    for (const Msg& m : r.messages()) {
        if (m.bytes[0] == 0x91 && m.bytes[1] == 60) {
            ++ons;
        }
        if (m.bytes[0] == 0x81 && m.bytes[1] == 60) {
            offs.push_back(m.frame);
        }
    }
    CHECK(ons == 2);
    REQUIRE(offs.size() == 1); // only when the last holder lets go: at the Stop
    CHECK(offs[0] == p + 6 * kStep / kBlock * kBlock);
}

TEST_CASE("MIDI out: ZP changes the track's program mid-phrase, after the old note's release (decision 0047)")
{
    Rig r;
    r.step(0, 48);                      // C-4: the instrument's program 5
    r.step(2, 52, kCmdProgram, 0x0A);   // E-4 with ZP 0A
    r.step(4, 55);                      // G-4: program 10 stays, nothing resent
    r.step(5, kNoteEmpty, kCmdProgram, 0x0B); // ZP alone: sent at once
    const std::uint64_t p = r.play(6 * kStep);
    const auto m = r.messages();
    std::vector<B> at2;
    for (const Msg& x : m) {
        if (x.frame == p + 2 * kStep) {
            at2.push_back(x.bytes);
        }
    }
    REQUIRE(at2.size() == 3);
    CHECK(at2[0] == B{0x81, 60, 0x40}); // the old note ends first
    CHECK(at2[1] == B{0xC1, 0x0A});     // then the program
    CHECK(at2[2] == B{0x91, 64, 100});  // then the new note
    int programs = 0;
    bool sentAlone = false;
    for (const Msg& x : m) {
        if (x.bytes[0] == 0xC1) {
            ++programs;
            sentAlone = sentAlone || (x.frame == p + 5 * kStep && x.bytes[1] == 0x0B);
        }
    }
    CHECK(programs == 3); // 5 at the start, 0A at step 2, 0B at step 5: none at step 4
    CHECK(sentAlone);
}

TEST_CASE("MIDI out: an arpeggio plays new notes, each starting before the last one ends")
{
    Rig r;
    r.step(0, 48, kCmdArpeggio, 0x37);
    const std::uint64_t p = r.play(4000);
    const auto m = r.messages();
    std::vector<Msg> notes;
    for (const Msg& x : m) {
        if ((x.bytes[0] & 0xF0) == 0x90 || (x.bytes[0] & 0xF0) == 0x80) {
            notes.push_back(x);
        }
    }
    REQUIRE(notes.size() >= 7);
    CHECK(notes[0].bytes == B{0x91, 60, 100});
    CHECK(notes[1].frame == p + 1000);
    CHECK(notes[1].bytes == B{0x91, 63, 100}); // +3 on ...
    CHECK(notes[2].bytes == B{0x81, 60, 0x40}); // ... then the old note off
    CHECK(notes[3].frame == p + 2000);
    CHECK(notes[3].bytes == B{0x91, 67, 100});
    CHECK(notes[4].bytes == B{0x81, 63, 0x40});
    CHECK(notes[5].bytes == B{0x91, 60, 100});
    CHECK(notes[6].bytes == B{0x81, 67, 0x40});
}

TEST_CASE("MIDI out: with a bend range, slides bend; the volume CC follows fades")
{
    Rig r;
    Instrument inst = r.doc.song().instruments[0];
    MidiParams p = readMidiParams(inst);
    p.bendRange = 2;
    p.volumeCc = 0x0B;
    writeMidiParams(inst, p);
    for (const EditOp& op : setInstrument(r.doc.song(), 0, inst)) {
        r.edit(op);
    }
    r.step(0, 48, kCmdSlideUp, 0x04); // a quarter semitone per tick
    r.step(1, kNoteEmpty, kCmdFadeOut, 0x20);
    r.play(2 * kStep);
    const auto m = r.messages();
    std::vector<int> bends;
    std::vector<int> levels;
    int noteOns = 0;
    for (const Msg& x : m) {
        const int kind = x.bytes[0] & 0xF0;
        if (kind == 0xE0) {
            bends.push_back(x.bytes[1] | (x.bytes[2] << 7));
        } else if (kind == 0xB0 && x.bytes[1] == 0x0B) {
            levels.push_back(x.bytes[2]);
        } else if (kind == 0x90) {
            ++noteOns;
        }
    }
    CHECK(noteOns == 1); // the slide never retriggers within the range
    REQUIRE(bends.size() >= 6);
    CHECK(bends[0] == 0x2000);
    for (std::size_t i = 1; i < 6; ++i) {
        CHECK(bends[i] == 0x2000 + static_cast<int>(i) * 4 * 0x2000 / (2 * 16)); // +1/4 semitone of a 2-semitone range per tick
    }
    REQUIRE(levels.size() >= 3);
    CHECK(levels.front() == 127);
    CHECK(std::is_sorted(levels.rbegin(), levels.rend())); // falling
    CHECK(levels.back() < 127);
}

TEST_CASE("MIDI out: a new play ends hanging notes and sends the program again; off means nothing queued")
{
    Rig r;
    r.step(0, 48);
    r.engine->post({Command::Type::Play, 0.0f});
    r.blocks(10);
    r.engine->post({Command::Type::Play, 0.0f}); // play again while the note sounds
    r.blocks(10);
    const auto m = r.messages();
    REQUIRE(m.size() == 5);
    CHECK(m[0].bytes == B{0xC1, 5});
    CHECK(m[1].bytes == B{0x91, 60, 100});
    CHECK(m[2].bytes == B{0x81, 60, 0x40});
    CHECK(m[3].bytes == B{0xC1, 5}); // every play sends the same MIDI
    CHECK(m[4].bytes == B{0x91, 60, 100});

    r.engine->post({Command::Type::Stop});
    r.blocks(1);
    r.messages();
    r.engine->setMidiNotesOut(false);
    r.play(2 * kStep);
    CHECK(r.messages().empty());
}

TEST_CASE("MIDI out: a note lands on the clock tick of its step")
{
    Rig r;
    r.engine->setClockOut(true);
    r.step(1, 48);
    r.engine->post({Command::Type::Play, 0.0f});
    r.blocks(40);
    std::vector<std::uint64_t> ticks;
    std::uint64_t noteOn = 0;
    MidiOutEvent e;
    while (r.engine->popMidiOut(e)) {
        if (e.kind == MidiOutEvent::Kind::Tick) {
            ticks.push_back(e.frame);
        } else if (e.kind == MidiOutEvent::Kind::Message && (e.bytes[0] & 0xF0) == 0x90) {
            noteOn = e.frame;
        }
    }
    REQUIRE(ticks.size() > 6);
    CHECK(noteOn == ticks[6]); // step 1 starts on tick 6
}

TEST_CASE("the MIDI out queue keeps taking events when some always wait to be sent")
{
    // A large buffer or offset: each round, new events arrive while the last
    // few are not due yet. The queue must drop what was sent, not fill up.
    app::MidiOutQueue q;
    std::uint64_t frame = 0;
    std::uint64_t refused = 0;
    std::size_t mostStored = 0;
    for (int round = 0; round < 20000; ++round) {
        for (int i = 0; i < 4; ++i) {
            MidiOutEvent e;
            e.frame = frame++;
            refused += q.push(e) ? 0 : 1;
        }
        q.sortWaiting();
        while (q.waiting() > 8) { // eight stay behind, every round
            q.pop();
        }
        mostStored = std::max(mostStored, q.stored());
    }
    CHECK(refused == 0);
    CHECK(mostStored <= app::MidiOutQueue::kCompactAt + 12);
    CHECK(q.front().frame == frame - 8);

    // No audio clock to send by: it keeps only so many.
    app::MidiOutQueue full;
    int kept = 0;
    for (std::size_t i = 0; i < app::MidiOutQueue::kMaxWaiting + 100; ++i) {
        kept += full.push(MidiOutEvent{}) ? 1 : 0;
    }
    CHECK(kept == static_cast<int>(app::MidiOutQueue::kMaxWaiting));

    // Events at one frame keep their order (note off before note on).
    app::MidiOutQueue order;
    MidiOutEvent late;
    late.frame = 10;
    MidiOutEvent off;
    off.frame = 5;
    off.size = 1;
    MidiOutEvent on = off;
    on.size = 2;
    order.push(late);
    order.push(off);
    order.push(on);
    order.sortWaiting();
    CHECK(order.front().size == 1);
    order.pop();
    CHECK(order.front().size == 2);
    order.pop();
    CHECK(order.front().frame == 10);
}

TEST_CASE("audio clock: clear() forgets the stopped device until the next one publishes")
{
    app::AudioClock clock;
    std::uint64_t frame = 0;
    std::uint64_t ns = 0;
    CHECK_FALSE(clock.read(frame, ns));
    clock.publish(4800, 1'000'000);
    REQUIRE(clock.read(frame, ns));
    CHECK(frame == 4800);
    clock.clear();
    CHECK_FALSE(clock.read(frame, ns)); // a failed reopen: nothing is timed against the old device
    clock.publish(0, 2'000'000);
    REQUIRE(clock.read(frame, ns));
    CHECK(ns == 2'000'000);
}

TEST_CASE("MIDI out: 0G onto a note of another, non-MIDI instrument ends the MIDI note there")
{
    Rig r;
    Instrument pulse = makeChipInstrument(InstrumentType::Pulse, "PULSE");
    for (const EditOp& op : setInstrument(r.doc.song(), 1, pulse)) {
        r.edit(op);
    }
    r.step(0, 48); // C-4 on the MIDI instrument
    PhraseStep glide;
    glide.note = 52;
    glide.instrument = 1;
    glide.cmd = kCmdGlide;
    glide.cmdValue = 0x10;
    r.edit(setPhraseStep(r.doc.song(), 0, 2, glide));
    const std::uint64_t p = r.play(4 * kStep);
    bool offAtGlide = false;
    for (const Msg& m : r.messages()) {
        if (m.bytes == B{0x81, 60, 0x40} && m.frame == p + 2 * kStep) {
            offAtGlide = true;
        }
    }
    CHECK(offAtGlide); // not left ringing under the pulse until Stop
}
