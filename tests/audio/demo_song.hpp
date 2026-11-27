#pragma once

// The golden-audio fixture (M1.8): a short song on the starter kit, built from
// edit ops. Five tracks: kick, snare, hats with accents, a transposed bass
// line with note-offs, and a lead melody. Changing it changes the reference
// WAV (tests/audio/demo.wav): regenerate and listen before accepting.

#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/synth/ceph_params.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/shark_params.hpp"

#include <memory>

namespace tracker::test {

inline std::unique_ptr<engine::model::Song> demoSong()
{
    using namespace engine::model;
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    for (const EditOp& op : engine::starterProjectEdits(*s)) {
        put(op);
    }
    auto note = [](int n, int inst, int vol = -1) {
        PhraseStep p;
        p.note = static_cast<std::uint8_t>(n);
        p.instrument = static_cast<std::uint8_t>(inst);
        if (vol >= 0) {
            p.volume = static_cast<std::uint8_t>(vol);
            p.flags = kStepHasVolume;
        }
        return p;
    };
    PhraseStep off;
    off.note = kNoteOff;

    // Phrase 00 kick, 01 snare, 02 hats, 03 bass, 04 lead.
    for (int step = 0; step < 16; step += 4) {
        put(setPhraseStep(*s, 0, step, note(48, 0)));
    }
    put(setPhraseStep(*s, 0, 14, note(48, 0, 0x80)));
    put(setPhraseStep(*s, 1, 4, note(48, 1)));
    put(setPhraseStep(*s, 1, 12, note(48, 1)));
    for (int step = 0; step < 16; step += 2) {
        put(setPhraseStep(*s, 2, step, note(48, 2, step % 4 == 0 ? 0xC0 : 0x50)));
    }
    // -1 = empty step, -2 = OFF.
    const int bass[16] = {36, -1, 36, -2, -1, -1, 39, -1, 43, -2, 36, -1, 34, -1, 36, -2};
    const int lead[16] = {60, -1, -1, 63, -1, 67, -1, -1, 65, -1, 63, -1, 62, -2, -1, -1};
    for (int step = 0; step < 16; ++step) {
        if (bass[step] >= 0) {
            put(setPhraseStep(*s, 3, step, note(bass[step], 3)));
        } else if (bass[step] == -2) {
            put(setPhraseStep(*s, 3, step, off));
        }
        if (lead[step] >= 0) {
            put(setPhraseStep(*s, 4, step, note(lead[step], 4, 0x90)));
        } else if (lead[step] == -2) {
            put(setPhraseStep(*s, 4, step, off));
        }
    }

    // Chains: one phrase each, except the bass, which repeats a fourth up.
    for (int c = 0; c < 5; ++c) {
        put(setChainStep(*s, c, 0, ChainStep{static_cast<std::uint8_t>(c), 0}));
    }
    put(setChainStep(*s, 3, 1, ChainStep{3, 5}));
    for (int t = 0; t < 5; ++t) {
        put(setSongCell(*s, 0, t, static_cast<std::uint8_t>(t)));
    }
    put(setTempo(*s, 132));
    return s;
}

// The M2 fixture: the same kit with the M2 features (commands, a table, a
// swing groove). Reference: tests/audio/m2_demo.wav.
inline std::unique_ptr<engine::model::Song> m2DemoSong()
{
    using namespace engine::model;
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    for (const EditOp& op : engine::starterProjectEdits(*s)) {
        put(op);
    }
    auto step = [](int n, int inst, int cmd = kCmdNone, int value = 0, int vol = -1) {
        PhraseStep p;
        p.note = static_cast<std::uint8_t>(n);
        p.instrument = static_cast<std::uint8_t>(inst);
        p.cmd = static_cast<std::uint8_t>(cmd);
        p.cmdValue = static_cast<std::uint8_t>(value);
        if (vol >= 0) {
            p.volume = static_cast<std::uint8_t>(vol);
            p.flags = kStepHasVolume;
        }
        return p;
    };
    // Swing: groove 00 alternates 8 and 4 ticks (66 %).
    put(setGrooveTicks(*s, 0, 0, 8));
    put(setGrooveTicks(*s, 0, 1, 4));

    // 00 kick; 01 snare with a retrigger roll; 02 hats by chance.
    for (int i = 0; i < 16; i += 4) {
        put(setPhraseStep(*s, 0, i, step(48, 0)));
    }
    put(setPhraseStep(*s, 1, 4, step(48, 1)));
    put(setPhraseStep(*s, 1, 12, step(48, 1, kCmdRetrigger, 0x22)));
    for (int i = 0; i < 16; ++i) {
        put(setPhraseStep(*s, 2, i, step(48, 2, kCmdChance, 0xA0, i % 2 == 0 ? 0xB0 : 0x60)));
    }
    // 03 bass: glides and a slide down.
    put(setPhraseStep(*s, 3, 0, step(36, 3)));
    put(setPhraseStep(*s, 3, 4, step(43, 3, kCmdGlide, 0x20)));
    put(setPhraseStep(*s, 3, 8, step(39, 3, kCmdGlide, 0x10)));
    put(setPhraseStep(*s, 3, 12, step(36, 3, kCmdSlideDown, 0x06)));
    // 04 lead: an arpeggio, then vibrato.
    put(setPhraseStep(*s, 4, 0, step(60, 4, kCmdArpeggio, 0x37, 0x80)));
    put(setPhraseStep(*s, 4, 8, step(67, 4, kCmdVibrato, 0x64, 0x80)));
    PhraseStep off;
    off.note = kNoteOff;
    put(setPhraseStep(*s, 4, 14, off));
    // 05 a lead note running table 00: octave flutter with a fade.
    put(setPhraseStep(*s, 5, 2, step(72, 4, kCmdTable, 0x00, 0x60)));
    put(setTableStep(*s, 0, 0, TableStep{0x70, kStepHasVolume, 0, kEmpty, 0, kCmdNone, 0, 0}));
    put(setTableStep(*s, 0, 1, TableStep{0x50, kStepHasVolume, 12, kEmpty, 0, kCmdNone, 0, 0}));
    put(setTableStep(*s, 0, 2, TableStep{0x30, kStepHasVolume, 7, kEmpty, 0, kCmdHop, 0x00, 0}));

    for (int c = 0; c < 6; ++c) {
        put(setChainStep(*s, c, 0, ChainStep{static_cast<std::uint8_t>(c), 0}));
        put(setSongCell(*s, 0, c, static_cast<std::uint8_t>(c)));
    }
    put(setChainStep(*s, 3, 1, ChainStep{3, 5}));
    put(setTempo(*s, 120));
    return s;
}

// The M3.1 fixture: chip instruments only (no samples). Reference:
// tests/audio/chip_demo.wav.
inline std::unique_ptr<engine::model::Song> chipDemoSong()
{
    using namespace engine::model;
    using engine::ChipParams;
    using engine::EnvelopeParams;
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    auto instrument = [&](int id, InstrumentType type, std::uint8_t shape, EnvelopeParams env, std::int8_t sweep = 0,
                          std::uint8_t crush = 0) {
        Instrument inst = engine::makeChipInstrument(type, "CHIP");
        ChipParams c = engine::readChipParams(inst);
        c.shape = shape;
        c.sweep = sweep;
        c.crush = crush;
        engine::writeChipParams(inst, c);
        engine::writeEnvelope(inst, env);
        for (const EditOp& op : setInstrument(*s, id, inst)) {
            put(op);
        }
    };
    instrument(0, InstrumentType::Pulse, 0x40, EnvelopeParams{0x04, 0x30, 0x90, 0x18}, 6); // lead: 25 %, slight sweep
    instrument(1, InstrumentType::Wave, 2, EnvelopeParams{0, 0x28, 0x60, 0x10});            // bass: saw
    instrument(2, InstrumentType::Noise, 0, EnvelopeParams{0, 0x0C, 0x00, 0});              // hat: long LFSR
    instrument(3, InstrumentType::Noise, 1, EnvelopeParams{0, 0x18, 0x00, 0});              // snare-ish: short LFSR
    instrument(4, InstrumentType::Wave, 1, EnvelopeParams{0x10, 0, 0xFF, 0x20}, 0, 12);     // pad: crushed triangle

    auto step = [](int n, int inst, int cmd = kCmdNone, int value = 0) {
        PhraseStep p;
        p.note = static_cast<std::uint8_t>(n);
        p.instrument = static_cast<std::uint8_t>(inst);
        p.cmd = static_cast<std::uint8_t>(cmd);
        p.cmdValue = static_cast<std::uint8_t>(value);
        return p;
    };
    const int lead[16] = {72, -1, 75, -1, 79, -1, 77, 75, -1, 72, -1, 70, 72, -1, -1, -1};
    for (int i = 0; i < 16; ++i) {
        if (lead[i] >= 0) {
            put(setPhraseStep(*s, 0, i, step(lead[i], 0, i == 4 ? kCmdVibrato : kCmdNone, 0x53)));
        }
    }
    const int bass[8] = {36, 36, 43, 36, 41, 36, 39, 34};
    for (int i = 0; i < 8; ++i) {
        put(setPhraseStep(*s, 1, i * 2, step(bass[i], 1)));
    }
    for (int i = 0; i < 16; i += 2) {
        put(setPhraseStep(*s, 2, i, step(84, 2)));
    }
    put(setPhraseStep(*s, 3, 4, step(60, 3)));
    put(setPhraseStep(*s, 3, 12, step(60, 3)));
    put(setPhraseStep(*s, 4, 0, step(60, 4)));
    put(setPhraseStep(*s, 4, 8, step(63, 4)));
    for (int c = 0; c < 5; ++c) {
        put(setChainStep(*s, c, 0, ChainStep{static_cast<std::uint8_t>(c), 0}));
        put(setSongCell(*s, 0, c, static_cast<std::uint8_t>(c)));
    }
    put(setTempo(*s, 140));
    return s;
}

// The CEPH fixture (decision 0052): one track per model, each a short phrase, two with MOD.
// Reference: tests/audio/ceph_demo.wav.
inline std::unique_ptr<engine::model::Song> cephDemoSong()
{
    using namespace engine::model;
    using engine::CephModel;
    using engine::CephParams;
    using engine::EnvelopeParams;
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    auto instrument = [&](int id, CephModel model, int timbre, int color, int mod, EnvelopeParams env) {
        Instrument inst;
        inst.type = InstrumentType::Ceph;
        CephParams c;
        c.volume = 0x80;
        c.model = model;
        c.timbre = static_cast<std::uint8_t>(timbre);
        c.color = static_cast<std::uint8_t>(color);
        c.mod = static_cast<std::int8_t>(mod);
        c.modDecay = 0x50;
        engine::writeCephParams(inst, c);
        engine::writeEnvelope(inst, env);
        for (const EditOp& op : setInstrument(*s, id, inst)) {
            put(op);
        }
    };
    instrument(0, CephModel::Chord, 0x50, 0x30, 0, EnvelopeParams{0x08, 0, 0xFF, 0x20});     // MIN7 pad
    instrument(1, CephModel::Fold, 0x40, 0x90, 60, EnvelopeParams{0, 0x30, 0x80, 0x10});    // bass, MOD on the fold
    instrument(2, CephModel::Sync, 0x90, 0x40, 0, EnvelopeParams{0x04, 0x30, 0xA0, 0x18});   // lead
    // Wide saws: written as the old CEPH SUPER and turned into a SHARK as a loaded song would be
    // (decision 0073).
    instrument(3, CephModel::Chord, 0xA0, 0xB0, 0, EnvelopeParams{0x10, 0, 0xFF, 0x20});
    s->instruments[3].params[engine::ceph_param::kModel] = engine::kCephRetiredSuper;
    engine::convertCephSuper(*s, 3);
    instrument(4, CephModel::Fm2, 0xB0, 0x40, -40, EnvelopeParams{0, 0x40, 0x00, 0x20});     // bell, MOD under
    instrument(5, CephModel::Pluck, 0xC0, 0x70, 0, EnvelopeParams{0, 0, 0xFF, 0x10});        // string
    instrument(6, CephModel::Formant, 0x30, 0x60, 0, EnvelopeParams{0x10, 0, 0xFF, 0x20});   // voice
    instrument(7, CephModel::Ring, 0x40, 0x20, 0, EnvelopeParams{0, 0x20, 0x00, 0x10});      // metallic hit

    auto step = [](int n, int inst) {
        PhraseStep p;
        p.note = static_cast<std::uint8_t>(n);
        p.instrument = static_cast<std::uint8_t>(inst);
        return p;
    };
    // Each track's notes on steps 0-15 (-1: none).
    const int notes[8][16] = {
        {48, -1, -1, -1, -1, -1, -1, -1, 46, -1, -1, -1, -1, -1, -1, -1},
        {36, -1, 36, -1, 43, -1, 36, -1, 41, -1, 36, -1, 39, -1, 34, -1},
        {72, -1, 75, -1, 79, -1, -1, 77, -1, 75, -1, -1, 72, -1, -1, -1},
        {-1, -1, -1, -1, 60, -1, -1, -1, -1, -1, -1, -1, 58, -1, -1, -1},
        {84, -1, -1, -1, -1, -1, 79, -1, -1, -1, 84, -1, -1, -1, -1, -1},
        {60, 67, 72, 67, 60, 67, 72, 75, 58, 65, 70, 65, 58, 65, 70, 74},
        {-1, -1, 55, -1, -1, -1, -1, -1, -1, -1, 53, -1, -1, -1, -1, -1},
        {-1, -1, -1, -1, 72, -1, -1, -1, -1, -1, -1, -1, 72, -1, 72, -1},
    };
    for (int t = 0; t < 8; ++t) {
        for (int i = 0; i < 16; ++i) {
            if (notes[t][i] >= 0) {
                put(setPhraseStep(*s, t, i, step(notes[t][i], t)));
            }
        }
        put(setChainStep(*s, t, 0, ChainStep{static_cast<std::uint8_t>(t), 0}));
        put(setSongCell(*s, 0, t, static_cast<std::uint8_t>(t)));
    }
    put(setTempo(*s, 130));
    return s;
}

// The M3.3 fixture: the chip song with rack effects on every track, and the
// bass filter swept from the FX column. Reference: tests/audio/rack_demo.wav.
inline std::unique_ptr<engine::model::Song> rackDemoSong()
{
    using namespace engine::model;
    auto s = chipDemoSong();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    auto slot = [&](int track, int slot, EffectType type, std::initializer_list<std::pair<int, int>> params) {
        RackSlot rs = engine::defaultSlot(type);
        for (const auto& [i, v] : params) {
            rs.params[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v);
        }
        put(setRackEffect(*s, track, slot, type));
        for (int i = 0; i < kRackParams; ++i) {
            put(setRackParam(*s, track, slot, i, rs.params[static_cast<std::size_t>(i)]));
        }
    };
    slot(0, 1, EffectType::Delay, {{0, 0xB0}, {1, 0x70}, {2, 0x60}}); // lead: echo
    slot(0, 2, EffectType::Chorus, {{1, 0xA0}, {2, 0x60}});
    slot(1, 1, EffectType::Filter, {{1, 0x40}, {2, 0x60}});            // bass: resonant low-pass ...
    slot(1, 2, EffectType::Drive, {{0, 0x80}, {3, 0x80}});             // ... into drive
    slot(2, 1, EffectType::BitCrush, {{0, 0x50}, {1, 0xC0}});          // hats: 6 bits
    slot(3, 1, EffectType::Compressor, {{0, 0x90}, {4, 0x18}});        // snare: squash and lift
    slot(3, 2, EffectType::Eq, {{3, 0xC0}});
    slot(4, 1, EffectType::Eq, {{0, 0x30}, {1, 0xA0}});                // pad: thinner, mid lift
    // The bass sweeps its cutoff up and back down from the FX column (slot 1, parameter 1).
    for (int i = 0; i < 16; ++i) {
        PhraseStep step = s->phrases[1].steps[static_cast<std::size_t>(i)];
        step.fxAddress = fxAddress(1, 1);
        step.fxValue = static_cast<std::uint8_t>(i < 8 ? 0x40 + i * 0x14 : 0x40 + (15 - i) * 0x14);
        put(setPhraseStep(*s, 1, i, step));
    }
    put(setRackParam(*s, 0, 0, kStripSendA, 0x00)); // the strip stays at its defaults
    return s;
}

// The M3 exit fixture: chip tracks (the rack demo) and sample tracks (the
// starter kit), every track with rack effects, the sends feeding the delay and
// reverb busses, a touched master, and FX-column automation of a filter, a send
// and the delay bus. Reference: tests/audio/mix_demo.wav.
inline std::unique_ptr<engine::model::Song> mixDemoSong()
{
    using namespace engine::model;
    auto s = rackDemoSong();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    auto slot = [&](int track, int slotIndex, EffectType type, std::initializer_list<std::pair<int, int>> params) {
        RackSlot rs = engine::defaultSlot(type);
        for (const auto& [i, v] : params) {
            rs.params[static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v);
        }
        put(setRackEffect(*s, track, slotIndex, type));
        for (int i = 0; i < kRackParams; ++i) {
            put(setRackParam(*s, track, slotIndex, i, rs.params[static_cast<std::size_t>(i)]));
        }
    };
    // Sample tracks 5-7: kick, snare, hat from the starter kit (slots 10-12, instruments 10-12).
    const char* kit[3] = {"KIT:KICK", "KIT:SNARE", "KIT:HAT"};
    for (int i = 0; i < 3; ++i) {
        for (const EditOp& op : setSampleFile(*s, 0x10 + i, kit[i])) {
            put(op);
        }
        for (const EditOp& op : setInstrument(*s, 0x10 + i, engine::makeSampleInstrument(static_cast<std::uint8_t>(0x10 + i), kit[i] + 4))) {
            put(op);
        }
    }
    auto step = [](int note, int inst, int fx = kEmpty, int fxValue = 0) {
        PhraseStep p;
        p.note = static_cast<std::uint8_t>(note);
        p.instrument = static_cast<std::uint8_t>(inst);
        p.fxAddress = static_cast<std::uint8_t>(fx);
        p.fxValue = static_cast<std::uint8_t>(fxValue);
        return p;
    };
    for (int i = 0; i < 16; i += 4) {
        put(setPhraseStep(*s, 5, i, step(48, 0x10)));
    }
    put(setPhraseStep(*s, 6, 4, step(48, 0x11)));
    put(setPhraseStep(*s, 6, 12, step(48, 0x11)));
    for (int i = 2; i < 16; i += 4) {
        // Off-beat hats; the delay bus FEEDBACK (FX 91) rises across the phrase.
        put(setPhraseStep(*s, 7, i, step(48, 0x12, fxAddress(kFxSlotBusA, 1), 0x40 + i * 0x08)));
    }
    for (int t = 5; t < 8; ++t) {
        put(setChainStep(*s, t, 0, ChainStep{static_cast<std::uint8_t>(t), 0}));
        put(setSongCell(*s, 0, t, static_cast<std::uint8_t>(t)));
    }
    slot(5, 1, EffectType::Compressor, {{0, 0xA0}});
    slot(6, 1, EffectType::Drive, {{0, 0x30}, {3, 0xD0}});
    slot(7, 1, EffectType::Eq, {{3, 0xC0}, {0, 0x40}});

    // Sends: lead and hats echo, pad and snare into the reverb.
    put(setRackParam(*s, 0, 0, kStripSendA, 0x90));
    put(setRackParam(*s, 7, 0, kStripSendA, 0x60));
    put(setRackParam(*s, 4, 0, kStripSendB, 0xA0));
    put(setRackParam(*s, 6, 0, kStripSendB, 0x80));
    // The pad's reverb send swells from the FX column (03xx).
    for (int i = 0; i < 16; i += 2) {
        PhraseStep st = s->phrases[4].steps[static_cast<std::size_t>(i)];
        st.fxAddress = fxAddress(0, kStripSendB);
        st.fxValue = static_cast<std::uint8_t>(0x40 + i * 0x0C);
        put(setPhraseStep(*s, 4, i, st));
    }
    // Master: a little low end, a touch of drive into a -1 dB ceiling.
    put(setMixerParam(*s, kMaster, 0, 0x98));
    put(setMixerParam(*s, kMaster, 4, 0x20));
    put(setMixerParam(*s, kMaster, 5, 0xEA));
    put(setMixerParam(*s, kBusB, 0, 0xC0));
    return s;
}

// The M3 zipper listening test: one held saw (C-3) through a resonant
// low-pass whose cutoff the FX column sweeps 00 -> F8 over 32 steps and back
// over the next 32, as a user would automate it. Every jump is smoothed over
// 5 ms; listen for clicks or buzz at each step. Reference: tests/audio/filter_sweep.wav.
inline std::unique_ptr<engine::model::Song> filterSweepSong()
{
    using namespace engine::model;
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    Instrument inst = engine::makeChipInstrument(InstrumentType::Wave, "SAW");
    engine::ChipParams c = engine::readChipParams(inst);
    c.shape = 2; // saw
    engine::writeChipParams(inst, c);
    for (const EditOp& op : setInstrument(*s, 0, inst)) {
        put(op);
    }
    RackSlot filter = engine::defaultSlot(EffectType::Filter);
    filter.params[2] = 0xA0; // resonance: makes every step easy to hear
    put(setRackEffect(*s, 0, 1, EffectType::Filter));
    for (int i = 0; i < kRackParams; ++i) {
        put(setRackParam(*s, 0, 1, i, filter.params[static_cast<std::size_t>(i)]));
    }
    for (int ph = 0; ph < 4; ++ph) {
        for (int i = 0; i < 16; ++i) {
            const int n = ph * 16 + i;                 // 0..63
            const int v = n < 32 ? n * 8 : (63 - n) * 8; // up, then down
            PhraseStep step;
            if (n == 0) {
                step.note = 36;
                step.instrument = 0;
            }
            step.fxAddress = fxAddress(1, 1);
            step.fxValue = static_cast<std::uint8_t>(v);
            put(setPhraseStep(*s, ph, i, step));
        }
        put(setChainStep(*s, 0, ph, ChainStep{static_cast<std::uint8_t>(ph), 0}));
    }
    put(setSongCell(*s, 0, 0, 0));
    return s;
}

} // namespace tracker::test
