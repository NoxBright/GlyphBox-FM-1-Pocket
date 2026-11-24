#include "tracker/platform/audio.hpp"

#include "tracker/engine/realtime.hpp"

#include <SDL3/SDL.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <string>

namespace tracker::platform {

namespace {

constexpr int kChannels = 2;
constexpr int kChunkFrames = 1024; // rendered in chunks of at most this many frames

void storeFloat(std::atomic<std::uint32_t>& slot, float v) noexcept
{
    slot.store(std::bit_cast<std::uint32_t>(v), std::memory_order_relaxed);
}

float loadFloat(const std::atomic<std::uint32_t>& slot) noexcept
{
    return std::bit_cast<float>(slot.load(std::memory_order_relaxed));
}

} // namespace

struct AudioDevice::Impl {
    SDL_AudioStream* stream = nullptr;
    bool subsystem = false;
    RenderFn render = nullptr;
    void* user = nullptr;
    int sampleRate = 0;
    int deviceBufferFrames = 0;
    int deviceSampleRate = 0;
    std::string deviceName;

    // Audio-thread state.
    std::array<float, kChunkFrames * kChannels> chunk{};
    std::uint64_t lastCallbackNs = 0;
    std::uint64_t lastRequestNs = 0; // duration of audio requested by the previous callback
    float loadSmoothed = 0.0f;

    // Published to the UI thread.
    std::atomic<std::uint64_t> callbacks{0};
    std::atomic<std::uint64_t> frames{0};
    std::atomic<std::uint32_t> xruns{0};
    std::atomic<std::uint32_t> loadBits{0};
    std::atomic<std::uint32_t> loadMaxBits{0};

    ~Impl()
    {
        if (stream) {
            SDL_DestroyAudioStream(stream); // stops the device and waits for the callback to finish
        }
        if (subsystem) {
            SDL_QuitSubSystem(SDL_INIT_AUDIO);
        }
    }

    static void SDLCALL onAudio(void* userdata, SDL_AudioStream* s, int additionalBytes, int /*totalBytes*/)
    {
        auto* self = static_cast<Impl*>(userdata);
        engine::rt::ScopedRealtime realtime;

        const std::uint64_t start = SDL_GetTicksNS();
        int remaining = additionalBytes / static_cast<int>(sizeof(float) * kChannels);
        const int requested = remaining;
        while (remaining > 0) {
            const int n = std::min(remaining, kChunkFrames);
            self->render(self->user, self->chunk.data(), n);
            SDL_PutAudioStreamData(s, self->chunk.data(), n * kChannels * static_cast<int>(sizeof(float)));
            remaining -= n;
        }
        const std::uint64_t end = SDL_GetTicksNS();

        if (requested > 0) {
            const std::uint64_t audioNs = static_cast<std::uint64_t>(requested) * 1'000'000'000ull /
                                          static_cast<std::uint64_t>(self->sampleRate);
            const std::uint64_t renderNs = end - start;
            const bool tooSlow = renderNs > audioNs;
            const bool lateArrival = self->lastCallbackNs != 0 && self->lastRequestNs != 0 &&
                                     start - self->lastCallbackNs > 2 * self->lastRequestNs + 2'000'000ull;
            if (tooSlow || lateArrival) {
                self->xruns.fetch_add(1, std::memory_order_relaxed);
            }

            const float load = static_cast<float>(renderNs) / static_cast<float>(audioNs);
            self->loadSmoothed += 0.05f * (load - self->loadSmoothed);
            storeFloat(self->loadBits, self->loadSmoothed);
            if (load > loadFloat(self->loadMaxBits)) {
                storeFloat(self->loadMaxBits, load);
            }
            self->lastRequestNs = audioNs;
            self->frames.fetch_add(static_cast<std::uint64_t>(requested), std::memory_order_relaxed);
        }
        self->lastCallbackNs = start;
        self->callbacks.fetch_add(1, std::memory_order_relaxed);
    }
};

std::unique_ptr<AudioDevice> AudioDevice::create(const AudioConfig& config, RenderFn render, void* user,
                                                 std::string& error)
{
    if (render == nullptr) {
        error = "no render function";
        return nullptr;
    }
    auto impl = std::make_unique<Impl>();
    impl->render = render;
    impl->user = user;
    impl->sampleRate = config.sampleRate;

    if (config.bufferFrames > 0) {
        SDL_SetHint(SDL_HINT_AUDIO_DEVICE_SAMPLE_FRAMES, std::to_string(config.bufferFrames).c_str());
    }
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        error = std::string("audio init: ") + SDL_GetError();
        return nullptr;
    }
    impl->subsystem = true;

    const SDL_AudioSpec spec{SDL_AUDIO_F32, kChannels, config.sampleRate};
    SDL_AudioDeviceID wanted = SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    if (!config.deviceName.empty()) {
        int count = 0;
        if (SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&count)) {
            for (int i = 0; i < count; ++i) {
                const char* n = SDL_GetAudioDeviceName(ids[i]);
                if (n != nullptr && config.deviceName == n) {
                    wanted = ids[i];
                    break;
                }
            }
            SDL_free(ids);
        }
    }
    impl->stream = SDL_OpenAudioDeviceStream(wanted, &spec, &Impl::onAudio, impl.get());
    if (!impl->stream) {
        error = std::string("open audio device: ") + SDL_GetError();
        return nullptr;
    }

    const SDL_AudioDeviceID device = SDL_GetAudioStreamDevice(impl->stream);
    SDL_AudioSpec deviceSpec{};
    int deviceFrames = 0;
    if (SDL_GetAudioDeviceFormat(device, &deviceSpec, &deviceFrames)) {
        impl->deviceBufferFrames = deviceFrames;
        impl->deviceSampleRate = deviceSpec.freq; // deviceFrames are at this rate, not ours
    }
    const char* name = SDL_GetAudioDeviceName(device);
    impl->deviceName = name ? name : "default";

    if (!SDL_ResumeAudioStreamDevice(impl->stream)) {
        error = std::string("start audio: ") + SDL_GetError();
        return nullptr;
    }
    return std::unique_ptr<AudioDevice>(new AudioDevice(std::move(impl)));
}

AudioDevice::AudioDevice(std::unique_ptr<Impl> impl) : impl_(std::move(impl)) {}

std::vector<std::string> audioOutputNames()
{
    std::vector<std::string> out;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
        return out;
    }
    int count = 0;
    if (SDL_AudioDeviceID* ids = SDL_GetAudioPlaybackDevices(&count)) {
        for (int i = 0; i < count; ++i) {
            if (const char* n = SDL_GetAudioDeviceName(ids[i])) {
                out.emplace_back(n);
            }
        }
        SDL_free(ids);
    }
    SDL_QuitSubSystem(SDL_INIT_AUDIO); // balanced: an open device keeps its own reference
    return out;
}

AudioDevice::~AudioDevice() = default;

AudioStats AudioDevice::stats() const
{
    AudioStats s;
    s.sampleRate = impl_->sampleRate;
    s.deviceBufferFrames = impl_->deviceBufferFrames;
    s.deviceSampleRate = impl_->deviceSampleRate > 0 ? impl_->deviceSampleRate : impl_->sampleRate;
    s.callbacks = impl_->callbacks.load(std::memory_order_relaxed);
    s.framesRendered = impl_->frames.load(std::memory_order_relaxed);
    s.xruns = impl_->xruns.load(std::memory_order_relaxed);
    s.cpuLoad = loadFloat(impl_->loadBits);
    s.cpuLoadMax = loadFloat(impl_->loadMaxBits);
    s.deviceName = impl_->deviceName;
    return s;
}

} // namespace tracker::platform
