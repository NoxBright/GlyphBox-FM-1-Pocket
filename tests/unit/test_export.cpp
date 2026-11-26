// M4.1: offline export (song once + tail, mix and stems), and play starting the same way every time.

#include "export_files.hpp"
#include "session.hpp"

#include "../audio/demo_song.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/rack_host.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/engine/synth/drawn_waves.hpp"
#include "tracker/platform/files.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <memory>
#include <thread>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = 48000;

// Collects every stream in memory.
struct MemorySink : ExportSink {
    std::vector<std::vector<float>> streams = std::vector<std::vector<float>>(1 + StemTaps::kCount);
    bool write(int stream, std::span<const float> stereo) override
    {
        auto& s = streams[static_cast<std::size_t>(stream)];
        s.insert(s.end(), stereo.begin(), stereo.end());
        return true;
    }
};

ExportReport exportToMemory(const Song& song, MemorySink& sink, bool stems = true)
{
    ExportOptions o;
    o.stems = stems;
    return exportSong(song, kitSamplesFor(song, kRate), kRate, o, sink);
}

// One step of a phrase on a track: the frames a step lasts at `bpm` with 6 ticks.
std::uint64_t stepFrames(int bpm) { return static_cast<std::uint64_t>(6.0 * 60.0 / (bpm * 24.0) * kRate); }

struct TempDir {
    fs::path path;
    TempDir()
    {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("tracker-export-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

} // namespace

TEST_CASE("export plays the song once: it ends when the longest track finishes its first pass")
{
    // Track 1: one phrase (16 steps), looping. Track 2: two rows of chains, 32 steps.
    auto s = test::chipDemoSong(); // tracks 1-5: one phrase each, 140 BPM
    for (const EditOp& op : {setChainStep(*s, 9, 0, ChainStep{1, 0}), setSongCell(*s, 0, 1, 9), setSongCell(*s, 1, 1, 9)}) {
        REQUIRE(apply(*s, op));
    }
    MemorySink sink;
    const ExportReport r = exportToMemory(*s, sink, false);
    CHECK(r.ended);
    const std::uint64_t pass = 32 * stepFrames(140);
    CHECK(r.songFrames + 64 >= pass); // ticks are whole samples: allow a little rounding
    CHECK(r.songFrames < pass + Engine::kSubBlock + 64);
    CHECK(r.frames > r.songFrames);           // a tail after the last notes ...
    CHECK(r.frames < r.songFrames + kRate * 3); // ... that ends once silent
    CHECK(sink.streams[0].size() == r.frames * 2);
    // The last block is silent: the export stopped on silence, not on the cap.
    float last = 0.0f;
    for (std::size_t i = sink.streams[0].size() - Engine::kSubBlock * 2; i < sink.streams[0].size(); ++i) {
        last = std::max(last, std::fabs(sink.streams[0][i]));
    }
    CHECK(last < ExportOptions::kSilence);
}

TEST_CASE("stems: tracks after their strips and the send returns add up to the master's input")
{
    // The M3.3 rack demo: effects on every track, the master at its neutral defaults.
    auto s = test::rackDemoSong();
    REQUIRE(apply(*s, setRackParam(*s, 0, 0, kStripSendA, 0x60)));
    REQUIRE(apply(*s, setRackParam(*s, 4, 0, kStripSendB, 0x80)));
    MemorySink sink;
    const ExportReport r = exportToMemory(*s, sink);
    REQUIRE(r.ended);
    REQUIRE(r.peak < Engine::kClipThreshold); // below the safety clipper: the master passes it unchanged
    int silentStems = 0;
    for (int i = 0; i < StemTaps::kCount; ++i) {
        REQUIRE(sink.streams[static_cast<std::size_t>(i) + 1].size() == sink.streams[0].size());
        silentStems += r.stemPeaks[static_cast<std::size_t>(i)] == 0.0f ? 1 : 0;
    }
    CHECK(silentStems == 3); // tracks 6-8 have nothing; both returns are fed
    for (std::size_t f = 0; f < sink.streams[0].size(); ++f) {
        float sum = 0.0f;
        for (int t = 0; t < kTrackCount; ++t) {
            sum += sink.streams[static_cast<std::size_t>(t) + 1][f];
        }
        sum += sink.streams[1 + StemTaps::kSendA][f] + sink.streams[1 + StemTaps::kSendB][f];
        REQUIRE(sink.streams[0][f] == sum); // the same additions in the same order: exact
    }
}

TEST_CASE("play starts the same way whatever played before: live playback equals the export, bit for bit")
{
    const auto song = test::mixDemoSong(); // every effect type, both busses, the master, samples and chips
    MemorySink exported;
    const ExportReport r = exportToMemory(*song, exported, false);
    REQUIRE(r.ended);

    // "Live": an engine with a history (previews, another play, a stop, odd block sizes) ...
    auto engine = std::make_unique<Engine>(kRate);
    SampleLibrary library(engine.get());
    Document doc(engine.get());
    const SampleBank bank = kitSamplesFor(*song, kRate);
    for (std::size_t i = 0; i < bank.size(); ++i) {
        if (bank[i]) {
            library.assign(static_cast<int>(i), bank[i]);
        }
    }
    doc.replaceSong(*song);
    std::vector<float> buf(4096 * 2);
    do {
        doc.flush();
        engine->process(buf.data(), 37);
    } while (doc.pending() > 0);
    RackHost racks(engine.get());
    racks.sync(doc.song());
    WaveHost waves(engine.get());
    waves.sync(doc.song());
    Command preview{Command::Type::PreviewNote, 60.0f, 2, 0x10};
    engine->post(preview);
    engine->process(buf.data(), 1000);
    engine->post({Command::Type::Play, 0.0f});
    for (int b = 0; b < 40; ++b) {
        engine->process(buf.data(), 441);
    }
    engine->post({Command::Type::Stop});
    engine->process(buf.data(), 999);

    // ... then plays the song as a device with 480-frame buffers would.
    engine->post({Command::Type::Play, 0.0f});
    std::vector<float> live;
    while (live.size() < r.songFrames * 2) {
        engine->process(buf.data(), 480);
        // Frames rendered before the command came first; the play begins where the engine says.
        const int from = live.empty() ? engine->playStartedAt() : 0;
        if (live.empty() && from < 0) {
            continue;
        }
        live.insert(live.end(), buf.begin() + from * 2, buf.begin() + 480 * 2);
    }
    REQUIRE(r.songFrames > 80000);
    for (std::size_t i = 0; i < r.songFrames * 2; ++i) { // up to the end of the pass: live playback loops on
        REQUIRE(live[i] == exported.streams[0][i]);
    }
}

TEST_CASE("the output is the same whatever the device's buffer size")
{
    const auto song = test::mixDemoSong();
    auto render = [&](int block) {
        auto engine = std::make_unique<Engine>(kRate);
        SampleLibrary library(engine.get());
        Document doc(engine.get());
        const SampleBank bank = kitSamplesFor(*song, kRate);
        for (std::size_t i = 0; i < bank.size(); ++i) {
            if (bank[i]) {
                library.assign(static_cast<int>(i), bank[i]);
            }
        }
        doc.replaceSong(*song);
        doc.flush();
        engine->process(nullptr, 0);
        RackHost racks(engine.get());
        racks.sync(doc.song());
        WaveHost waves(engine.get());
        waves.sync(doc.song());
        engine->process(nullptr, 0);
        engine->post({Command::Type::Play, 0.0f});
        std::vector<float> out;
        std::vector<float> buf(static_cast<std::size_t>(block) * 2);
        while (out.size() < static_cast<std::size_t>(kRate) * 2) {
            engine->process(buf.data(), block);
            out.insert(out.end(), buf.begin(), buf.end());
        }
        out.resize(static_cast<std::size_t>(kRate) * 2);
        return out;
    };
    const auto reference = render(256);
    for (int block : {37, 441, 480, 1000, 4096}) {
        CAPTURE(block);
        REQUIRE(render(block) == reference);
    }
}

TEST_CASE("an export can be cancelled; a failing sink stops it")
{
    const auto song = test::mixDemoSong();
    struct CancelAfter : ExportSink {
        std::atomic<bool>* cancel = nullptr;
        int writes = 0;
        bool write(int, std::span<const float>) override
        {
            if (++writes == 10) {
                cancel->store(true);
            }
            return true;
        }
    };
    std::atomic<bool> cancel{false};
    CancelAfter sink;
    sink.cancel = &cancel;
    ExportOptions o;
    const ExportReport r = exportSong(*song, kitSamplesFor(*song, kRate), kRate, o, sink, nullptr, &cancel);
    CHECK(r.cancelled);
    CHECK_FALSE(r.ended);
    CHECK(r.frames == 10 * Engine::kSubBlock);

    struct Failing : ExportSink {
        bool write(int, std::span<const float>) override { return false; }
    } failing;
    CHECK(exportSong(*song, kitSamplesFor(*song, kRate), kRate, o, failing).failed);
}

TEST_CASE("export to files: 32-bit float WAVs, silent stems left out, an earlier export replaced")
{
    TempDir dir;
    const auto song = test::rackDemoSong();
    // A file left from an earlier export of a stem that is silent now must go.
    std::string error;
    REQUIRE(platform::writeFileAtomic(dir.path / "track-8.wav", std::vector<std::uint8_t>{1, 2, 3}, error));
    ExportOptions o;
    o.stems = true;
    const app::ExportFilesResult r = app::exportToFolder(*song, kitSamplesFor(*song, kRate), kRate, dir.path, o);
    REQUIRE(r.ok);
    REQUIRE(r.files.size() == 1 + 5); // the mix and tracks 1-5; tracks 6-8 and both sends are silent
    CHECK(r.files[0].filename() == "mix.wav");
    CHECK_FALSE(fs::exists(dir.path / "track-8.wav"));
    CHECK_FALSE(fs::exists(dir.path / "mix.wav.part"));
    std::vector<std::uint8_t> bytes;
    REQUIRE(platform::readFile(dir.path / "mix.wav", bytes, error));
    REQUIRE(bytes.size() == io::kFloatHeaderBytes + r.report.frames * 2 * sizeof(float));
    const auto header = io::wavFloatHeader(r.report.frames, 2, kRate);
    CHECK(std::equal(header.begin(), header.end(), bytes.begin()));
    float first = 0.0f;
    std::memcpy(&first, bytes.data() + io::kFloatHeaderBytes, sizeof(float));
    CHECK(std::isfinite(first));
}

TEST_CASE("export to files: 24- and 16-bit PCM with dither match the float mix; the same export gives the same bytes; mix only (M5.D5)")
{
    const auto song = test::rackDemoSong();
    MemorySink memory;
    exportToMemory(*song, memory, false);
    const std::vector<float>& mix = memory.streams[0];
    std::string error;
    for (int bits : {24, 16}) {
        CAPTURE(bits);
        TempDir dir;
        ExportOptions o;
        o.stems = false; // the mix alone
        const app::ExportFilesResult r = app::exportToFolder(*song, kitSamplesFor(*song, kRate), kRate, dir.path, o, nullptr, nullptr, bits);
        REQUIRE(r.ok);
        REQUIRE(r.files.size() == 1);
        CHECK_FALSE(fs::exists(dir.path / "track-1.wav"));
        std::vector<std::uint8_t> bytes;
        REQUIRE(platform::readFile(dir.path / "mix.wav", bytes, error));
        const std::size_t width = static_cast<std::size_t>(bits / 8);
        REQUIRE(bytes.size() == io::kPcmHeaderBytes + mix.size() * width);
        const auto header = io::wavPcmHeader(r.report.frames, 2, kRate, bits);
        CHECK(std::equal(header.begin(), header.end(), bytes.begin()));
        // Every sample is the float mix, rounded with at most 1.5 LSB of dither and rounding.
        const double full = bits == 24 ? 8388607.0 : 32767.0;
        double worst = 0.0;
        for (std::size_t i = 0; i < mix.size(); ++i) {
            const std::uint8_t* p = bytes.data() + io::kPcmHeaderBytes + i * width;
            std::int32_t v = bits == 24 ? static_cast<std::int32_t>(p[0] | (p[1] << 8) | (p[2] << 16)) : static_cast<std::int16_t>(p[0] | (p[1] << 8));
            if (bits == 24 && (v & 0x800000) != 0) {
                v -= 0x1000000;
            }
            worst = std::max(worst, std::fabs(v - std::clamp(static_cast<double>(mix[i]), -1.0, 1.0) * full));
        }
        CHECK(worst <= 1.5);
        // Deterministic: a second export writes the same bytes.
        TempDir again;
        REQUIRE(app::exportToFolder(*song, kitSamplesFor(*song, kRate), kRate, again.path, o, nullptr, nullptr, bits).ok);
        std::vector<std::uint8_t> second;
        REQUIRE(platform::readFile(again.path / "mix.wav", second, error));
        CHECK(second == bytes);
    }
}

TEST_CASE("the session exports in the background into exports/; an empty song row says so")
{
    TempDir dir;
    auto engine = std::make_unique<Engine>(kRate);
    SampleLibrary library(engine.get());
    Document doc(engine.get());
    app::ProjectSession session(doc, library, dir.path);
    session.newProject();
    const ui::StoreResult empty = session.startExport();
    CHECK_FALSE(empty.ok);
    CHECK(empty.message == "SONG ROW 00 IS EMPTY: NOTHING TO PLAY");

    doc.replaceSong(*test::chipDemoSong());
    const ui::StoreResult started = session.startExport();
    REQUIRE(started.ok);
    CHECK(started.message == "EXPORTING TO EXPORTS/NEW");
    session.waitForExport();
    const ui::ExportStatus s = session.exportStatus();
    CHECK_FALSE(s.running);
    CHECK(s.ok);
    CHECK(s.message.rfind("EXPORTED 0:0", 0) == 0);
    CHECK(fs::exists(dir.path / "exports" / "new" / "mix.wav"));
    CHECK(fs::exists(dir.path / "exports" / "new" / "track-5.wav"));
    CHECK_FALSE(fs::exists(dir.path / "exports" / "new" / "track-6.wav"));
}

TEST_CASE("a cancelled export leaves the last good one in place (review fix)")
{
    TempDir dir;
    const auto song = test::rackDemoSong();
    std::string error;
    const std::vector<std::uint8_t> old{1, 2, 3};
    REQUIRE(platform::writeFileAtomic(dir.path / "mix.wav", old, error));
    REQUIRE(platform::writeFileAtomic(dir.path / "track-1.wav", old, error));
    ExportOptions o;
    o.stems = true;
    std::atomic<bool> cancel{true}; // cancelled at once
    const app::ExportFilesResult r = app::exportToFolder(*song, kitSamplesFor(*song, kRate), kRate, dir.path, o, nullptr, &cancel);
    CHECK_FALSE(r.ok);
    CHECK(r.error == "cancelled");
    std::vector<std::uint8_t> bytes;
    REQUIRE(platform::readFile(dir.path / "mix.wav", bytes, error)); // before the fix: deleted first
    CHECK(bytes == old);
    REQUIRE(platform::readFile(dir.path / "track-1.wav", bytes, error));
    CHECK(bytes == old);
    CHECK_FALSE(fs::exists(dir.path / "mix.wav.part"));
}

TEST_CASE("PCM dither started from a zero state is still noise, not a fixed -1 LSB offset")
{
    const std::vector<float> silence(4000, 0.0f);
    std::uint32_t rng = 0; // xorshift's one stuck state
    std::vector<std::uint8_t> pcm;
    engine::io::appendPcm(silence, 16, rng, pcm);
    REQUIRE(pcm.size() == silence.size() * 2);
    long sum = 0;
    int distinct[3] = {}; // -1, 0, +1
    for (std::size_t i = 0; i < pcm.size(); i += 2) {
        const auto v = static_cast<std::int16_t>(pcm[i] | (pcm[i + 1] << 8));
        REQUIRE(v >= -1);
        REQUIRE(v <= 1);
        ++distinct[v + 1];
        sum += v;
    }
    CHECK(rng != 0);
    CHECK(distinct[0] > 0);
    CHECK(distinct[1] > 0);
    CHECK(distinct[2] > 0);
    CHECK(std::abs(static_cast<double>(sum) / static_cast<double>(silence.size())) < 0.1); // no DC
}

TEST_CASE("WAV headers near 4 GB stop at a whole frame, and declare what fits in RIFF")
{
    const std::uint64_t huge = 1ull << 40; // far past 4 GB
    for (int bits : {16, 24, 32}) {
        const std::vector<std::uint8_t> h = bits == 32 ? engine::io::wavFloatHeader(huge, 2, 48000)
                                                       : engine::io::wavPcmHeader(huge, 2, 48000, bits);
        const std::size_t headerBytes = h.size();
        auto get32 = [&](std::size_t at) {
            return std::uint32_t{h[at]} | (std::uint32_t{h[at + 1]} << 8) | (std::uint32_t{h[at + 2]} << 16) | (std::uint32_t{h[at + 3]} << 24);
        };
        const std::uint32_t data = get32(headerBytes - 4);
        const std::uint32_t riff = get32(4);
        const std::uint32_t blockAlign = 2u * static_cast<std::uint32_t>(bits / 8);
        INFO("bits ", bits);
        CHECK(data % blockAlign == 0);
        CHECK(static_cast<std::uint64_t>(riff) == headerBytes - 8 + data);
        CHECK(static_cast<std::uint64_t>(data) / blockAlign == engine::io::wavMaxFrames(headerBytes, 2, bits / 8));
        CHECK(static_cast<std::uint64_t>(data) + blockAlign + headerBytes - 8 > 0xFFFFFFFFull); // one more frame would not fit
    }
}

TEST_CASE("export: options out of range are brought into range, not cast blindly")
{
    auto song = std::make_unique<Song>();
    for (const EditOp& op : engine::starterProjectEdits(*song)) {
        apply(*song, op);
    }
    apply(*song, setSongCell(*song, 0, 0, 0));
    apply(*song, setChainStep(*song, 0, 0, ChainStep{0, 0}));
    apply(*song, setPhraseStep(*song, 0, 0, PhraseStep{36, 0x00, 0, 0, kEmpty, 0, kCmdNone, 0}));
    struct Count : engine::ExportSink {
        std::uint64_t frames = 0;
        bool write(int stream, std::span<const float> stereo) override
        {
            frames += stream == 0 ? stereo.size() / 2 : 0;
            return true;
        }
    };
    const engine::SampleBank bank = engine::kitSamplesFor(*song, 48000);
    for (double bad : {-5.0, std::nan("")}) {
        engine::ExportOptions o;
        o.maxSongSeconds = bad; // nothing of the song
        o.maxTailSeconds = bad; // and no tail
        Count sink;
        const engine::ExportReport r = engine::exportSong(*song, bank, 48000, o, sink);
        INFO("seconds ", bad);
        CHECK_FALSE(r.failed);
        CHECK(r.songFrames <= static_cast<std::uint64_t>(engine::Engine::kSubBlock));
        CHECK(r.frames <= static_cast<std::uint64_t>(2 * engine::Engine::kSubBlock));
        CHECK(sink.frames == r.frames);
    }
    {
        engine::ExportOptions o;
        o.startRow = 9999; // past the last row: from the last row
        o.maxSongSeconds = 1.0;
        Count sink;
        CHECK_FALSE(engine::exportSong(*song, bank, 48000, o, sink).failed);
    }
    Count sink;
    const engine::ExportReport bad = engine::exportSong(*song, bank, 0, {}, sink); // no rate: nothing to render
    CHECK(bad.failed);
    CHECK(sink.frames == 0);
}
