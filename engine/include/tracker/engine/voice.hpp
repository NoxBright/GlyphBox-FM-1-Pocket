#pragma once

// One sounding note of any instrument type (decision 0026): a sample voice,
// a chip voice, or a CEPH voice behind the same small interface, so the engine's
// tracks, tails and commands treat every type alike. Not copyable: a new note
// swaps a track's main and tail voices rather than copying one (see below). Real-time safe.

#include "tracker/engine/sample/sample_voice.hpp"
#include "tracker/engine/synth/ceph_voice.hpp"
#include "tracker/engine/synth/chip_voice.hpp"
#include "tracker/engine/synth/shark_voice.hpp"

namespace tracker::engine {

class Voice {
public:
    // Never copied: a track swaps its two voices instead (a CEPH voice carries PLUCK's
    // string, 32 KB). The compiler refuses any copy.
    Voice() = default;
    Voice(const Voice&) = delete;
    Voice& operator=(const Voice&) = delete;

    void startSample(const SampleData* data, const SampleParams& p, std::uint8_t note, float gain, int rate,
                     std::uint8_t offset, const EnvelopeParams& env, const model::SliceStarts* slices = nullptr) noexcept
    {
        kind_ = Kind::Sample;
        chipVoice_.stop();
        cephVoice_.stop();
        sharkVoice_.stop();
        sampleVoice_.start(data, p, note, gain, rate, offset, env, slices);
    }

    void startChip(model::InstrumentType type, const ChipParams& p, const EnvelopeParams& env, std::uint8_t note,
                   float gain, int rate, const DrawnWaveTables* drawn = nullptr,
                   const model::VoiceSettings* voice = nullptr, double beatFrames = 24000.0) noexcept
    {
        kind_ = Kind::Chip;
        sampleVoice_.stop();
        cephVoice_.stop();
        sharkVoice_.stop();
        chipVoice_.start(type, p, env, note, gain, rate, drawn, voice, beatFrames);
    }

    void startCeph(const CephParams& p, const EnvelopeParams& env, std::uint8_t note, float gain, int rate,
                   const model::VoiceSettings* voice = nullptr, double beatFrames = 24000.0) noexcept
    {
        kind_ = Kind::Ceph;
        sampleVoice_.stop();
        chipVoice_.stop();
        sharkVoice_.stop();
        cephVoice_.start(p, env, note, gain, rate, voice, beatFrames);
    }

    void startShark(const model::SharkParams& p, std::uint8_t crush, const EnvelopeParams& env, std::uint8_t note, float gain,
                    int rate, const model::VoiceSettings* voice = nullptr, double beatFrames = 24000.0) noexcept
    {
        kind_ = Kind::Shark;
        sampleVoice_.stop();
        chipVoice_.stop();
        cephVoice_.stop();
        sharkVoice_.start(p, crush, env, note, gain, rate, voice, beatFrames);
    }

    void replaceWave(const DrawnWaveTables* old, const DrawnWaveTables* now) noexcept { chipVoice_.replaceWave(old, now); }
    void dropSample(const SampleData* old) noexcept { sampleVoice_.dropSample(old); }

    void release() noexcept
    {
        switch (kind_) {
        case Kind::Sample: sampleVoice_.release(); break;
        case Kind::Chip: chipVoice_.release(); break;
        case Kind::Ceph: cephVoice_.release(); break;
        case Kind::Shark: sharkVoice_.release(); break;
        }
    }
    void setGain(float g) noexcept
    {
        switch (kind_) {
        case Kind::Sample: sampleVoice_.setGain(g); break;
        case Kind::Chip: chipVoice_.setGain(g); break;
        case Kind::Ceph: cephVoice_.setGain(g); break;
        case Kind::Shark: sharkVoice_.setGain(g); break;
        }
    }
    void setPitch(double s) noexcept
    {
        switch (kind_) {
        case Kind::Sample: sampleVoice_.setPitch(s); break;
        case Kind::Chip: chipVoice_.setPitch(s); break;
        case Kind::Ceph: cephVoice_.setPitch(s); break;
        case Kind::Shark: sharkVoice_.setPitch(s); break;
        }
    }
    void setNote(std::uint8_t n) noexcept
    {
        switch (kind_) {
        case Kind::Sample: sampleVoice_.setNote(n); break;
        case Kind::Chip: chipVoice_.setNote(n); break;
        case Kind::Ceph: cephVoice_.setNote(n); break;
        case Kind::Shark: sharkVoice_.setNote(n); break;
        }
    }
    bool releasing() const noexcept
    {
        switch (kind_) {
        case Kind::Sample: return sampleVoice_.releasing();
        case Kind::Chip: return chipVoice_.releasing();
        case Kind::Ceph: return cephVoice_.releasing();
        case Kind::Shark: return sharkVoice_.releasing();
        }
        return false;
    }
    bool active() const noexcept
    {
        switch (kind_) {
        case Kind::Sample: return sampleVoice_.active();
        case Kind::Chip: return chipVoice_.active();
        case Kind::Ceph: return cephVoice_.active();
        case Kind::Shark: return sharkVoice_.active();
        }
        return false;
    }
    void stop() noexcept
    {
        sampleVoice_.stop();
        chipVoice_.stop();
        cephVoice_.stop();
        sharkVoice_.stop();
    }
    void render(float* out, int frames) noexcept
    {
        switch (kind_) {
        case Kind::Sample: sampleVoice_.render(out, frames); break;
        case Kind::Chip: chipVoice_.render(out, frames); break;
        case Kind::Ceph: cephVoice_.render(out, frames); break;
        case Kind::Shark: sharkVoice_.render(out, frames); break;
        }
    }

private:
    enum class Kind : std::uint8_t { Sample = 0, Chip, Ceph, Shark };
    Kind kind_ = Kind::Sample;
    SampleVoice sampleVoice_;
    ChipVoice chipVoice_;
    CephVoice cephVoice_;
    SharkVoice sharkVoice_;
};

} // namespace tracker::engine
