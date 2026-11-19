// M1.8: offline rendering and WAV encoding.

#include "../audio/demo_song.hpp"

#include "tracker/engine/io/project_format.hpp"
#include "tracker/engine/io/wav_writer.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/sample/sample_data.hpp"

#include <doctest.h>

#include <cstring>
#include <vector>

using namespace tracker;

TEST_CASE("16-bit WAV encoding: header, clamping, rounding, and it decodes back")
{
    const std::vector<float> in = {0.0f, 1.0f, -1.0f, 2.0f, -2.0f, 0.5f};
    const std::vector<std::uint8_t> wav = engine::io::encodeWav16(in, 2, 44100);
    REQUIRE(wav.size() == 44 + in.size() * 2);
    CHECK(std::memcmp(wav.data(), "RIFF", 4) == 0);
    CHECK(std::memcmp(wav.data() + 8, "WAVE", 4) == 0);
    CHECK(wav[24] == (44100 & 0xFF));
    // 0.5 -> 16384 (16383.5 rounds away from zero); 2.0 clamps to 32767.
    CHECK(wav[44 + 10] == 0x00);
    CHECK(wav[44 + 11] == 0x40);
    CHECK(wav[44 + 6] == 0xFF);
    CHECK(wav[44 + 7] == 0x7F);

    const engine::DecodeResult back = engine::decodeWav(wav, "t.wav");
    REQUIRE(back.sample);
    CHECK(back.sample->channels == 2);
    CHECK(back.sample->frames == 3);
    CHECK(back.sample->sampleRate == 44100);
}

TEST_CASE("kit samples are made from slot names; other names are reported")
{
    auto song = test::demoSong();
    std::vector<std::string> missing;
    engine::SampleBank bank = engine::kitSamplesFor(*song, 48000, &missing);
    for (int i = 0; i < engine::kStarterKitSize; ++i) {
        CHECK(bank[static_cast<std::size_t>(i)] != nullptr);
    }
    CHECK(missing.empty());

    for (const auto& op : engine::model::setSampleFile(*song, 9, "FOO.WAV")) {
        engine::model::apply(*song, op);
    }
    bank = engine::kitSamplesFor(*song, 48000, &missing);
    CHECK(bank[9] == nullptr);
    CHECK(missing == std::vector<std::string>{"FOO.WAV"});
}

TEST_CASE("an offline render of the demo song makes sound and is deterministic")
{
    const auto song = test::demoSong();
    const engine::SampleBank bank = engine::kitSamplesFor(*song, 48000);
    const engine::RenderResult a = engine::renderSong(*song, bank, 48000, 48000);
    CHECK(a.stereo.size() == 96000);
    CHECK(a.events > 10); // about 9 steps of 5 tracks in one second at 132 BPM
    CHECK(a.peak > 0.1f);
    CHECK(a.peak <= 1.0f);

    // Same song, through the file format: bit-identical audio.
    const auto file = engine::io::encodeProject(*song);
    const auto loaded = engine::io::decodeProject(file);
    REQUIRE(loaded.song);
    const engine::RenderResult b = engine::renderSong(*loaded.song, bank, 48000, 48000);
    CHECK(std::memcmp(a.stereo.data(), b.stereo.data(), a.stereo.size() * sizeof(float)) == 0);

    // An empty song is silent.
    const engine::RenderResult empty = engine::renderSong(engine::model::Song{}, bank, 48000, 4800);
    CHECK(empty.peak == 0.0f);
    CHECK(empty.events == 0);
}
