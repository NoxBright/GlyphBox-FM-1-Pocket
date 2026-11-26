#include "tracker/engine/sample/sample_data.hpp"

#define DR_WAV_IMPLEMENTATION
#define DR_WAV_NO_STDIO
#include <dr_wav.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <new>

namespace tracker::engine {

namespace {

constexpr std::uint64_t kMaxFrames = 1u << 28; // about 93 minutes at 48 kHz: a sanity limit
constexpr unsigned kMaxChannels = 64;          // more is not a sound file anyone records (and only 2 are kept)
constexpr drwav_uint64 kChunkFrames = 4096;

// The sample, still writable: decodeWav() adds the file's markers before sharing it as const.
std::shared_ptr<SampleData> buildSample(std::vector<float> interleaved, int channels, int sampleRate, std::string_view name)
{
    auto s = std::make_shared<SampleData>();
    s->channels = std::clamp(channels, 1, 2);
    s->sampleRate = sampleRate > 0 ? sampleRate : 48000;
    s->frames = static_cast<std::uint32_t>(interleaved.size() / static_cast<std::size_t>(s->channels));
    interleaved.resize(static_cast<std::size_t>(s->frames) * static_cast<std::size_t>(s->channels));
    s->pcm = std::move(interleaved);
    for (float& v : s->pcm) {
        // A float WAV can hold NaN or infinity. Played, one would latch into every
        // filter, delay and reverb after it; as the peak, it would break NORMALISE.
        if (!std::isfinite(v)) {
            v = 0.0f;
        }
        s->peak = std::max(s->peak, std::fabs(v));
    }
    s->name = std::string(name);
    return s;
}

// dr_wav sizes its metadata from the lengths the chunks claim, before reading them: a tiny
// file whose LIST entry claims 4 GB would ask for 4 GB. Nothing honest in a file needs more
// than a small multiple of the file's own size, so larger requests are refused.
void* cappedMalloc(size_t size, void* cap) { return size <= *static_cast<const size_t*>(cap) ? std::malloc(size) : nullptr; }
void* cappedRealloc(void* p, size_t size, void* cap)
{
    return size <= *static_cast<const size_t*>(cap) ? std::realloc(p, size) : nullptr;
}
void cappedFree(void* p, void*) { std::free(p); }

} // namespace

static DecodeResult decodeUnguarded(std::span<const std::uint8_t> bytes, std::string_view name)
{
    DecodeResult result;
    drwav wav;
    // The metadata (cue markers, every name and note) is a few structs per chunk plus the
    // chunks' own text: 64 times the file and 64 KB more is far beyond any real file, and 16 MB
    // is far beyond any real file's metadata however long its audio.
    constexpr size_t kMetadataCeiling = size_t{16} << 20;
    size_t cap = bytes.size() > (kMetadataCeiling - 65536) / 64 ? kMetadataCeiling : bytes.size() * 64 + 65536;
    const drwav_allocation_callbacks capped{&cap, &cappedMalloc, &cappedRealloc, &cappedFree};
    // If the metadata is refused (a damaged or hostile chunk), the audio still loads, unmarked.
    if (bytes.empty() || (!drwav_init_memory_with_metadata(&wav, bytes.data(), bytes.size(), 0, &capped) &&
                          !drwav_init_memory(&wav, bytes.data(), bytes.size(), &capped))) {
        result.error = "not a readable WAV file";
        return result;
    }
    // dr_wav's own memory goes back however this ends, an exception included.
    struct Close {
        drwav* w;
        ~Close() { drwav_uninit(w); }
    } close{&wav};
    const unsigned inChannels = wav.channels;
    const drwav_uint64 frames = wav.totalPCMFrameCount;
    if (inChannels == 0 || wav.sampleRate == 0) {
        result.error = "WAV file has no channels or no sample rate";
        return result;
    }
    if (inChannels > kMaxChannels) {
        result.error = "WAV file has too many channels";
        return result;
    }
    if (frames == 0 || frames > kMaxFrames) {
        result.error = frames == 0 ? "WAV file is empty" : "WAV file is too long";
        return result;
    }

    // The header's length is not trusted: a few bytes can claim hours. Read in
    // chunks of the real data, and reserve no more than the file can hold
    // (at least 4 bits per sample, the smallest any WAV format dr_wav reads uses).
    const int outChannels = inChannels >= 2 ? 2 : 1;
    const std::uint64_t fileCanHold = static_cast<std::uint64_t>(bytes.size()) * 2 / inChannels;
    std::vector<float> pcm;
    pcm.reserve(static_cast<std::size_t>(std::min<std::uint64_t>(frames, fileCanHold)) * static_cast<std::size_t>(outChannels));
    std::vector<float> chunk(static_cast<std::size_t>(kChunkFrames) * inChannels);
    drwav_uint64 read = 0;
    while (read < frames) {
        const drwav_uint64 want = std::min<drwav_uint64>(kChunkFrames, frames - read);
        const drwav_uint64 got = drwav_read_pcm_frames_f32(&wav, want, chunk.data());
        if (got == 0) {
            break; // the data ends before the header said
        }
        for (drwav_uint64 f = 0; f < got; ++f) {
            for (int c = 0; c < outChannels; ++c) {
                pcm.push_back(chunk[static_cast<std::size_t>(f) * inChannels + static_cast<std::size_t>(c)]);
            }
        }
        read += got;
    }
    const unsigned rate = wav.sampleRate;
    // Markers (decision 0063): every cue point inside the audio, in order, once each.
    std::vector<std::uint32_t> cues;
    for (drwav_uint32 m = 0; m < wav.metadataCount; ++m) {
        const drwav_metadata& meta = wav.pMetadata[m];
        if (meta.type != drwav_metadata_type_cue) {
            continue;
        }
        for (drwav_uint32 c = 0; c < meta.data.cue.cuePointCount; ++c) {
            const drwav_uint32 at = meta.data.cue.pCuePoints[c].sampleOffset;
            if (at < read) {
                cues.push_back(static_cast<std::uint32_t>(at));
            }
        }
    }
    if (read == 0) {
        result.error = "could not read audio data";
        return result;
    }
    std::sort(cues.begin(), cues.end());
    cues.erase(std::unique(cues.begin(), cues.end()), cues.end());
    auto sample = buildSample(std::move(pcm), outChannels, static_cast<int>(rate), name);
    sample->cues = std::move(cues);
    result.sample = std::move(sample);
    return result;
}

DecodeResult decodeWav(std::span<const std::uint8_t> bytes, std::string_view name)
{
    // A long file needs its decoded copy as well as its bytes: without the memory for both,
    // the import or audition fails with a message instead of ending the app.
    try {
        return decodeUnguarded(bytes, name);
    } catch (const std::bad_alloc&) {
        DecodeResult result;
        result.error = "not enough memory for this WAV file";
        return result;
    }
}

std::shared_ptr<const SampleData> makeSample(std::vector<float> interleaved, int channels, int sampleRate,
                                             std::string_view name)
{
    return buildSample(std::move(interleaved), channels, sampleRate, name);
}

} // namespace tracker::engine
