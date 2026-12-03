// GlyphBox Pocket engine, sequencer, and audio request queue tests.

#include "../../fm1/core/pocket.h"
#include "../../fm1/core/pk_queue.h"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <cstdint>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace {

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

std::vector<std::int16_t>& waves()
{
    static std::vector<std::int16_t> t = [] {
        std::vector<std::int16_t> v(PK_WAVES_LEN);
        pk_waves_build(v.data());
        return v;
    }();
    return t;
}

PkInstrument chip(int type, int shape)
{
    PkInstrument in = pk_instrument(static_cast<std::uint8_t>(type), "T");
    in.shape = static_cast<std::uint8_t>(shape);
    return in;
}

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

TEST_CASE("pocket: LFO 1 on a pulse's DUTY (its engine row) moves the width; other engines have no DUTY")
{
    PkInstrument in = chip(PK_PULSE, 0x80);
    in.matrix[PK_SRC_LFO1][PK_DST_ENG1] = 0x40;
    in.lfo_shape = 2; // square: the duty jumps between two widths
    in.lfo_rate = 0x80;
    PkVoice pv{};
    pk_voice_start(&pv, &in, 45, 1.0f, 44100, waves().data(), 22050.0f);
    const float base = pv.duty;
    std::vector<float> out(2 * 100);
    pk_voice_render(&pv, out.data(), 100); // the square's first half: up
    CHECK(pv.duty == doctest::Approx(base + 0.5f * (64.0f / 127.0f)).epsilon(1e-4));
    PkInstrument wave = chip(PK_WAVE, 0);
    wave.matrix[PK_SRC_LFO1][PK_DST_ENG1] = 0x7F;
    pk_voice_start(&pv, &wave, 45, 1.0f, 44100, waves().data(), 22050.0f);
    CHECK(pv.mx_on == 0);
    CHECK(std::string(pk_engine_dest_name(PK_PULSE, 0)) == "DUTY");
    CHECK(pk_engine_dest_name(PK_WAVE, 0) == nullptr); // (a pulse's only)
    CHECK(std::string(pk_engine_dest_name(PK_WAVE, 1)) == "FOLD");
    CHECK(std::string(pk_engine_dest_name(PK_NOISE, 1)) == "FOLD");
    CHECK(pk_engine_dest_name(PK_NONE, 0) == nullptr);
    CHECK(pk_engine_dest_name(PK_NONE, 1) == nullptr);
    CHECK(pk_engine_of(PK_PULSE) == PK_ENG_WAVES);
    CHECK(pk_engine_of(PK_NOISE) == PK_ENG_WAVES);
    CHECK(pk_engine_of(PK_NONE) == PK_ENG_NONE);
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

TEST_CASE("pocket: the delay's TIME spans 20 to 500 ms; SYNC is a note value at the tempo, at most 500 ms")
{
    CHECK(pk_fx_delay_ms(0x00) == doctest::Approx(20.0f));
    CHECK(pk_fx_delay_ms(0xFF) == doctest::Approx(500.0f).epsilon(1e-3));
    CHECK(pk_fx_delay_ms(0xC8) == doctest::Approx(250.0f).epsilon(0.02));
    for (int v = 1; v < 256; ++v) {
        CHECK(pk_fx_delay_ms(static_cast<std::uint8_t>(v)) > pk_fx_delay_ms(static_cast<std::uint8_t>(v - 1)));
    }
    CHECK(pk_fx_delay_note(0x00) == 0);
    CHECK(pk_fx_delay_note(0xFF) == 11);
    PkMix m{};
    m.delay_time = 0xC8;
    CHECK(pk_fx_delay_time_ms(&m, 120) == pk_fx_delay_ms(0xC8));
    m.delay_sync = 1;
    for (int n = 0; n < 12; ++n) {
        m.delay_time = static_cast<std::uint8_t>((n * 255 + 5) / 11); // what a click of K1 sets
        CHECK(pk_fx_delay_note(m.delay_time) == n);
    }
    m.delay_time = (6 * 255 + 5) / 11; // 1/8 at 120 BPM: 250 ms
    CHECK(pk_fx_delay_time_ms(&m, 120) == doctest::Approx(250.0f));
    m.delay_time = (3 * 255 + 5) / 11; // 1/4 at 140 BPM: 428.6 ms
    CHECK(pk_fx_delay_time_ms(&m, 140) == doctest::Approx(60000.0f / 140.0f));
    m.delay_time = 0; // 1/1 at 120: 2 s, longer than the line
    CHECK(pk_fx_delay_time_ms(&m, 120) == doctest::Approx(500.0f));
}

TEST_CASE("pocket: a new delay TIME glides as tape would, never faster than a quarter of the speed, and arrives")
{
    const auto s = std::make_unique<PkSong>();
    pk_song_demo(s.get());
    for (int t = 0; t < 4; ++t) {
        s->mix.send[t] = 0xFF;
    }
    s->mix.delay_feedback = 0xE0;
    s->mix.delay_time = 0x00;
    auto e = std::make_unique<PkEngine>();
    std::vector<std::int16_t> line(2 * PK_DELAY_FRAMES(44100));
    pk_engine_init(e.get(), 44100, waves().data());
    pk_engine_set_delay(e.get(), line.data(), PK_DELAY_FRAMES(44100));
    pk_seq_play(&e->seq, s.get(), 0);
    std::vector<float> out(2 * 4410);
    pk_engine_render(e.get(), s.get(), out.data(), 4410);
    CHECK(e->delay.time_frames == doctest::Approx(44100.0f * 0.020f));
    s->mix.delay_time = 0xFF; // 20 -> 500 ms
    const float target = 44100.0f * pk_fx_delay_ms(0xFF) / 1000.0f;
    float was = e->delay.time_frames, most = 0.0f;
    int frames = 0;
    while (e->delay.time_frames != target && frames < 4 * 44100) {
        pk_engine_render(e.get(), s.get(), out.data(), 64);
        most = std::max(most, (e->delay.time_frames - was) / 64.0f);
        was = e->delay.time_frames;
        frames += 64;
    }
    CHECK(e->delay.time_frames == target); // there, exactly
    CHECK(most <= 0.25f + 1e-4f);         // a quarter of the speed at most: no chirp
    const float held = (target - 882.0f) / 0.25f; // ~84700 frames (1.9 s) at a quarter of the speed
    CHECK(frames > held - 64);
    CHECK(frames < held + 44100 / 2); // then the last of it (60 ms a step of e) in under half a second
}

TEST_CASE("pocket: the matrix (ENV 2 and LFO 2 on pitch, cutoff, volume, pan)")
{
    // ENV 2 held full, PITCH at +7F: the note an octave up, exactly
    PkInstrument in = chip(PK_WAVE, 0);
    in.env2_a = 0;
    in.env2_s = 0xFF;
    in.matrix[PK_SRC_ENV2][PK_DST_PITCH] = 127;
    const std::vector<float> up = pocketNote(in, 45, 8000);
    const std::vector<float> octave = pocketNote(chip(PK_WAVE, 0), 57, 8000);
    double ref = 0.0;
    CHECK(shareOff(up, octave, ref) < 1e-6);
    // -7F: an octave down
    in.matrix[PK_SRC_ENV2][PK_DST_PITCH] = -127;
    CHECK(shareOff(pocketNote(in, 57, 8000), pocketNote(chip(PK_WAVE, 0), 45, 8000), ref) < 1e-6);

    // ENV 2 decaying to nothing, VOLUME at +7F: the note follows it down; with no cell it sustains
    PkInstrument vol = chip(PK_PULSE, 0x80);
    vol.env2_a = 0;
    vol.env2_d = 0x30;
    vol.env2_s = 0;
    vol.matrix[PK_SRC_ENV2][PK_DST_VOLUME] = 127;
    const std::vector<float> fading = pocketNote(vol, 45, 44100);
    PkInstrument plain = vol;
    plain.matrix[PK_SRC_ENV2][PK_DST_VOLUME] = 0;
    const std::vector<float> held = pocketNote(plain, 45, 44100);
    CHECK(energy(fading, 2 * 30000, 2 * 44100) < 1e-6 * energy(held, 2 * 30000, 2 * 44100));
    CHECK(energy(fading, 0, 200) > 0.5 * energy(held, 0, 200)); // full at the start

    // ENV 2 full, CUTOFF at +7F on a low filter: brighter (more energy through) than the filter alone; RESO at
    // +7F on it: a peak, more again; with the filter off neither does anything
    PkInstrument dark = chip(PK_WAVE, 2);
    dark.flt_mode = PK_FILTER_LOW;
    dark.flt_cutoff = 0x30;
    PkInstrument opened = dark;
    opened.env2_a = 0;
    opened.env2_s = 0xFF;
    opened.matrix[PK_SRC_ENV2][PK_DST_CUTOFF] = 127;
    CHECK(energy(pocketNote(opened, 45, 8000), 0, 16000) > 2.0 * energy(pocketNote(dark, 45, 8000), 0, 16000));
    PkInstrument peaked = dark;
    peaked.flt_cutoff = 0x60;
    PkInstrument flat = peaked;
    peaked.env2_a = 0;
    peaked.env2_s = 0xFF;
    peaked.matrix[PK_SRC_ENV2][PK_DST_RESO] = 127;
    CHECK(energy(pocketNote(peaked, 45, 8000), 0, 16000) > 1.5 * energy(pocketNote(flat, 45, 8000), 0, 16000));
    PkInstrument off = opened;
    off.flt_mode = PK_FILTER_OFF;
    off.matrix[PK_SRC_ENV2][PK_DST_RESO] = 127;
    PkInstrument bare = chip(PK_WAVE, 2);
    bare.flt_cutoff = 0x30;
    CHECK(pocketNote(off, 45, 4000) == pocketNote(bare, 45, 4000));

    // LFO 2 (a square) to PAN: the sides take turns; ENV 2 (held at 1) to PAN: right, all the time
    PkInstrument pan = chip(PK_PULSE, 0x80);
    pan.lfo2_shape = 2;
    pan.lfo2_rate = 0x90;
    pan.matrix[PK_SRC_LFO2][PK_DST_PAN] = 127;
    const std::vector<float> p = pocketNote(pan, 45, 44100);
    const double l = energy(p, 0, 2 * 1000, 0), r = energy(p, 0, 2 * 1000, 1);
    CHECK(r > 10.0 * l + 1e-9); // the square's top: right
    PkInstrument still = chip(PK_PULSE, 0x80);
    still.env2_a = 0;
    still.env2_s = 0xFF;
    still.matrix[PK_SRC_ENV2][PK_DST_PAN] = 127;
    const std::vector<float> q = pocketNote(still, 45, 8000);
    CHECK(energy(q, 32, 16000, 0) < 1e-9); // (past the first 16 frames: PAN ramps there)
    // nothing in the matrix, or only on what this instrument has not (a noise has no DUTY): the plain voice
    PkInstrument idle = chip(PK_NOISE, 0);
    idle.matrix[PK_SRC_LFO1][PK_DST_ENG1] = 0x40;
    idle.matrix[PK_SRC_LFO2][PK_DST_ENG1] = -0x40;
    CHECK(pocketNote(idle, 45, 4000) == pocketNote(chip(PK_NOISE, 0), 45, 4000));
}

namespace {

// how much of a signal's energy differs from itself `lag` frames later (left channel)
double lagged(const std::vector<float>& a, std::size_t from, std::size_t to, std::size_t lag)
{
    double d = 0.0, e = 0.0;
    for (std::size_t i = from; i < to; ++i) {
        const double x = a[2 * i], y = a[2 * (i + lag)];
        d += (x - y) * (x - y);
        e += x * x;
    }
    return d / (e + 1e-30);
}

// the energy of the frame-to-frame change: a measure of the high harmonics
double edges(const std::vector<float>& a, std::size_t from, std::size_t to)
{
    double e = 0.0;
    for (std::size_t i = from + 1; i < to; ++i) {
        const double dx = a[2 * i] - a[2 * (i - 1)];
        e += dx * dx;
    }
    return e;
}

} // namespace

TEST_CASE("pocket WAVES: SUB adds a square an octave down; DETUNE beats (not on a noise); FOLD brightens")
{
    // note 57 (440 Hz): a period of 100.23 frames. A sine repeats after one; with SUB only after two
    const PkInstrument sine = chip(PK_WAVE, 0);
    PkInstrument sub = sine;
    sub.engine[PK_WV_SUB] = 0xFF;
    const auto plain = pocketNote(sine, 57, 8000), low = pocketNote(sub, 57, 8000);
    CHECK(lagged(plain, 2000, 6000, 100) < 0.01);
    CHECK(lagged(low, 2000, 6000, 100) > 0.5);
    CHECK(lagged(low, 2000, 6000, 200) < 0.05);
    // nothing of WAVES' own set: exactly the voice as it was
    PkInstrument zero = sine;
    zero.engine[PK_WV_DUTY_KEPT] = 0x30; // (a kept duty is not a sound)
    CHECK(pocketNote(zero, 57, 8000) == plain);

    // DETUNE FF: two sines a semitone apart beat 13 times a second: the level swells and dies
    PkInstrument det = sine;
    det.engine[PK_WV_DETUNE] = 0xFF;
    const auto beat = pocketNote(det, 57, 22050);
    double lo = 1e9, hi = 0.0;
    for (std::size_t w = 0; w + 441 <= 22050; w += 441) { // 10 ms windows
        const double e = energy(beat, 2 * w, 2 * (w + 441));
        lo = std::min(lo, e);
        hi = std::max(hi, e);
    }
    CHECK(hi > 10.0 * lo);
    PkInstrument noisy = chip(PK_NOISE, PK_NOISE_WHITE);
    PkInstrument noisyDet = noisy;
    noisyDet.engine[PK_WV_DETUNE] = 0xFF;
    CHECK(pocketNote(noisyDet, 57, 4000) == pocketNote(noisy, 57, 4000));

    // FOLD FF: the sine folded over and over, far brighter
    PkInstrument folded = sine;
    folded.engine[PK_WV_FOLD] = 0xFF;
    const auto bright = pocketNote(folded, 45, 8000), dull = pocketNote(chip(PK_WAVE, 0), 45, 8000);
    CHECK(edges(bright, 1000, 7000) > 8.0 * edges(dull, 1000, 7000));
    // the matrix's FOLD (ENV 2 held full at +7F) is the same as FOLD FF
    PkInstrument routed = sine;
    routed.env2_a = 0;
    routed.env2_s = 0xFF;
    routed.matrix[PK_SRC_ENV2][PK_DST_ENG2] = 127;
    double ref = 0.0;
    CHECK(shareOff(pocketNote(routed, 45, 8000), bright, ref) < 1e-6);
}

TEST_CASE("pocket: a silent track is passed over, and nothing sounds different for it")
{
    // a track's filter on makes it run in full; silence through it is silence still. So: the same to the last bit
    auto play = [](bool in_full) {
        const auto s = std::make_unique<PkSong>();
        const auto e = std::make_unique<PkEngine>();
        std::vector<std::int16_t> line(2 * PK_DELAY_FRAMES(44100));
        pk_song_demo(s.get());
        for (int t = 0; t < PK_TRACKS; ++t) {
            s->mix.send[t] = 0xC0;
            if (t >= 4 && in_full) {
                s->mix.filter[t] = PK_FILTER_LOW;
            }
        }
        pk_engine_init(e.get(), 44100, waves().data());
        pk_engine_set_delay(e.get(), line.data(), PK_DELAY_FRAMES(44100));
        std::vector<float> out, block(512);
        for (int b = 0; b < 172 * 14; ++b) {
            if (b == 0) {
                pk_seq_play(&e->seq, s.get(), 0);
            } else if (b == 172 * 2) { // faders moved meanwhile, on the playing tracks and the silent ones
                s->mix.volume[1] = 0x40;
                s->mix.volume[6] = 0x40;
                s->mix.mute = 1u << 5;
            } else if (b == 172 * 3) {
                pk_seq_stop(&e->seq); // long enough for the delay to run out and rest
            } else if (b == 172 * 12) {
                s->phrases[8].steps[0].note = 60; // a silent track comes in
                s->phrases[8].steps[0].instrument = 0;
                s->rows[0][6] = 8;
                s->mix.filter[6] = PK_FILTER_OFF;
                pk_seq_play(&e->seq, s.get(), 0);
            }
            pk_engine_render(e.get(), s.get(), block.data(), 256);
            out.insert(out.end(), block.begin(), block.end());
        }
        return out;
    };
    const auto skipped = play(false), full = play(true);
    CHECK(*std::max_element(full.end() - 88200, full.end()) > 0.01f); // it plays again at the end
    CHECK(skipped == full);
}

TEST_CASE("pocket: an overload cuts the notes fading out, and replaced ones for 10 s; held notes play on")
{
    const auto s = std::make_unique<PkSong>();
    pk_song_clear(s.get());
    s->instruments[0] = pk_instrument(PK_WAVE, "PAD");
    s->instruments[0].release = 0xFF; // 10 s
    s->phrases[0].steps[0].note = 48; // a new note every 8 steps: the one before rings on
    s->phrases[0].steps[0].instrument = 0;
    s->phrases[0].steps[8].note = 55;
    s->rows[0][0] = 0;
    s->phrases[1].steps[0].note = 60; // another track's: held
    s->phrases[1].steps[0].instrument = 0;
    s->rows[0][1] = 1;
    s->tempo = 120;
    const auto e = std::make_unique<PkEngine>();
    pk_engine_init(e.get(), 44100, waves().data());
    pk_seq_play(&e->seq, s.get(), 0);
    std::vector<float> out(2 * 44100);
    const std::uint32_t half = 8 * 5513; // 8 steps
    pk_engine_render(e.get(), s.get(), out.data(), 44100);
    pk_engine_render(e.get(), s.get(), out.data(), half - 44100 + 1000);
    auto sounding = [&](int t) { return e->tracks[t].voice[0].active + e->tracks[t].voice[1].active; };
    REQUIRE(sounding(0) == 2); // the second note, and the first fading
    REQUIRE(sounding(1) == 1);
    pk_engine_overload(e.get());
    CHECK(e->lean == 441000);
    pk_engine_render(e.get(), s.get(), out.data(), 300); // 5 ms and a little
    CHECK(sounding(0) == 1); // the fading one gone
    CHECK(e->tracks[0].voice[e->tracks[0].main].fade_step == 0.0f);
    CHECK(e->tracks[1].voice[e->tracks[1].main].fade_step == 0.0f); // the held ones untouched
    // within the 10 s a note a new one replaces is cut too; otherwise it rings on
    for (const bool lean : {true, false}) {
        pk_engine_init(e.get(), 44100, waves().data());
        pk_seq_play(&e->seq, s.get(), 0);
        pk_engine_render(e.get(), s.get(), out.data(), half - 1000);
        e->lean = lean ? 2000 : 0;
        pk_engine_render(e.get(), s.get(), out.data(), 1400); // past the second note, and 5 ms
        CHECK(sounding(0) == (lean ? 1 : 2));
        pk_engine_render(e.get(), s.get(), out.data(), 1000);
        CHECK(e->lean == 0); // over
    }
}

#ifdef POCKET_WAVES_INC
namespace {
#include POCKET_WAVES_INC
} // namespace
TEST_CASE("pocket: the WAVE tables the FM-1 reads from its flash are the engine's (to the last bit)")
{
    REQUIRE(sizeof WAVES == 2u * PK_WAVES_LEN);
    int most = 0;
    for (std::size_t i = 0; i < PK_WAVES_LEN; ++i) {
        most = std::max(most, std::abs(WAVES[i] - waves()[i]));
    }
    CHECK(most <= 1);
}
#endif

TEST_CASE("pocket TIDAL: two sines, the index, its decay, feedback and fine; its matrix rows; clean at the top")
{
    PkInstrument in = pk_instrument(PK_TIDAL, "TIDAL");
    CHECK(pk_tidal_ratio(&in) == 1.0f); // its defaults
    CHECK(std::string(pk_engine_name(pk_engine_of(PK_TIDAL))) == "TIDAL");
    in.engine[PK_TD_DECAY] = 0;
    // INDEX 00: the sine itself (WAVES' is the same one, out of its table)
    PkInstrument plain = in;
    plain.engine[PK_TD_INDEX] = 0;
    double ref = 0.0;
    CHECK(shareOff(pocketNote(plain, 57, 8000), pocketNote(chip(PK_WAVE, 0), 57, 8000), ref) < 1e-6);
    // INDEX, then FEEDBACK, each brighter; DECAY takes the index away while the note is held
    PkInstrument bright = in, fed = in, plucked = in;
    bright.engine[PK_TD_INDEX] = fed.engine[PK_TD_INDEX] = plucked.engine[PK_TD_INDEX] = 0xA0;
    fed.engine[PK_TD_FEEDBACK] = 0xFF;
    plucked.engine[PK_TD_DECAY] = 0x30;
    const auto b = pocketNote(bright, 45, 44100), p = pocketNote(plucked, 45, 44100);
    const double dull = edges(pocketNote(plain, 45, 44100), 1000, 11000);
    CHECK(edges(b, 1000, 11000) > 3.0 * dull);
    CHECK(edges(pocketNote(fed, 45, 44100), 1000, 11000) > 1.2 * edges(b, 1000, 11000));
    CHECK(edges(p, 0, 1000) > 0.5 * edges(b, 0, 1000));
    CHECK(edges(p, 34000, 44000) < 1.05 * dull);
    // no constant offset, whatever the ratio and the feedback
    for (int r = 0; r < PK_TD_RATIOS; ++r) {
        PkInstrument t = fed;
        t.engine[PK_TD_RATIO] = static_cast<std::uint8_t>(r);
        const auto out = pocketNote(t, 57, 44100);
        double mean = 0.0;
        for (std::size_t i = 0; i < 44100; ++i) {
            mean += out[2 * i] / 44100.0;
        }
        CHECK(std::fabs(mean) < 0.02);
    }
    // where no overtone fits below half the rate, the sine alone (and nothing folds back)
    PkInstrument top = fed, sine = plain;
    top.engine[PK_TD_RATIO] = sine.engine[PK_TD_RATIO] = PK_TD_RATIOS - 1;
    CHECK(pocketNote(top, 93, 4000) == pocketNote(sine, 93, 4000));
    // the matrix: INDEX all the way (ENV 2 held) is INDEX FF; RATIO all the way an octave, 1 to 2
    PkInstrument moved = plain, set = plain;
    moved.env2_s = 0xFF;
    moved.matrix[PK_SRC_ENV2][PK_DST_ENG1] = 127;
    set.engine[PK_TD_INDEX] = 0xFF;
    CHECK(shareOff(pocketNote(moved, 45, 8000), pocketNote(set, 45, 8000), ref) < 1e-4);
    moved = set = bright;
    moved.env2_s = 0xFF;
    moved.matrix[PK_SRC_ENV2][PK_DST_ENG2] = 127;
    set.engine[PK_TD_RATIO] = 5;
    REQUIRE(pk_tidal_ratio(&set) == 2.0f);
    CHECK(shareOff(pocketNote(moved, 45, 8000), pocketNote(set, 45, 8000), ref) < 1e-4);
    // the same in any block size (pocketNote's are 97 frames)
    PkVoice v{};
    pk_voice_start(&v, &fed, 45, 0.7f, 44100, waves().data(), 22050.0f);
    std::vector<float> whole(2 * 8000, 0.0f);
    pk_voice_render(&v, whole.data(), 8000);
    CHECK(whole == pocketNote(fed, 45, 8000));
}

TEST_CASE("pocket BREAK: a sine bent into seven shapes; AMOUNT, DECAY and FLOOR; no offset, no clicks between shapes")
{
    PkInstrument in = pk_instrument(PK_BREAK, "BREAK");
    CHECK(std::string(pk_engine_name(pk_engine_of(PK_BREAK))) == "BREAK");
    PkInstrument sine = in;
    sine.engine[PK_BK_AMOUNT] = 0;
    const auto plain = pocketNote(sine, 45, 44100);
    const double dull = edges(plain, 1000, 11000);
    for (int shape = 0; shape < PK_BR_SHAPES; ++shape) {
        PkInstrument t = in;
        t.engine[PK_BK_SHAPE] = static_cast<std::uint8_t>(shape);
        t.engine[PK_BK_AMOUNT] = 0xE0;
        t.engine[PK_BK_DECAY] = 0;
        const auto out = pocketNote(t, 45, 44100);
        INFO("shape ", shape);
        CHECK(edges(out, 1000, 11000) > 2.0 * dull); // bent: brighter
        double mean = 0.0, first = 0.0;
        for (std::size_t i = 0; i < 44100; ++i) {
            mean += out[2 * i] / 44100.0;
            first += i < 2005 ? out[2 * i] / 2005.0 : 0.0; // ten cycles of the start (a thump would be here)
        }
        CHECK(std::fabs(mean) < 0.01);
        CHECK(std::fabs(first) < 0.02);
    }
    // FLOOR 00: the amount dies away to the sine; FF: it does not move
    PkInstrument gone = in, held = in, stays = in;
    gone.engine[PK_BK_DECAY] = held.engine[PK_BK_DECAY] = 0x30;
    gone.engine[PK_BK_FLOOR] = 0;
    held.engine[PK_BK_FLOOR] = 0xFF;
    stays.engine[PK_BK_DECAY] = 0;
    const auto g = pocketNote(gone, 45, 44100);
    CHECK(edges(g, 0, 1000) > 2.0 * edges(plain, 0, 1000));
    CHECK(edges(g, 34000, 44000) < 1.05 * dull);
    double ref = 0.0;
    CHECK(shareOff(pocketNote(held, 45, 8000), pocketNote(stays, 45, 8000), ref) < 1e-6);
    // the matrix: AMOUNT all the way is FF; SHAPE all the way, from the first shape to the last. A shape that changes while
    // the note sounds does not click: no step bigger than the shapes' own
    PkInstrument moved = sine, set = sine;
    moved.env2_s = 0xFF;
    moved.matrix[PK_SRC_ENV2][PK_DST_ENG1] = moved.matrix[PK_SRC_ENV2][PK_DST_ENG2] = 127;
    set.engine[PK_BK_AMOUNT] = 0xFF;
    set.engine[PK_BK_SHAPE] = PK_BR_SHAPES - 1;
    CHECK(shareOff(pocketNote(moved, 45, 8000), pocketNote(set, 45, 8000), ref) < 1e-6);
    PkInstrument turning = stays;
    turning.engine[PK_BK_AMOUNT] = 0x60;
    auto step = [](const std::vector<float>& a) {
        float most = 0.0f;
        for (std::size_t i = 2; i < a.size(); i += 2) {
            most = std::max(most, std::fabs(a[i] - a[i - 2]));
        }
        return most;
    };
    float own = 0.0f;
    for (int shape = 0; shape < PK_BR_SHAPES; ++shape) {
        turning.engine[PK_BK_SHAPE] = static_cast<std::uint8_t>(shape);
        own = std::max(own, step(pocketNote(turning, 45, 22050)));
    }
    turning.engine[PK_BK_SHAPE] = 3;
    turning.lfo_shape = 4; // a random one, often
    turning.lfo_rate = 0xE0;
    turning.matrix[PK_SRC_LFO1][PK_DST_ENG2] = 64;
    CHECK(step(pocketNote(turning, 45, 44100)) < 1.5f * own);
    // the same in any block size (pocketNote's are 97 frames)
    PkVoice v{};
    pk_voice_start(&v, &turning, 45, 0.7f, 44100, waves().data(), 22050.0f);
    std::vector<float> whole(2 * 8000, 0.0f);
    pk_voice_render(&v, whole.data(), 8000);
    CHECK(whole == pocketNote(turning, 45, 8000));
}

TEST_CASE("pocket GROVE: struck, it rings and dies away; DAMP, HARD, MATERIAL, PLACE; a breath is held")
{
    PkInstrument in = pk_instrument(PK_GROVE, "GROVE");
    CHECK(std::string(pk_engine_name(pk_engine_of(PK_GROVE))) == "GROVE");
    in.engine[PK_GB_MATERIAL] = 0; // a string
    const auto rings = pocketNote(in, 45, 44100);
    CHECK(energy(rings, 0, 8820) > 100.0 * energy(rings, 79380, 88200)); // gone a second later
    CHECK(energy(rings, 79380, 88200) > 0.0);
    PkInstrument damped = in, soft = in, hard = in, middle = in;
    damped.engine[PK_GB_DAMP] = 0xE0;
    CHECK(energy(pocketNote(damped, 45, 44100), 22050, 44100) < 0.01 * energy(rings, 22050, 44100));
    soft.engine[PK_GB_HARD] = 0;
    hard.engine[PK_GB_HARD] = 0xFF;
    auto bright = [&](const PkInstrument& i) { // the high tones' share
        const auto o = pocketNote(i, 45, 11025);
        return edges(o, 100, 11000) / energy(o, 200, 22000, 0);
    };
    CHECK(bright(hard) > 4.0 * bright(soft));
    // struck in the middle, a string's even tones are silent: it repeats, upside down, every half cycle (220 Hz)
    hard.engine[PK_GB_PLACE] = 0xFF;
    const auto odd = pocketNote(hard, 45, 11025);
    double same = 0.0, all = 0.0;
    for (std::size_t i = 2000; i < 4000; ++i) {
        same += (odd[2 * i] + odd[2 * (i + 100)]) * (odd[2 * i] + odd[2 * (i + 100)]);
        all += odd[2 * i] * odd[2 * i];
    }
    CHECK(same < 0.05 * all);
    // each strike sounds, and starts from silence (no click)
    for (int hit = 0; hit < PK_GV_HITS; ++hit) {
        PkInstrument t = in;
        t.engine[PK_GB_HIT] = static_cast<std::uint8_t>(hit);
        const auto o = pocketNote(t, 45, 44100);
        INFO("hit ", hit);
        CHECK(energy(o, 0, 8820) > 1.0);
        CHECK(std::fabs(o[0]) < 0.06f);
        CHECK((energy(o, 79380, 88200) > 0.1 * energy(o, 0, 8820)) == (hit == PK_GV_BREATH)); // a breath goes on
    }
    // the matrix: HARD and DAMP all the way are FF
    PkInstrument moved = soft, set = soft;
    moved.env2_s = 0xFF;
    moved.matrix[PK_SRC_ENV2][PK_DST_ENG1] = moved.matrix[PK_SRC_ENV2][PK_DST_ENG2] = 127;
    set.engine[PK_GB_HARD] = set.engine[PK_GB_DAMP] = 0xFF;
    double ref = 0.0;
    CHECK(shareOff(pocketNote(moved, 45, 8000), pocketNote(set, 45, 8000), ref) < 1e-6);
    // a bent note (a slide) keeps ringing, in tune; a tone above hearing is left out and the rest go on
    PkVoice v{};
    pk_voice_start(&v, &in, 45, 0.7f, 44100, waves().data(), 22050.0f);
    std::vector<float> whole(2 * 8000, 0.0f);
    pk_voice_render(&v, whole.data(), 8000);
    CHECK(whole == pocketNote(in, 45, 8000)); // the same in any block size (pocketNote's are 97 frames)
    pk_voice_set_note(&v, 108);
    std::fill(whole.begin(), whole.end(), 0.0f);
    pk_voice_render(&v, whole.data(), 8000);
    CHECK(energy(whole, 0, 16000) > 0.0);
    CHECK(*std::max_element(whole.begin(), whole.end()) < 1.0f);
}

TEST_CASE("pocket CEPH: its tables and POSITION, the WARPs, its matrix rows; any block size")
{
    PkInstrument in = pk_instrument(PK_CEPH, "CEPH");
    CHECK(pk_engine_of(PK_CEPH) == PK_ENG_CEPH);
    CHECK(std::string(pk_engine_name(PK_ENG_CEPH)) == "CEPH");
    in.engine[PK_CP_POSITION] = 0; // RISE's first frame is a sine, its last a saw
    const auto sine = pocketNote(in, 45, 8000);
    PkInstrument saw = in;
    saw.engine[PK_CP_POSITION] = 0xFF;
    CHECK(edges(pocketNote(saw, 45, 8000), 100, 7900) > 4.0 * edges(sine, 100, 7900));
    // every table at every place, high and low, warped or not: it sounds, with no offset, within its peak
    for (int table = 0; table < PK_CP_TABLES; ++table) {
        for (int warp = 0; warp < PK_CW_WARPS; ++warp) {
            for (const int note : {24, 60, 107}) {
                PkInstrument t = in;
                t.engine[PK_CP_TABLE] = static_cast<std::uint8_t>(table);
                t.engine[PK_CP_POSITION] = static_cast<std::uint8_t>(85 * warp);
                t.engine[PK_CP_WARP] = static_cast<std::uint8_t>(warp);
                t.engine[PK_CP_AMOUNT] = 0xC0;
                const auto o = pocketNote(t, static_cast<std::uint8_t>(note), 8000);
                double sum = 0.0;
                for (std::size_t i = 0; i < o.size(); i += 2) {
                    sum += o[i];
                }
                INFO("table ", table, " warp ", warp, " note ", note);
                CHECK(energy(o, 0, 16000) > 2.0);
                CHECK(std::fabs(sum / 8000.0) < 0.02);
                CHECK(*std::max_element(o.begin(), o.end()) < 0.8f);
            }
        }
    }
    // a WARP of 00 is none, whichever it is; more of it changes the wave
    for (int warp = PK_CW_BEND; warp < PK_CW_SYNC; ++warp) {
        PkInstrument t = in;
        t.engine[PK_CP_WARP] = static_cast<std::uint8_t>(warp);
        CHECK(pocketNote(t, 45, 4000) == pocketNote(in, 45, 4000));
        t.engine[PK_CP_AMOUNT] = 0x80;
        double ref = 0.0;
        CHECK(shareOff(pocketNote(t, 45, 4000), pocketNote(in, 45, 4000), ref) > 0.02);
    }
    // the matrix: POSITION and WARP all the way are FF
    PkInstrument moved = in, set = in;
    moved.env2_s = 0xFF;
    moved.matrix[PK_SRC_ENV2][PK_DST_ENG1] = moved.matrix[PK_SRC_ENV2][PK_DST_ENG2] = 127;
    set.engine[PK_CP_POSITION] = set.engine[PK_CP_AMOUNT] = 0xFF;
    double ref = 0.0;
    CHECK(shareOff(pocketNote(moved, 45, 8000), pocketNote(set, 45, 8000), ref) < 1e-4);
    // the same in any block size (pocketNote's are 97 frames), gliding through the table as it plays
    in.env2_a = 0x40;
    in.matrix[PK_SRC_ENV2][PK_DST_ENG1] = 127;
    PkVoice v{};
    pk_voice_start(&v, &in, 45, 0.7f, 44100, waves().data(), 22050.0f);
    std::vector<float> whole(2 * 8000, 0.0f);
    pk_voice_render(&v, whole.data(), 8000);
    CHECK(whole == pocketNote(in, 45, 8000));
}

TEST_CASE("pocket CEPH: the engine tells where in the table a sounding note is (DETAIL's picture)")
{
    const auto s = std::make_unique<PkSong>();
    pk_song_clear(s.get());
    PkInstrument& in = s->instruments[3];
    in = pk_instrument(PK_CEPH, "CEPH");
    in.engine[PK_CP_POSITION] = 0;
    in.env2_s = 0xFF;
    s->phrases[0].steps[0].note = 45;
    s->phrases[0].steps[0].instrument = 3;
    const auto e = std::make_unique<PkEngine>();
    pk_engine_init(e.get(), 44100, waves().data());
    std::vector<float> out(2 * 4000);
    CHECK(pk_engine_position(e.get(), 3) == -1);
    pk_seq_play_phrase(&e->seq, s.get(), 0, 0);
    pk_engine_render(e.get(), s.get(), out.data(), 4000);
    CHECK(pk_engine_position(e.get(), 3) == 0);
    CHECK(pk_engine_position(e.get(), 2) == -1); // (another instrument's)
    in.matrix[PK_SRC_ENV2][PK_DST_ENG1] = 127;   // ENV 2 moves it all the way
    pk_engine_panic(e.get());
    pk_seq_play_phrase(&e->seq, s.get(), 0, 0);
    pk_engine_render(e.get(), s.get(), out.data(), 4000);
    CHECK(pk_engine_position(e.get(), 3) >= 250);
}

TEST_CASE("pocket WINDS: its sounds in tune, held or dying away; any block size; the vibrato comes in; GROVE has no new hits")
{
    CHECK(pk_engine_of(PK_WINDS) == PK_ENG_WINDS);
    CHECK(std::string(pk_engine_name(PK_ENG_WINDS)) == "WINDS");
    CHECK(PK_GV_HITS == 4);
    for (int sound = 0; sound < PK_WD_SOUNDS; ++sound) {
        PkInstrument in = pk_instrument(PK_WINDS, "W");
        in.volume = 0x55;
        pk_winds_sound(&in, sound);
        INFO(std::string(pk_winds_name(sound)));
        CHECK(in.engine[PK_WD_SOUND] == sound);
        CHECK(in.volume == 0x55);
        const bool held = sound <= PK_WD_CELLO;
        PkInstrument still = in; // without its vibrato: the note's own pitch
        still.matrix[PK_SRC_LFO1][PK_DST_PITCH] = still.matrix[PK_SRC_LFO1][PK_DST_VOLUME] = 0;
        for (const int note : {45, 57, 69}) {
            const auto o = pocketNote(still, static_cast<std::uint8_t>(note), 44100);
            CHECK(energy(o, 8820, 17640) > 20.0);
            CHECK((energy(o, 70560, 88200) > 0.8 * energy(o, 17640, 35280)) == held);
            CHECK(*std::max_element(o.begin(), o.end()) < 0.8f);
            // in tune: a cycle on, it is nearly the same (the breath apart); not at another time
            const double cycle = 44100.0 / (440.0 * std::pow(2.0, (note - 57) / 12.0));
            auto apart = [&](double frames) {
                double d = 0.0, e = 0.0;
                for (std::size_t i = 20000; i < 24000; ++i) {
                    const double at = static_cast<double>(i) + frames;
                    const auto k = static_cast<std::size_t>(at);
                    const double f = at - static_cast<double>(k), y = o[2 * k] + (o[2 * k + 2] - o[2 * k]) * f;
                    d += (y - o[2 * i]) * (y - o[2 * i]);
                    e += static_cast<double>(o[2 * i]) * o[2 * i];
                }
                return d / e;
            };
            CHECK(apart(cycle) < 0.5);
            CHECK(apart(1.4 * cycle) > 0.8);
        }
        PkVoice v{};
        pk_voice_start(&v, &in, 57, 0.7f, 44100, waves().data(), 22050.0f);
        std::vector<float> whole(2 * 8000, 0.0f);
        pk_voice_render(&v, whole.data(), 1000);
        const float early = std::fabs(v.mod_pitch);
        pk_voice_render(&v, whole.data() + 2000, 7000);
        CHECK(whole == pocketNote(in, 57, 8000));
        if (held) {
            CHECK(early < 0.05f); // (the vibrato is hardly there yet)
            CHECK(v.gv_rise > 0.1f);
            CHECK(v.gv_rise < 0.5f);
        }
    }
}

TEST_CASE("pocket DRUMS: every drum of every machine is heard and ends; its knobs; a drum a key; any block size")
{
    CHECK(std::string(pk_engine_name(pk_engine_of(PK_DRUMS))) == "DRUMS");
    for (int kit = 0; kit < PK_DRUM_KITS; ++kit) {
        for (int drum = 0; drum < PK_DRUM_SOUNDS; ++drum) {
            PkInstrument in = pk_instrument(PK_DRUMS, "D");
            in.engine[PK_DM_KIT] = static_cast<std::uint8_t>(kit);
            in.engine[PK_DM_DRUM] = static_cast<std::uint8_t>(1 + drum);
            INFO(std::string(pk_drum_kit_name(kit)), " ", std::string(pk_drum_name(drum)));
            PkVoice v{};
            pk_voice_start(&v, &in, 60, 0.7f, 44100, waves().data(), 22050.0f);
            std::vector<float> o(2 * 110250, 0.0f);
            pk_voice_render(&v, o.data(), 110250);
            CHECK(!pk_voice_active(&v)); // (in two seconds and a half)
            const float peak = *std::max_element(o.begin(), o.end());
            CHECK(peak > 0.1f);
            CHECK(peak < 0.6f);
            CHECK(std::vector<float>(o.begin(), o.begin() + 16000) == pocketNote(in, 60, 8000));
            in.engine[PK_DM_DECAY] = 0x40; // shorter, and longer
            const auto brief = pocketNote(in, 60, 22050);
            in.engine[PK_DM_DECAY] = 0xC0;
            CHECK(energy(brief, 0, 44100) < energy(pocketNote(in, 60, 22050), 0, 44100));
        }
    }
    PkInstrument kit = pk_instrument(PK_DRUMS, "K");
    const int keys[12] = {PK_DR_KICK, PK_DR_RIM, PK_DR_SNARE, PK_DR_CLAP, PK_DR_COWBELL, PK_DR_TOM,
                          PK_DR_HAT, PK_DR_TOM, PK_DR_SHAKER, PK_DR_TOM, PK_DR_OPEN, PK_DR_CYMBAL};
    for (int note = 0; note < PK_NOTES; ++note) {
        CHECK(pk_drum_of(&kit, static_cast<std::uint8_t>(note)) == keys[note % 12]);
    }
    CHECK(pocketNote(kit, 36, 4000) == pocketNote(kit, 72, 4000)); // the same in every octave
    CHECK(pocketNote(kit, 41, 4000) != pocketNote(kit, 45, 4000)); // the low tom, the high one
    // one drum: the key is its pitch
    kit.engine[PK_DM_DRUM] = 1 + PK_DR_TOM;
    CHECK(edges(pocketNote(kit, 84, 4000), 100, 3900) > 1.5 * edges(pocketNote(kit, 60, 4000), 100, 3900));
    // CRUSH F, two levels: it ends all the same
    kit.crush = 15;
    PkVoice v{};
    pk_voice_start(&v, &kit, 60, 0.7f, 44100, waves().data(), 22050.0f);
    std::vector<float> o(2 * 110250, 0.0f);
    pk_voice_render(&v, o.data(), 110250);
    CHECK(!pk_voice_active(&v));
}

TEST_CASE("pocket DRUMS: a hit rings on under the next; a hat cuts the open hat; OFF and a release end it")
{
    auto play = [](std::vector<std::pair<int, int>> notes, auto&& set) { // (step, note); five steps at 150 BPM
        auto s = std::make_unique<PkSong>();
        auto e = std::make_unique<PkEngine>();
        pk_song_clear(s.get());
        s->tempo = 150;
        s->instruments[0] = pk_instrument(PK_DRUMS, "K");
        set(s->instruments[0]);
        for (const auto& [step, note] : notes) {
            s->phrases[0].steps[step].note = static_cast<std::uint8_t>(note);
            s->phrases[0].steps[step].instrument = 0;
        }
        pk_engine_init(e.get(), 44100, waves().data());
        pk_seq_play_phrase(&e->seq, s.get(), 0, 0);
        std::vector<float> o(2 * 4410 * 5);
        pk_engine_render(e.get(), s.get(), o.data(), 4410 * 5);
        return o;
    };
    const auto none = [](PkInstrument&) {};
    auto late = [](const std::vector<float>& o) { return energy(o, 2 * 4410 * 3, 2 * 4410 * 4); };
    const double kick = late(play({{0, 48}}, none)), open = late(play({{0, 58}}, none));
    CHECK(kick > 1.0);
    CHECK(open > 0.0001);
    CHECK(late(play({{0, 48}, {1, 49}}, none)) > 0.8 * kick);            // a rim shot over the kick
    CHECK(late(play({{0, 58}, {1, 54}}, none)) < 0.01 * open);           // the hat closes
    CHECK(late(play({{0, 58}, {1, 49}}, none)) > 0.5 * open);            // a rim shot does not close it
    CHECK(late(play({{0, 58}, {1, 49}, {2, 54}}, none)) < 0.05 * open);  // the hat does, past the rim shot
    CHECK(late(play({{0, 48}, {1, PK_NOTE_OFF}}, none)) < 0.001 * kick);
    CHECK(late(play({{0, 48}, {1, 49}}, [](PkInstrument& in) { in.release = 0x10; })) < 0.01 * kick);
    CHECK(late(play({{0, 48}, {3, 48}}, [](PkInstrument& in) { in.glide = 0x10; })) > 2.0 * kick); // struck again, not slid
}

namespace {
std::vector<std::uint32_t> midiSent;
} // namespace

TEST_CASE("pocket MIDI OUT: each note and its end, on its channel; none left hanging; a muted track's are not sent")
{
    auto s = std::make_unique<PkSong>();
    auto e = std::make_unique<PkEngine>();
    std::vector<float> out(2 * 4410 * 8);
    auto play = [&](auto&& set) {
        pk_song_clear(s.get());
        s->tempo = 150; // a step: 4410 frames
        s->instruments[0] = pk_instrument(PK_MIDI, "M");
        s->instruments[0].engine[PK_MO_CHANNEL] = 2;
        s->instruments[0].volume = 0xFF;
        s->instruments[1] = pk_instrument(PK_PULSE, "P");
        PkStep* st = s->phrases[0].steps;
        st[0].note = 57;
        st[0].instrument = 0;
        st[1].note = 60;
        st[1].volume = 0x80;
        st[1].flags = PK_HAS_VOLUME;
        st[2].note = PK_NOTE_OFF;
        st[3].note = 45;
        st[4].note = 50;
        st[4].instrument = 1; // the next one a pulse's
        set();
        midiSent.clear();
        pk_engine_init(e.get(), 44100, waves().data());
        e->midi = [](std::uint32_t p) { midiSent.push_back(p); };
        pk_seq_play_phrase(&e->seq, s.get(), 0, 0);
        pk_engine_render(e.get(), s.get(), out.data(), 4410 * 5);
    };
    play([] {});
    // cable 0: a note on 9, off 8; then the status (channel 3), the number (A-4 is 69), how hard
    const std::vector<std::uint32_t> want = {0x7F459209u, 0x00458208u, 0x40489209u, 0x00488208u, 0x7F399209u, 0x00398208u};
    CHECK(midiSent == want);
    CHECK(energy(out, 0, 2 * 4410 * 4) == 0.0); // silent itself
    CHECK(energy(out, 2 * 4410 * 4, 2 * 4410 * 5) > 0.0);
    play([&] { s->mix.mute = 1; });
    CHECK(midiSent.empty());
    // stopped in the middle of a note, and the song replaced: let go
    play([&] { s->phrases[0].steps[1].note = s->phrases[0].steps[2].note = s->phrases[0].steps[3].note = s->phrases[0].steps[4].note = PK_NOTE_EMPTY; });
    CHECK(midiSent.size() == 1);
    pk_seq_stop(&e->seq);
    pk_engine_render(e.get(), s.get(), out.data(), 64);
    CHECK(midiSent.size() == 2);
    CHECK(midiSent.back() == 0x00458208u);
    pk_engine_key(e.get(), s.get(), 0, 0, 48); // a key, held
    CHECK(midiSent.back() == 0x7F3C9209u);
    pk_engine_key(e.get(), s.get(), 0, 0, 50);
    CHECK(midiSent.size() == 5);
    pk_engine_panic(e.get());
    CHECK(midiSent.size() == 6);
    pk_engine_key_release(e.get());
    CHECK(midiSent.size() == 6); // (let go already)
    // the channel changed while a note is held: it ends where it began
    pk_engine_key(e.get(), s.get(), 0, 0, 48);
    s->instruments[0].engine[PK_MO_CHANNEL] = 7;
    pk_engine_key_release(e.get());
    CHECK(midiSent.back() == 0x003C8208u);
    // without a way out: silence, and no harm
    e->midi = nullptr;
    pk_engine_key(e.get(), s.get(), 0, 0, 48);
    pk_engine_key_release(e.get());
}

TEST_CASE("pocket SHARK: 1 to 9 saws, DETUNE, MIX and SPREAD; its matrix rows; any block size")
{
    const PkInstrument shark = pk_instrument(PK_SHARK, "SHARK"); // seven saws, the desktop's defaults
    CHECK(pk_engine_of(PK_SHARK) == PK_ENG_SHARK);
    CHECK(std::string(pk_engine_name(PK_ENG_SHARK)) == "SHARK");
    for (const int set : {0, 2, 7, 8, 9, 10, 255}) { // what is no odd number up to 9 is 7
        PkInstrument in = shark;
        in.engine[PK_SH_SAWS] = static_cast<std::uint8_t>(set);
        CHECK(pk_shark_saws(&in) == (set == 9 ? 9 : 7));
    }
    const auto full = pocketNote(shark, 45, 22050);
    auto sides = [&](const std::vector<float>& v) {
        double d = 0.0, e = 0.0;
        for (std::size_t i = 0; i < v.size(); i += 2) {
            d += static_cast<double>(v[i] - v[i + 1]) * (v[i] - v[i + 1]);
            e += static_cast<double>(v[i]) * v[i];
        }
        return d / e;
    };
    CHECK(sides(full) > 0.05); // SPREAD: the channels differ
    PkInstrument mono = shark;
    mono.engine[PK_SH_SPREAD] = 0;
    CHECK(sides(pocketNote(mono, 45, 22050)) == 0.0);
    // MIX 00 leaves the one saw on the note: the same as SAWS 1 (its start, and nothing else, differs)
    PkInstrument lone = shark, alone = shark;
    lone.engine[PK_SH_MIX] = 0;
    alone.engine[PK_SH_SAWS] = 1;
    const auto a = pocketNote(lone, 45, 22050), b = pocketNote(alone, 45, 22050);
    CHECK(energy(a, 0, a.size()) == doctest::Approx(energy(b, 0, b.size())).epsilon(0.01));
    // the filter runs on both channels: a low one takes the top off each
    PkInstrument dark = shark;
    dark.flt_mode = PK_FILTER_LOW;
    dark.flt_cutoff = 0x40;
    const auto low = pocketNote(dark, 45, 22050);
    for (const int ch : {0, 1}) {
        CHECK(energy(low, 4000, 44000, ch) < 0.8 * energy(full, 4000, 44000, ch));
        CHECK(energy(low, 4000, 44000, ch) > 0.0);
    }
    // the matrix: DETUNE all the way (ENV 2 held) is DETUNE FF; SPREAD all the way opens a mono one
    PkInstrument moved = shark, set = shark;
    moved.env2_s = 0xFF;
    moved.matrix[PK_SRC_ENV2][PK_DST_ENG1] = 127;
    set.engine[PK_SH_DETUNE] = 0xFF;
    double ref = 0.0;
    CHECK(shareOff(pocketNote(moved, 45, 8000), pocketNote(set, 45, 8000), ref) < 1e-4);
    mono.env2_s = 0xFF;
    mono.matrix[PK_SRC_ENV2][PK_DST_ENG2] = 127;
    CHECK(sides(pocketNote(mono, 45, 22050)) > 0.05);
    // the same in any block size (pocketNote's are 97 frames), and silent after its release
    PkVoice v{};
    pk_voice_start(&v, &shark, 45, 0.7f, 44100, waves().data(), 22050.0f);
    std::vector<float> whole(full.size(), 0.0f);
    pk_voice_render(&v, whole.data(), 22050);
    CHECK(whole == full);
    pk_voice_release(&v);
    pk_voice_render(&v, whole.data(), 1000);
    CHECK(!pk_voice_active(&v));
}

TEST_CASE("pocket WAVES: a folded wave keeps no constant offset (a thump at the note's ends), from its start on")
{
    for (const int duty : {0x20, 0x40, 0x80}) {
        for (const int fold : {0x18, 0x30, 0x80, 0xFF}) {
            for (const int sub : {0, 0x60}) {
                PkInstrument in = chip(PK_PULSE, duty);
                in.engine[PK_WV_FOLD] = static_cast<std::uint8_t>(fold);
                in.engine[PK_WV_SUB] = static_cast<std::uint8_t>(sub);
                const auto out = pocketNote(in, 57, 8000);
                for (const std::size_t from : {std::size_t{0}, std::size_t{6000}}) { // ten cycles (100.23 frames) of each
                    double mean = 0.0;
                    for (std::size_t i = from; i < from + 1002; ++i) {
                        mean += out[2 * i] / 1002.0;
                    }
                    INFO("duty ", duty, " fold ", fold, " sub ", sub, " from ", from);
                    CHECK(std::fabs(mean) < 0.02); // (a voice peaks at 0.35)
                }
            }
        }
    }
}

TEST_CASE("pocket WAVES: SWEEP moves any kind's pitch, not only a pulse's")
{
    PkInstrument in = chip(PK_WAVE, 2); // a saw
    in.sweep = 0x7F;                    // up ~32 semitones a second
    const auto out = pocketNote(in, 45, 44100);
    auto crossings = [&](std::size_t from, std::size_t to) {
        int n = 0;
        for (std::size_t i = from + 1; i < to; ++i) {
            n += (out[2 * i - 2] < 0.0f) != (out[2 * i] < 0.0f);
        }
        return n;
    };
    CHECK(crossings(40000, 44100) > 4 * crossings(0, 4100));
}

TEST_CASE("pocket: the matrix's KEY (the note from C-5) and RAND (a new value each note, the same each play)")
{
    // KEY to PITCH: at C-5 nothing moves; above it the note is sharper
    PkInstrument keyed = chip(PK_WAVE, 0);
    keyed.matrix[PK_SRC_KEY][PK_DST_PITCH] = 127;
    CHECK(pocketNote(keyed, 60, 4000) == pocketNote(chip(PK_WAVE, 0), 60, 4000));
    PkVoice pv{};
    pk_voice_start(&pv, &keyed, 72, 1.0f, 44100, waves().data(), 22050.0f);
    std::vector<float> out(2 * 32);
    pk_voice_render(&pv, out.data(), 32);
    CHECK(pv.mod_pitch == doctest::Approx(12.0f * 12.0f / 60.0f)); // a fifth of the way up: 2.4 semitones
    // RAND: each note a new value on the same voice, and a fresh voice draws the same values again
    PkInstrument rnd = chip(PK_WAVE, 0);
    rnd.matrix[PK_SRC_RAND][PK_DST_PAN] = 127;
    PkVoice a{}, b{};
    std::vector<float> first;
    for (int n = 0; n < 4; ++n) {
        pk_voice_start(&a, &rnd, 60, 1.0f, 44100, waves().data(), 22050.0f);
        first.push_back(a.rand);
        CHECK(a.rand >= -1.0f);
        CHECK(a.rand <= 1.0f);
    }
    CHECK(first[0] != first[1]);
    CHECK(first[1] != first[2]);
    for (int n = 0; n < 4; ++n) {
        pk_voice_start(&b, &rnd, 60, 1.0f, 44100, waves().data(), 22050.0f);
        CHECK(b.rand == first[std::size_t(n)]);
    }
}

TEST_CASE("pocket: matrix VOLUME moves smoothly, a step a frame, not in jumps every 16 frames")
{
    PkInstrument in = chip(PK_WAVE, 0);
    in.lfo_shape = 2; // a square, fast: the level jumps between full and nothing
    in.lfo_rate = 0xFF;
    in.matrix[PK_SRC_LFO1][PK_DST_VOLUME] = 127;
    PkVoice pv{};
    pk_voice_start(&pv, &in, 60, 1.0f, 44100, waves().data(), 22050.0f);
    float was = pv.mod_vol, most = 0.0f;
    std::vector<float> out(2);
    for (int i = 0; i < 4410; ++i) {
        pk_voice_render(&pv, out.data(), 1);
        most = std::max(most, std::fabs(pv.mod_vol - was));
        was = pv.mod_vol;
    }
    CHECK(most <= 1.0f / 16.0f + 1e-5f);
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

TEST_CASE("pocket: 0I on a new note starts it silent and rises past its step")
{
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
    PkSeq q;
    pk_seq_init(&q, 44100);
    pk_seq_play(&q, pk.get(), 0);
    std::vector<PkEvent> pe(64);
    std::vector<std::tuple<std::uint64_t, int, int>> a; // frame, action, level
    for (std::uint64_t at = 0; at < 44100u * 4u; at += 300) {
        const int ca = pk_seq_advance(&q, pk.get(), 300, pe.data(), 64);
        for (int i = 0; i < ca; ++i) {
            a.emplace_back(at + pe[static_cast<std::size_t>(i)].frame, pe[static_cast<std::size_t>(i)].action,
                           pe[static_cast<std::size_t>(i)].level);
        }
    }
    REQUIRE(!a.empty());
    CHECK(std::get<1>(a[0]) == PK_ACT_ON);
    CHECK(std::get<2>(a[0]) == 0);
    CHECK(std::any_of(a.begin(), a.end(), [](const auto& event) { return std::get<2>(event) > 0; }));
}

TEST_CASE("pocket: a release's starter song is empty, with the demo's four instruments")
{
    auto starter = std::make_unique<PkSong>(), demo = std::make_unique<PkSong>();
    pk_song_starter(starter.get());
    pk_song_demo(demo.get());
    for (int r = 0; r < PK_ROWS; ++r) {
        for (int t = 0; t < PK_TRACKS; ++t) {
            REQUIRE(starter->rows[r][t] == PK_EMPTY);
        }
    }
    for (const PkPhrase& ph : starter->phrases) {
        for (const PkStep& st : ph.steps) {
            REQUIRE(st.note == PK_NOTE_EMPTY);
            REQUIRE(st.cmd == PK_CMD_NONE);
        }
    }
    for (int i = 0; i < PK_INSTRUMENTS; ++i) { // the same instruments as the demo's
        CHECK(std::memcmp(&starter->instruments[i], &demo->instruments[i], sizeof(PkInstrument)) == 0);
    }
    CHECK(starter->instruments[0].type == PK_PULSE);
    CHECK(starter->instruments[3].type == PK_WAVE);
    CHECK(starter->tempo == PK_DEFAULT_TEMPO);
    CHECK(starter->name[0] == 0);
    PkSeq q;
    pk_seq_init(&q, 44100);
    pk_seq_play(&q, starter.get(), 0); // nothing to play: PLAY stays off
    CHECK(!pk_seq_playing(&q));
}
