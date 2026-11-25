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

namespace {

// An engine with the song, its samples, rack effects and drawn waves in place,
// ready for its first note. The hosts own what the engine plays: keep them alive.
struct OfflineRig {
    std::unique_ptr<Engine> engine;
    std::unique_ptr<SampleLibrary> library;
    std::unique_ptr<Document> doc;
    std::unique_ptr<RackHost> racks;
    std::unique_ptr<WaveHost> waves;

    OfflineRig(const model::Song& song, const SampleBank& samples, int sampleRate)
        : engine(std::make_unique<Engine>(sampleRate)),
          library(std::make_unique<SampleLibrary>(engine.get())),
          doc(std::make_unique<Document>(engine.get()))
    {
        for (std::size_t i = 0; i < samples.size(); ++i) {
            if (samples[i]) {
                library->assign(static_cast<int>(i), samples[i]);
            }
        }
        doc->replaceSong(song);
        // Hand the song and samples to the engine before the first note: an empty
        // block applies queued edits and sample swaps without rendering.
        do {
            doc->flush();
            engine->process(nullptr, 0);
        } while (doc->pending() > 0);
        racks = std::make_unique<RackHost>(engine.get()); // effects for the song's rack slots
        racks->sync(doc->song());
        waves = std::make_unique<WaveHost>(engine.get()); // tables for the song's drawn waves
        waves->sync(doc->song());
        engine->process(nullptr, 0);
    }
};

} // namespace

RenderResult renderSong(const model::Song& song, const SampleBank& samples, int sampleRate, std::uint64_t frames,
                        int startRow)
{
    OfflineRig rig(song, samples, sampleRate);
    Engine* engine = rig.engine.get();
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

ExportReport exportSong(const model::Song& song, const SampleBank& samples, int sampleRate, const ExportOptions& options,
                        ExportSink& sink, std::atomic<std::uint64_t>* framesDone, const std::atomic<bool>* cancel)
{
    if (sampleRate <= 0) {
        ExportReport none;
        none.failed = true; // no rate: nothing can be rendered
        return none;
    }
    // Lengths become frame counts: a negative, NaN or huge one must not be cast as it is.
    const auto seconds = [](double s) { return std::isfinite(s) ? std::clamp(s, 0.0, 24.0 * 3600.0) : 0.0; };
    const int startRow = std::clamp(options.startRow, 0, model::kSongRows - 1);
    OfflineRig rig(song, samples, sampleRate);
    Engine* engine = rig.engine.get();
    constexpr int kChunk = Engine::kSubBlock;
    std::vector<float> mix(kChunk * 2);
    std::vector<std::vector<float>> stems;
    StemTaps taps;
    if (options.stems) {
        stems.assign(StemTaps::kCount, std::vector<float>(kChunk * 2));
        for (int i = 0; i < StemTaps::kCount; ++i) {
            taps.buffers[static_cast<std::size_t>(i)] = stems[static_cast<std::size_t>(i)].data();
        }
        engine->setStemTaps(&taps);
    }
    engine->post({Command::Type::PlaySongOnce, static_cast<float>(startRow)});

    ExportReport r;
    const auto maxSong = static_cast<std::uint64_t>(seconds(options.maxSongSeconds) * sampleRate);
    const auto maxTail = static_cast<std::uint64_t>(seconds(options.maxTailSeconds) * sampleRate);
    const auto silentNeeded = static_cast<std::uint64_t>(ExportOptions::kSilentSeconds * sampleRate);
    std::uint64_t silentRun = 0;
    std::uint64_t tail = 0;
    bool inTail = false;
    while (true) {
        if (cancel != nullptr && cancel->load(std::memory_order_relaxed)) {
            r.cancelled = true;
            break;
        }
        engine->process(mix.data(), kChunk);
        float loudest = 0.0f;
        for (float v : mix) {
            loudest = std::max(loudest, std::fabs(v));
        }
        r.peak = std::max(r.peak, loudest);
        if (!sink.write(0, mix)) {
            r.failed = true;
            break;
        }
        for (std::size_t i = 0; i < stems.size(); ++i) {
            float p = 0.0f;
            for (float v : stems[i]) {
                p = std::max(p, std::fabs(v));
            }
            r.stemPeaks[i] = std::max(r.stemPeaks[i], p);
            loudest = std::max(loudest, p);
            if (!sink.write(static_cast<int>(i) + 1, stems[i])) {
                r.failed = true;
            }
        }
        if (r.failed) {
            break;
        }
        r.frames += kChunk;
        if (framesDone != nullptr) {
            framesDone->store(r.frames, std::memory_order_relaxed);
        }
        if (!inTail) {
            r.songFrames = r.frames;
            if (engine->songEnded()) {
                r.ended = true;
                r.songFrames = engine->songLengthFrames();
                inTail = true;
            } else if (r.frames >= maxSong) {
                engine->post({Command::Type::Stop}); // cut: release and let the tail ring out
                inTail = true;
            }
            continue;
        }
        tail += kChunk;
        silentRun = loudest < ExportOptions::kSilence ? silentRun + kChunk : 0;
        if (silentRun >= silentNeeded || tail >= maxTail) {
            break;
        }
    }
    engine->setStemTaps(nullptr);
    r.events = engine->eventsTotal();
    return r;
}

BounceResult bouncePhrase(const model::Song& song, const SampleBank& samples, int sampleRate, int track, int phrase,
                          const BounceOptions& options)
{
    BounceResult r;
    if (sampleRate <= 0 || track < 0 || track >= model::kTrackCount || phrase < 0 || phrase >= model::kPhraseCount) {
        return r;
    }
    const auto seconds = [](double s) { return std::isfinite(s) ? std::clamp(s, 0.0, 3600.0) : 0.0; };
    OfflineRig rig(song, samples, sampleRate);
    Engine* engine = rig.engine.get();
    Command play{Command::Type::PlayPhraseOnce, static_cast<float>(phrase)};
    play.track = static_cast<std::uint8_t>(track);
    engine->post(play);

    constexpr int kChunk = Engine::kSubBlock; // one sequencer advance per call: lastEvents() is all of it
    std::vector<float> mix(kChunk * 2);
    const auto maxPhrase = static_cast<std::uint64_t>(seconds(options.maxPhraseSeconds) * sampleRate);
    const auto maxTail = static_cast<std::uint64_t>(seconds(options.maxTailSeconds) * sampleRate);
    const auto silentNeeded = static_cast<std::uint64_t>(ExportOptions::kSilentSeconds * sampleRate);
    std::uint64_t frames = 0, tail = 0, silentRun = 0;
    bool inTail = false;
    while (true) {
        engine->process(mix.data(), kChunk);
        for (const StepEvent& e : engine->lastEvents()) {
            if (e.action == StepEvent::NoteAction::NoteOn && !e.retrigger && !e.legato && e.track == track) {
                const auto at = static_cast<std::uint32_t>(frames + e.frame);
                if (r.hits.empty() || r.hits.back() != at) {
                    r.hits.push_back(at);
                }
            }
        }
        float loudest = 0.0f;
        for (float v : mix) {
            loudest = std::max(loudest, std::fabs(v));
        }
        r.peak = std::max(r.peak, loudest);
        r.stereo.insert(r.stereo.end(), mix.begin(), mix.end());
        frames += kChunk;
        if (!inTail) {
            if (engine->songEnded()) {
                r.ended = true;
                r.phraseFrames = engine->songLengthFrames();
                inTail = true;
            } else if (frames >= maxPhrase) {
                r.phraseFrames = frames;
                engine->post({Command::Type::Stop});
                inTail = true;
            }
            continue;
        }
        tail += kChunk;
        silentRun = loudest < ExportOptions::kSilence ? silentRun + kChunk : 0;
        if (silentRun >= silentNeeded || tail >= maxTail) {
            break;
        }
    }
    // The silence that ended the tail is not worth keeping: trim it to the last sound.
    std::size_t keep = r.stereo.size() / 2;
    while (keep > r.phraseFrames && std::fabs(r.stereo[2 * keep - 1]) < ExportOptions::kSilence &&
           std::fabs(r.stereo[2 * keep - 2]) < ExportOptions::kSilence) {
        --keep;
    }
    r.stereo.resize(keep * 2);
    return r;
}

} // namespace tracker::engine
