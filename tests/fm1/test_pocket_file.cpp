// GlyphBox Pocket's songs kept (fm1/core/pk_file.h): the bytes of a song, read back the same; bytes that are no song
// refused; and the slots in a flash that programs as NOR does, a save cut short at any point keeping the song before.

#include "../../fm1/core/pk_file.h"

#include <doctest.h>

#include <cstring>
#include <memory>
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
    std::uint8_t byte() { return static_cast<std::uint8_t>(next() >> 8); }
    int below(int n) { return static_cast<int>(next() % static_cast<std::uint32_t>(n)); }
};

// A song with every field set, each to a value the Pocket keeps as it is.
std::unique_ptr<PkSong> fullSong(std::uint32_t seed)
{
    auto s = std::make_unique<PkSong>();
    pk_song_clear(s.get());
    Rng r{seed};
    s->tempo = static_cast<std::uint16_t>(PK_MIN_TEMPO + r.below(PK_MAX_TEMPO - PK_MIN_TEMPO + 1));
    s->transpose = static_cast<std::int8_t>(r.byte());
    s->theme = static_cast<std::uint8_t>(r.below(5));
    std::memcpy(s->name, "SONG-12 AB", 10);
    s->seed = r.next();
    for (auto& row : s->rows) {
        for (auto& cell : row) {
            cell = static_cast<std::uint8_t>(r.below(3) ? r.below(PK_PHRASES) : PK_EMPTY);
        }
    }
    for (auto& ph : s->phrases) {
        for (auto& st : ph.steps) {
            const int k = r.below(4);
            st.note = static_cast<std::uint8_t>(k < 2 ? r.below(PK_NOTES) : k == 2 ? PK_NOTE_OFF : PK_NOTE_EMPTY);
            st.instrument = static_cast<std::uint8_t>(r.below(2) ? r.below(PK_INSTRUMENTS) : PK_EMPTY);
            st.volume = r.byte();
            st.flags = static_cast<std::uint8_t>(r.below(2) ? PK_HAS_VOLUME : 0);
            st.cmd = static_cast<std::uint8_t>(r.below(PK_COMMANDS));
            st.cmd_value = st.cmd ? r.byte() : 0;
        }
    }
    for (int i = 0; i < PK_INSTRUMENTS; ++i) {
        PkInstrument& in = s->instruments[i];
        const auto type = static_cast<std::uint8_t>(1 + i % 3);
        in = pk_instrument(type, "INST");
        in.name[4] = static_cast<char>('A' + i % 26);
        in.volume = r.byte();
        in.shape = type == PK_PULSE ? static_cast<std::uint8_t>(1 + r.below(255))
                 : type == PK_WAVE  ? static_cast<std::uint8_t>(r.below(PK_WAVE_SHAPES))
                                    : static_cast<std::uint8_t>(r.below(PK_NOISE_MODES));
        in.sweep = type == PK_PULSE ? static_cast<std::int8_t>(r.byte()) : 0;
        in.fine = static_cast<std::int8_t>(r.byte());
        in.crush = static_cast<std::uint8_t>(r.below(16));
        in.attack = r.byte();
        in.decay = r.byte();
        in.sustain = r.byte();
        in.release = r.byte();
        in.repeat = static_cast<std::uint8_t>(r.below(2));
        in.lfo_shape = static_cast<std::uint8_t>(r.below(PK_LFO_SHAPES));
        in.lfo_rate = r.byte();
        in.lfo_sync = static_cast<std::uint8_t>(r.below(2));
        in.flt_mode = static_cast<std::uint8_t>(r.below(PK_FILTER_MODES));
        in.flt_cutoff = r.byte();
        in.flt_reso = r.byte();
        in.flt_key = r.byte();
        in.env2_a = r.byte(), in.env2_d = r.byte(), in.env2_s = r.byte(), in.env2_r = r.byte();
        in.lfo2_shape = static_cast<std::uint8_t>(r.below(PK_LFO_SHAPES));
        in.lfo2_rate = r.byte();
        in.lfo2_sync = static_cast<std::uint8_t>(r.below(2));
        for (auto& e : in.engine) {
            e = r.byte();
        }
        for (auto& src : in.matrix) {
            for (auto& cell : src) {
                cell = static_cast<std::int8_t>(r.below(3) ? 0 : r.below(255) - 127);
            }
        }
        in.pitch_amt = static_cast<std::int8_t>(r.below(97) - 48);
        in.pitch_time = r.byte();
        in.glide = r.byte();
        in.pan = static_cast<std::int8_t>(r.below(255) - 127);
    }
    PkMix& m = s->mix;
    for (int t = 0; t < PK_TRACKS; ++t) {
        m.volume[t] = r.byte();
        m.pan[t] = r.byte();
        m.filter[t] = static_cast<std::uint8_t>(r.below(PK_FILTER_MODES));
        m.cutoff[t] = r.byte();
        m.resonance[t] = r.byte();
        m.drive[t] = r.byte();
        m.tone[t] = r.byte();
        m.send[t] = r.byte();
        m.drive_mix[t] = r.byte();
        m.drive_out[t] = r.byte();
    }
    m.mute = r.byte();
    m.master = r.byte();
    m.delay_time = r.byte();
    m.delay_feedback = r.byte();
    m.delay_tone = r.byte();
    m.delay_return = r.byte();
    m.delay_sync = static_cast<std::uint8_t>(r.byte() & 1u);
    return s;
}

std::vector<std::uint8_t> bytesOf(const PkSong& s)
{
    std::vector<std::uint8_t> out;
    const std::uint32_t n = pk_song_write(
        &s,
        [](void* ctx, const std::uint8_t* b, std::uint32_t k) {
            CHECK(k <= 256u);
            auto* v = static_cast<std::vector<std::uint8_t>*>(ctx);
            v->insert(v->end(), b, b + k);
        },
        &out);
    CHECK(n == out.size());
    return out;
}

bool same(const PkSong& a, const PkSong& b) { return std::memcmp(&a, &b, sizeof a) == 0; }

// A flash in memory, as NOR: an erase sets a 4 KiB sector to FF, a write can only clear bits. `budget` bytes of
// writes and erases (an erase counts 1) go through, then the power is gone: what was cut short stays half done.
struct Flash {
    static Flash* now;
    std::vector<std::uint8_t> mem = std::vector<std::uint8_t>(0x60000, 0xFF);
    long budget = -1; // -1: no end
    bool spend(long n)
    {
        if (budget < 0) {
            return true;
        }
        if (budget < n) {
            budget = 0;
            return false;
        }
        budget -= n;
        return true;
    }
    static const std::uint8_t* data(std::uint32_t off) { return off < now->mem.size() ? now->mem.data() + off : nullptr; }
    static int erase(std::uint32_t off)
    {
        if ((off & 0xFFFu) || off >= now->mem.size() || !now->spend(1)) {
            return -1;
        }
        std::memset(now->mem.data() + off, 0xFF, 0x1000);
        return 0;
    }
    static int write(std::uint32_t off, const void* src, std::uint32_t n)
    {
        if (off + n > now->mem.size()) {
            return -1;
        }
        const auto* b = static_cast<const std::uint8_t*>(src);
        for (std::uint32_t i = 0; i < n; ++i) {
            if (!now->spend(1)) {
                return -1;
            }
            now->mem[off + i] &= b[i];
        }
        return 0;
    }
    PkFlash api() const { return PkFlash{&Flash::data, &Flash::erase, &Flash::write}; }
};
Flash* Flash::now = nullptr;

constexpr std::uint32_t kBase = 0x8000;

// The slot's song, read: true and *out, or false.
bool slotSong(const PkFlash& f, int slot, PkSong& out)
{
    std::uint32_t n = 0;
    const std::uint8_t* b = pk_store_song(&f, kBase, slot, &n);
    return b != nullptr && pk_song_read(&out, b, n) == 0;
}

} // namespace

TEST_CASE("pocket file: a song read back from its bytes is the same song (every field)")
{
    for (std::uint32_t seed : {1u, 7u, 99u}) {
        const auto a = fullSong(seed);
        const auto bytes = bytesOf(*a);
        CHECK(bytes.size() == PK_FILE_BYTES);
        auto b = std::make_unique<PkSong>();
        REQUIRE(pk_song_read(b.get(), bytes.data(), static_cast<std::uint32_t>(bytes.size())) == 0);
        CHECK(same(*a, *b));
        char name[PK_SONG_NAME + 1];
        REQUIRE(pk_song_read_name(bytes.data(), static_cast<std::uint32_t>(bytes.size()), name) == 0);
        CHECK(std::string(name) == "SONG-12 AB");
    }
    auto demo = std::make_unique<PkSong>(), back = std::make_unique<PkSong>();
    pk_song_demo(demo.get());
    const auto bytes = bytesOf(*demo);
    REQUIRE(pk_song_read(back.get(), bytes.data(), static_cast<std::uint32_t>(bytes.size())) == 0);
    CHECK(same(*demo, *back));
}

TEST_CASE("pocket file: bytes that are no song are refused, and the song is left as it was")
{
    const auto a = fullSong(3);
    const auto good = bytesOf(*a);
    auto s = std::make_unique<PkSong>();
    pk_song_demo(s.get());
    const auto before = bytesOf(*s);
    auto refused = [&](std::vector<std::uint8_t> b) {
        CHECK(pk_song_read(s.get(), b.data(), static_cast<std::uint32_t>(b.size())) == -1);
        CHECK(bytesOf(*s) == before);
    };
    refused(std::vector<std::uint8_t>(good.begin(), good.end() - 1)); // short
    auto longer = good;
    longer.push_back(0);
    refused(longer);
    auto magic = good;
    magic[0] = 'X';
    refused(magic);
    auto version = good;
    version[4] = 3;
    refused(version);
    version[4] = 0;
    refused(version);
    auto inst = good;
    inst[5] = 20; // an instrument shorter than version 1's
    refused(inst);
    inst[5] = PK_FILE_V1_INSTRUMENT; // version 2 with version 1's instrument: shorter than version 2's
    refused(inst);
    refused({});
    CHECK(pk_song_read(s.get(), nullptr, 0) == -1);
}

TEST_CASE("pocket file: values out of range are read as empty or their defaults, never kept")
{
    const auto a = fullSong(5);
    auto b = bytesOf(*a);
    b[8] = 5; // tempo 5: under 20
    b[9] = 0;
    b[28] = 0x90;                   // a cell's phrase 90: none
    b[540] = 0xF0;                  // a note F0: none
    b[541] = 0x40;                  // instrument 40
    b[544] = 0x33;                  // command 33
    const std::size_t inst = 540 + std::size_t{PK_PHRASES} * PK_STEPS * 6;
    b[inst] = 200;                  // type 200
    b[inst + PK_FILE_INSTRUMENT + 2] = 0;   // instrument 01 (a WAVE): shape 0, fine
    b[inst + PK_FILE_INSTRUMENT + 5] = 0x40; // crush 40
    b[inst + PK_FILE_INSTRUMENT + 11] = 9;  // LFO shape 9
    b[inst + PK_FILE_INSTRUMENT + 50] = 0x80; // a matrix amount of -128: -127
    const std::size_t mix = inst + std::size_t{PK_INSTRUMENTS} * PK_FILE_INSTRUMENT;
    b[mix + 16] = 7;                // filter 7
    auto s = std::make_unique<PkSong>();
    REQUIRE(pk_song_read(s.get(), b.data(), static_cast<std::uint32_t>(b.size())) == 0);
    CHECK(s->tempo == PK_MIN_TEMPO);
    CHECK(s->rows[0][0] == PK_EMPTY);
    CHECK(s->phrases[0].steps[0].note == PK_NOTE_EMPTY);
    CHECK(s->phrases[0].steps[0].instrument == PK_EMPTY);
    CHECK(s->phrases[0].steps[0].cmd == PK_CMD_NONE);
    CHECK(s->phrases[0].steps[0].cmd_value == 0);
    CHECK(s->instruments[0].type == PK_NONE);
    CHECK(s->instruments[1].type == PK_WAVE);
    CHECK(s->instruments[1].crush == 0);
    CHECK(s->instruments[1].lfo_shape == 0);
    CHECK(s->instruments[1].matrix[0][0] == -127);
    CHECK(s->mix.filter[0] == PK_FILTER_OFF);
}

TEST_CASE("pocket file: a later version's longer instruments and mix are read, their new fields passed over")
{
    const auto a = fullSong(11);
    const auto v1 = bytesOf(*a);
    // the same song with 5 more bytes an instrument and 10 more in the mix
    std::vector<std::uint8_t> v(v1.begin(), v1.begin() + 540 + std::size_t{PK_PHRASES} * PK_STEPS * 6);
    v[5] = PK_FILE_INSTRUMENT + 5;
    v[6] = PK_FILE_MIX + 10;
    std::size_t at = v.size();
    for (int i = 0; i < PK_INSTRUMENTS; ++i, at += PK_FILE_INSTRUMENT) {
        v.insert(v.end(), v1.begin() + static_cast<long>(at), v1.begin() + static_cast<long>(at + PK_FILE_INSTRUMENT));
        v.insert(v.end(), 5, 0xAB);
    }
    v.insert(v.end(), v1.begin() + static_cast<long>(at), v1.end());
    v.insert(v.end(), 10, 0xCD);
    auto b = std::make_unique<PkSong>();
    REQUIRE(pk_song_read(b.get(), v.data(), static_cast<std::uint32_t>(v.size())) == 0);
    CHECK(same(*a, *b));
}

TEST_CASE("pocket file: a song saved before the drive's mix and output (a 70-byte mix) reads with them at defaults")
{
    const auto a = fullSong(13);
    const auto now = bytesOf(*a);
    std::vector<std::uint8_t> old(now.begin(), now.end() - 17); // the first version's mix: 70 bytes
    old[6] = PK_FILE_MIX_FIRST;
    auto b = std::make_unique<PkSong>();
    REQUIRE(pk_song_read(b.get(), old.data(), static_cast<std::uint32_t>(old.size())) == 0);
    for (int t = 0; t < PK_TRACKS; ++t) {
        CHECK(b->mix.drive_mix[t] == 0xFF);
        CHECK(b->mix.drive_out[t] == 0xC0);
        b->mix.drive_mix[t] = a->mix.drive_mix[t];
        b->mix.drive_out[t] = a->mix.drive_out[t];
    }
    CHECK(b->mix.delay_sync == 0);
    b->mix.delay_sync = a->mix.delay_sync;
    b->mix.delay_time = a->mix.delay_time; // (its curve was another: test_pocket_bugs.cpp)
    CHECK(same(*a, *b)); // all else as saved
}

TEST_CASE("pocket file: a song saved before the delay's SYNC (an 86-byte mix) reads with its time in ms")
{
    auto a = fullSong(14);
    a->mix.delay_sync = 1;
    const auto now = bytesOf(*a);
    std::vector<std::uint8_t> old(now.begin(), now.end() - 1);
    old[6] = 86;
    auto b = std::make_unique<PkSong>();
    REQUIRE(pk_song_read(b.get(), old.data(), static_cast<std::uint32_t>(old.size())) == 0);
    CHECK(b->mix.delay_sync == 0);
    b->mix.delay_sync = 1;
    b->mix.delay_time = a->mix.delay_time; // (its curve was another: test_pocket_bugs.cpp)
    CHECK(same(*a, *b));
}

namespace {

// What version 1 kept of an instrument and the matrix has not: the LFO's target and depth, the modulator
// (ENV 2 or LFO 2), LFO 2's depth, two routes.
struct V1Mod {
    std::uint8_t lfo_target = 0, lfo_depth = 0, mod_type = 0, lfo2_depth = 0xFF;
    std::uint8_t route_dest[2] = {0, 0};
    std::int8_t route_amt[2] = {0, 0};
};

// The song as version 1 wrote it: 46-byte instruments (or their first 25), the rest as now.
std::vector<std::uint8_t> v1Bytes(const PkSong& s, const std::vector<V1Mod>& mods, std::uint8_t inst_len = 46)
{
    const auto now = bytesOf(s);
    const std::size_t inst = 540 + std::size_t{PK_PHRASES} * PK_STEPS * 6;
    std::vector<std::uint8_t> v(now.begin(), now.begin() + static_cast<long>(inst));
    v[4] = 1;
    v[5] = inst_len;
    for (int i = 0; i < PK_INSTRUMENTS; ++i) {
        const PkInstrument& in = s.instruments[i];
        const V1Mod m = i < static_cast<int>(mods.size()) ? mods[std::size_t(i)] : V1Mod{};
        std::vector<std::uint8_t> b = {in.type,    in.volume,     in.shape,    std::uint8_t(in.sweep),
                                       std::uint8_t(in.fine), in.crush, in.attack, in.decay,
                                       in.sustain, in.release,    in.repeat,   m.lfo_target,
                                       in.lfo_shape, in.lfo_rate, m.lfo_depth, in.lfo_sync};
        b.insert(b.end(), in.name, in.name + PK_NAME);
        b.push_back(0);
        const std::uint8_t ed[21] = {in.flt_mode,  in.flt_cutoff, in.flt_reso,   in.flt_key,  m.mod_type,
                                     in.env2_a,    in.env2_d,     in.env2_s,     in.env2_r,   in.lfo2_shape,
                                     in.lfo2_rate, m.lfo2_depth,  in.lfo2_sync,  m.route_dest[0], m.route_dest[1],
                                     std::uint8_t(m.route_amt[0]), std::uint8_t(m.route_amt[1]),
                                     std::uint8_t(in.pitch_amt), in.pitch_time, in.glide, std::uint8_t(in.pan)};
        b.insert(b.end(), ed, ed + 21);
        v.insert(v.end(), b.begin(), b.begin() + inst_len);
    }
    v.insert(v.end(), now.end() - PK_FILE_MIX, now.end());
    return v;
}

// fullSong's, as version 1 can say it: no engine bytes, no matrix
std::unique_ptr<PkSong> v1Song(std::uint32_t seed)
{
    auto s = fullSong(seed);
    for (auto& in : s->instruments) {
        std::memset(in.engine, 0, sizeof in.engine);
        std::memset(in.matrix, 0, sizeof in.matrix);
    }
    return s;
}

} // namespace

TEST_CASE("pocket file: a SHARK, and SWEEP on any wave, are kept")
{
    auto a = std::make_unique<PkSong>(), b = std::make_unique<PkSong>();
    pk_song_clear(a.get());
    for (const int type : {PK_PULSE, PK_WAVE, PK_NOISE, PK_SHARK, PK_TIDAL, PK_BREAK, PK_GROVE, PK_CEPH, PK_WINDS, PK_DRUMS, PK_MIDI}) {
        a->instruments[type] = pk_instrument(static_cast<std::uint8_t>(type), "SWEPT");
        a->instruments[type].sweep = static_cast<std::int8_t>(-10 * type);
    }
    a->instruments[PK_SHARK].engine[PK_SH_SAWS] = 9;
    const auto bytes = bytesOf(*a);
    REQUIRE(pk_song_read(b.get(), bytes.data(), static_cast<std::uint32_t>(bytes.size())) == 0);
    CHECK(same(*a, *b));
}

TEST_CASE("pocket file: a version-1 song reads with everything it kept; no LFO target and no routes: no matrix")
{
    const auto a = v1Song(31);
    const auto v1 = v1Bytes(*a, {});
    auto b = std::make_unique<PkSong>();
    REQUIRE(pk_song_read(b.get(), v1.data(), static_cast<std::uint32_t>(v1.size())) == 0);
    CHECK(same(*a, *b));
}

TEST_CASE("pocket file: version 1's LFO target and modulator routes become matrix cells that sound the same")
{
    enum { V1_PITCH = 1, V1_VOLUME, V1_CUTOFF, V1_PAN, V1_DUTY };
    enum { R_PITCH = 1, R_CUTOFF, R_VOLUME, R_PAN, R_TIMBRE, R_LFO_RATE };
    const auto a = v1Song(37);
    std::vector<V1Mod> mods(PK_INSTRUMENTS);
    // instrument 0 (PULSE): LFO 1 on PITCH, full; ENV 2 to PITCH +7F and to CUTOFF -40
    mods[0].lfo_target = V1_PITCH, mods[0].lfo_depth = 0xFF;
    mods[0].route_dest[0] = R_PITCH, mods[0].route_amt[0] = 127;
    mods[0].route_dest[1] = R_CUTOFF, mods[0].route_amt[1] = -0x40;
    // instrument 1 (WAVE): LFO 1 on CUTOFF at FF (4 octaves then: 4/6 of the matrix's 6); LFO 2 at depth 80 to PAN
    // +7F, and to TIMBRE (a WAVE has none: gone)
    mods[1].lfo_target = V1_CUTOFF, mods[1].lfo_depth = 0xFF;
    mods[1].mod_type = 1, mods[1].lfo2_depth = 0x80;
    mods[1].route_dest[0] = R_PAN, mods[1].route_amt[0] = 127;
    mods[1].route_dest[1] = R_TIMBRE, mods[1].route_amt[1] = 127;
    // instrument 3 (PULSE): LFO 1 on DUTY at 80; ENV 2 to PITCH +20 (was linear: 12 x 20/7F; now a x |a|), and to
    // LFO 1's rate (no cell: gone)
    mods[3].lfo_target = V1_DUTY, mods[3].lfo_depth = 0x80;
    mods[3].route_dest[0] = R_PITCH, mods[3].route_amt[0] = 0x20;
    mods[3].route_dest[1] = R_LFO_RATE, mods[3].route_amt[1] = 0x40;
    // instrument 4 (WAVE): LFO 1 on DUTY: a WAVE has none, gone
    mods[4].lfo_target = V1_DUTY, mods[4].lfo_depth = 0xFF;
    const auto v1 = v1Bytes(*a, mods);
    auto b = std::make_unique<PkSong>();
    REQUIRE(pk_song_read(b.get(), v1.data(), static_cast<std::uint32_t>(v1.size())) == 0);
    REQUIRE(a->instruments[0].type == PK_PULSE);
    REQUIRE(a->instruments[1].type == PK_WAVE);
    REQUIRE(a->instruments[3].type == PK_PULSE);
    REQUIRE(a->instruments[4].type == PK_WAVE);
    auto cells = [](const PkInstrument& in) {
        int n = 0;
        for (const auto& src : in.matrix) {
            for (const auto cell : src) {
                n += cell != 0;
            }
        }
        return n;
    };
    const PkInstrument& i0 = b->instruments[0];
    CHECK(i0.matrix[PK_SRC_LFO1][PK_DST_PITCH] == 127);
    CHECK(i0.matrix[PK_SRC_ENV2][PK_DST_PITCH] == 127);   // 12 semitones either way
    CHECK(i0.matrix[PK_SRC_ENV2][PK_DST_CUTOFF] == -0x40);
    CHECK(cells(i0) == 3);
    const PkInstrument& i1 = b->instruments[1];
    CHECK(i1.matrix[PK_SRC_LFO1][PK_DST_CUTOFF] == 85);    // 127 x 4/6
    CHECK(i1.matrix[PK_SRC_LFO2][PK_DST_PAN] == 64);       // 127 x 80/FF
    CHECK(cells(i1) == 2);
    const PkInstrument& i3 = b->instruments[3];
    CHECK(i3.matrix[PK_SRC_LFO1][PK_DST_ENG1] == 64);      // 127 x 80/FF
    CHECK(i3.matrix[PK_SRC_ENV2][PK_DST_PITCH] == 64);     // 127 x sqrt(20/7F): the same 1.9 semitones
    CHECK(cells(i3) == 2);
    CHECK(cells(b->instruments[4]) == 0);
    CHECK(cells(b->instruments[2]) == 0);
    // all else as saved
    for (auto& in : b->instruments) {
        std::memset(in.matrix, 0, sizeof in.matrix);
    }
    CHECK(same(*a, *b));
}

TEST_CASE("pocket file: a version-1 song saved before the EDIT page (25-byte instruments) reads with its defaults")
{
    enum { V1_VOLUME = 2 };
    const auto a = v1Song(17);
    std::vector<V1Mod> mods(1);
    mods[0].lfo_target = V1_VOLUME, mods[0].lfo_depth = 0xFF;
    const auto old = v1Bytes(*a, mods, PK_FILE_V1_INSTRUMENT_FIRST);
    auto b = std::make_unique<PkSong>();
    REQUIRE(pk_song_read(b.get(), old.data(), static_cast<std::uint32_t>(old.size())) == 0);
    for (int i = 0; i < PK_INSTRUMENTS; ++i) {
        const PkInstrument d = pk_instrument(a->instruments[i].type, nullptr);
        PkInstrument& got = b->instruments[i];
        CHECK(got.flt_mode == d.flt_mode);
        CHECK(got.flt_cutoff == d.flt_cutoff);
        CHECK(got.env2_d == d.env2_d);
        CHECK(got.pitch_amt == 0);
        CHECK(got.glide == 0);
        CHECK(got.volume == a->instruments[i].volume); // the first fields as saved
        CHECK(got.lfo_rate == a->instruments[i].lfo_rate);
        CHECK(std::memcmp(got.name, a->instruments[i].name, PK_NAME) == 0);
    }
    CHECK(b->instruments[0].matrix[PK_SRC_LFO1][PK_DST_VOLUME] == 127); // its LFO target, as a cell
}

TEST_CASE("pocket store: slots save and read back; the FM-1 opens the one saved last")
{
    Flash fl;
    Flash::now = &fl;
    const PkFlash f = fl.api();
    std::uint32_t n = 99;
    CHECK(pk_store_latest(&f, kBase) == -1);
    CHECK(pk_store_song(&f, kBase, 0, &n) == nullptr);
    const auto a = fullSong(21), b = fullSong(22), c = fullSong(23);
    REQUIRE(pk_store_save(&f, kBase, 2, a.get()) == 0);
    CHECK(pk_store_latest(&f, kBase) == 2);
    REQUIRE(pk_store_save(&f, kBase, 0, b.get()) == 0);
    CHECK(pk_store_latest(&f, kBase) == 0);
    auto got = std::make_unique<PkSong>();
    REQUIRE(slotSong(f, 2, *got));
    CHECK(same(*got, *a));
    REQUIRE(slotSong(f, 0, *got));
    CHECK(same(*got, *b));
    // saved again and again: the copies take turns, the slot always reads the last
    for (int i = 0; i < 5; ++i) {
        REQUIRE(pk_store_save(&f, kBase, 2, (i & 1) ? a.get() : c.get()) == 0);
        REQUIRE(slotSong(f, 2, *got));
        CHECK(same(*got, (i & 1) ? *a : *c));
        CHECK(pk_store_latest(&f, kBase) == 2);
    }
    CHECK(!slotSong(f, 1, *got));
    CHECK(!slotSong(f, 3, *got));
    CHECK(pk_store_save(&f, kBase, 4, a.get()) == -1);
    // nothing outside the slots was touched
    for (std::size_t i = 0; i < fl.mem.size(); ++i) {
        if (i < kBase || i >= kBase + PK_STORE_BYTES) {
            REQUIRE(fl.mem[i] == 0xFF);
        }
    }
}

TEST_CASE("pocket store: a save cut short anywhere (the power gone) leaves the song saved before")
{
    const auto a = fullSong(31), b = fullSong(32);
    long full = 0;
    {
        Flash fl;
        Flash::now = &fl;
        const PkFlash f = fl.api();
        REQUIRE(pk_store_save(&f, kBase, 1, a.get()) == 0);
        fl.budget = 1L << 30;
        REQUIRE(pk_store_save(&f, kBase, 1, b.get()) == 0);
        full = (1L << 30) - fl.budget;
    }
    CHECK(full > static_cast<long>(PK_FILE_BYTES));
    auto got = std::make_unique<PkSong>();
    for (long cut = 0; cut <= full; cut += (cut < 8 || cut > full - 40) ? 1 : 997) {
        Flash fl;
        Flash::now = &fl;
        const PkFlash f = fl.api();
        REQUIRE(pk_store_save(&f, kBase, 1, a.get()) == 0);
        fl.budget = cut;
        const int rc = pk_store_save(&f, kBase, 1, b.get());
        fl.budget = -1;
        INFO("cut after ", cut, " of ", full);
        REQUIRE(slotSong(f, 1, *got));
        if (rc == 0) {
            CHECK(same(*got, *b));
        } else {
            CHECK(same(*got, *a)); // not whole: the old song
        }
        CHECK(pk_store_latest(&f, kBase) == 1);
        // and the next save, the power back, goes through
        REQUIRE(pk_store_save(&f, kBase, 1, b.get()) == 0);
        REQUIRE(slotSong(f, 1, *got));
        CHECK(same(*got, *b));
    }
}

TEST_CASE("pocket store: a damaged copy is passed over for the other")
{
    Flash fl;
    Flash::now = &fl;
    const PkFlash f = fl.api();
    const auto a = fullSong(41), b = fullSong(42);
    REQUIRE(pk_store_save(&f, kBase, 3, a.get()) == 0); // copy A
    REQUIRE(pk_store_save(&f, kBase, 3, b.get()) == 0); // copy B, current
    const std::uint32_t copyB = kBase + 3u * 2u * PK_STORE_COPY + PK_STORE_COPY;
    fl.mem[copyB + PK_STORE_HEAD + 1000] ^= 0x10; // a bit gone in B's data
    auto got = std::make_unique<PkSong>();
    REQUIRE(slotSong(f, 3, *got));
    CHECK(same(*got, *a));
    fl.mem[copyB - PK_STORE_COPY + 3] ^= 0x01; // and A's head: no song at all
    CHECK(!slotSong(f, 3, *got));
    CHECK(pk_store_latest(&f, kBase) == -1);
}
