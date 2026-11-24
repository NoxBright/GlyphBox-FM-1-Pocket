#pragma once

// Audio output device (DESIGN.md §5.2, §5.4). Opens the default output as
// float32 stereo and calls a render function on SDL's audio thread whenever
// the device needs more sound. The render function runs marked real-time
// (tracker/engine/realtime.hpp): it must not allocate, lock or do I/O.
// Plain C++ types only: no SDL type may appear here.

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tracker::platform {

struct AudioConfig {
    int sampleRate = 48000;
    int bufferFrames = 256; // requested device buffer; the OS may choose another
    std::string deviceName; // output device by name (M4.6); "" or not found = the system default
};

// Names of the audio output devices (M4.6). Requires a live Runtime; starts SDL's audio if needed.
std::vector<std::string> audioOutputNames();

// Renders `frames` frames of interleaved stereo float into `out`.
using RenderFn = void (*)(void* user, float* out, int frames);

struct AudioStats {
    int sampleRate = 0;           // the rate we render at (SDL converts to the device's)
    int deviceSampleRate = 0;     // the device's own rate
    int deviceBufferFrames = 0;   // what the device actually uses, at deviceSampleRate
    std::uint64_t callbacks = 0;
    std::uint64_t framesRendered = 0;
    std::uint32_t xruns = 0;      // estimated dropouts, see below
    float cpuLoad = 0.0f;         // render time / audio time, smoothed (0..1)
    float cpuLoadMax = 0.0f;      // worst single callback since start
    std::string deviceName;
};

// About `xruns`: SDL does not report device underruns directly. A callback is
// counted as a likely dropout when rendering took longer than the audio it
// produced, or when the device thread arrived much later than expected
// (more than twice the previous request's duration). This over-counts rather
// than under-counts.

class AudioDevice {
public:
    // Returns nullptr and fills `error` on failure. Requires a live Runtime.
    // Playback starts immediately; `render` must be ready to be called.
    static std::unique_ptr<AudioDevice> create(const AudioConfig& config, RenderFn render, void* user,
                                               std::string& error);
    ~AudioDevice(); // stops playback before returning
    AudioDevice(const AudioDevice&) = delete;
    AudioDevice& operator=(const AudioDevice&) = delete;

    AudioStats stats() const;

private:
    struct Impl;
    explicit AudioDevice(std::unique_ptr<Impl> impl);
    std::unique_ptr<Impl> impl_;
};

} // namespace tracker::platform
