// GlyphBox Pocket (fm1/core, the FM-1's engine in C) against the desktop engine it follows (fm1/PLAN.md):
// the same songs give the same events from both sequencers, and the same notes the same sound from both chip voices.

#include "../../fm1/core/pocket.h"

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sequencer.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/chip_voice.hpp"

#include <doctest.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace tracker::engine;
using model::InstrumentType;

struct Rng {
    std::uint32_t s;
    std::uint32_t next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return s;
    }
    int below(int n) { return static_cast<int>(next() % static_cast<std::uint32_t>(n)); }
};

std::unique_ptr<PkSong> randomSong(std::uint32_t seed)
{
    static const std::uint8_t kCmds[] = {PK_CMD_ARPEGGIO, PK_CMD_SLIDE_UP, PK_CMD_SLIDE_DOWN, PK_CMD_GLIDE,
                                         PK_CMD_VIBRATO, PK_CMD_FADE_IN, PK_CMD_FADE_OUT, PK_CMD_TREMOLO,
                                         PK_CMD_CUT, PK_CMD_DELAY, PK_CMD_RETRIGGER, PK_CMD_CHANCE, PK_CMD_KILL};
    auto s = std::make_unique<PkSong>();
    pk_song_clear(s.get());
    Rng r{seed};
    s->tempo = static_cast<std::uint16_t>(60 + r.below(200));
    s->transpose = static_cast<std::int8_t>(r.below(5) - 2);
    s->seed = 0x1234567u * seed + 1u;
    for (int i = 0; i < 6; ++i) {
        s->instruments[i] = pk_instrument(static_cast<std::uint8_t>(PK_PULSE + i % 3), "I");
    }
    for (int p = 0; p < 12; ++p) {
        for (auto& st : s->phrases[p].steps) {
            const int k = r.below(10);
            st.note = static_cast<std::uint8_t>(k < 4 ? 24 + r.below(60) : k == 4 ? PK_NOTE_OFF : PK_NOTE_EMPTY);
            st.instrument = static_cast<std::uint8_t>(r.below(4) == 0 ? r.below(6) : PK_EMPTY);
            if (r.below(5) == 0) {
                st.volume = static_cast<std::uint8_t>(r.below(256));
                st.flags = static_cast<std::uint8_t>(PK_HAS_VOLUME);
            }
            if (r.below(3) == 0) {
                st.cmd = kCmds[r.below(static_cast<int>(sizeof kCmds))];
                // small values mostly, so cuts, delays and kills land inside the step
                st.cmd_value = static_cast<std::uint8_t>(r.below(3) == 0 ? r.below(256) : r.below(8) * 16 + r.below(8));
            }
        }
    }
    for (int t = 0; t < PK_TRACKS; ++t) {
        // a block or two of filled rows per track, with gaps
        int row = r.below(3);
        for (int b = 0; b < 2; ++b) {
            const int len = 1 + r.below(4);
            for (int i = 0; i < len && row < 12; ++i, ++row) {
                s->rows[row][t] = static_cast<std::uint8_t>(r.below(12));
            }
            row += 1 + r.below(2);
        }
    }
    return s;
}

// The desktop song a Pocket song plays as: chain n holds phrase n alone, and the song's cells name those chains.
std::unique_ptr<model::Song> toDesktop(const PkSong& p)
{
    auto s = std::make_unique<model::Song>();
    s->project.tempo = p.tempo;
    s->project.transpose = p.transpose;
    s->project.randomSeed = p.seed;
    for (int r = 0; r < PK_ROWS; ++r) {
        for (int t = 0; t < PK_TRACKS; ++t) {
            s->rows[static_cast<std::size_t>(r)].chain[static_cast<std::size_t>(t)] = p.rows[r][t];
        }
    }
    for (int ph = 0; ph < PK_PHRASES; ++ph) {
        s->chains[static_cast<std::size_t>(ph)].steps[0].phrase = static_cast<std::uint8_t>(ph);
        for (int i = 0; i < PK_STEPS; ++i) {
            const PkStep& a = p.phrases[ph].steps[i];
            auto& d = s->phrases[static_cast<std::size_t>(ph)].steps[static_cast<std::size_t>(i)];
            d.note = a.note;
            d.instrument = a.instrument;
            d.volume = a.volume;
            d.flags = (a.flags & PK_HAS_VOLUME) ? model::kStepHasVolume : 0;
            d.cmd = a.cmd;
            d.cmdValue = a.cmd_value;
        }
    }
    return s;
}

struct Ev {
    std::uint64_t frame;
    int track, action, note, instrument, hasVolume, volume, pitch, level, legato, retrigger, cmd, cmdValue;
    bool operator==(const Ev&) const = default;
};

int pkAction(StepEvent::NoteAction a)
{
    return a == StepEvent::NoteAction::NoteOn ? PK_ACT_ON : a == StepEvent::NoteAction::NoteOff ? PK_ACT_OFF : PK_ACT_NONE;
}

enum class Mode { Song, Phrase };

// Both sequencers from the same start, in the same random blocks, for `frames`; then stopped for one block.
void compareSequencers(std::uint32_t seed, Mode mode, int start, int track, std::uint64_t frames)
{
    const auto pk = randomSong(seed);
    const auto song = toDesktop(*pk);
    constexpr int kRate = 44100;
    PkSeq q;
    pk_seq_init(&q, kRate);
    Sequencer d(kRate);
    if (mode == Mode::Song) {
        pk_seq_play(&q, pk.get(), start);
        d.play(*song, start);
    } else {
        pk_seq_play_phrase(&q, pk.get(), track, start);
        d.playPhrase(*song, track, start);
    }
    std::vector<Ev> a, b;
    std::vector<PkEvent> pe(256);
    std::vector<StepEvent> de(256);
    Rng r{seed * 7u + 1u};
    std::uint64_t at = 0;
    bool stopped = false;
    while (true) {
        const int n = 1 + r.below(700);
        if (at >= frames && !stopped) {
            pk_seq_stop(&q);
            d.stop();
            stopped = true;
        }
        const int ca = pk_seq_advance(&q, pk.get(), static_cast<std::uint32_t>(n), pe.data(), static_cast<int>(pe.size()));
        const int cb = d.advance(*song, n, de);
        for (int i = 0; i < ca; ++i) {
            const PkEvent& e = pe[static_cast<std::size_t>(i)];
            a.push_back({at + e.frame, e.track, e.action, e.action == PK_ACT_ON ? e.note : 0, e.instrument, e.has_volume,
                         e.has_volume ? e.volume : 0, e.pitch, e.level, e.legato, e.retrigger, e.cmd, e.cmd_value});
        }
        for (int i = 0; i < cb; ++i) {
            const StepEvent& e = de[static_cast<std::size_t>(i)];
            const int act = pkAction(e.action);
            b.push_back({at + e.frame, e.track, act, act == PK_ACT_ON ? e.note : 0, e.instrument, e.hasVolume ? 1 : 0,
                         e.hasVolume ? e.volume : 0, e.pitch, e.level, e.legato ? 1 : 0, e.retrigger ? 1 : 0, e.cmd,
                         e.cmdValue});
        }
        at += static_cast<std::uint64_t>(n);
        if (stopped) {
            break;
        }
    }
    CHECK(q.dropped == 0);
    REQUIRE(a.size() == b.size());
    for (std::size_t i = 0; i < a.size(); ++i) {
        INFO("seed ", seed, " event ", i, " frame ", a[i].frame, " vs ", b[i].frame, " track ", a[i].track, " cmd ",
             a[i].cmd, " pitch ", a[i].pitch, " vs ", b[i].pitch, " level ", a[i].level, " vs ", b[i].level);
        CHECK(a[i] == b[i]);
    }
    CHECK(!a.empty());
}

} // namespace

TEST_CASE("pocket: the sequencer's events are the desktop's (song and phrase play, every core command, stop)")
{
    for (std::uint32_t seed = 1; seed <= 24; ++seed) {
        const auto pk = randomSong(seed);
        int row = 0;
        while (row < 12 && pk->rows[row][0] == PK_EMPTY) {
            ++row;
        }
        compareSequencers(seed, Mode::Song, row, 0, 44100u * 6u);
        compareSequencers(seed, Mode::Phrase, static_cast<int>(seed % 12), static_cast<int>(seed % 8), 44100u * 3u);
    }
}

TEST_CASE("pocket: the tick clock keeps the exact fraction (a step at 140 BPM is 4725 frames at 44.1 kHz)")
{
    auto s = std::make_unique<PkSong>();
    pk_song_clear(s.get());
    s->tempo = 140;
    s->instruments[0] = pk_instrument(PK_PULSE, "LEAD");
    for (auto& st : s->phrases[0].steps) {
        st.note = 48;
        st.instrument = 0;
    }
    s->rows[0][0] = 0;
    PkSeq q;
    pk_seq_init(&q, 44100);
    pk_seq_play(&q, s.get(), 0);
    std::vector<PkEvent> ev(64);
    std::vector<std::uint64_t> on;
    for (std::uint64_t at = 0; at < 4725u * 40u; at += 100u) {
        const int n = pk_seq_advance(&q, s.get(), 100, ev.data(), 64);
        for (int i = 0; i < n; ++i) {
            if (ev[static_cast<std::size_t>(i)].action == PK_ACT_ON) {
                on.push_back(at + ev[static_cast<std::size_t>(i)].frame);
            }
        }
    }
    REQUIRE(on.size() == 40);
    for (std::size_t i = 0; i < on.size(); ++i) {
        CHECK(on[i] == i * 4725u);
    }
}

TEST_CASE("pocket: the demo song plays on the desktop's sequencer the same")
{
    auto pk = std::make_unique<PkSong>();
    pk_song_demo(pk.get());
    const auto song = toDesktop(*pk);
    PkSeq q;
    pk_seq_init(&q, 44100);
    Sequencer d(44100);
    pk_seq_play(&q, pk.get(), 0);
    d.play(*song, 0);
    std::vector<PkEvent> pe(256);
    std::vector<StepEvent> de(256);
    int count = 0;
    for (int block = 0; block < 44100 * 8 / 512; ++block) {
        const int ca = pk_seq_advance(&q, pk.get(), 512, pe.data(), 256);
        const int cb = d.advance(*song, 512, de);
        REQUIRE(ca == cb);
        for (int i = 0; i < ca; ++i) {
            CHECK(pe[static_cast<std::size_t>(i)].pitch == de[static_cast<std::size_t>(i)].pitch);
            CHECK(pe[static_cast<std::size_t>(i)].level == de[static_cast<std::size_t>(i)].level);
            CHECK(pe[static_cast<std::size_t>(i)].frame == de[static_cast<std::size_t>(i)].frame);
        }
        count += ca;
    }
    CHECK(count > 100);
}

namespace {

std::vector<std::int16_t>& waves()
{
    static std::vector<std::int16_t> t = [] {
        std::vector<std::int16_t> v(PK_WAVES_LEN);
        pk_waves_build(v.data());
        return v;
    }();
    return t;
}

struct Diff {
    double ref = 0.0, err = 0.0;
};

// One note on both voices for `frames`, released at `releaseAt`: the energy of the desktop's, and of the difference.
Diff compareVoice(const PkInstrument& in, std::uint8_t note, float gain, int frames, int releaseAt)
{
    constexpr int kRate = 44100;
    PkVoice pv;
    pk_voice_start(&pv, &in, note, gain, kRate, waves().data());
    ChipVoice dv;
    ChipParams cp;
    cp.volume = in.volume;
    cp.shape = in.shape;
    cp.sweep = in.sweep;
    cp.fineTune = in.fine;
    cp.crush = in.crush;
    EnvelopeParams ep;
    ep.attack = in.attack;
    ep.decay = in.decay;
    ep.sustain = in.sustain;
    ep.release = in.release;
    ep.repeat = in.repeat != 0;
    const auto type = in.type == PK_PULSE ? InstrumentType::Pulse : in.type == PK_WAVE ? InstrumentType::Wave : InstrumentType::Noise;
    dv.start(type, cp, ep, note, gain, kRate);
    std::vector<float> a(static_cast<std::size_t>(frames) * 2, 0.0f), b(a.size(), 0.0f);
    int at = 0;
    while (at < frames) {
        const int n = std::min(97, frames - at);
        if (at <= releaseAt && releaseAt < at + n) {
            const int k = releaseAt - at;
            pk_voice_render(&pv, a.data() + 2 * at, static_cast<unsigned>(k));
            dv.render(b.data() + 2 * at, k);
            pk_voice_release(&pv);
            dv.release();
            pk_voice_render(&pv, a.data() + 2 * releaseAt, static_cast<unsigned>(n - k));
            dv.render(b.data() + 2 * releaseAt, n - k);
        } else {
            pk_voice_render(&pv, a.data() + 2 * at, static_cast<unsigned>(n));
            dv.render(b.data() + 2 * at, n);
        }
        at += n;
    }
    Diff d;
    for (std::size_t i = 0; i < a.size(); ++i) {
        d.ref += static_cast<double>(b[i]) * b[i];
        d.err += static_cast<double>(a[i] - b[i]) * (a[i] - b[i]);
    }
    CHECK(pk_voice_active(&pv) == dv.active());
    return d;
}

PkInstrument chip(int type, int shape)
{
    PkInstrument in = pk_instrument(static_cast<std::uint8_t>(type), "T");
    in.shape = static_cast<std::uint8_t>(shape);
    return in;
}

} // namespace

TEST_CASE("pocket: the chip voices sound as the desktop's")
{
    struct Case {
        PkInstrument in;
        std::uint8_t note;
        double tolerance; // the difference's energy, as a share of the note's
    };
    std::vector<Case> cases;
    for (int duty : {0x80, 0x40, 0x10, 0xE0}) {
        cases.push_back({chip(PK_PULSE, duty), 45, 1e-4});
    }
    for (int shape = 0; shape < PK_WAVE_SHAPES; ++shape) {
        cases.push_back({chip(PK_WAVE, shape), 33, 1e-4});
        cases.push_back({chip(PK_WAVE, shape), 81, 1e-4});
    }
    for (int mode : {PK_NOISE_LONG, PK_NOISE_SHORT, PK_NOISE_METAL}) {
        cases.push_back({chip(PK_NOISE, mode), 60, 1e-3});
    }
    for (int mode : {PK_NOISE_WHITE, PK_NOISE_PINK, PK_NOISE_BROWN}) {
        cases.push_back({chip(PK_NOISE, mode), 60, 1e-4});
    }
    PkInstrument sweep = chip(PK_PULSE, 0x80);
    sweep.sweep = -40;
    sweep.fine = 37;
    cases.push_back({sweep, 70, 1e-3});
    PkInstrument env = chip(PK_WAVE, 2);
    env.attack = 0x30;
    env.decay = 0x40;
    env.sustain = 0x60;
    env.release = 0x50;
    cases.push_back({env, 52, 1e-4});
    env.repeat = 1;
    cases.push_back({env, 52, 1e-4});
    PkInstrument crush = chip(PK_WAVE, 0);
    crush.crush = 0x0C;
    cases.push_back({crush, 40, 1e-3});
    crush.crush = 0x0F;
    cases.push_back({crush, 40, 1e-3});
    for (const Case& c : cases) {
        const Diff d = compareVoice(c.in, c.note, 0.7f, 30000, 20000);
        INFO("type ", int(c.in.type), " shape ", int(c.in.shape), " note ", int(c.note), " error share ", d.err / d.ref);
        CHECK(d.ref > 1.0);
        CHECK(d.err <= c.tolerance * d.ref);
    }
}

TEST_CASE("pocket: a sounding note's pitch and gain change as the desktop's (commands' slides and fades)")
{
    for (int type : {PK_PULSE, PK_WAVE}) {
        PkInstrument in = chip(type, type == PK_PULSE ? 0x60 : 2);
        PkVoice pv;
        pk_voice_start(&pv, &in, 50, 0.6f, 44100, waves().data());
        ChipVoice dv;
        ChipParams cp;
        cp.volume = in.volume;
        cp.shape = in.shape;
        dv.start(type == PK_PULSE ? InstrumentType::Pulse : InstrumentType::Wave, cp, EnvelopeParams{}, 50, 0.6f, 44100);
        std::vector<float> a(2 * 20000, 0.0f), b(a.size(), 0.0f);
        for (int at = 0; at < 20000; at += 500) {
            const float semis = static_cast<float>((at / 500) % 7) * 0.375f - 1.0f;
            const float gain = 0.2f + 0.1f * static_cast<float>((at / 500) % 5);
            pk_voice_set_pitch(&pv, semis);
            dv.setPitch(static_cast<double>(semis));
            pk_voice_set_gain(&pv, gain);
            dv.setGain(gain);
            pk_voice_render(&pv, a.data() + 2 * at, 500);
            dv.render(b.data() + 2 * at, 500);
        }
        double ref = 0.0, err = 0.0;
        for (std::size_t i = 0; i < a.size(); ++i) {
            ref += static_cast<double>(b[i]) * b[i];
            err += static_cast<double>(a[i] - b[i]) * (a[i] - b[i]);
        }
        INFO("type ", type, " error share ", err / ref);
        CHECK(err <= 1e-3 * ref);
    }
}

TEST_CASE("pocket: CRACKLE crackles about as much as the desktop's")
{
    const Diff d = compareVoice(chip(PK_NOISE, PK_NOISE_CRACKLE), 90, 1.0f, 44100, 40000);
    CHECK(d.ref > 0.1);
    CHECK(d.err < 0.5 * d.ref); // the same clicks (one decided a hair differently is the most it may differ by)
}

TEST_CASE("pocket: the engine sounds the same rendered in any block size, and stops to silence")
{
    const auto s = randomSong(5);
    auto render = [&](unsigned block, std::vector<float>& out) {
        PkEngine e;
        pk_engine_init(&e, 44100, waves().data());
        pk_seq_play(&e.seq, s.get(), 0);
        const unsigned total = 44100 * 3;
        out.assign(total * 2, 0.0f);
        for (unsigned at = 0; at < total; at += block) {
            pk_engine_render(&e, s.get(), out.data() + 2 * at, std::min(block, total - at));
        }
        pk_seq_stop(&e.seq);
        std::vector<float> tail(44100 / 10 * 2);
        pk_engine_render(&e, s.get(), tail.data(), 44100 / 10);
        float last = 0.0f;
        for (std::size_t i = tail.size() / 2; i < tail.size(); ++i) {
            last = std::max(last, std::fabs(tail[i]));
        }
        CHECK(last == 0.0f); // 5 ms after stop: nothing left
    };
    std::vector<float> a, b, c;
    render(256, a);
    render(1, b);
    render(37, c);
    float peak = 0.0f;
    for (float v : a) {
        peak = std::max(peak, std::fabs(v));
    }
    CHECK(peak > 0.01f);
    CHECK(peak < 1.0f);
    CHECK(a == b);
    CHECK(a == c);
}
