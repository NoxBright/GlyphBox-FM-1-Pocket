// Auditioning a WAV on the File screen (decision 0065): START plays it as it is, before import.

#include "session.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/platform/files.hpp"
#include "tracker/ui/screens/file_screen.hpp"

#include <doctest.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;
namespace fs = std::filesystem;

namespace {

constexpr int kRate = 48000;

struct TempDir {
    fs::path path;
    TempDir()
    {
        static int counter = 0;
        const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        path = fs::temp_directory_path() / ("tracker-audition-" + std::to_string(stamp) + "-" + std::to_string(++counter));
        fs::create_directories(path);
    }
    ~TempDir()
    {
        std::error_code ec;
        fs::remove_all(path, ec);
    }
};

struct Recorder : ui::Transport {
    int songs = 0;
    int auditions = 0;
    int auditionTrack = -1;
    void playSong(int) override { ++songs; }
    void playPhrase(int, int) override {}
    void stop() override {}
    void auditionSample(int track) override
    {
        ++auditions;
        auditionTrack = track;
    }
};

float peakOf(const std::vector<float>& x)
{
    float p = 0.0f;
    for (float v : x) {
        p = std::max(p, std::fabs(v));
    }
    return p;
}

} // namespace

TEST_CASE("audition: the engine plays the audition slot as it is, until Stop; no song can reach that slot")
{
    auto owned = std::make_unique<Engine>(kRate); // about 1 MB: never on the stack
    Engine& engine = *owned;
    SampleLibrary library(&engine);
    std::vector<float> tone(4 * 4800);
    for (std::size_t i = 0; i < tone.size(); ++i) {
        tone[i] = 0.5f * static_cast<float>(std::sin(6.283185307179586 * 440.0 * static_cast<double>(i) / kRate));
    }
    REQUIRE(library.assign(kAuditionSlot, makeSample(tone, 1, kRate, "tone.wav")));
    std::vector<float> out(2 * Engine::kSubBlock);
    engine.process(out.data(), 0); // takes the sample
    CHECK(engine.sample(kAuditionSlot) != nullptr);

    Command c{Command::Type::AuditionSample, 0.0f};
    c.track = 2;
    engine.post(c);
    std::vector<float> heard;
    for (int b = 0; b < 20; ++b) {
        engine.process(out.data(), Engine::kSubBlock);
        heard.insert(heard.end(), out.begin(), out.end());
    }
    CHECK(peakOf(heard) > 0.1f);

    engine.post({Command::Type::Stop});
    for (int b = 0; b < 20; ++b) { // the 5 ms release
        engine.process(out.data(), Engine::kSubBlock);
    }
    engine.process(out.data(), Engine::kSubBlock);
    CHECK(peakOf(out) == 0.0f);

    // A Sample instrument naming slot 80 (the audition slot's number) plays nothing.
    Instrument inst = makeSampleInstrument(0x00, "X");
    inst.params[sample_param::kSlot] = static_cast<std::uint8_t>(kAuditionSlot);
    REQUIRE(readSampleParams(inst).sampleSlot == kAuditionSlot);
    CHECK(kAuditionSlot >= kSampleSlots);
}

TEST_CASE("File screen: START on a WAV auditions it on the instrument's track; on a folder, the song")
{
    TempDir root, lib;
    fs::create_directories(lib.path / "drums");
    std::vector<float> pcm(9600, 0.25f);
    std::string error;
    REQUIRE(platform::writeFileAtomic(lib.path / "hit.wav", io::encodeWav16(pcm, 1, kRate), error));
    Document doc;
    SampleLibrary library;
    app::ProjectSession session{doc, library, root.path, kRate, lib.path};
    session.newProject();
    Recorder transport;
    ui::Telemetry telemetry;
    ui::ScreenContext ctx{doc, transport, telemetry, &library, &session};
    ui::FileScreen screen;
    screen.open(0x05, 3, ctx);
    CHECK(screen.currentTrack() == 3);
    const Song before = doc.song();

    // The list: .., drums/, hit.wav. Down to hit.wav.
    const auto rowOf = [&](int i) {
        while (screen.row() < i) {
            screen.handle({ui::ActionType::Move, ui::Direction::Down}, ctx);
        }
    };
    rowOf(2);
    screen.play(ctx);
    CHECK(transport.auditions == 1);
    CHECK(transport.auditionTrack == 3);
    CHECK(screen.message() == "PLAYING HIT.WAV 0:00");
    REQUIRE(library.get(kAuditionSlot) != nullptr);
    CHECK(library.get(kAuditionSlot)->frames == 9600);
    CHECK(doc.song() == before); // nothing imported, nothing changed

    // On the folder: the song, as before.
    screen.handle({ui::ActionType::Move, ui::Direction::Up}, ctx);
    screen.play(ctx);
    CHECK(transport.songs == 1);
    CHECK(transport.auditions == 1);
}

TEST_CASE("audition: the next WAV goes into the other slot, so the one playing fades out instead of stopping dead")
{
    auto owned = std::make_unique<Engine>(kRate); // about 1 MB: never on the stack
    Engine& engine = *owned;
    SampleLibrary library(&engine);
    const auto toneAt = [](double hz) {
        std::vector<float> t(4 * 4800);
        for (std::size_t i = 0; i < t.size(); ++i) {
            t[i] = 0.5f * static_cast<float>(std::sin(6.283185307179586 * hz * static_cast<double>(i) / kRate));
        }
        return makeSample(t, 1, kRate, "tone.wav");
    };
    std::vector<float> out(2 * Engine::kSubBlock), heard;
    Command c{Command::Type::AuditionSample, 0.0f};
    c.track = 2;
    REQUIRE(library.assign(kAuditionSlot, toneAt(440.0)));
    engine.process(out.data(), 0);
    engine.post(c);
    for (int b = 0; b < 10; ++b) {
        engine.process(out.data(), Engine::kSubBlock);
        heard.insert(heard.end(), out.begin(), out.end());
    }
    REQUIRE(library.assign(kAuditionSlot + 1, toneAt(330.0)));
    engine.post(c);
    for (int b = 0; b < 10; ++b) {
        engine.process(out.data(), Engine::kSubBlock);
        heard.insert(heard.end(), out.begin(), out.end());
    }
    float most = 0.0f;
    for (std::size_t i = 2; i < heard.size(); i += 2) {
        most = std::max(most, std::fabs(heard[i] - heard[i - 2]));
    }
    // A 0.5 sine at 440 Hz moves at most 0.03 a sample (times the instrument's volume): a cut
    // from the middle of one would jump far more.
    CHECK(most < 0.1f);
    CHECK(peakOf(std::vector<float>(heard.end() - 2 * Engine::kSubBlock, heard.end())) > 0.05f); // the second plays
}

TEST_CASE("File screen: auditions take turns between the two audition slots")
{
    TempDir root, lib;
    std::vector<float> pcm(4800, 0.25f);
    std::string error;
    REQUIRE(platform::writeFileAtomic(lib.path / "a.wav", io::encodeWav16(pcm, 1, kRate), error));
    pcm.resize(9600, 0.25f);
    REQUIRE(platform::writeFileAtomic(lib.path / "b.wav", io::encodeWav16(pcm, 1, kRate), error));
    Document doc;
    SampleLibrary library;
    app::ProjectSession session{doc, library, root.path, kRate, lib.path};
    session.newProject();
    REQUIRE(session.loadAudition(lib.path.string(), "a.wav").ok);
    REQUIRE(session.loadAudition(lib.path.string(), "b.wav").ok);
    REQUIRE(library.get(kAuditionSlot) != nullptr);
    REQUIRE(library.get(kAuditionSlot + 1) != nullptr);
    CHECK(library.get(kAuditionSlot)->frames == 4800);
    CHECK(library.get(kAuditionSlot + 1)->frames == 9600);
}

TEST_CASE("with no audio device, idle() keeps the engine's queues drained and drops playback")
{
    auto owned = std::make_unique<Engine>(kRate); // about 1 MB: never on the stack
    Engine& engine = *owned;
    SampleLibrary library(&engine);
    std::vector<float> tone(480, 0.25f);
    // Far more sample swaps than may be in flight: each frame's idle() takes them, collect()
    // frees the ones the engine handed back, and none is ever refused.
    for (int i = 0; i < 200; ++i) {
        REQUIRE(library.assign(1, makeSample(tone, 1, kRate, "t.wav")));
        engine.idle();
        library.collect();
    }
    CHECK(engine.sample(1) != nullptr);
    // A Play while there is no device is dropped: a device opened later starts stopped.
    engine.post({Command::Type::Play, 0.0f});
    engine.idle();
    std::vector<float> out(2 * Engine::kSubBlock);
    engine.process(out.data(), Engine::kSubBlock);
    CHECK_FALSE(engine.playPosition(0).playing);
}
