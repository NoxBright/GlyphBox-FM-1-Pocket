#include "tracker/engine/engine.hpp"
#include "tracker/engine/realtime.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace tracker::engine;

namespace {

constexpr int kRate = 48000;

std::vector<float> render(Engine& e, int frames, int block = 256)
{
    std::vector<float> out(static_cast<std::size_t>(frames) * 2);
    for (int done = 0; done < frames;) {
        const int n = std::min(block, frames - done);
        e.process(out.data() + static_cast<std::size_t>(done) * 2, n);
        done += n;
    }
    return out;
}

float peak(const std::vector<float>& s, std::size_t from = 0)
{
    float p = 0.0f;
    for (std::size_t i = from; i < s.size(); ++i) {
        p = std::max(p, std::fabs(s[i]));
    }
    return p;
}

} // namespace

TEST_CASE("engine is silent until the tone is switched on")
{
    auto e = std::make_unique<Engine>(kRate);
    const auto out = render(*e, kRate / 10);
    CHECK(peak(out) == 0.0f);
}

TEST_CASE("tone fades in over 5 ms, then plays at the set amplitude and frequency")
{
    auto e = std::make_unique<Engine>(kRate);
    REQUIRE(e->post({Command::Type::ToneOn}));
    const auto out = render(*e, kRate); // one second

    // The very first samples are tiny: no click.
    CHECK(std::fabs(out[2]) < 0.01f);
    // After the fade, the peak is the tone amplitude.
    CHECK(peak(out, static_cast<std::size_t>(kRate / 100) * 2) == doctest::Approx(Engine::kToneAmplitude).epsilon(0.01));

    // 440 Hz: 440 rising zero crossings in one second (left channel).
    int rising = 0;
    for (std::size_t i = 2; i < out.size(); i += 2) {
        rising += (out[i - 2] < 0.0f && out[i] >= 0.0f) ? 1 : 0;
    }
    CHECK(rising >= 438);
    CHECK(rising <= 441);

    // Stereo: both channels identical.
    for (std::size_t i = 0; i < out.size(); i += 2) {
        REQUIRE(out[i] == out[i + 1]);
    }
}

TEST_CASE("tone off fades to exact silence within 5 ms of the next sub-block")
{
    auto e = std::make_unique<Engine>(kRate);
    e->post({Command::Type::ToneOn});
    render(*e, kRate / 10);
    e->post({Command::Type::ToneOff});
    const auto out = render(*e, kRate / 10);
    // A command acts from the next sub-block rendered (M4.1): frames already rendered play first.
    const std::size_t fadeEnd = (static_cast<std::size_t>(kRate * Engine::kFadeSeconds) + Engine::kSubBlock) * 2 + 4;
    CHECK(peak(out, fadeEnd) == 0.0f);

    // Largest step between neighbouring samples stays small: no click.
    float maxStep = 0.0f;
    for (std::size_t i = 2; i < out.size(); i += 2) {
        maxStep = std::max(maxStep, std::fabs(out[i] - out[i - 2]));
    }
    CHECK(maxStep < 0.02f);
}

TEST_CASE("output is deterministic and independent of block size")
{
    auto a = std::make_unique<Engine>(kRate);
    auto b = std::make_unique<Engine>(kRate);
    a->post({Command::Type::ToneOn});
    b->post({Command::Type::ToneOn});
    const auto outA = render(*a, 20000, 64);
    const auto outB = render(*b, 20000, 997);
    CHECK(outA == outB);
}

TEST_CASE("frequency command changes pitch and is clamped")
{
    auto e = std::make_unique<Engine>(kRate);
    e->post({Command::Type::SetToneFrequency, 1000.0f});
    e->post({Command::Type::ToneOn});
    const auto out = render(*e, kRate);
    int rising = 0;
    for (std::size_t i = 2; i < out.size(); i += 2) {
        rising += (out[i - 2] < 0.0f && out[i] >= 0.0f) ? 1 : 0;
    }
    CHECK(rising >= 998);
    CHECK(rising <= 1001);

    // Absurd values are clamped, never NaN.
    e->post({Command::Type::SetToneFrequency, 1.0e9f});
    const auto high = render(*e, 4800);
    CHECK(std::all_of(high.begin(), high.end(), [](float s) { return std::isfinite(s); }));
}

TEST_CASE("levels and scope frames reach the UI side")
{
    auto e = std::make_unique<Engine>(kRate);
    e->post({Command::Type::ToneOn});
    render(*e, 4800);
    const Levels l = e->takeLevels();
    CHECK(l.peakLeft == doctest::Approx(Engine::kToneAmplitude).epsilon(0.01));
    CHECK(l.peakRight == doctest::Approx(Engine::kToneAmplitude).epsilon(0.01));
    CHECK(e->takeLevels().peakLeft == 0.0f); // taking resets

    ScopeFrame f;
    int frames = 0;
    while (e->popScope(f)) {
        ++frames;
    }
    CHECK(frames > 0);
    // The scope shows the real output level of the mix: the tone is 0.2 of full scale.
    CHECK(*std::max_element(f.samples.begin(), f.samples.end()) == static_cast<int>(Engine::kToneAmplitude * 127.0f));
}

TEST_CASE("process() never allocates")
{
    auto e = std::make_unique<Engine>(kRate);
    std::vector<float> buffer(4096 * 2);
    const auto before = rt::allocationsInRealtime();
    {
        rt::ScopedRealtime realtime;
        e->post({Command::Type::ToneOn});
        for (int i = 0; i < 200; ++i) {
            e->process(buffer.data(), 4096);
        }
        e->post({Command::Type::ToneOff});
        e->process(buffer.data(), 4096);
    }
    CHECK(rt::allocationsInRealtime() == before);
}

TEST_CASE("the allocation guard really counts allocations on a real-time thread")
{
    const auto before = rt::allocationsInRealtime();
    {
        rt::ScopedRealtime realtime;
        auto leak = std::make_unique<int>(7); // deliberately allocates
        CHECK(*leak == 7);
    }
    CHECK(rt::allocationsInRealtime() == before + 1);
    rt::gAllocationsInRealtime.store(before); // leave the counter as we found it

    auto notCounted = std::make_unique<int>(1); // outside ScopedRealtime: fine
    CHECK(rt::allocationsInRealtime() == before);
}

TEST_CASE("a new engine reports nothing sounding before its first block")
{
    auto e = std::make_unique<Engine>(48000);
    for (int t = 0; t < tracker::engine::model::kTrackCount; ++t) {
        CHECK(e->soundingNote(t) == tracker::engine::model::kEmpty);
        CHECK(e->playPosition(t).table == tracker::engine::model::kEmpty);
        CHECK(e->playPosition(t).chain == tracker::engine::model::kEmpty);
    }
}
