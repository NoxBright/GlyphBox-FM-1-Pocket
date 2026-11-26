// M3.2: the rack framework — effect metadata, the swap protocol, the FX
// column, smoothing and reset on play.

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/drive.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/rack/rack_host.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/synth/chip_params.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace tracker::engine;
using namespace tracker::engine::model;

TEST_CASE("effect metadata: at most 16 parameters, short names, defaults in range, curves behave")
{
    for (EffectType t : kEffectTypes) {
        const EffectInfo& info = effectInfo(t);
        CAPTURE(info.name);
        CHECK(info.type == t);
        CHECK(info.name.size() <= 6);
        CHECK(info.paramCount <= kRackParams);
        CHECK((t == EffectType::None) == (info.paramCount == 0));
        for (int i = 0; i < info.paramCount; ++i) {
            const ParamInfo& p = info.params[static_cast<std::size_t>(i)];
            CAPTURE(p.name);
            CHECK(!p.name.empty());
            CHECK(p.name.size() <= 9);
            const float lo = std::min(p.min, p.max);
            const float hi = std::max(p.min, p.max);
            for (int v = 0; v < 256; v += 15) {
                const float x = paramValue(p, static_cast<std::uint8_t>(v));
                CHECK(x >= lo - 1e-3f);
                CHECK(x <= hi + 1e-3f);
            }
            CHECK(paramValue(p, 0x00) <= paramValue(p, 0xFF)); // every curve rises
        }
        const RackSlot d = defaultSlot(t);
        CHECK(d.type == t);
    }
    // Centred parameters are exactly 0 at 80; the strip's defaults are the model's.
    CHECK(paramValue(effectInfo(EffectType::Eq).params[0], 0x80) == 0.0f);
    const RackSlot strip = Rack::defaultStrip();
    for (int i = 0; i < stripInfo().paramCount; ++i) {
        CHECK(stripInfo().params[static_cast<std::size_t>(i)].defaultValue == strip.params[static_cast<std::size_t>(i)]);
    }
    CHECK(createEffect(EffectType::Drive) != nullptr);
    CHECK(createEffect(EffectType::None) == nullptr);
}

TEST_CASE("smoothed parameters glide over 5 ms; snap jumps")
{
    Smoothed s;
    s.setRate(48000);
    s.snap(0.0f);
    s.set(1.0f);
    float prev = 0.0f;
    int frames = 0;
    while (s.next() < 1.0f && frames < 1000) {
        CHECK(s.value() - prev <= 1.0f / 200.0f);
        prev = s.value();
        ++frames;
    }
    CHECK(frames == doctest::Approx(240).epsilon(0.02));
    s.snap(0.25f);
    CHECK(s.next() == 0.25f);
}

namespace {

// One track playing a long LEAD-like pulse, with a Drive in slot 1.
struct RackRig {
    std::unique_ptr<Engine> engine = std::make_unique<Engine>(48000);
    Document doc{engine.get()};
    RackHost racks{engine.get()};
    std::vector<float> buf = std::vector<float>(512 * 2);

    explicit RackRig(bool drive = true, std::uint8_t fxAddress = kEmpty, std::uint8_t fxValue = 0)
    {
        for (const EditOp& op : setInstrument(doc.song(), 0, makeChipInstrument(InstrumentType::Pulse, "P"))) {
            REQUIRE(doc.edit(op));
        }
        PhraseStep st;
        st.note = 48;
        st.instrument = 0;
        st.fxAddress = fxAddress;
        st.fxValue = fxValue;
        REQUIRE(doc.edit(setPhraseStep(doc.song(), 0, 0, st)));
        REQUIRE(doc.edit(setChainStep(doc.song(), 0, 0, ChainStep{0, 0})));
        REQUIRE(doc.edit(setSongCell(doc.song(), 0, 0, 0)));
        if (drive) {
            const RackSlot d = defaultSlot(EffectType::Drive);
            REQUIRE(doc.edit(setRackEffect(doc.song(), 0, 1, EffectType::Drive)));
            for (int i = 0; i < 4; ++i) {
                REQUIRE(doc.edit(setRackParam(doc.song(), 0, 1, i, d.params[static_cast<std::size_t>(i)])));
            }
        }
        settle();
    }
    void settle()
    {
        while (doc.pending() > 0) {
            doc.flush();
            engine->process(buf.data(), 0);
        }
        racks.sync(doc.song());
        engine->process(buf.data(), 0);
        racks.collect();
    }
    // Plays from row 0 and returns `blocks` x 512 frames of the left channel.
    std::vector<float> play(int blocks)
    {
        engine->post({Command::Type::Play, 0.0f});
        std::vector<float> out;
        for (int b = 0; b < blocks; ++b) {
            engine->process(buf.data(), 512);
            for (int i = 0; i < 512; ++i) {
                out.push_back(buf[static_cast<std::size_t>(2 * i)]);
            }
        }
        return out;
    }
};

bool sameSignal(const std::vector<float>& a, const std::vector<float>& b) { return a == b; }

float peak(const std::vector<float>& x, std::size_t from = 0, std::size_t to = 0)
{
    float p = 0.0f;
    for (std::size_t i = from; i < (to == 0 ? x.size() : to); ++i) {
        p = std::max(p, std::fabs(x[i]));
    }
    return p;
}

} // namespace

TEST_CASE("a Drive in slot 1 changes the sound; removing it restores the dry signal")
{
    RackRig dry(false);
    RackRig wet(true);
    const auto d = dry.play(20);
    const auto w = wet.play(20);
    CHECK(peak(d) > 0.05f);
    CHECK_FALSE(sameSignal(d, w));

    // Type back to None: the slot passes sound through at once (even before the host syncs).
    REQUIRE(wet.doc.edit(setRackEffect(wet.doc.song(), 0, 1, EffectType::None)));
    wet.doc.flush();
    wet.engine->post({Command::Type::Stop});
    for (int b = 0; b < 4; ++b) {
        wet.engine->process(wet.buf.data(), 512); // let the last note fade out
    }
    const auto again = wet.play(20);
    CHECK(sameSignal(again, d));
    // The host hands the old Drive back and frees it.
    wet.racks.sync(wet.doc.song());
    wet.engine->process(wet.buf.data(), 0);
    wet.racks.collect();
    CHECK(wet.racks.inFlight() == 0);
    CHECK(wet.racks.get(0, 1) == nullptr);
}

TEST_CASE("the FX column sets a live parameter; play resets racks to the stored values")
{
    // 1003: slot 1 (Drive), parameter 3 (OUTPUT) = 00 (-24 dB) on the first step.
    RackRig quiet(true, fxAddress(1, 3), 0x00);
    RackRig normal(true);
    const auto q = quiet.play(20);
    const auto n = normal.play(20);
    CHECK(peak(q, 2048) < peak(n, 2048) * 0.3f);

    // 0000: the channel strip's volume to 00 silences the track.
    RackRig strip(false, fxAddress(0, kStripVolume), 0x00);
    CHECK(peak(strip.play(20), 4096) < 1e-4f);

    // A Rack edit while playing reaches the effect too (live values follow edits).
    RackRig edit(true);
    edit.play(4);
    REQUIRE(edit.doc.edit(setRackParam(edit.doc.song(), 0, 1, 3, 0x00)));
    edit.doc.flush();
    std::vector<float> after;
    for (int b = 0; b < 10; ++b) {
        edit.engine->process(edit.buf.data(), 512);
        for (int i = 0; i < 512; ++i) {
            after.push_back(edit.buf[static_cast<std::size_t>(2 * i)]);
        }
    }
    CHECK(peak(after, 1024) < peak(n, 2048) * 0.3f);
}

TEST_CASE("Drive: parameter jumps glide (no zipper); output is finite and bounded")
{
    Drive d;
    std::uint8_t params[16] = {0x00, 0xFF, 0x00, 0xFF}; // no gain, dry, 0 dB out
    d.reset(48000, params);
    std::vector<float> x(4800 * 2, 0.5f);
    d.setParam(3, 0x00, false); // output 0 dB -> -24 dB
    d.process(x.data(), 4800);
    float maxStep = 0.0f;
    for (int i = 1; i < 4800; ++i) {
        maxStep = std::max(maxStep, std::fabs(x[static_cast<std::size_t>(2 * i)] - x[static_cast<std::size_t>(2 * i - 2)]));
    }
    CHECK(maxStep < 0.5f / 200.0f);                    // spread over ~240 frames, never a jump
    CHECK(x[2 * 4799] == doctest::Approx(0.5f * decibelsToGain(-24.0f)).epsilon(0.01));

    params[0] = 0xFF; // 36 dB into the clipper, wet
    params[2] = 0xFF;
    d.reset(48000, params);
    std::vector<float> loud(2000 * 2);
    for (std::size_t i = 0; i < loud.size(); ++i) {
        loud[i] = std::sin(static_cast<float>(i) * 0.05f);
    }
    d.process(loud.data(), 2000);
    for (float v : loud) {
        CHECK(std::isfinite(v));
        CHECK(std::fabs(v) <= 1.0f);
    }
}

TEST_CASE("effects and swaps allocate nothing on the audio thread")
{
    RackRig r(true);
    REQUIRE(r.doc.edit(setRackEffect(r.doc.song(), 0, 2, EffectType::Drive))); // a second Drive, swapped in mid-play
    r.doc.flush();
    r.racks.sync(r.doc.song()); // built here, on the "UI thread"
    const std::uint32_t before = rt::allocationsInRealtime();
    {
        rt::ScopedRealtime realtime;
        r.engine->post({Command::Type::Play, 0.0f});
        for (int b = 0; b < 100; ++b) {
            r.engine->process(r.buf.data(), 512);
        }
    }
    CHECK(rt::allocationsInRealtime() == before);
    CHECK(r.racks.get(0, 2) != nullptr);
}
