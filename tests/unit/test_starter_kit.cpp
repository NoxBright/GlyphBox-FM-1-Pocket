#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/starter_kit.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <string_view>

using namespace tracker::engine;
using namespace tracker::engine::model;

TEST_CASE("the starter kit has five named sounds within full scale")
{
    const auto kit = makeStarterKit(48000);
    REQUIRE(kit.size() == kStarterKitSize);
    for (std::size_t i = 0; i < kit.size(); ++i) {
        REQUIRE(kit[i]);
        CHECK(kit[i]->name == kStarterKitNames[i]);
        CHECK(kit[i]->frames > 1000);
        float peak = 0.0f;
        for (float x : kit[i]->pcm) {
            REQUIRE(std::isfinite(x));
            peak = std::max(peak, std::fabs(x));
        }
        CHECK(peak <= 1.0f);
        CHECK(peak > 0.2f); // audible
    }
    CHECK_FALSE(makeKitSound("KIT:NOPE"));
    CHECK_FALSE(makeKitSound("KICK")); // no prefix: not a kit name
}

TEST_CASE("bass and lead loop seamlessly: the sample wraps onto its own continuation")
{
    for (std::string_view name : {std::string_view("KIT:BASS"), std::string_view("KIT:LEAD")}) {
        CAPTURE(name);
        const auto s = makeKitSound(name);
        REQUIRE(s);
        // Whole cycles: the step from the last frame back to the first is no bigger
        // than a normal step inside the waveform.
        float maxStep = 0.0f;
        for (std::uint32_t i = 1; i < s->frames; ++i) {
            maxStep = std::max(maxStep, std::fabs(s->at(i, 0) - s->at(i - 1, 0)));
        }
        const float wrapStep = std::fabs(s->at(0, 0) - s->at(s->frames - 1, 0));
        CHECK(wrapStep <= maxStep);
    }
}

TEST_CASE("a new project gets instruments 00-04 playing the kit")
{
    auto song = std::make_unique<Song>();
    for (const EditOp& op : starterProjectEdits(*song)) {
        REQUIRE(apply(*song, op));
    }
    for (int i = 0; i < kStarterKitSize; ++i) {
        const Instrument& inst = song->instruments[static_cast<std::size_t>(i)];
        CHECK(inst.type == InstrumentType::Sample);
        const SampleParams p = readSampleParams(inst);
        CHECK(p.sampleSlot == i);
        const std::string_view file(song->samples[static_cast<std::size_t>(i)].file.data());
        CHECK(file.substr(0, 4) == "KIT:");
        CHECK(makeKitSound(file)); // save/load can regenerate it from the name
    }
    CHECK(readSampleParams(song->instruments[3]).loop == LoopMode::Forward);
    CHECK(readSampleParams(song->instruments[3]).rootNote == 36);
    CHECK(readSampleParams(song->instruments[0]).loop == LoopMode::Off);
    CHECK(song->instruments[5].type == InstrumentType::None);
}
