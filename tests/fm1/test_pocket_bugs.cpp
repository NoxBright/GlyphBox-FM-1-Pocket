// What the bug pass after 0.2 beta found: each of these failed before its fix.
#include "../../fm1/core/pocket.h"
#include "../../fm1/core/pk_file.h"
#include "../../fm1/ui/pk_ui.h"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

namespace {
constexpr unsigned kRate = 44100;

const std::vector<std::int16_t>& tables()
{
    static const std::vector<std::int16_t> t = [] {
        std::vector<std::int16_t> w(PK_WAVES_LEN);
        pk_waves_build(w.data());
        return w;
    }();
    return t;
}

PkVoice start(const PkInstrument& in, int note)
{
    PkVoice v{};
    pk_voice_start(&v, &in, static_cast<std::uint8_t>(note), 1.0f, kRate, tables().data(), 22050.0f);
    return v;
}

std::vector<float> run(PkVoice& v, unsigned frames)
{
    std::vector<float> out(2 * frames, 0.0f);
    pk_voice_render(&v, out.data(), frames);
    return out;
}

double power(const std::vector<float>& v, std::size_t from, std::size_t to)
{
    double e = 0.0;
    for (std::size_t i = 2 * from; i < 2 * to; ++i) {
        e += static_cast<double>(v[i]) * v[i];
    }
    return e / static_cast<double>(to - from);
}

struct Played {
    std::unique_ptr<PkSong> s = std::make_unique<PkSong>();
    std::unique_ptr<PkEngine> e = std::make_unique<PkEngine>();
    Played()
    {
        pk_song_clear(s.get());
        s->tempo = 150; // a step: 4410 frames
        pk_engine_init(e.get(), kRate, tables().data());
    }
    void note(int step, int n, int instrument)
    {
        s->phrases[0].steps[step].note = static_cast<std::uint8_t>(n);
        s->phrases[0].steps[step].instrument = static_cast<std::uint8_t>(instrument);
    }
    std::vector<float> play(unsigned frames)
    {
        std::vector<float> out(2 * frames);
        pk_seq_play_phrase(&e->seq, s.get(), 0, 0);
        pk_engine_render(e.get(), s.get(), out.data(), frames);
        return out;
    }
};
} // namespace

TEST_CASE("pocket bugs: a third note on a track does not cut the first one's long release with a click")
{
    Played p;
    PkInstrument& in = p.s->instruments[0];
    in = pk_instrument(PK_WAVE, "SINE"); // (a sine has no steps of its own)
    in.attack = 0x10;
    in.release = 0xC0;
    for (int i = 0; i < 6; ++i) {
        p.note(i, 40 + i, 0);
    }
    const auto o = p.play(4410 * 6);
    float jump = 0.0f;
    for (std::size_t i = 1; i < o.size() / 2; ++i) {
        jump = std::max(jump, std::fabs(o[2 * i] - o[2 * i - 2]));
    }
    CHECK(jump < 0.04f); // (three sines at most: 0.02 a frame)
}

TEST_CASE("pocket bugs: RESO goes back when what moves it is back at zero")
{
    PkInstrument in = pk_instrument(PK_PULSE, "R");
    in.flt_mode = PK_FILTER_LOW;
    in.flt_cutoff = 0x80;
    PkInstrument moved = in;
    moved.env2_d = 0x01; // up for one step of 16 frames, then 0
    moved.matrix[PK_SRC_ENV2][PK_DST_RESO] = 127;
    PkVoice a = start(in, 45), b = start(moved, 45);
    run(a, 4410);
    run(b, 4410);
    CHECK(b.flt_k == doctest::Approx(a.flt_k));
}

TEST_CASE("pocket bugs: ENV 2 with no release falls as the note ends")
{
    PkInstrument in = pk_instrument(PK_PULSE, "E");
    in.release = 0x80;
    in.env2_s = 0xFF;
    in.env2_r = 0;
    in.matrix[PK_SRC_ENV2][PK_DST_PITCH] = 127;
    PkVoice v = start(in, 45);
    run(v, 1000);
    CHECK(v.mod_pitch == doctest::Approx(12.0f));
    pk_voice_release(&v);
    run(v, 1000);
    CHECK(v.mod_pitch == 0.0f);
}

TEST_CASE("pocket bugs: CEPH's warps come in gradually from 00")
{
    PkInstrument in = pk_instrument(PK_CEPH, "C");
    in.engine[PK_CP_POSITION] = 0xFF;
    for (int warp = 0; warp < PK_CW_WARPS; ++warp) {
        in.engine[PK_CP_WARP] = static_cast<std::uint8_t>(warp);
        in.engine[PK_CP_AMOUNT] = 0;
        PkVoice a = start(in, 33);
        const auto none = run(a, 4000);
        PkVoice b = start(in, 33);
        b.cp_amount = 0.0001f;
        pk_voice_set_pitch(&b, 1e-6f); // (worked out again)
        const auto hardly = run(b, 4000);
        double off = 0.0;
        for (std::size_t i = 0; i < none.size(); ++i) {
            off += std::pow(static_cast<double>(none[i]) - hardly[i], 2);
        }
        INFO("warp ", warp);
        CHECK(off / 4000.0 < 0.01 * power(none, 0, 4000));
    }
}

TEST_CASE("pocket bugs: GROVE keeps its high tones through a fall in pitch at its start")
{
    PkInstrument in = pk_instrument(PK_GROVE, "G");
    in.engine[PK_GB_MATERIAL] = 0;
    in.engine[PK_GB_HARD] = 0xFF;
    in.engine[PK_GB_DAMP] = 0;
    PkInstrument drop = in;
    drop.pitch_amt = 48;
    drop.pitch_time = 0;
    PkVoice a = start(in, 72), b = start(drop, 72);
    run(a, 4000);
    run(b, 4000);
    CHECK(a.gv_live == b.gv_live);
}

TEST_CASE("pocket bugs: a gliding instrument's note after another instrument's is its own, not the old voice moved")
{
    Played p;
    p.s->instruments[0] = pk_instrument(PK_PULSE, "A");
    p.s->instruments[1] = pk_instrument(PK_WAVE, "B");
    p.s->instruments[1].glide = 0x10;
    p.note(0, 45, 0);
    p.note(1, 50, 1);
    p.play(4410 + 1000);
    const PkTrackVoices& t = p.e->tracks[0];
    CHECK(t.voice[t.main].type == PK_WAVE);
}

TEST_CASE("pocket bugs: a gliding note after one that has died away is heard")
{
    for (const int type : {PK_PULSE, PK_GROVE}) {
        Played p;
        PkInstrument& in = p.s->instruments[0];
        in = pk_instrument(static_cast<std::uint8_t>(type), "P");
        in.glide = 0x20;
        in.engine[PK_GB_DAMP] = type == PK_GROVE ? 0xFF : 0;
        if (type == PK_PULSE) {
            in.decay = 0x18;
            in.sustain = 0;
        }
        p.note(0, 45, 0);
        p.note(8, 50, 0);
        const auto o = p.play(4410 * 9);
        INFO("type ", type);
        CHECK(power(o, 4410 * 8, 4410 * 8 + 1500) > 0.1 * power(o, 0, 1500));
    }
}

TEST_CASE("pocket bugs: a note swept for minutes stays at the top of its range")
{
    PkInstrument in = pk_instrument(PK_PULSE, "S");
    in.sweep = 127;
    PkVoice v = start(in, 60);
    v.sweep = 1000.0f; // half a minute on
    for (int i = 0; i < 60; ++i) {
        run(v, kRate);
        REQUIRE(v.inc > 0.48f);
    }
}

TEST_CASE("pocket bugs: an amount on a TO row goes through zero, and a target does not take another's amount")
{
    PkUi ui;
    auto s = std::make_unique<PkSong>();
    PkSeq q;
    pk_song_clear(s.get());
    pk_seq_init(&q, kRate);
    pk_ui_init(&ui, nullptr, tables().data(), 0);
    PkInstrument& in = s->instruments[0];
    in = pk_instrument(PK_PULSE, "T");
    in.matrix[PK_SRC_LFO1][PK_DST_PITCH] = 2;
    ui.tab = PK_SCR_INSTRUMENT;
    auto turn = [&](int enc, int d) {
        PkInput i{};
        i.key_down = -1;
        i.enc[enc] = static_cast<std::int8_t>(d);
        pk_ui_input(&ui, s.get(), &q, &i);
    };
    PkInput press{};
    press.key_down = -1;
    press.pressed = 1u << PK_B_LFO;
    pk_ui_input(&ui, s.get(), &q, &press);
    turn(PK_E_ROW, 1);
    for (int i = 0; i < 4; ++i) {
        turn(PK_E_K2, -1);
    }
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_PITCH] < 0);
    in.matrix[PK_SRC_LFO1][PK_DST_VOLUME] = 33;
    turn(PK_E_K1, 1);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_VOLUME] == 33);
}

TEST_CASE("pocket bugs: a key's own note tells where in the table it is (DETAIL's picture), another engine's does not")
{
    PkInstrument in = pk_instrument(PK_CEPH, "C");
    in.engine[PK_CP_POSITION] = 0xFF;
    PkVoice v = start(in, 45), other = start(pk_instrument(PK_PULSE, "P"), 45);
    run(v, 100);
    CHECK(pk_voice_position(&v) == 0xFF);
    CHECK(pk_voice_position(&other) == -1);
}

// ---- the code review's, after the bug pass

TEST_CASE("pocket bugs: a song saved by 0.1 keeps its delay's time (the knob's curve is another now)")
{
    auto s = std::make_unique<PkSong>(), back = std::make_unique<PkSong>();
    pk_song_clear(s.get());
    for (const int was : {0, 0x40, 0xA0, 0xC0, 0xFF}) {
        s->mix.delay_time = static_cast<std::uint8_t>(was);
        std::vector<std::uint8_t> bytes;
        pk_song_write(s.get(), [](void* c, const std::uint8_t* b, std::uint32_t n) {
            auto* v = static_cast<std::vector<std::uint8_t>*>(c);
            v->insert(v->end(), b, b + n);
        }, &bytes);
        REQUIRE(pk_song_read(back.get(), bytes.data(), static_cast<std::uint32_t>(bytes.size())) == 0);
        CHECK(back->mix.delay_time == was); // (saved now: as it is)
        bytes.pop_back(); // as 0.1 wrote the mix: no delay sync at its end
        bytes[6] = 86;
        REQUIRE(pk_song_read(back.get(), bytes.data(), static_cast<std::uint32_t>(bytes.size())) == 0);
        const float ms = std::min(500.0f, 20.0f * std::pow(2.0f, 5.6438562f * static_cast<float>(was) / 255.0f));
        INFO("byte ", was);
        CHECK(pk_fx_delay_ms(back->mix.delay_time) == doctest::Approx(ms).epsilon(0.01));
    }
}

TEST_CASE("pocket bugs: a gliding GROVE note is heard after a high one that has died away")
{
    Played p;
    PkInstrument& in = p.s->instruments[0];
    in = pk_instrument(PK_GROVE, "G"); // a bar: its highest tones are past hearing up here
    in.glide = 0x20;
    in.engine[PK_GB_DAMP] = 0xFF;
    p.note(0, 84, 0);
    p.note(8, 72, 0);
    const auto o = p.play(4410 * 9);
    CHECK(power(o, 4410 * 8, 4410 * 8 + 1500) > 0.1 * power(o, 0, 1500));
}

TEST_CASE("pocket bugs: a glide from a note that has died away keeps the line's volume")
{
    Played p;
    PkInstrument& in = p.s->instruments[0];
    in = pk_instrument(PK_PULSE, "P");
    in.decay = 0x18;
    in.sustain = 0;
    in.glide = 0xFF;
    p.note(0, 45, 0);
    p.s->phrases[0].steps[0].volume = 0x40;
    p.s->phrases[0].steps[0].flags = PK_HAS_VOLUME;
    p.note(8, 45, 0);
    const auto o = p.play(4410 * 9);
    CHECK(power(o, 4410 * 8, 4410 * 8 + 1500) / power(o, 0, 1500) == doctest::Approx(1.0).epsilon(0.1));
}

TEST_CASE("pocket bugs: a target turned into another stays the one being turned")
{
    PkUi ui;
    auto s = std::make_unique<PkSong>();
    PkSeq q;
    pk_song_clear(s.get());
    pk_seq_init(&q, kRate);
    pk_ui_init(&ui, nullptr, tables().data(), 0);
    PkInstrument& in = s->instruments[0];
    in = pk_instrument(PK_PULSE, "T");
    in.matrix[PK_SRC_LFO1][PK_DST_PITCH] = 40;
    in.matrix[PK_SRC_LFO1][PK_DST_VOLUME] = 33;
    ui.tab = PK_SCR_INSTRUMENT;
    PkInput i{};
    i.key_down = -1;
    i.pressed = 1u << PK_B_LFO;
    pk_ui_input(&ui, s.get(), &q, &i);
    i.pressed = 0;
    i.enc[PK_E_ROW] = 1;
    pk_ui_input(&ui, s.get(), &q, &i);
    i.enc[PK_E_ROW] = 0;
    i.enc[PK_E_K1] = 1;
    for (int k = 0; k < 9; ++k) {
        pk_ui_input(&ui, s.get(), &q, &i);
    }
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_VOLUME] == 33);
    CHECK(in.matrix[PK_SRC_LFO1][PK_DST_RESO] == 40); // as far as the other lets it
}

TEST_CASE("pocket bugs: a held note that has died away costs nothing more, and is nowhere in its table")
{
    for (const int type : {PK_PULSE, PK_CEPH, PK_GROVE}) {
        PkInstrument in = pk_instrument(static_cast<std::uint8_t>(type), "H");
        if (type == PK_GROVE) {
            in.engine[PK_GB_DAMP] = 0xFF;
        } else {
            in.decay = 0x18;
            in.sustain = 0;
        }
        in.flt_mode = PK_FILTER_LOW; // (its ringing heard to the end)
        in.flt_reso = 0xFF;
        in.flt_cutoff = 0x80;
        PkVoice v = start(in, 45);
        const auto o = run(v, 2 * kRate);
        INFO("type ", type);
        CHECK(pk_voice_position(&v) == -1);
        CHECK(!pk_voice_active(&v));
        CHECK(power(o, 0, 2000) > 0.0);
        float end = 0.0f; // the last sound before the silence: too little to click
        for (const float y : o) {
            end = y != 0.0f ? std::fabs(y) : end;
        }
        CHECK(end < 1e-4f);
    }
}

TEST_CASE("pocket bugs: a note played by hand goes through its track: its send to the delay, its volume; muted, it is heard")
{
    auto play = [](int track, auto&& set) { // a key held 50 ms; a second
        Played p;
        std::vector<std::int16_t> line(2 * PK_DELAY_FRAMES(kRate));
        pk_engine_set_delay(p.e.get(), line.data(), PK_DELAY_FRAMES(kRate));
        p.s->instruments[0] = pk_instrument(PK_PULSE, "K");
        set(p.s->mix);
        std::vector<float> out(2 * kRate);
        pk_engine_key(p.e.get(), p.s.get(), track, 0, 60);
        pk_engine_render(p.e.get(), p.s.get(), out.data(), 2205);
        pk_engine_key_release(p.e.get());
        pk_engine_render(p.e.get(), p.s.get(), out.data() + 2 * 2205, kRate - 2205);
        return out;
    };
    const auto dry = play(3, [](PkMix&) {});
    const auto sent = play(3, [](PkMix& m) { m.send[3] = 0x80; });
    const auto other = play(2, [](PkMix& m) { m.send[3] = 0x80; });
    CHECK(power(dry, 0, 2205) > 0.0);
    CHECK(power(dry, 10000, 20000) == 0.0);
    CHECK(power(sent, 10000, 20000) > 1e-5); // the echo, a quarter of a second on
    CHECK(power(other, 10000, 20000) == 0.0);
    CHECK(power(play(3, [](PkMix& m) { m.volume[3] = 0; }), 100, kRate) == 0.0);
    CHECK(power(play(3, [](PkMix& m) { m.mute = 1u << 3; }), 0, 2205) > 0.5 * power(dry, 0, 2205));
}

TEST_CASE("pocket bugs: an engine chosen for an empty instrument sounds, in every slot; one saved silent is mended")
{
    auto s = std::make_unique<PkSong>(), back = std::make_unique<PkSong>();
    PkUi ui;
    PkSeq q;
    pk_seq_init(&q, kRate);
    for (int slot = 4; slot < PK_INSTRUMENTS; ++slot) {
        for (int engine = PK_ENG_WAVES; engine < PK_ENG_MIDI; ++engine) {
            pk_song_starter(s.get()); // as a new song has them: 04 on are empty
            pk_ui_init(&ui, nullptr, tables().data(), 0);
            ui.screen = ui.tab = PK_SCR_INSTRUMENT;
            ui.instrument = static_cast<std::uint8_t>(slot);
            PkInput i{};
            i.key_down = -1;
            i.enc[PK_E_ROW] = 1; // TYPE
            pk_ui_input(&ui, s.get(), &q, &i);
            i.enc[PK_E_ROW] = 0;
            i.enc[PK_E_K1] = static_cast<std::int8_t>(engine);
            pk_ui_input(&ui, s.get(), &q, &i);
            REQUIRE(pk_engine_of(s->instruments[slot].type) == engine);
            PkVoice v = start(s->instruments[slot], 57);
            INFO("instrument ", slot, " engine ", engine);
            CHECK(power(run(v, 4000), 0, 4000) > 0.001);
        }
    }
    PkInstrument& in = s->instruments[7]; // as it was left before: an engine, all it shares with the others 0
    in = PkInstrument{};
    in.type = PK_PULSE;
    in.shape = 0x80;
    std::vector<std::uint8_t> bytes;
    pk_song_write(s.get(), [](void* c, const std::uint8_t* b, std::uint32_t n) {
        auto* v = static_cast<std::vector<std::uint8_t>*>(c);
        v->insert(v->end(), b, b + n);
    }, &bytes);
    REQUIRE(pk_song_read(back.get(), bytes.data(), static_cast<std::uint32_t>(bytes.size())) == 0);
    PkVoice v = start(back->instruments[7], 57);
    CHECK(power(run(v, 4000), 0, 4000) > 0.001);
    CHECK(back->instruments[8].type == PK_NONE);
}
