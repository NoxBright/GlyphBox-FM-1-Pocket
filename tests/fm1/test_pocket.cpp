// GlyphBox Pocket (fm1/core, the FM-1's engine in C) against the desktop engine it follows (fm1/PLAN.md):
// the same songs give the same events from both sequencers, and the same notes the same sound from both chip voices.

#include "../../fm1/core/pocket.h"

#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sequencer.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/chip_voice.hpp"
#include "tracker/engine/rack/bus_effects.hpp"
#include "tracker/engine/rack/drive.hpp"
#include "tracker/engine/rack/effects.hpp"

#include <doctest.h>

#include <cmath>
#include <cstdint>
#include <memory>
#include <tuple>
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
    // The Pocket's song walk on the desktop: an empty cell in a row that has a phrase on any track is a rest as long
    // as a phrase, so it gets a chain of one empty phrase (80, which the Pocket never uses).
    constexpr std::uint8_t kRest = 0x80;
    s->chains[kRest].steps[0].phrase = kRest;
    for (int r = 0; r < PK_ROWS; ++r) {
        bool used = false;
        for (int t = 0; t < PK_TRACKS; ++t) {
            used = used || p.rows[r][t] < PK_PHRASES;
        }
        for (int t = 0; t < PK_TRACKS; ++t) {
            const std::uint8_t c = p.rows[r][t];
            s->rows[static_cast<std::size_t>(r)].chain[static_cast<std::size_t>(t)] = c < PK_PHRASES ? c : used ? kRest : c;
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
    CHECK(a.size() == b.size());
    for (std::size_t i = 0; i < std::min(a.size(), b.size()); ++i) {
        INFO("seed ", seed, " event ", i, " frame ", a[i].frame, " vs ", b[i].frame, " track ", a[i].track, " vs ",
             b[i].track, " action ", a[i].action, " vs ", b[i].action, " cmd ", a[i].cmd, " pitch ", a[i].pitch, " vs ",
             b[i].pitch, " level ", a[i].level, " vs ", b[i].level);
        CHECK(a[i] == b[i]);
        if (!(a[i] == b[i])) {
            break; // the first difference says what it is
        }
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
    pk_voice_start(&pv, &in, note, gain, kRate, waves().data(), 22050.0f);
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
        pk_voice_start(&pv, &in, 50, 0.6f, 44100, waves().data(), 22050.0f);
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

namespace {

double shareOff(const std::vector<float>& got, const std::vector<float>& want, double& ref)
{
    double err = 0.0;
    ref = 0.0;
    for (std::size_t i = 0; i < want.size(); ++i) {
        ref += static_cast<double>(want[i]) * want[i];
        err += static_cast<double>(got[i] - want[i]) * (got[i] - want[i]);
    }
    return err / std::max(ref, 1e-30);
}

// The pocket engine playing one held note on track 0 (a WAVE SAW, something to filter), with the mix as `setup`
// leaves it.
template <typename Setup>
std::vector<float> renderHeld(int frames, Setup setup, std::vector<std::int16_t>* line = nullptr)
{
    auto s = std::make_unique<PkSong>();
    pk_song_clear(s.get());
    s->instruments[0] = pk_instrument(PK_WAVE, "SAW");
    s->instruments[0].shape = 2;
    s->phrases[0].steps[0].note = 45;
    s->phrases[0].steps[0].instrument = 0;
    s->rows[0][0] = 0;
    setup(*s);
    auto e = std::make_unique<PkEngine>();
    pk_engine_init(e.get(), 44100, waves().data());
    if (line != nullptr) {
        line->assign(2 * PK_DELAY_FRAMES(44100), 0);
        pk_engine_set_delay(e.get(), line->data(), PK_DELAY_FRAMES(44100));
    }
    pk_seq_play_phrase(&e->seq, s.get(), 0, 0);
    std::vector<float> out(static_cast<std::size_t>(frames) * 2);
    pk_engine_render(e.get(), s.get(), out.data(), static_cast<std::uint32_t>(frames));
    return out;
}

} // namespace

TEST_CASE("pocket: a track's FILTER is the desktop rack's (low, high and band, at several cutoffs and resonances)")
{
    constexpr int kFrames = 12000;
    const std::vector<float> dry = renderHeld(kFrames, [](PkSong&) {});
    struct Case {
        std::uint8_t mode, desktopMode, cutoff, resonance;
    };
    const Case cases[] = {{PK_FILTER_LOW, 0x00, 0x90, 0x20}, {PK_FILTER_LOW, 0x00, 0x50, 0xE0},
                          {PK_FILTER_HIGH, 0x80, 0xA0, 0x40}, {PK_FILTER_BAND, 0xFF, 0x98, 0xC0},
                          {PK_FILTER_LOW, 0x00, 0xFF, 0x00}};
    for (const Case& c : cases) {
        const std::vector<float> wet = renderHeld(kFrames, [&](PkSong& s) {
            s.mix.filter[0] = c.mode;
            s.mix.cutoff[0] = c.cutoff;
            s.mix.resonance[0] = c.resonance;
        });
        Filter f;
        const std::uint8_t params[3] = {c.desktopMode, c.cutoff, c.resonance};
        f.reset(44100, params);
        std::vector<float> want = dry;
        f.process(want.data(), kFrames);
        double ref = 0.0;
        const double share = shareOff(wet, want, ref);
        INFO("mode ", int(c.mode), " cutoff ", int(c.cutoff), " resonance ", int(c.resonance), " error share ", share);
        CHECK(ref > 1.0);
        CHECK(share < 1e-6);
    }
}

TEST_CASE("pocket: a track's DRIVE is the desktop rack's (amount, tone, mix and output)")
{
    constexpr int kFrames = 12000;
    const std::vector<float> dry = renderHeld(kFrames, [](PkSong&) {});
    const float strip = pk_volume_gain(0xC0); // the drive is before the strip; the strip is a constant gain here
    for (std::uint8_t amount : {std::uint8_t{0x10}, std::uint8_t{0x80}, std::uint8_t{0xFF}}) {
        for (std::uint8_t tone : {std::uint8_t{0xFF}, std::uint8_t{0x60}}) {
            const std::uint8_t mix = tone == 0xFF ? 0xFF : 0x90, out = tone == 0xFF ? 0xC0 : 0xE8;
            const std::vector<float> wet = renderHeld(kFrames, [&](PkSong& s) {
                s.mix.drive[0] = amount;
                s.mix.tone[0] = tone;
                s.mix.drive_mix[0] = mix;
                s.mix.drive_out[0] = out;
            });
            Drive d;
            const std::uint8_t params[4] = {amount, tone, mix, out};
            d.reset(44100, params);
            std::vector<float> want = dry;
            for (float& v : want) {
                v /= strip;
            }
            d.process(want.data(), kFrames);
            for (float& v : want) {
                v *= strip;
            }
            double ref = 0.0;
            const double share = shareOff(wet, want, ref);
            INFO("amount ", int(amount), " tone ", int(tone), " error share ", share);
            CHECK(ref > 1.0);
            CHECK(share < 1e-6);
        }
    }
}

TEST_CASE("pocket: the delay bus is the desktop's send A (post-fader send, the echoes at RETURN)")
{
    constexpr int kFrames = 44100;
    // a short note, then its echoes; on the second step, so the send has reached its level (it glides a block)
    const auto shortNote = [](PkSong& s) {
        s.phrases[0].steps[1] = s.phrases[0].steps[0];
        s.phrases[0].steps[0].note = PK_NOTE_EMPTY;
        s.phrases[0].steps[0].instrument = PK_EMPTY;
        s.phrases[0].steps[2].note = PK_NOTE_OFF;
    };
    const std::vector<float> dry = renderHeld(kFrames, shortNote);
    struct Case {
        std::uint8_t time, feedback, tone, ret;
    };
    for (const Case& c : {Case{0xA0, 0x80, 0xC0, 0xC0}, Case{0x60, 0xE0, 0x70, 0xFF}, Case{0xC4, 0x30, 0xFF, 0x90}}) {
        std::vector<std::int16_t> line;
        const std::vector<float> wet = renderHeld(
            kFrames,
            [&](PkSong& s) {
                shortNote(s);
                s.mix.send[0] = 0xFF;
                s.mix.delay_time = c.time;
                s.mix.delay_feedback = c.feedback;
                s.mix.delay_tone = c.tone;
                s.mix.delay_return = c.ret;
            },
            &line);
        BusDelay d;
        const std::uint8_t params[4] = {c.time, c.feedback, c.tone, c.ret};
        d.reset(44100, params);
        std::vector<float> echoes = dry;
        d.process(echoes.data(), kFrames);
        std::vector<float> want = dry;
        for (std::size_t i = 0; i < want.size(); ++i) {
            want[i] += echoes[i] * pk_volume_gain(c.ret);
        }
        double ref = 0.0;
        const double share = shareOff(wet, want, ref);
        INFO("time ", int(c.time), " feedback ", int(c.feedback), " error share ", share);
        CHECK(share < 1e-6); // the line's 16 bits are the difference
        // and there are echoes: after the note, the sound goes on
        double tail = 0.0;
        for (std::size_t i = 2 * 4725 * 3; i < want.size(); ++i) {
            tail += static_cast<double>(wet[i]) * wet[i];
        }
        CHECK(tail > 0.05 * ref);
    }
}

TEST_CASE("pocket: an instrument's LFO is the desktop's VoiceSettings LFO (pitch, level, pan; free and synced)")
{
    struct Case {
        std::uint8_t target, desktopTarget, shape, rate, depth, sync;
    };
    const Case cases[] = {
        {PK_LFO_PITCH, 1, 0, 0xA0, 0x60, 0}, {PK_LFO_PITCH, 1, 1, 0xC0, 0xFF, 0}, {PK_LFO_VOLUME, 2, 2, 0x90, 0xC0, 0},
        {PK_LFO_VOLUME, 2, 3, 0x70, 0xFF, 1}, {PK_LFO_PAN, 4, 0, 0xB0, 0x80, 0}, {PK_LFO_PAN, 4, 4, 0xD0, 0xFF, 0},
        {PK_LFO_PITCH, 1, 4, 0xE0, 0x90, 1},
    };
    constexpr float kBeat = 44100.0f * 60.0f / 140.0f;
    for (const Case& c : cases) {
        PkInstrument in = chip(PK_WAVE, 0);
        in.lfo_target = c.target;
        in.lfo_shape = c.shape;
        in.lfo_rate = c.rate;
        in.lfo_depth = c.depth;
        in.lfo_sync = c.sync;
        PkVoice pv;
        pk_voice_start(&pv, &in, 57, 0.7f, 44100, waves().data(), kBeat);
        ChipVoice dv;
        ChipParams cp;
        cp.volume = in.volume;
        cp.shape = in.shape;
        model::VoiceSettings vs;
        vs.lfoTarget = c.desktopTarget;
        vs.lfoShape = c.shape;
        vs.lfoRate = c.rate;
        vs.lfoDepth = c.depth;
        vs.lfoSync = c.sync;
        dv.start(InstrumentType::Wave, cp, EnvelopeParams{}, 57, 0.7f, 44100, nullptr, &vs, static_cast<double>(kBeat));
        constexpr int kFrames = 44100;
        std::vector<float> a(2 * kFrames, 0.0f), b(a.size(), 0.0f);
        for (int at = 0; at < kFrames; at += 101) {
            const int n = std::min(101, kFrames - at);
            pk_voice_render(&pv, a.data() + 2 * at, static_cast<unsigned>(n));
            dv.render(b.data() + 2 * at, n);
        }
        double ref = 0.0;
        const double share = shareOff(a, b, ref);
        INFO("target ", int(c.target), " shape ", int(c.shape), " rate ", int(c.rate), " sync ", int(c.sync),
             " error share ", share);
        CHECK(ref > 1.0);
        CHECK(share < 1e-3);
    }
}

TEST_CASE("pocket: DUTY moves a pulse's width with the LFO; other types ignore it")
{
    PkInstrument in = chip(PK_PULSE, 0x80);
    in.lfo_target = PK_LFO_DUTY;
    in.lfo_shape = 2; // square: the duty jumps between two widths
    in.lfo_rate = 0x80;
    in.lfo_depth = 0x80;
    PkVoice pv;
    pk_voice_start(&pv, &in, 45, 1.0f, 44100, waves().data(), 22050.0f);
    const float base = pv.duty;
    std::vector<float> out(2 * 100);
    pk_voice_render(&pv, out.data(), 100); // the square's first half: up
    CHECK(pv.duty == doctest::Approx(base + 0.5f * (128.0f / 255.0f)).epsilon(1e-4));
    PkInstrument wave = chip(PK_WAVE, 0);
    wave.lfo_target = PK_LFO_DUTY;
    wave.lfo_depth = 0xFF;
    pk_voice_start(&pv, &wave, 45, 1.0f, 44100, waves().data(), 22050.0f);
    CHECK(pv.lfo_target == PK_LFO_OFF);
}

TEST_CASE("pocket: the engine with FX and the delay sounds the same rendered in any block size")
{
    const auto s = randomSong(9);
    for (int t = 0; t < PK_TRACKS; ++t) {
        s->mix.filter[t] = static_cast<std::uint8_t>(t % 4);
        s->mix.cutoff[t] = static_cast<std::uint8_t>(0x60 + 0x10 * t);
        s->mix.drive[t] = static_cast<std::uint8_t>(t & 1 ? 0x70 : 0);
        s->mix.send[t] = static_cast<std::uint8_t>(0x20 * t);
    }
    auto render = [&](unsigned block, std::vector<float>& out) {
        auto e = std::make_unique<PkEngine>();
        std::vector<std::int16_t> line(2 * PK_DELAY_FRAMES(44100));
        pk_engine_init(e.get(), 44100, waves().data());
        pk_engine_set_delay(e.get(), line.data(), PK_DELAY_FRAMES(44100));
        pk_seq_play(&e->seq, s.get(), 0);
        const unsigned total = 44100 * 2;
        out.assign(total * 2, 0.0f);
        for (unsigned at = 0; at < total; at += block) {
            pk_engine_render(e.get(), s.get(), out.data() + 2 * at, std::min(block, total - at));
        }
    };
    std::vector<float> a, b;
    render(256, a);
    render(23, b);
    float peak = 0.0f;
    for (float v : a) {
        peak = std::max(peak, std::fabs(v));
    }
    CHECK(peak > 0.01f);
    CHECK(a == b);
}

#include "../../fm1/core/pk_queue.h"

TEST_CASE("pocket queue: requests arrive whole and in order; a full queue never loses STOP or a release")
{
    PkQueue q{};
    auto make = [](std::uint8_t kind, int note = -1) {
        PkRequest r{};
        r.kind = kind;
        r.note = static_cast<std::int16_t>(note);
        return r;
    };
    PkRequest got{};
    CHECK(pk_queue_take(&q, &got) == 0);
    // a STOP then a PLAY before the interrupt runs: both arrive, in order (no later request overwrites one)
    PkRequest stop = make(PK_REQ_STOP), song = make(PK_REQ_SONG), note = make(PK_REQ_NOTE, 60);
    song.id = 5;
    CHECK(pk_queue_send(&q, &stop) == 0);
    CHECK(pk_queue_send(&q, &song) == 0);
    REQUIRE(pk_queue_take(&q, &got));
    CHECK(got.kind == PK_REQ_STOP);
    REQUIRE(pk_queue_take(&q, &got));
    CHECK(got.kind == PK_REQ_SONG);
    CHECK(got.id == 5);
    CHECK(pk_queue_take(&q, &got) == 0);
    // full: notes are dropped and counted, STOP and RELEASE held (each merged) and sent first when there is room
    for (int i = 0; i < PK_QUEUE_SIZE; ++i) {
        note.note = static_cast<std::int16_t>(40 + i);
        REQUIRE(pk_queue_send(&q, &note) == 0);
    }
    CHECK(pk_queue_send(&q, &note) == -1);
    PkRequest rel = make(PK_REQ_RELEASE);
    CHECK(pk_queue_send(&q, &rel) == 1);
    CHECK(pk_queue_send(&q, &stop) == 1);
    CHECK(pk_queue_send(&q, &stop) == 1);
    CHECK(pk_queue_send(&q, &song) == -1); // would overtake the held ones: dropped
    CHECK(q.dropped == 2);
    REQUIRE(pk_queue_take(&q, &got)); // the interrupt makes room for one
    CHECK(got.note == 40);
    CHECK(pk_queue_flush(&q) == -1); // STOP goes in, RELEASE still waits
    for (int i = 1; i < PK_QUEUE_SIZE; ++i) {
        REQUIRE(pk_queue_take(&q, &got));
        CHECK(got.note == 40 + i);
    }
    REQUIRE(pk_queue_take(&q, &got));
    CHECK(got.kind == PK_REQ_STOP);
    CHECK(pk_queue_flush(&q) == 0);
    REQUIRE(pk_queue_take(&q, &got));
    CHECK(got.kind == PK_REQ_RELEASE);
    CHECK(pk_queue_take(&q, &got) == 0); // the second STOP was merged into the first
    // the indices run past 2^32 without harm
    q.head = q.tail = 0xFFFFFFF0u;
    for (int i = 0; i < 40; ++i) {
        note.note = static_cast<std::int16_t>(i);
        REQUIRE(pk_queue_send(&q, &note) == 0);
        REQUIRE(pk_queue_take(&q, &got));
        CHECK(got.note == i);
    }
}

TEST_CASE("pocket: the song moves down a row at a time on every track; an empty cell rests; the block loops")
{
    auto s = std::make_unique<PkSong>();
    pk_song_clear(s.get());
    s->instruments[0] = pk_instrument(PK_PULSE, "A");
    s->phrases[0].steps[0].note = 48;
    s->phrases[0].steps[0].instrument = 0;
    s->phrases[1].steps[0].note = 60;
    s->phrases[1].steps[0].instrument = 0;
    s->rows[0][0] = 0; // row 00: track 1 only
    s->rows[1][1] = 1; // row 01: track 2 only (it used to never start from row 00)
    s->rows[2][0] = 0; // row 02: track 1 again, after track 1's rest on row 01
    PkSeq q;
    pk_seq_init(&q, 44100);
    pk_seq_play(&q, s.get(), 0);
    const std::uint32_t step = 44100u * 60u / (PK_DEFAULT_TEMPO * 4u) + 1u, rowFrames = step * PK_STEPS;
    std::vector<PkEvent> ev(64);
    std::vector<std::pair<std::uint64_t, int>> ons; // (frame, track)
    for (std::uint64_t at = 0; at < 4ull * rowFrames - step; at += 64) {
        const int n = pk_seq_advance(&q, s.get(), 64, ev.data(), 64);
        for (int i = 0; i < n; ++i) {
            if (ev[static_cast<std::size_t>(i)].action == PK_ACT_ON) {
                ons.emplace_back(at + ev[static_cast<std::size_t>(i)].frame, ev[static_cast<std::size_t>(i)].track);
            }
        }
    }
    // a note at the top of each row: track 1, track 2, track 1, then the block again from row 00: track 1
    REQUIRE(ons.size() == 4);
    const int tracks[4] = {0, 1, 0, 0};
    for (std::size_t i = 0; i < 4; ++i) {
        CHECK(ons[i].second == tracks[i]);
        CHECK((ons[i].first + rowFrames / 2) / rowFrames == i); // at the top of its own row, in order
    }
}

TEST_CASE("pocket queue: a play or note sent before the song is replaced goes stale; STOP and RELEASE never do")
{
    PkQueue q{};
    PkRequest r{}, got{};
    r.kind = PK_REQ_SONG;
    CHECK(pk_queue_send(&q, &r) == 0);
    r.kind = PK_REQ_NOTE;
    CHECK(pk_queue_send(&q, &r) == 0);
    r.kind = PK_REQ_STOP;
    CHECK(pk_queue_send(&q, &r) == 0);
    pk_queue_new_song(&q); // LOAD or NEW SONG before the interrupt ran
    r.kind = PK_REQ_PHRASE;
    CHECK(pk_queue_send(&q, &r) == 0); // made for the new song
    int stale = 0, kinds[4] = {};
    for (int i = 0; i < 4; ++i) {
        REQUIRE(pk_queue_take(&q, &got));
        kinds[i] = got.kind;
        stale += pk_queue_stale(&q, &got);
        if (got.kind == PK_REQ_STOP || got.kind == PK_REQ_PHRASE) {
            CHECK(!pk_queue_stale(&q, &got));
        }
    }
    CHECK(stale == 2); // the old song's play and note
    CHECK(kinds[3] == PK_REQ_PHRASE);
    // 256 songs later the generation wraps; a request is still judged by equality
    for (int i = 0; i < 256; ++i) {
        pk_queue_new_song(&q);
    }
    CHECK(pk_queue_send(&q, &r) == 0);
    REQUIRE(pk_queue_take(&q, &got));
    CHECK(!pk_queue_stale(&q, &got));
}

TEST_CASE("pocket: PLAY on an empty song row stays stopped (and releases what sounded)")
{
    auto s = std::make_unique<PkSong>();
    pk_song_demo(s.get());
    PkSeq q;
    pk_seq_init(&q, 44100);
    pk_seq_play(&q, s.get(), 10); // row 0A: empty
    CHECK(!pk_seq_playing(&q));
    pk_seq_play(&q, s.get(), 0);
    CHECK(pk_seq_playing(&q));
    std::vector<PkEvent> ev(64);
    pk_seq_advance(&q, s.get(), 256, ev.data(), 64); // notes on
    pk_seq_play(&q, s.get(), 10);
    CHECK(!pk_seq_playing(&q));
    const int n = pk_seq_advance(&q, s.get(), 256, ev.data(), 64);
    int offs = 0;
    for (int i = 0; i < n; ++i) {
        offs += ev[static_cast<std::size_t>(i)].action == PK_ACT_OFF ? 1 : 0;
    }
    CHECK(offs >= 3); // lead, bass and pad released
}

TEST_CASE("pocket: panic (and so New Song and LOAD) silences the delay's echoes at once; STOP keeps them")
{
    const auto s = std::make_unique<PkSong>();
    pk_song_demo(s.get());
    for (int t = 0; t < 4; ++t) {
        s->mix.send[t] = 0xFF;
    }
    s->mix.delay_feedback = 0xE0;
    auto run = [&](bool panic, std::vector<float>& after) {
        auto e = std::make_unique<PkEngine>();
        std::vector<std::int16_t> line(2 * PK_DELAY_FRAMES(44100));
        pk_engine_init(e.get(), 44100, waves().data());
        pk_engine_set_delay(e.get(), line.data(), PK_DELAY_FRAMES(44100));
        pk_seq_play(&e->seq, s.get(), 0);
        std::vector<float> out(2 * 44100);
        pk_engine_render(e.get(), s.get(), out.data(), 44100);
        pk_seq_stop(&e->seq);
        if (panic) {
            pk_engine_panic(e.get());
        }
        after.assign(2 * 22050, 0.0f);
        pk_engine_render(e.get(), s.get(), after.data(), 22050);
        // and played again, it sounds as a fresh engine does: nothing of the old line comes back
        std::vector<float> again(2 * 44100);
        pk_seq_play(&e->seq, s.get(), 1);
        if (panic) {
            pk_engine_render(e.get(), s.get(), again.data(), 44100);
            auto f = std::make_unique<PkEngine>();
            std::vector<std::int16_t> line2(2 * PK_DELAY_FRAMES(44100));
            pk_engine_init(f.get(), 44100, waves().data());
            pk_engine_set_delay(f.get(), line2.data(), PK_DELAY_FRAMES(44100));
            std::vector<float> idle(2 * 22050); // stopped as long as the other was (its sends' glides done the same)
            pk_engine_render(f.get(), s.get(), idle.data(), 22050);
            pk_seq_play(&f->seq, s.get(), 1);
            std::vector<float> fresh(2 * 44100);
            pk_engine_render(f.get(), s.get(), fresh.data(), 44100);
            double err = 0.0, ref = 0.0;
            for (std::size_t i = 0; i < fresh.size(); ++i) {
                err += static_cast<double>(again[i] - fresh[i]) * (again[i] - fresh[i]);
                ref += static_cast<double>(fresh[i]) * fresh[i];
            }
            INFO("difference from a fresh engine ", err / ref);
            CHECK(err <= 1e-9 * ref);
        }
    };
    std::vector<float> stopped, panicked;
    run(false, stopped);
    run(true, panicked);
    float tail = 0.0f, after = 0.0f;
    for (std::size_t i = 2 * 4410; i < stopped.size(); ++i) { // from 100 ms on: past the notes' release
        tail = std::max(tail, std::fabs(stopped[i]));
        after = std::max(after, std::fabs(panicked[i]));
    }
    CHECK(tail > 0.01f); // STOP: the echoes ring on
    CHECK(after == 0.0f);
}

namespace {

// One note on a Pocket voice for `frames`, in odd blocks; its output.
std::vector<float> pocketNote(const PkInstrument& in, std::uint8_t note, int frames, int releaseAt = -1)
{
    PkVoice v;
    pk_voice_start(&v, &in, note, 0.7f, 44100, waves().data(), 22050.0f);
    std::vector<float> out(static_cast<std::size_t>(frames) * 2, 0.0f);
    for (int at = 0; at < frames; at += 97) {
        const int n = std::min(97, frames - at);
        if (releaseAt >= at && releaseAt < at + n) {
            pk_voice_render(&v, out.data() + 2 * at, static_cast<unsigned>(releaseAt - at));
            pk_voice_release(&v);
            pk_voice_render(&v, out.data() + 2 * releaseAt, static_cast<unsigned>(n - (releaseAt - at)));
        } else {
            pk_voice_render(&v, out.data() + 2 * at, static_cast<unsigned>(n));
        }
    }
    return out;
}

double energy(const std::vector<float>& a, std::size_t from, std::size_t to, int channel = -1)
{
    double e = 0.0;
    for (std::size_t i = from; i < to && i < a.size(); ++i) {
        if (channel < 0 || static_cast<int>(i & 1u) == channel) {
            e += static_cast<double>(a[i]) * a[i];
        }
    }
    return e;
}

} // namespace

TEST_CASE("pocket: an instrument's filter, pitch envelope and pan are the desktop's voice settings")
{
    struct Case {
        std::uint8_t mode, cutoff, reso;
        std::int8_t pitch;
        std::uint8_t time;
        std::int8_t pan;
        std::uint8_t lfoTarget, lfoDepth;
    };
    const Case cases[] = {
        {PK_FILTER_LOW, 0x90, 0x80, 0, 0, 0, 0, 0},     {PK_FILTER_HIGH, 0xA0, 0x20, 0, 0, 0, 0, 0},
        {PK_FILTER_BAND, 0x98, 0xC0, 0, 0, 0, 0, 0},    {PK_FILTER_OFF, 0xFF, 0x00, 24, 0x50, 0, 0, 0},
        {PK_FILTER_LOW, 0x70, 0x60, -12, 0x30, 0, 0, 0}, {PK_FILTER_OFF, 0xFF, 0x00, 0, 0, -60, 0, 0},
        {PK_FILTER_OFF, 0xFF, 0x00, 0, 0, 100, 0, 0},    {PK_FILTER_LOW, 0x80, 0x90, 0, 0, 0, PK_LFO_CUTOFF, 0xC0},
    };
    for (const Case& c : cases) {
        // a saw, something to filter; a sine under a pitch sweep (a saw's band-limited tables change with the pitch,
        // a moment apart on the two sides, and with them the harmonics: not this test's subject)
        PkInstrument in = chip(PK_WAVE, c.pitch ? 0 : 2);
        in.flt_mode = c.mode;
        in.flt_cutoff = c.cutoff;
        in.flt_reso = c.reso;
        in.pitch_amt = c.pitch;
        in.pitch_time = c.time;
        in.pan = c.pan;
        in.lfo_target = c.lfoTarget;
        in.lfo_depth = c.lfoDepth;
        in.lfo_rate = 0x90;
        const std::vector<float> a = pocketNote(in, 45, 30000);
        ChipVoice dv;
        ChipParams cp;
        cp.volume = in.volume;
        cp.shape = in.shape;
        model::VoiceSettings vs;
        vs.filter = c.mode;
        vs.cutoffDrop = static_cast<std::uint8_t>(0xFF - c.cutoff);
        vs.resonance = c.reso;
        vs.pitchAmount = c.pitch;
        vs.pitchTime = c.time;
        vs.pan = c.pan;
        vs.lfoTarget = c.lfoTarget;
        vs.lfoDepth = c.lfoDepth;
        vs.lfoRate = 0x90;
        dv.start(InstrumentType::Wave, cp, EnvelopeParams{}, 45, 0.7f, 44100, nullptr, &vs, 22050.0);
        std::vector<float> b(a.size(), 0.0f);
        for (int at = 0; at < 30000; at += 97) {
            dv.render(b.data() + 2 * at, std::min(97, 30000 - at));
        }
        INFO("mode ", int(c.mode), " cutoff ", int(c.cutoff), " pitch ", int(c.pitch), " pan ", int(c.pan), " lfo ",
             int(c.lfoTarget));
        if (c.pitch == 0) {
            double ref = 0.0;
            const double share = shareOff(a, b, ref);
            INFO("error share ", share);
            CHECK(ref > 1.0);
            CHECK(share < 1e-3);
        } else {
            // a pitch sweep: single precision (the FM-1's) and the desktop's double drift apart in phase, so the
            // two are compared as heard, window by window: the pitch (zero crossings) and the loudness
            for (int w = 0; w + 2500 <= 30000; w += 2500) {
                int za = 0, zb = 0;
                double ea = 0.0, eb = 0.0;
                for (int i = w + 1; i < w + 2500; ++i) {
                    const std::size_t k = 2 * static_cast<std::size_t>(i);
                    za += (a[k] >= 0.0f) != (a[k - 2] >= 0.0f);
                    zb += (b[k] >= 0.0f) != (b[k - 2] >= 0.0f);
                    ea += static_cast<double>(a[k]) * a[k];
                    eb += static_cast<double>(b[k]) * b[k];
                }
                INFO("window ", w, " crossings ", za, " vs ", zb, " energy ", ea, " vs ", eb);
                CHECK(std::abs(za - zb) <= 2);
                CHECK(std::abs(ea - eb) <= 0.03 * eb);
            }
        }
    }
}

TEST_CASE("pocket: the modulator's routes (ENV 2 or LFO 2: pitch, cutoff, volume, pan)")
{
    // ENV 2 held full, PITCH at +127: the note an octave up, exactly
    PkInstrument in = chip(PK_WAVE, 0);
    in.env2_a = 0;
    in.env2_s = 0xFF;
    in.route_dest[0] = PK_DEST_PITCH;
    in.route_amt[0] = 127;
    const std::vector<float> up = pocketNote(in, 45, 8000);
    const std::vector<float> octave = pocketNote(chip(PK_WAVE, 0), 57, 8000);
    double ref = 0.0;
    CHECK(shareOff(up, octave, ref) < 1e-6);

    // ENV 2 decaying to nothing, VOLUME at +127: the note follows it down; unrouted it sustains
    PkInstrument vol = chip(PK_PULSE, 0x80);
    vol.env2_a = 0;
    vol.env2_d = 0x30;
    vol.env2_s = 0;
    vol.route_dest[0] = PK_DEST_VOLUME;
    vol.route_amt[0] = 127;
    const std::vector<float> fading = pocketNote(vol, 45, 44100);
    PkInstrument plain = vol;
    plain.route_dest[0] = PK_DEST_OFF;
    const std::vector<float> held = pocketNote(plain, 45, 44100);
    CHECK(energy(fading, 2 * 30000, 2 * 44100) < 1e-6 * energy(held, 2 * 30000, 2 * 44100));
    CHECK(energy(fading, 0, 200) > 0.5 * energy(held, 0, 200)); // full at the start

    // ENV 2 full, CUTOFF at +127 on a low filter: brighter (more energy through) than the filter alone
    PkInstrument dark = chip(PK_WAVE, 2);
    dark.flt_mode = PK_FILTER_LOW;
    dark.flt_cutoff = 0x30;
    PkInstrument opened = dark;
    opened.env2_a = 0;
    opened.env2_s = 0xFF;
    opened.route_dest[1] = PK_DEST_CUTOFF;
    opened.route_amt[1] = 127;
    CHECK(energy(pocketNote(opened, 45, 8000), 0, 16000) > 2.0 * energy(pocketNote(dark, 45, 8000), 0, 16000));

    // LFO 2 (a square) to PAN: the sides take turns; the same with the modulator on ENV: centred
    PkInstrument pan = chip(PK_PULSE, 0x80);
    pan.mod_type = PK_MOD_LFO;
    pan.lfo2_shape = 2;
    pan.lfo2_rate = 0x90;
    pan.lfo2_depth = 0xFF;
    pan.route_dest[0] = PK_DEST_PAN;
    pan.route_amt[0] = 127;
    const std::vector<float> p = pocketNote(pan, 45, 44100);
    const double l = energy(p, 0, 2 * 1000, 0), r = energy(p, 0, 2 * 1000, 1);
    CHECK(r > 10.0 * l + 1e-9); // the square's top: right
    PkInstrument still = pan;
    still.env2_a = 0;
    still.env2_s = 0xFF;
    still.mod_type = PK_MOD_ENV; // ENV 2 at 1: right, all the time
    const std::vector<float> q = pocketNote(still, 45, 8000);
    CHECK(energy(q, 0, 16000, 0) < 1e-9);
    // nothing routed: exactly the plain voice (the modulator costs nothing then)
    PkInstrument idle = chip(PK_PULSE, 0x80);
    idle.mod_type = PK_MOD_LFO;
    idle.route_dest[0] = PK_DEST_PITCH; // a destination without an amount: off
    CHECK(pocketNote(idle, 45, 4000) == pocketNote(chip(PK_PULSE, 0x80), 45, 4000));
}

TEST_CASE("pocket: an instrument's glide makes the same events as 0G on every step")
{
    auto withGlide = std::make_unique<PkSong>(), with0G = std::make_unique<PkSong>();
    for (PkSong* s : {withGlide.get(), with0G.get()}) {
        pk_song_clear(s);
        s->instruments[0] = pk_instrument(PK_PULSE, "LEAD");
        const std::uint8_t notes[4] = {48, 55, 52, 60};
        for (int i = 0; i < 4; ++i) {
            s->phrases[0].steps[i * 2].note = notes[i];
            s->phrases[0].steps[i * 2].instrument = 0;
        }
        s->rows[0][0] = 0;
    }
    withGlide->instruments[0].glide = 0x08;
    for (int i = 0; i < 4; ++i) { // (step 0 too: the phrase loops, and its first note glides from the last)
        with0G->phrases[0].steps[i * 2].cmd = PK_CMD_GLIDE;
        with0G->phrases[0].steps[i * 2].cmd_value = 0x08;
    }
    auto events = [](const PkSong* s) {
        PkSeq q;
        pk_seq_init(&q, 44100);
        pk_seq_play(&q, s, 0);
        std::vector<PkEvent> ev(64);
        std::vector<std::tuple<std::uint32_t, int, int, int, int>> out;
        std::uint32_t at = 0;
        for (int b = 0; b < 400; ++b, at += 256) {
            const int n = pk_seq_advance(&q, s, 256, ev.data(), 64);
            for (int i = 0; i < n; ++i) {
                const PkEvent& e = ev[static_cast<std::size_t>(i)];
                out.emplace_back(at + e.frame, e.action, e.note, e.pitch, e.legato);
            }
        }
        return out;
    };
    const auto a = events(withGlide.get()), b = events(with0G.get());
    CHECK(a.size() == b.size());
    CHECK(a == b);
    int legato = 0;
    for (const auto& e : a) {
        legato += std::get<4>(e);
    }
    CHECK(legato >= 3); // every note after the very first glides in
}

TEST_CASE("pocket: 0I on a new note starts it silent and rises past its step (the desktop's, decision 0076)")
{
    // the Pocket and the desktop sequencer, event for event, on a phrase of fades
    auto pk = std::make_unique<PkSong>();
    pk_song_clear(pk.get());
    pk->instruments[0] = pk_instrument(PK_PULSE, "A");
    const std::uint8_t notes[8] = {48, PK_NOTE_EMPTY, 52, 55, PK_NOTE_EMPTY, 48, PK_NOTE_EMPTY, 60};
    const std::uint8_t cmds[8] = {PK_CMD_FADE_IN, PK_CMD_NONE, PK_CMD_FADE_IN, PK_CMD_FADE_OUT, PK_CMD_FADE_IN,
                                  PK_CMD_FADE_IN, PK_CMD_CUT, PK_CMD_FADE_IN};
    const std::uint8_t vals[8] = {0x10, 0, 0x60, 0x08, 0x20, 0x04, 0x83, 0x30};
    for (int i = 0; i < 8; ++i) {
        PkStep& st = pk->phrases[0].steps[i * 2];
        st.note = notes[i];
        st.instrument = 0;
        st.cmd = cmds[i];
        st.cmd_value = vals[i];
    }
    pk->rows[0][0] = 0;
    const auto song = toDesktop(*pk);
    PkSeq q;
    pk_seq_init(&q, 44100);
    Sequencer d(44100);
    pk_seq_play(&q, pk.get(), 0);
    d.play(*song, 0);
    std::vector<PkEvent> pe(64);
    std::vector<StepEvent> de(64);
    std::vector<std::tuple<std::uint64_t, int, int>> a, b; // frame, action, level
    for (std::uint64_t at = 0; at < 44100u * 4u; at += 300) {
        const int ca = pk_seq_advance(&q, pk.get(), 300, pe.data(), 64);
        const int cb = d.advance(*song, 300, de);
        for (int i = 0; i < ca; ++i) {
            a.emplace_back(at + pe[static_cast<std::size_t>(i)].frame, pe[static_cast<std::size_t>(i)].action,
                           pe[static_cast<std::size_t>(i)].level);
        }
        for (int i = 0; i < cb; ++i) {
            b.emplace_back(at + de[static_cast<std::size_t>(i)].frame, pkAction(de[static_cast<std::size_t>(i)].action),
                           de[static_cast<std::size_t>(i)].level);
        }
    }
    CHECK(a == b);
    // and the first note did start silent
    REQUIRE(!a.empty());
    CHECK(std::get<1>(a[0]) == PK_ACT_ON);
    CHECK(std::get<2>(a[0]) == 0);
}
