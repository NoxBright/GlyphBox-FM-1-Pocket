// The engine benchmark (PLAN.md Â§5.3, M3 exit criterion; DESIGN.md Â§5.4).
//
// Plays the stress song: the M3 mix demo with every rack slot of every track
// busy (8 tracks x 8 effects, the heavy ones included), both sends fed by
// every track, the master EQ, drive and limiter on, and the sample tracks on
// the windowed-sinc resampler. It times Engine::process for each 256-frame
// block at 48 kHz, the device block size DESIGN Â§5.4 budgets for.
//
// Budget: the engine uses under 25 % of the block time on average. The run
// fails if it does not (in optimised builds; an unoptimised Debug build only
// reports), or if the audio thread allocates.
//
//   tracker_bench [--seconds S]

#include "../audio/demo_song.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/rack/rack_host.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/render/offline.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/synth/drawn_waves.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr int kRate = 48000;
constexpr int kBlock = 256;
constexpr double kBudget = 0.25;

std::unique_ptr<Song> stressSong()
{
    auto s = test::mixDemoSong();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    // Every slot of every track: the heaviest effects twice per rack.
    constexpr EffectType kChain[kRackSlots] = {EffectType::Filter, EffectType::Chorus, EffectType::Compressor, EffectType::Delay,
                                               EffectType::Eq,     EffectType::Drive,  EffectType::Chorus,     EffectType::Delay};
    for (int t = 0; t < kTrackCount; ++t) {
        for (int slot = 1; slot <= kRackSlots; ++slot) {
            const EffectType type = kChain[(slot - 1 + t) % kRackSlots];
            const RackSlot rs = defaultSlot(type);
            put(setRackEffect(*s, t, slot, type));
            for (int i = 0; i < kRackParams; ++i) {
                put(setRackParam(*s, t, slot, i, rs.params[static_cast<std::size_t>(i)]));
            }
        }
        put(setRackParam(*s, t, 0, kStripSendA, 0x80));
        put(setRackParam(*s, t, 0, kStripSendB, 0x80));
    }
    put(setMixerParam(*s, kMaster, 1, 0xA0)); // the mid band and the high shelf off 0 dB: EQ runs
    put(setMixerParam(*s, kMaster, 3, 0x70));
    put(setMixerParam(*s, kMaster, 4, 0x60)); // drive into the limiter
    for (int i = 0; i < kInstrumentCount; ++i) {
        if (s->instruments[static_cast<std::size_t>(i)].type == InstrumentType::Sample) {
            put(setInstrumentParam(*s, i, sample_param::kResampler, 1));
        }
    }
    return s;
}

} // namespace

int main(int argc, char** argv)
{
    double seconds = 20.0;
    for (int i = 1; i + 1 < argc; ++i) {
        if (std::strcmp(argv[i], "--seconds") == 0) {
            seconds = std::max(1.0, std::atof(argv[i + 1]));
        }
    }

    const auto song = stressSong();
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
    do {
        doc.flush();
        engine->process(nullptr, 0);
    } while (doc.pending() > 0);
    RackHost racks(engine.get());
    racks.sync(doc.song());
    WaveHost waves(engine.get());
    waves.sync(doc.song());
    engine->process(nullptr, 0);
    engine->post({Command::Type::Play, 0.0f});

    std::vector<float> out(kBlock * 2);
    for (int b = 0; b < kRate / kBlock; ++b) { // one second to warm up: caches, voices, tails
        engine->process(out.data(), kBlock);
    }

    const int blocks = static_cast<int>(seconds * kRate / kBlock);
    std::vector<double> times;
    times.reserve(static_cast<std::size_t>(blocks));
    float peak = 0.0f;
    const std::uint32_t allocationsBefore = rt::allocationsInRealtime();
    for (int b = 0; b < blocks; ++b) {
        const auto t0 = std::chrono::steady_clock::now();
        {
            rt::ScopedRealtime realtime;
            engine->process(out.data(), kBlock);
        }
        const auto t1 = std::chrono::steady_clock::now();
        times.push_back(std::chrono::duration<double>(t1 - t0).count());
        for (float v : out) {
            peak = std::max(peak, std::fabs(v));
        }
    }
    const std::uint32_t allocations = rt::allocationsInRealtime() - allocationsBefore;

    const double blockTime = static_cast<double>(kBlock) / kRate;
    double sum = 0.0;
    for (double t : times) {
        sum += t;
    }
    const double mean = sum / static_cast<double>(times.size());
    std::vector<double> sorted = times;
    std::sort(sorted.begin(), sorted.end());
    const double p99 = sorted[static_cast<std::size_t>(0.99 * static_cast<double>(sorted.size() - 1))];
    const double worst = sorted.back();
#ifdef NDEBUG
    constexpr bool kEnforced = true;
    const char* build = "optimised";
#else
    constexpr bool kEnforced = false;
    const char* build = "Debug (not enforced)";
#endif
    std::printf("benchmark: stress song, %d blocks of %d frames at %d Hz, %s build\n", blocks, kBlock, kRate, build);
    std::printf("  mean %.1f us (%.1f %% of the %.0f us block), p99 %.1f %%, worst %.1f %%; budget %.0f %% on average\n",
                mean * 1e6, 100.0 * mean / blockTime, blockTime * 1e6, 100.0 * p99 / blockTime, 100.0 * worst / blockTime,
                100.0 * kBudget);
    std::printf("  output peak %.3f, %u audio-thread allocation(s), %llu events\n", static_cast<double>(peak), allocations,
                static_cast<unsigned long long>(engine->eventsTotal()));
    if (allocations != 0) {
        std::printf("FAIL: the audio thread allocated\n");
        return 1;
    }
    if (peak <= 0.01f) {
        std::printf("FAIL: the stress song is silent\n");
        return 1;
    }
    if (kEnforced && mean > kBudget * blockTime) {
        std::printf("FAIL: over budget\n");
        return 1;
    }
    return 0;
}
