#pragma once

// The audio engine (DESIGN.md §5.2-5.4). For M0.6 it only plays a test tone,
// but its shape is the final one:
//
//   UI thread    --post(Command)-->  [SPSC queue]  --> audio thread
//   audio thread --ScopeFrame----->  [SPSC queue]  --> UI thread (popScope)
//   audio thread --peak levels---->  [atomics]     --> UI thread (takeLevels)
//
// process() runs on the audio thread: no allocation, no locks, no I/O.
// Output is float32 interleaved stereo and fully deterministic.

#include "tracker/engine/spsc_queue.hpp"

#include <array>
#include <atomic>
#include <cstdint>

namespace tracker::engine {

struct Command {
    enum class Type : std::uint8_t { ToneOn, ToneOff, SetToneFrequency };
    Type type = Type::ToneOff;
    float value = 0.0f;
};

// A short slice of the output for the oscilloscope: 64 samples of the mono
// mix (-127..127), spanning 256 frames, aligned to a rising zero crossing.
struct ScopeFrame {
    std::array<std::int8_t, 64> samples{};
};

struct Levels {
    float peakLeft = 0.0f;  // linear, 0..1+ since the last takeLevels()
    float peakRight = 0.0f;
};

class Engine {
public:
    static constexpr float kToneAmplitude = 0.2f;   // about -14 dBFS
    static constexpr float kFadeSeconds = 0.005f;   // 5 ms on/off ramp: no clicks
    static constexpr int kScopeDecimation = 4;      // 64 samples x 4 = 256 frames

    explicit Engine(int sampleRate) noexcept;

    // --- UI thread -----------------------------------------------------------
    bool post(const Command& c) noexcept { return commands_.tryPush(c); } // false if the queue is full
    bool popScope(ScopeFrame& out) noexcept { return scope_.tryPop(out); }
    Levels takeLevels() noexcept;

    // --- Audio thread --------------------------------------------------------
    void process(float* interleavedStereo, int frames) noexcept;

    int sampleRate() const noexcept { return sampleRate_; }

private:
    void applyCommands() noexcept;
    void captureScope(float mono) noexcept;
    static void raisePeak(std::atomic<std::uint32_t>& slot, float value) noexcept;

    int sampleRate_;
    SpscQueue<Command, 64> commands_;
    SpscQueue<ScopeFrame, 8> scope_;
    std::atomic<std::uint32_t> peakLeftBits_{0};
    std::atomic<std::uint32_t> peakRightBits_{0};

    // Audio-thread state.
    double phase_ = 0.0;          // 0..1
    double frequency_ = 440.0;
    float gain_ = 0.0f;           // current, ramps toward target
    float gainTarget_ = 0.0f;
    float gainStep_ = 0.0f;       // per frame
    ScopeFrame scopeFrame_{};
    int scopeFill_ = 0;
    int scopeDecim_ = 0;
    int scopeWait_ = 0;           // frames spent waiting for a trigger
    bool scopeArmed_ = true;
    float scopePrev_ = 0.0f;
};

} // namespace tracker::engine
