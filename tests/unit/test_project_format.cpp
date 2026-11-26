// M1.7: the project file format, version 1.

#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sample/starter_kit.hpp"

#include <doctest.h>

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

using namespace tracker::engine;
using namespace tracker::engine::model;
using tracker::engine::io::crc32;
using tracker::engine::io::decodeProject;
using tracker::engine::io::encodeProject;

namespace {

bool hasWarning(const io::DecodeResult& r, const std::string& part)
{
    for (const std::string& w : r.warnings) {
        if (w.find(part) != std::string::npos) {
            return true;
        }
    }
    return false;
}

std::uint32_t get32(const std::vector<std::uint8_t>& b, std::size_t at)
{
    return std::uint32_t{b[at]} | (std::uint32_t{b[at + 1]} << 8) | (std::uint32_t{b[at + 2]} << 16) |
           (std::uint32_t{b[at + 3]} << 24);
}

void put32(std::vector<std::uint8_t>& b, std::size_t at, std::uint32_t v)
{
    for (int i = 0; i < 4; ++i) {
        b[at + static_cast<std::size_t>(i)] = static_cast<std::uint8_t>(v >> (8 * i));
    }
}

// Replaces the trailing CRC chunk after the bytes before it were changed.
void reseal(std::vector<std::uint8_t>& file)
{
    const std::size_t crcChunk = file.size() - 12;
    put32(file, crcChunk + 8, crc32(std::span<const std::uint8_t>(file.data(), crcChunk)));
}

// Finds a chunk by id; returns its header offset (or npos).
std::size_t findChunk(const std::vector<std::uint8_t>& file, const char* id)
{
    std::size_t pos = 8;
    while (pos + 8 <= file.size()) {
        if (std::memcmp(file.data() + pos, id, 4) == 0) {
            return pos;
        }
        pos += 8 + get32(file, pos + 4);
    }
    return std::string::npos;
}

// A song with something in every pool.
std::unique_ptr<Song> busySong()
{
    auto s = std::make_unique<Song>();
    for (const EditOp& op : starterProjectEdits(*s)) {
        apply(*s, op);
    }
    std::uint32_t lcg = 7;
    auto next = [&] { return lcg = lcg * 1664525u + 1013904223u; };
    for (int i = 0; i < 3000; ++i) {
        const std::uint32_t r = next();
        switch (r % 6) {
        case 0: apply(*s, setSongCell(*s, static_cast<int>(next() % 256), static_cast<int>(next() % 8), static_cast<std::uint8_t>(next() % 255))); break;
        case 1: apply(*s, setChainStep(*s, static_cast<int>(next() % 255), static_cast<int>(next() % 16), ChainStep{static_cast<std::uint8_t>(next() % 255), static_cast<std::int8_t>(next())})); break;
        case 2: apply(*s, setPhraseStep(*s, static_cast<int>(next() % 255), static_cast<int>(next() % 16), PhraseStep{static_cast<std::uint8_t>(next() % 120), 0x01, static_cast<std::uint8_t>(next()), kStepHasVolume, 0x12, static_cast<std::uint8_t>(next()), 0x0A, 0x37})); break;
        case 3: apply(*s, setGrooveTicks(*s, static_cast<int>(next() % 32), static_cast<int>(next() % 16), static_cast<std::uint8_t>(next()))); break;
        case 4: apply(*s, setRackParam(*s, static_cast<int>(next() % 8), static_cast<int>(next() % 9), static_cast<int>(next() % 16), static_cast<std::uint8_t>(next()))); break;
        default: apply(*s, setTableStep(*s, static_cast<int>(next() % 128), static_cast<int>(next() % 16), TableStep{1, 1, -3, 0x01, 0x40, 0, 0, 0})); break;
        }
    }
    apply(*s, setTempo(*s, 173));
    apply(*s, setProjectTranspose(*s, -5));
    for (const EditOp& op : setSampleFile(*s, 0x40, "MY_LOOP.WAV")) {
        apply(*s, op);
    }
    s->project.name = {'D', 'E', 'M', 'O'};
    s->project.randomSeed = 0xDEADBEEF;
    return s;
}

} // namespace

TEST_CASE("CRC-32 matches the standard check value")
{
    const char* text = "123456789";
    CHECK(crc32(std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(text), 9)) == 0xCBF43926u);
    CHECK(crc32({}) == 0u);
}

TEST_CASE("a song survives a round trip byte for byte")
{
    for (int k = 0; k < 2; ++k) {
        auto song = k == 0 ? std::make_unique<Song>() : busySong();
        const auto file = encodeProject(*song);
        const auto back = decodeProject(file);
        REQUIRE_MESSAGE(back.song, back.error);
        CHECK(back.warnings.empty());
        CHECK(std::memcmp(back.song.get(), song.get(), sizeof(Song)) == 0);
        CHECK(encodeProject(*back.song) == file); // and encodes identically again
    }
}

TEST_CASE("the version 1 layout is pinned")
{
    const auto file = encodeProject(Song{});
    CHECK(file[0] == 'T');
    CHECK(file[3] == 'P');
    CHECK(file[4] == 1);
    CHECK(file[5] == 0);
    // Header, 13 data chunks + the CRC chunk, settings payload, pools, CRC value.
    CHECK(file.size() == 8 + 14 * 8 + 24 + (sizeof(Song) - sizeof(ProjectSettings)) + 4);
    const char* order[] = {"PROJ", "ROWS", "CHNS", "PHRS", "INST", "TABL", "GROV", "RACK", "SMPL", "MIXR", "CRC "};
    std::size_t last = 0;
    for (const char* id : order) {
        const std::size_t at = findChunk(file, id);
        REQUIRE_MESSAGE(at != std::string::npos, id);
        CHECK(at > last);
        last = at;
    }
    // Tempo is stored little-endian at a fixed place in PROJ.
    const std::size_t proj = findChunk(file, "PROJ");
    CHECK(file[proj + 8 + 16] == (kDefaultTempo & 0xFF));
    CHECK(file[proj + 8 + 17] == (kDefaultTempo >> 8));
}

TEST_CASE("bad files are rejected with a reason, and load nothing")
{
    const auto good = encodeProject(*busySong());

    auto notOurs = good;
    notOurs[0] = 'X';
    CHECK(decodeProject(notOurs).error.find("not a Glyph-Box") != std::string::npos);

    auto newer = good;
    newer[4] = 2;
    const auto rNewer = decodeProject(newer);
    CHECK_FALSE(rNewer.song);
    CHECK(rNewer.error.find("newer") != std::string::npos);

    auto damaged = good;
    damaged[1000] ^= 0x01; // one flipped bit inside the song data
    const auto rDamaged = decodeProject(damaged);
    CHECK_FALSE(rDamaged.song);
    CHECK(rDamaged.error.find("damaged") != std::string::npos);

    const std::vector<std::uint8_t> cut(good.begin(), good.begin() + 5000);
    const auto rCut = decodeProject(cut);
    CHECK_FALSE(rCut.song);
    CHECK(rCut.error.find("cut short") != std::string::npos);

    CHECK_FALSE(decodeProject({}).song);
}

TEST_CASE("unknown chunks are skipped with a warning (files from newer versions)")
{
    auto file = encodeProject(*busySong());
    const std::size_t crcAt = file.size() - 12;
    const std::vector<std::uint8_t> extra = {'F', 'U', 'T', 'R', 3, 0, 0, 0, 1, 2, 3};
    file.insert(file.begin() + static_cast<std::ptrdiff_t>(crcAt), extra.begin(), extra.end());
    reseal(file);
    const auto r = decodeProject(file);
    REQUIRE_MESSAGE(r.song, r.error);
    CHECK(hasWarning(r, "FUTR"));
    CHECK(std::memcmp(r.song.get(), busySong().get(), sizeof(Song)) == 0);
}

TEST_CASE("a missing or short chunk keeps defaults for what it lacks, with a warning")
{
    const auto song = busySong();
    auto file = encodeProject(*song);

    // Drop the GROV chunk entirely.
    {
        auto f = file;
        const std::size_t at = findChunk(f, "GROV");
        const std::size_t len = 8 + get32(f, at + 4);
        f.erase(f.begin() + static_cast<std::ptrdiff_t>(at), f.begin() + static_cast<std::ptrdiff_t>(at + len));
        reseal(f);
        const auto r = decodeProject(f);
        REQUIRE_MESSAGE(r.song, r.error);
        CHECK(hasWarning(r, "GROV missing"));
        CHECK(r.song->grooves == Song{}.grooves);
        CHECK(r.song->phrases == song->phrases);
    }
    // Shorten RACK by its last 16 bytes.
    {
        auto f = file;
        const std::size_t at = findChunk(f, "RACK");
        const std::uint32_t len = get32(f, at + 4);
        put32(f, at + 4, len - 16);
        f.erase(f.begin() + static_cast<std::ptrdiff_t>(at + 8 + len - 16), f.begin() + static_cast<std::ptrdiff_t>(at + 8 + len));
        reseal(f);
        const auto r = decodeProject(f);
        REQUIRE_MESSAGE(r.song, r.error);
        CHECK(hasWarning(r, "RACK is shorter"));
        CHECK(r.song->racks[0] == song->racks[0]);
        CHECK(r.song->racks[7].slots[7].params == Song{}.racks[7].slots[7].params);
    }
}

TEST_CASE("a file without a checksum still loads, with a warning")
{
    auto file = encodeProject(*busySong());
    file.resize(file.size() - 12);
    const auto r = decodeProject(file);
    REQUIRE_MESSAGE(r.song, r.error);
    CHECK(hasWarning(r, "no checksum"));
}

TEST_CASE("an out-of-range tempo is clamped on load")
{
    auto file = encodeProject(Song{});
    const std::size_t proj = findChunk(file, "PROJ");
    file[proj + 8 + 16] = 0x00;
    file[proj + 8 + 17] = 0x00; // tempo 0
    reseal(file);
    const auto r = decodeProject(file);
    REQUIRE(r.song);
    CHECK(r.song->project.tempo == kMinTempo);
}

TEST_CASE("a file from before M3.5 (no MIXR chunk) loads with the default mixer and no warning")
{
    auto song = busySong();
    song->mixer.slots[kMaster].params[7] = 0x40;
    auto file = encodeProject(*song);
    const std::size_t at = findChunk(file, "MIXR");
    REQUIRE(at != std::string::npos);
    const std::size_t len = 8 + get32(file, at + 4);
    file.erase(file.begin() + static_cast<std::ptrdiff_t>(at), file.begin() + static_cast<std::ptrdiff_t>(at + len));
    reseal(file);
    const auto r = decodeProject(file);
    REQUIRE_MESSAGE(r.song, r.error);
    CHECK(r.warnings.empty());
    CHECK(r.song->mixer == Mixer{});
    CHECK(r.song->phrases == song->phrases);
}

TEST_CASE("sample names that are not one plain file name are emptied on load")
{
    CHECK(io::isSafeSampleFileName("loop.wav"));
    CHECK(io::isSafeSampleFileName("my loop (2).WAV"));
    CHECK(io::isSafeSampleFileName("KIT:KICK")); // a kit name, never a path
    CHECK(io::isSafeSampleFileName(""));
    CHECK_FALSE(io::isSafeSampleFileName(".."));
    CHECK_FALSE(io::isSafeSampleFileName("."));
    CHECK_FALSE(io::isSafeSampleFileName("../evil.wav"));
    CHECK_FALSE(io::isSafeSampleFileName("a/b.wav"));
    CHECK_FALSE(io::isSafeSampleFileName("a\\b.wav"));
    CHECK_FALSE(io::isSafeSampleFileName("C:evil.wav"));
    CHECK_FALSE(io::isSafeSampleFileName("x.wav:stream"));

    Song song;
    auto name = [&](int slot, const char* text) {
        auto& f = song.samples[static_cast<std::size_t>(slot)].file;
        f.fill('\0');
        const std::string_view t(text);
        std::copy_n(t.begin(), std::min(t.size(), f.size() - 1), f.begin());
    };
    name(0, "KIT:KICK");
    name(1, "ok.wav");
    name(2, "../../outside.wav");
    name(3, "C:\\Windows\\win.ini");
    const auto back = decodeProject(encodeProject(song));
    REQUIRE_MESSAGE(back.song, back.error);
    CHECK(std::string(back.song->samples[0].file.data()) == "KIT:KICK");
    CHECK(std::string(back.song->samples[1].file.data()) == "ok.wav");
    CHECK(back.song->samples[2].file[0] == '\0');
    CHECK(back.song->samples[3].file[0] == '\0');
    CHECK(hasWarning(back, "sample slot 2"));
    CHECK(hasWarning(back, "sample slot 3"));
}

TEST_CASE("a short PROJ chunk keeps the defaults for what is missing, not tempo 20 and seed 0")
{
    Song song;
    for (const EditOp& op : setProjectName(song, "SHORT")) {
        apply(song, op);
    }
    auto file = encodeProject(song);
    const std::size_t proj = findChunk(file, "PROJ");
    REQUIRE(proj != std::string::npos);
    const std::uint32_t full = get32(file, proj + 4);
    REQUIRE(full > 16);
    // Only the name: tempo, transpose and seed cut off.
    file.erase(file.begin() + static_cast<std::ptrdiff_t>(proj + 8 + 16), file.begin() + static_cast<std::ptrdiff_t>(proj + 8 + full));
    put32(file, proj + 4, 16);
    reseal(file);
    const auto r = decodeProject(file);
    REQUIRE_MESSAGE(r.song, r.error);
    CHECK(hasWarning(r, "shorter than expected"));
    const ProjectSettings defaults;
    CHECK(std::string(r.song->project.name.data(), 5) == "SHORT");
    CHECK(r.song->project.tempo == defaults.tempo);
    CHECK(r.song->project.transpose == defaults.transpose);
    CHECK(r.song->project.randomSeed == defaults.randomSeed);
}

TEST_CASE("phrase settings: edit ops in range, a phrase's for undo, saved in their own optional chunk (decision 0060)")
{
    Song song;
    CHECK(song.phraseSettings[3].steps() == 16); // all zeros: 16 steps in 4s, no command
    CHECK(song.phraseSettings[3].beatRows() == 4);
    const EditOp len = setPhraseLength(song, 3, 12);
    REQUIRE(len.length == 1);
    CHECK(classify(len.offset).pool == Pool::Phrases);
    CHECK(classify(len.offset).index == 3);
    apply(song, len);
    apply(song, setPhraseBeat(song, 3, 3));
    apply(song, setPhraseCommand(song, 3, kCmdVibrato, 0x24));
    CHECK(song.phraseSettings[3].steps() == 12);
    CHECK(song.phraseSettings[3].beatRows() == 3);
    CHECK(song.phraseSettings[3].cmd == kCmdVibrato);
    CHECK(setPhraseLength(song, 3, 0).length == 0);
    CHECK(setPhraseLength(song, 3, 17).length == 0);
    CHECK(setPhraseBeat(song, kPhraseCount, 4).length == 0);
    CHECK(setPhraseCommand(song, 3, kCmdNone, 0x55).after[1] == 0); // no command, no value

    const auto file = encodeProject(song);
    const auto back = decodeProject(file);
    REQUIRE(back.song);
    CHECK(back.song->phraseSettings[3] == song.phraseSettings[3]);
    CHECK(back.warnings.empty());
}
