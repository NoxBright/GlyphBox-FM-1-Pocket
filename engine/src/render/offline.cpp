#include "tracker/engine/render/offline.hpp"

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/rack/rack_host.hpp"
#include "tracker/engine/sample/sample_library.hpp"
#include "tracker/engine/sample/starter_kit.hpp"
#include "tracker/engine/synth/drawn_waves.hpp"

#include <algorithm>
#include <cmath>
#include <string_view>

namespace tracker::engine {

SampleBank kitSamplesFor(const model::Song& song, int sampleRate, std::vector<std::string>* missing)
{
    SampleBank bank{};
    for (std::size_t i = 0; i < bank.size(); ++i) {
        const auto& file = song.samples[i].file;
        const std::string_view name(file.data(), static_cast<std::size_t>(std::find(file.begin(), file.end(), '\0') - file.begin()));
        if (name.empty()) {
            continue;
        }
        bank[i] = makeKitSound(name, sampleRate);
        if (!bank[i] && missing != nullptr) {
            missing->push_back(std::string(name));
        }
    }
    return bank;
}

RenderResult renderSong(const model::Song& song, const SampleBank& samples, int sampleRate, std::uint64_t frames,
                        int startRow)
{
    auto engine = std::make_unique<Engine>(sampleRate);
    SampleLibrary library(engine.get());
    Document doc(engine.get());
    for (std::size_t i = 0; i < samples.size(); ++i) {
        if (samples[i]) {
            library.assign(static_cast<int>(i), samples[i]);
        }
    }
    doc.replaceSong(song);

    // Hand the song and samples to the engine before the first note: an empty
    // block applies queued edits and sample swaps without rendering.
    do {
        doc.flush();
        engine->process(nullptr, 0);
    } while (doc.pending() > 0);
    RackHost racks(engine.get()); // effects for the song's rack slots, swapped in before the first note
    racks.sync(doc.song());
    WaveHost waves(engine.get()); // tables for the song's drawn waves
    waves.sync(doc.song());
    engine->process(nullptr, 0);
    engine->post({Command::Type::Play, static_cast<float>(startRow)});

    RenderResult r;
    r.stereo.resize(static_cast<std::size_t>(frames) * 2);
    constexpr std::uint64_t kBlock = 1024;
    for (std::uint64_t done = 0; done < frames;) {
        const std::uint64_t n = std::min(kBlock, frames - done);
        engine->process(r.stereo.data() + done * 2, static_cast<int>(n));
        done += n;
    }
    r.events = engine->eventsTotal();
    for (float s : r.stereo) {
        r.peak = std::max(r.peak, std::fabs(s));
    }
    return r;
}

} // namespace tracker::engine
