#pragma once

// One sounding note of any instrument type (decision 0026): a sample voice or
// a chip voice behind the same small interface, so the engine's tracks, tails
// and commands treat every type alike. Plain value type: copying it (main ->
// tail on a new note) copies the whole voice state. Real-time safe.

#include "tracker/engine/sample/sample_voice.hpp"
#include "tracker/engine/synth/chip_voice.hpp"

namespace tracker::engine {

class Voice {
public:
    void startSample(const SampleData* data, const SampleParams& p, std::uint8_t note, float gain, int rate,
                     std::uint8_t offset, const EnvelopeParams& env) noexcept
    {
        chip_ = false;
        chipVoice_.stop();
        sampleVoice_.start(data, p, note, gain, rate, offset, env);
    }

    void startChip(model::InstrumentType type, const ChipParams& p, const EnvelopeParams& env, std::uint8_t note,
                   float gain, int rate, const DrawnWaveTables* drawn = nullptr) noexcept
    {
        chip_ = true;
        sampleVoice_.stop();
        chipVoice_.start(type, p, env, note, gain, rate, drawn);
    }

    void replaceWave(const DrawnWaveTables* old, const DrawnWaveTables* now) noexcept { chipVoice_.replaceWave(old, now); }
    void dropSample(const SampleData* old) noexcept { sampleVoice_.dropSample(old); }

    void release() noexcept { chip_ ? chipVoice_.release() : sampleVoice_.release(); }
    void setGain(float g) noexcept { chip_ ? chipVoice_.setGain(g) : sampleVoice_.setGain(g); }
    void setPitch(double s) noexcept { chip_ ? chipVoice_.setPitch(s) : sampleVoice_.setPitch(s); }
    void setNote(std::uint8_t n) noexcept { chip_ ? chipVoice_.setNote(n) : sampleVoice_.setNote(n); }
    bool releasing() const noexcept { return chip_ ? chipVoice_.releasing() : sampleVoice_.releasing(); }
    bool active() const noexcept { return chip_ ? chipVoice_.active() : sampleVoice_.active(); }
    void stop() noexcept
    {
        sampleVoice_.stop();
        chipVoice_.stop();
    }
    void render(float* out, int frames) noexcept { chip_ ? chipVoice_.render(out, frames) : sampleVoice_.render(out, frames); }

private:
    bool chip_ = false;
    SampleVoice sampleVoice_;
    ChipVoice chipVoice_;
};

} // namespace tracker::engine
