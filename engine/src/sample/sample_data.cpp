#include "tracker/engine/sample/sample_data.hpp"

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include <dr_wav.h>

#include <algorithm>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr std::uint64_t kMaxFrames = 1u << 28; // about 93 minutes at 48 kHz: a sanity limit

} // namespace

DecodeResult decodeWav(std::span<const std::uint8_t> bytes, std::string_view name)
{
    DecodeResult result;
    drwav wav;
    if (bytes.empty() || !drwav_init_memory(&wav, bytes.data(), bytes.size(), nullptr)) {
        result.error = "not a readable WAV file";
        return result;
    }
    const unsigned inChannels = wav.channels;
    const drwav_uint64 frames = wav.totalPCMFrameCount;
    if (inChannels == 0 || wav.sampleRate == 0) {
        drwav_uninit(&wav);
        result.error = "WAV file has no channels or no sample rate";
        return result;
    }
    if (frames == 0 || frames > kMaxFrames) {
        drwav_uninit(&wav);
        result.error = frames == 0 ? "WAV file is empty" : "WAV file is too long";
        return result;
    }

    std::vector<float> all(static_cast<std::size_t>(frames) * inChannels);
    const drwav_uint64 read = drwav_read_pcm_frames_f32(&wav, frames, all.data());
    const unsigned rate = wav.sampleRate;
    drwav_uninit(&wav);
    if (read == 0) {
        result.error = "could not read audio data";
        return result;
    }

    const int outChannels = inChannels >= 2 ? 2 : 1;
    std::vector<float> pcm(static_cast<std::size_t>(read) * static_cast<std::size_t>(outChannels));
    for (drwav_uint64 f = 0; f < read; ++f) {
        for (int c = 0; c < outChannels; ++c) {
            pcm[static_cast<std::size_t>(f) * static_cast<std::size_t>(outChannels) + static_cast<std::size_t>(c)] =
                all[static_cast<std::size_t>(f) * inChannels + static_cast<std::size_t>(c)];
        }
    }
    result.sample = makeSample(std::move(pcm), outChannels, static_cast<int>(rate), name);
    return result;
}

std::shared_ptr<const SampleData> makeSample(std::vector<float> interleaved, int channels, int sampleRate,
                                             std::string_view name)
{
    auto s = std::make_shared<SampleData>();
    s->channels = std::clamp(channels, 1, 2);
    s->sampleRate = sampleRate > 0 ? sampleRate : 48000;
    s->frames = static_cast<std::uint32_t>(interleaved.size() / static_cast<std::size_t>(s->channels));
    interleaved.resize(static_cast<std::size_t>(s->frames) * static_cast<std::size_t>(s->channels));
    s->pcm = std::move(interleaved);
    for (float v : s->pcm) {
        s->peak = std::max(s->peak, std::fabs(v));
    }
    s->name = std::string(name);
    return s;
}

} // namespace tracker::engine
