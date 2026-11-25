// DUCK (decision 0064): a rack effect that turns its track down while another track sounds.

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/rack/effects.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/synth/chip_params.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr int kRate = 48000;
constexpr std::size_t kStep = 6 * 960; // 125 BPM

std::unique_ptr<Duck> makeDuck(std::initializer_list<std::pair<int, std::uint8_t>> overrides)
{
    RackSlot s = defaultSlot(EffectType::Duck);
    for (const auto& [i, v] : overrides) {
        s.params[static_cast<std::size_t>(i)] = v;
    }
    auto d = std::make_unique<Duck>();
    d->reset(kRate, s.params.data());
    return d;
}

// Track `held` holds a pulse note from step 0; track `hit` plays a short noise burst at step 8.
std::unique_ptr<Song> duckSong(int held, int hit)
{
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { REQUIRE(apply(*s, op)); };
    put(setTempo(*s, 125));
    Instrument pulse = makeChipInstrument(InstrumentType::Pulse, "PAD");
    writeEnvelope(pulse, EnvelopeParams{0, 0, 0xFF, 0x08});
    Instrument noise = makeChipInstrument(InstrumentType::Noise, "HIT");
    writeEnvelope(noise, EnvelopeParams{0, 0x0C, 0x00, 0});
    for (const EditOp& op : setInstrument(*s, 0, pulse)) {
        put(op);
    }
    for (const EditOp& op : setInstrument(*s, 1, noise)) {
        put(op);
    }
    PhraseStep a;
    a.note = 48;
    a.instrument = 0;
    put(setPhraseStep(*s, 0, 0, a));
    PhraseStep b;
    b.note = 48;
    b.instrument = 1;
    put(setPhraseStep(*s, 1, 8, b));
    put(setChainStep(*s, 0, 0, ChainStep{0, 0}));
    put(setChainStep(*s, 1, 0, ChainStep{1, 0}));
    put(setSongCell(*s, 0, held, 0));
    put(setSongCell(*s, 0, hit, 1));
    return s;
}

struct Stems : ExportSink {
    std::vector<std::vector<float>> streams = std::vector<std::vector<float>>(1 + StemTaps::kCount);
    bool write(int stream, std::span<const float> stereo) override
    {
        auto& s = streams[static_cast<std::size_t>(stream)];
        s.insert(s.end(), stereo.begin(), stereo.end());
        return true;
    }
};

std::vector<float> stemOf(const Song& song, int track)
{
    Stems sink;
    ExportOptions o;
    o.stems = true;
    o.maxTailSeconds = 0.5;
    exportSong(song, SampleBank{}, kRate, o, sink);
    return sink.streams[static_cast<std::size_t>(1 + track)];
}

double rms(const std::vector<float>& stereo, std::size_t from, std::size_t to)
{
    double sum = 0.0;
    for (std::size_t f = from; f < to; ++f) {
        sum += static_cast<double>(stereo[2 * f]) * stereo[2 * f];
    }
    return std::sqrt(sum / static_cast<double>(to - from));
}

} // namespace

TEST_CASE("duck: no key leaves the sound exactly as it was; a loud key turns it down by AMOUNT, and it recovers")
{
    std::vector<float> x(2 * 4800, 0.5f);
    auto quiet = makeDuck({{1, 0xFF}});
    std::vector<float> y = x;
    quiet->process(y.data(), 4800); // nothing to listen to
    CHECK(y == x);

    auto d = makeDuck({{1, 0x80}, {2, 0x00}, {3, 0x00}, {4, 0x00}}); // ~50 %, any sound counts, fast
    const std::vector<float> key(4800, 1.0f);
    y = x;
    d->listen(key.data());
    d->process(y.data(), 4800);
    const float down = y[2 * 4799];
    CHECK(down == doctest::Approx(0.5f * (1.0f - 0x80 / 255.0f)).epsilon(0.01));
    CHECK(d->reduction() == doctest::Approx(0x80 / 255.0f).epsilon(0.01));
    // The key stops: back up within RELEASE (10 ms at 00), 100 ms later as good as full.
    y = x;
    d->process(y.data(), 4800);
    CHECK(y[2 * 4799] == doctest::Approx(0.5f).epsilon(0.01)); // the last trace of it, under -48 dB, is within 1 %
}

TEST_CASE("duck: SOURCE picks the track by step, 1 to 8")
{
    const ParamInfo& source = effectInfo(EffectType::Duck).params[0];
    CHECK(paramValue(source, 0x00) == 1.0f);
    CHECK(paramValue(source, 0xFF) == 8.0f);
    auto d = makeDuck({{0, 0xFF}});
    CHECK(d->source() == 7);
    d->setParam(0, 0x00, false);
    CHECK(d->source() == 0);
}

TEST_CASE("duck in the engine: a track is pushed down while its source sounds, whichever comes first")
{
    // Track 1 holds a pad; track 8 hits at step 8. DUCK on track 1, keyed from track 8 (a later
    // track, so its voices must be rendered before track 1's rack runs).
    auto dry = duckSong(0, 7);
    auto ducked = duckSong(0, 7);
    REQUIRE(apply(*ducked, setRackEffect(*ducked, 0, 1, EffectType::Duck)));
    for (const auto& [p, v] : {std::pair<int, std::uint8_t>{0, 0xFF}, {1, 0xFF}, {2, 0x00}, {3, 0x00}, {4, 0x40}}) {
        REQUIRE(apply(*ducked, setRackParam(*ducked, 0, 1, p, v)));
    }
    const std::vector<float> a = stemOf(*dry, 0);
    const std::vector<float> b = stemOf(*ducked, 0);
    REQUIRE(a.size() == b.size());
    // Before the hit: bit for bit the same.
    CHECK(std::equal(a.begin(), a.begin() + static_cast<std::ptrdiff_t>(2 * (8 * kStep - 256)), b.begin()));
    // Just after it: pushed most of the way down (100 %, any sound counts).
    const double before = rms(a, 8 * kStep + 200, 8 * kStep + 1200);
    const double after = rms(b, 8 * kStep + 200, 8 * kStep + 1200);
    CHECK(before > 0.05);
    CHECK(after < before * 0.1);

    // The other way round: DUCK on track 8, keyed from track 1, is pushed down too.
    auto other = duckSong(0, 7);
    REQUIRE(apply(*other, setRackEffect(*other, 7, 1, EffectType::Duck)));
    for (const auto& [p, v] : {std::pair<int, std::uint8_t>{0, 0x00}, {1, 0xFF}, {2, 0x00}, {3, 0x00}}) {
        REQUIRE(apply(*other, setRackParam(*other, 7, 1, p, v)));
    }
    const double hitDry = rms(stemOf(*dry, 7), 8 * kStep + 200, 8 * kStep + 1200);
    const double hitDucked = rms(stemOf(*other, 7), 8 * kStep + 200, 8 * kStep + 1200);
    CHECK(hitDry > 0.05);
    CHECK(hitDucked < hitDry * 0.1);
}
