#pragma once

// The envelope every instrument type shares (decision 0026): attack from 0 to
// full, decay to the sustain level, sustain until released, release to
// silence; all segments linear in gain, computed per sample.
//
// With the default settings (instant attack and decay, sustain FF, release 00)
// next() returns exactly 1.0f until release, and release is left to the
// voice's own 5 ms de-click: a voice multiplying by it sounds bit-for-bit as
// it did without an envelope.
//
// Real-time safe: no allocation.

#include "tracker/engine/synth/chip_params.hpp"

#include <algorithm>

namespace tracker::engine {

class Envelope {
public:
    static constexpr float kDeclickSeconds = 0.005f; // the shortest audible step: an instant change takes this long

    void start(const EnvelopeParams& p, int rate) noexcept
    {
        const float r = static_cast<float>(std::max(1, rate));
        sustain_ = p.sustain == 0xFF ? 1.0f : static_cast<float>(p.sustain) / 255.0f;
        attackStep_ = p.attack == 0 ? 0.0f : 1.0f / std::max(1.0f, static_cast<float>(envelopeSeconds(p.attack)) * r);
        // Decay covers the distance from full to the sustain level in its time. Decay 00 is instant,
        // but after an attack an instant drop to a lower sustain would click: it takes the 5 ms
        // de-click time instead. (Without an attack the note simply starts at the sustain level.)
        const float decaySeconds = p.decay != 0 ? static_cast<float>(envelopeSeconds(p.decay)) : p.attack != 0 ? kDeclickSeconds : 0.0f;
        decayStep_ = decaySeconds <= 0.0f || sustain_ >= 1.0f ? 0.0f : (1.0f - sustain_) / std::max(1.0f, decaySeconds * r);
        releaseFrames_ = p.release == 0 ? 0.0f : std::max(1.0f, static_cast<float>(envelopeSeconds(p.release)) * r);
        releaseStep_ = 0.0f; // set by release(), from the level reached then
        // Repeat (decision 0046): from the sustain level back up to full, and down again, while held.
        // An instant attack still takes the de-click time, so each cycle starts without a click.
        repeat_ = p.repeat && decayStep_ > 0.0f;
        repeatStep_ = !repeat_ ? 0.0f : attackStep_ > 0.0f ? attackStep_ : 1.0f / std::max(1.0f, kDeclickSeconds * r);
        stage_ = p.attack != 0 ? Stage::Attack : decayStep_ > 0.0f ? Stage::Decay : Stage::Sustain;
        level_ = p.attack == 0 ? 1.0f : 0.0f;
        if (stage_ == Stage::Sustain) {
            level_ = sustain_;
        }
    }

    // True if this envelope has its own release time (otherwise the voice de-clicks).
    bool ownsRelease() const noexcept { return releaseFrames_ > 0.0f; }

    // RELEASE is the time the fade takes from the level the note has reached (decision 0041).
    void release() noexcept
    {
        if (stage_ == Stage::Done || stage_ == Stage::Release) {
            return;
        }
        stage_ = Stage::Release;
        if (releaseFrames_ > 0.0f) {
            if (level_ <= 0.0f) {
                level_ = 0.0f;
                stage_ = Stage::Done;
                return;
            }
            releaseStep_ = level_ / releaseFrames_;
        }
    }

    bool releasing() const noexcept { return stage_ == Stage::Release; }
    bool finished() const noexcept { return stage_ == Stage::Done; }

    // The gain for this sample; then advances one sample.
    float next() noexcept
    {
        const float out = level_;
        switch (stage_) {
        case Stage::Attack:
            level_ += attackStep_;
            if (level_ >= 1.0f) {
                level_ = 1.0f;
                stage_ = decayStep_ > 0.0f ? Stage::Decay : Stage::Sustain;
                if (stage_ == Stage::Sustain) {
                    level_ = sustain_;
                }
            }
            break;
        case Stage::Decay:
            level_ -= decayStep_;
            if (level_ <= sustain_) {
                level_ = sustain_;
                stage_ = repeat_ ? Stage::Rise : Stage::Sustain;
            }
            break;
        case Stage::Rise: // repeat: back up to full at the attack's rate, then decay again
            level_ += repeatStep_;
            if (level_ >= 1.0f) {
                level_ = 1.0f;
                stage_ = Stage::Decay;
            }
            break;
        case Stage::Sustain: break;
        case Stage::Release:
            if (releaseStep_ > 0.0f) {
                level_ -= releaseStep_;
                if (level_ <= 0.0f) {
                    level_ = 0.0f;
                    stage_ = Stage::Done;
                }
            }
            break;
        case Stage::Done: break;
        }
        return out;
    }

private:
    enum class Stage : std::uint8_t { Attack, Decay, Sustain, Release, Done, Rise };
    Stage stage_ = Stage::Sustain;
    bool repeat_ = false;
    float repeatStep_ = 0.0f;
    float level_ = 1.0f;
    float sustain_ = 1.0f;
    float attackStep_ = 0.0f;
    float decayStep_ = 0.0f;
    float releaseFrames_ = 0.0f; // RELEASE in frames; 0 = the voice's own 5 ms de-click
    float releaseStep_ = 0.0f;
};

} // namespace tracker::engine
