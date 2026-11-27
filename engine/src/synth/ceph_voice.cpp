#include "tracker/engine/synth/ceph_voice.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr double kTwoPi = 6.28318530717958647692;
constexpr double kPi = 3.14159265358979323846;

double noteHz(double semitones) noexcept { return 440.0 * std::pow(2.0, (semitones - 57.0) / 12.0); }

float polyBlep(double t, double dt) noexcept
{
    if (dt <= 0.0) {
        return 0.0f;
    }
    if (t < dt) {
        const double x = t / dt;
        return static_cast<float>(x + x - x * x - 1.0);
    }
    if (t > 1.0 - dt) {
        const double x = (t - 1.0) / dt;
        return static_cast<float>(x * x + x + x + 1.0);
    }
    return 0.0f;
}

float blepSaw(double phase, double dt) noexcept
{
    return static_cast<float>(2.0 * phase - 1.0) - polyBlep(phase, dt);
}

float blepPulse(double phase, double dt, double duty) noexcept
{
    float s = phase < duty ? 1.0f : -1.0f;
    s += polyBlep(phase, dt);
    double fall = phase - duty;
    if (fall < 0.0) {
        fall += 1.0;
    }
    s -= polyBlep(fall, dt);
    return s - static_cast<float>(2.0 * duty - 1.0);
}

float triWave(double phase) noexcept
{
    const double t = phase < 0.5 ? 4.0 * phase - 1.0 : 3.0 - 4.0 * phase;
    return static_cast<float>(t);
}

struct ChordDef {
    std::string_view name;
    std::array<int, 4> semi;
};

constexpr std::array<ChordDef, 12> kChords = {{
    {"5TH", {0, 7, 12, 19}},
    {"SUS2", {0, 2, 7, 12}},
    {"MIN", {0, 3, 7, 12}},
    {"MAJ", {0, 4, 7, 12}},
    {"SUS4", {0, 5, 7, 12}},
    {"MIN7", {0, 3, 7, 10}},
    {"DOM7", {0, 4, 7, 10}},
    {"MAJ7", {0, 4, 7, 11}},
    {"DIM", {0, 3, 6, 9}},
    {"MIN9", {0, 3, 7, 14}},
    {"MAJ9", {0, 4, 7, 14}},
    {"OCT", {-12, 0, 12, 24}},
}};

struct FmRatioDef {
    std::string_view name;
    double ratio;
};

constexpr std::array<FmRatioDef, 12> kFmRatios = {{
    {"0.5X", 0.5}, {"1.0X", 1.0}, {"1.5X", 1.5}, {"2.0X", 2.0},
    {"3.0X", 3.0}, {"4.0X", 4.0}, {"5.0X", 5.0}, {"6.0X", 6.0},
    {"7.0X", 7.0}, {"8.0X", 8.0}, {"12X", 12.0}, {"16X", 16.0},
}};

// Classic vowel formants (F1, F2, F3 in Hz) and relative amplitudes: AH, EH, EE, OH, OO.
struct VowelDef {
    std::array<float, 3> freq;
    std::array<float, 3> gain;
};

constexpr std::array<VowelDef, 5> kVowels = {{
    {{730.0f, 1090.0f, 2440.0f}, {1.00f, 0.50f, 0.25f}}, // AH
    {{530.0f, 1840.0f, 2480.0f}, {1.00f, 0.55f, 0.28f}}, // EH
    {{270.0f, 2290.0f, 3010.0f}, {1.00f, 0.45f, 0.25f}}, // EE
    {{570.0f, 840.0f, 2410.0f}, {1.00f, 0.50f, 0.20f}},  // OH
    {{300.0f, 870.0f, 2240.0f}, {1.00f, 0.45f, 0.18f}},  // OO
}};

int indexForNorm(float v, int count) noexcept
{
    return std::clamp(static_cast<int>(v * static_cast<float>(count)), 0, count - 1);
}

// A setting byte's step, by the rule the sound uses (TIMBRE and COLOR as 0..1, as MOD moves
// them), so the decode line and the preview always name what plays.
int indexForByte(std::uint8_t v, int count) noexcept
{
    return indexForNorm(static_cast<float>(v) / 255.0f, count);
}

// 2^(s/12) for s = -12..24, the chord intervals: worked out once, not per sample.
const std::array<double, 37> kSemitoneRatio = [] {
    std::array<double, 37> r{};
    for (int s = -12; s <= 24; ++s) {
        r[static_cast<std::size_t>(s + 12)] = std::pow(2.0, static_cast<double>(s) / 12.0);
    }
    return r;
}();

// Smooth West-Coast wavefolder.
float wavefold(float x) noexcept
{
    return static_cast<float>(std::sin(static_cast<double>(x) * kPi * 0.5));
}

// sin(beta x sin(...)) has harmonics up to about (beta + 1) of its base frequency, with a tail
// a few harmonics further. The largest beta whose harmonics, with that tail, stay under 0.45 of
// the output rate: `spacing` is the frequency (in cycles per sample) its harmonics step by.
double maxIndexFor(double spacing, double highestBase, double tail = 3.0) noexcept
{
    return spacing > 0.0 ? std::max(0.0, (0.45 - highestBase) / spacing - 1.0 - tail) : 0.0;
}

// The naive (not band-limited) SYNC slave wave at `phase`: saw and square, mixed by COLOR.
float syncNaive(double phase, float color) noexcept
{
    const float saw = static_cast<float>(2.0 * phase - 1.0);
    const float pls = phase < 0.5 ? 1.0f : -1.0f;
    return saw * (1.0f - color) + pls * color;
}

} // namespace

float CephVoice::FormantSvf::processBandpass(float x, float g, float k) noexcept
{
    const float a1 = 1.0f / (1.0f + g * (g + k));
    const float a2 = g * a1;
    const float a3 = g * a2;
    const float v3 = x - ic2;
    const float v1 = a1 * ic1 + a2 * v3;
    const float v2 = ic2 + a2 * ic1 + a3 * v3;
    ic1 = 2.0f * v1 - ic1;
    ic2 = 2.0f * v2 - ic2;
    return v1;
}

std::string_view CephVoice::chordName(std::uint8_t timbre) noexcept
{
    return kChords[static_cast<std::size_t>(indexForByte(timbre, static_cast<int>(kChords.size())))].name;
}

std::string_view CephVoice::fmRatioName(std::uint8_t color) noexcept
{
    return kFmRatios[static_cast<std::size_t>(indexForByte(color, static_cast<int>(kFmRatios.size())))].name;
}

void CephVoice::start(const CephParams& p, const EnvelopeParams& env, std::uint8_t note, float gain, int outputRate,
                      const model::VoiceSettings* voice, double beatFrames) noexcept
{
    active_ = true;
    rate_ = std::max(1, outputRate);
    model_ = p.model;
    fine_ = static_cast<double>(p.fineTune) / 128.0;
    noteSemitones_ = static_cast<double>(note) + fine_;
    pitchOffset_ = 0.0;

    baseTimbre_ = static_cast<float>(p.timbre) / 255.0f;
    color_ = static_cast<float>(p.color) / 255.0f;
    modDepth_ = static_cast<float>(p.mod) / 127.0f;
    modEnv_ = 1.0f;
    const double decaySec = cephModDecaySeconds(p.modDecay);
    // Reach ~-60 dB (0.001) in decaySec.
    modDecayMul_ = static_cast<float>(std::exp(-6.90775527898 / (decaySec * static_cast<double>(rate_))));

    crushLevels_ = p.crush > 0 ? (1 << (16 - std::min<int>(p.crush, 15))) : 0;

    phases_.fill(0.0);
    // Deterministic slight phase offsets for Chord/Super so attack has no artificial spike.
    if (model_ == CephModel::Super || model_ == CephModel::Chord) {
        phases_ = {0.0, 0.19, 0.43, 0.67, 0.83};
    }
    fmPrev_ = 0.0f;
    syncBlepNext_ = 0.0f;
    dcX_ = 0.0f;
    dcY_ = 0.0f;
    // FOLD's DC blocker: 0.998 at 48 kHz (about 15 Hz); the same cutoff at other rates.
    dcPole_ = rate_ == 48000 ? 0.998f : static_cast<float>(std::pow(0.998, 48000.0 / rate_));
    superSemi_ = -1.0; // no SUPER ratios worked out yet
    formantT_ = -1.0f; // no FORMANT bands yet
    formants_ = {};

    env_.start(env, rate_);
    gain_ = gain;
    gainTarget_ = gain;
    gainStep_ = 0.0f;
    fade_ = 1.0f;
    fadeStep_ = 0.0f;

    shaper_.start(voice, rate_, beatFrames, true);
    shaperPitch_ = shaper_.pitchSemitones();
    updateIncrement();
    if (model_ == CephModel::Pluck) {
        initPluck();
    }
    if (model_ == CephModel::Fold) {
        // The DC blocker starts as if the wave had been playing: holding its average offset,
        // so the note does not begin with that offset draining away (a thump).
        const float t = std::clamp(baseTimbre_ + modDepth_ * modEnv_, 0.0f, 1.0f);
        constexpr int kPoints = 256;
        double sum = 0.0;
        for (int i = 0; i < kPoints; ++i) {
            sum += foldRaw(static_cast<double>(i) / kPoints, t);
        }
        dcX_ = static_cast<float>(sum / kPoints);
        dcY_ = 0.0f;
    }
}

float CephVoice::foldRaw(double phase, float t) const noexcept
{
    const float base = static_cast<float>(std::sin(phase * kTwoPi));
    // The fold's index is drive x pi/2; on high notes it is held down so the folded
    // harmonics stay under Nyquist instead of aliasing (as WAVE drops harmonics).
    const double maxDrive = maxIndexFor(increment_, increment_) / (kPi * 0.5);
    const float drive = static_cast<float>(std::min(1.0 + 7.0 * static_cast<double>(t), std::max(1.0, maxDrive)));
    const float bias = (color_ - 0.5f) * 1.4f;
    return wavefold(base * drive + bias);
}

float CephVoice::blockDc(float x) noexcept
{
    // A one-pole DC blocker, about 15 Hz at any rate.
    const float y = x - dcX_ + dcPole_ * dcY_;
    dcX_ = x;
    dcY_ = y;
    return y;
}

void CephVoice::initPluck() noexcept
{
    // Every element of pluckBuf_ is written below (the pluck, then its repeats behind it).
    pluckWrite_ = 0;
    pluckLp_ = 0.0f;
    pluckT_ = -1.0f; // the rate may have changed since the last note: work the constants out again

    const double period = increment_ > 0.0 ? 1.0 / increment_ : 100.0;
    const int len = std::clamp(static_cast<int>(std::round(period)), 4, kPluckMaxDelay - 2);
    // Deterministic xorshift32 noise burst shaped by `color_` (exciter brightness + pluck comb).
    std::uint32_t rng = 0x51A7CE0Fu;
    float lp = 0.0f;
    // The exciter's one-pole brightness, tuned at 48 kHz: the same cutoff at other rates.
    float alpha = 0.08f + 0.90f * color_;
    if (rate_ != kPluckRefRate) {
        alpha = 1.0f - static_cast<float>(std::pow(1.0 - static_cast<double>(alpha), static_cast<double>(kPluckRefRate) / rate_));
    }
    float mean = 0.0f;
    for (int i = 0; i < len; ++i) {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        const float n = static_cast<float>(rng) * (2.0f / 4294967295.0f) - 1.0f;
        lp += alpha * (n - lp);
        pluckBuf_[static_cast<std::size_t>(i)] = lp;
        mean += lp;
    }
    mean /= static_cast<float>(len);
    for (int i = 0; i < len; ++i) {
        pluckBuf_[static_cast<std::size_t>(i)] -= mean; // DC-free excitation
    }
    // Behind the pluck (before index 0, wrapping to the end) the string repeats it, period by
    // period, so anything that reads further back than one period (a slide down right after
    // the pluck, or a delay that rounds one frame past it) reads the pluck, never silence.
    for (int j = 1; j <= kPluckMaxDelay - len; ++j) {
        pluckBuf_[static_cast<std::size_t>(kPluckMaxDelay - j)] = pluckBuf_[static_cast<std::size_t>(len - 1 - (j - 1) % len)];
    }
    pluckWrite_ = len;
}

void CephVoice::updateIncrement() noexcept
{
    const double hz = noteHz(noteSemitones_ + pitchOffset_ + shaperPitch_);
    increment_ = std::clamp(hz / static_cast<double>(rate_), 1e-6, 0.48);
}

void CephVoice::release(float seconds) noexcept
{
    if (!active_) {
        return;
    }
    if (env_.ownsRelease()) {
        env_.release();
        return;
    }
    if (fadeStep_ > 0.0f) {
        return;
    }
    env_.release(); // as CHIP's: the envelope holds the level it reached while the fade runs
    const float frames = std::max(1.0f, seconds * static_cast<float>(rate_));
    fadeStep_ = fade_ / frames;
}

void CephVoice::setGain(float gain) noexcept
{
    gainTarget_ = gain;
    const float frames = std::max(1.0f, kGainGlideSeconds * static_cast<float>(rate_));
    gainStep_ = std::fabs(gainTarget_ - gain_) / frames;
}

void CephVoice::setPitch(double semitones) noexcept
{
    pitchOffset_ = semitones;
    updateIncrement();
}

void CephVoice::setNote(std::uint8_t note) noexcept
{
    noteSemitones_ = static_cast<double>(note) + fine_;
    updateIncrement();
}

void CephVoice::stepSample(float& outL, float& outR) noexcept
{
    const float t = std::clamp(baseTimbre_ + modDepth_ * modEnv_ + shaper_.timbre(), 0.0f, 1.0f);
    modEnv_ *= modDecayMul_;

    float l = 0.0f;
    float r = 0.0f;

    switch (model_) {
    case CephModel::Chord: {
        const ChordDef& ch = kChords[static_cast<std::size_t>(indexForNorm(t, static_cast<int>(kChords.size())))];
        const float triMix = std::clamp(1.0f - color_ * 2.0f, 0.0f, 1.0f);
        const float sawMix = color_ < 0.5f ? color_ * 2.0f : (1.0f - color_) * 2.0f;
        const float plsMix = std::clamp((color_ - 0.5f) * 2.0f, 0.0f, 1.0f);
        constexpr std::array<float, 4> panL = {0.65f, 0.40f, 0.60f, 0.35f};
        for (std::size_t i = 0; i < 4; ++i) {
            const double mult = kSemitoneRatio[static_cast<std::size_t>(ch.semi[i] + 12)];
            const double dt = std::min(increment_ * mult, 0.48);
            const double ph = phases_[i];
            const float v = triMix * triWave(ph) + sawMix * blepSaw(ph, dt) + plsMix * blepPulse(ph, dt, 0.35);
            l += v * panL[i];
            r += v * (1.0f - panL[i]);
            phases_[i] = ph + dt;
            if (phases_[i] >= 1.0) {
                phases_[i] -= 1.0;
            }
        }
        l *= 0.60f;
        r *= 0.60f;
        break;
    }
    case CephModel::Fold: {
        const double ph = phases_[0];
        l = r = blockDc(foldRaw(ph, t)); // COLOR's bias makes the fold uneven: no offset
        phases_[0] = ph + increment_;
        if (phases_[0] >= 1.0) {
            phases_[0] -= 1.0;
        }
        break;
    }
    case CephModel::Sync: {
        // A naive saw and square slave, restarted by the master. Every jump inside this sample
        // (the slave's own wrap, the square's fall at half way, the restart) gets a 2-sample
        // polyBLEP: this sample takes J (1 - d)^2 / 2 and the next -J d^2 / 2, for a jump J at
        // fraction d of the way to the next sample, so none of them aliases.
        const double slaveMult = 1.0 + 7.0 * static_cast<double>(t);
        const double slaveDt = std::min(increment_ * slaveMult, 0.48);
        float y = syncNaive(phases_[1], color_) + syncBlepNext_;
        float next = 0.0f;
        const auto jumpAt = [&](double d, float jump) {
            y += jump * static_cast<float>(0.5 * (1.0 - d) * (1.0 - d));
            next -= jump * static_cast<float>(0.5 * d * d);
        };
        const float sawWeight = 1.0f - color_;
        const float squareWeight = color_;
        // The slave from phase `from`, over the sample fraction [d0, d1): its jumps, and where it ends.
        const auto travel = [&](double from, double d0, double d1) {
            const double to = from + slaveDt * (d1 - d0);
            if (from < 0.5 && to >= 0.5) {
                jumpAt(d0 + (0.5 - from) / slaveDt, -2.0f * squareWeight);
            }
            if (to >= 1.0) { // slaveDt < 0.5: at most one wrap, and no second half-way after it
                jumpAt(d0 + (1.0 - from) / slaveDt, -2.0f * sawWeight + 2.0f * squareWeight);
                return to - 1.0;
            }
            return to;
        };
        const double nextMaster = phases_[0] + increment_;
        if (nextMaster >= 1.0) {
            const double d = std::clamp((1.0 - phases_[0]) / increment_, 0.0, 1.0);
            const double before = travel(phases_[1], 0.0, d);
            jumpAt(d, syncNaive(0.0, color_) - syncNaive(before, color_));
            phases_[1] = travel(0.0, d, 1.0);
            phases_[0] = nextMaster - 1.0;
        } else {
            phases_[1] = travel(phases_[1], 0.0, 1.0);
            phases_[0] = nextMaster;
        }
        syncBlepNext_ = next;
        l = r = blockDc(y); // a synced square is uneven (its halves cut short): no offset
        break;
    }
    case CephModel::Super: {
        constexpr std::array<double, 5> spread = {-1.0, -0.45, 0.0, 0.45, 1.0};
        constexpr std::array<float, 5> panL = {0.80f, 0.65f, 0.50f, 0.35f, 0.20f};
        const double maxSemi = 0.65 * static_cast<double>(t * t); // up to ~65 cents spread
        if (maxSemi != superSemi_) { // the ratios change only when TIMBRE (or MOD) moves
            superSemi_ = maxSemi;
            for (std::size_t i = 0; i < 5; ++i) {
                superMult_[i] = std::pow(2.0, (spread[i] * maxSemi) / 12.0);
            }
        }
        const float sideGain = 0.15f + 0.85f * color_;
        const float norm = 1.0f / (1.0f + 2.0f * sideGain);
        for (std::size_t i = 0; i < 5; ++i) {
            const double mult = superMult_[i];
            const double dt = std::min(increment_ * mult, 0.48);
            const float g = i == 2 ? 1.0f : sideGain;
            const float v = blepSaw(phases_[i], dt) * g;
            l += v * panL[i];
            r += v * (1.0f - panL[i]);
            phases_[i] += dt;
            if (phases_[i] >= 1.0) {
                phases_[i] -= 1.0;
            }
        }
        l *= norm * 1.4f;
        r *= norm * 1.4f;
        break;
    }
    case CephModel::Fm2: {
        const FmRatioDef& rd = kFmRatios[static_cast<std::size_t>(indexForNorm(color_, static_cast<int>(kFmRatios.size())))];
        const double modDt = std::min(increment_ * rd.ratio, 0.48);
        const float modSig = static_cast<float>(std::sin(phases_[1] * kTwoPi + static_cast<double>(fmPrev_) * 0.45));
        fmPrev_ = modSig;
        // Sidebands sit every modulator frequency around the carrier; on high notes the index
        // is held down so they stay under Nyquist instead of aliasing.
        const double index = std::min(static_cast<double>(t * t) * 6.5, maxIndexFor(modDt, increment_, 5.0)); // a wider tail: the modulator's feedback widens it
        const float car = static_cast<float>(std::sin(phases_[0] * kTwoPi + static_cast<double>(modSig) * index));
        l = r = car;
        phases_[0] += increment_;
        if (phases_[0] >= 1.0) {
            phases_[0] -= 1.0;
        }
        phases_[1] += modDt;
        if (phases_[1] >= 1.0) {
            phases_[1] -= std::floor(phases_[1]);
        }
        break;
    }
    case CephModel::Pluck: {
        if (t != pluckT_ || increment_ != pluckInc_) { // only when TIMBRE (or MOD) or the pitch moves
            pluckT_ = t;
            pluckInc_ = increment_;
            // One-pole string damping controlled by `t` (higher = brighter, longer ring).
            // Tuned at 48 kHz; at another rate the filter keeps the same cutoff in Hz, so the
            // string is as bright and dies as fast whatever the rate.
            float damp = 0.08f + 0.88f * t;
            if (rate_ != kPluckRefRate) {
                damp = 1.0f - static_cast<float>(std::pow(1.0 - static_cast<double>(damp), static_cast<double>(kPluckRefRate) / rate_));
            }
            // The loop is the delay line plus the damping filter, which delays the note's
            // frequency too: the line is shortened by that much, so the string plays in tune.
            const double w = kTwoPi * increment_;
            const double pole = 1.0 - static_cast<double>(damp);
            const double filterDelay = std::atan2(pole * std::sin(w), 1.0 - pole * std::cos(w)) / w;
            const double delay = std::clamp(1.0 / increment_ - filterDelay, 1.0, static_cast<double>(kPluckMaxDelay - 2));
            pluckDamp_ = damp;
            pluckD0_ = static_cast<int>(delay);
            pluckFrac_ = static_cast<float>(delay - static_cast<double>(pluckD0_));
            // Pitch-compensated feedback so high notes don't die too fast.
            // Applied once per trip round the string; its pitch compensation reads the pitch as at 48 kHz.
            const double increment48 = rate_ == kPluckRefRate ? increment_ : increment_ * static_cast<double>(rate_) / kPluckRefRate;
            pluckDecay_ = 0.992f + 0.0065f * std::min(1.0f, static_cast<float>(increment48 * 20.0));
        }
        const float damp = pluckDamp_;
        const int d0 = pluckD0_;
        const float frac = pluckFrac_;
        const int idx0 = (pluckWrite_ - d0 + kPluckMaxDelay) % kPluckMaxDelay;
        const int idx1 = (idx0 - 1 + kPluckMaxDelay) % kPluckMaxDelay;
        const float delayed = pluckBuf_[static_cast<std::size_t>(idx0)] * (1.0f - frac) +
                              pluckBuf_[static_cast<std::size_t>(idx1)] * frac;
        pluckLp_ += damp * (delayed - pluckLp_);
        pluckBuf_[static_cast<std::size_t>(pluckWrite_)] = pluckLp_ * pluckDecay_;
        pluckWrite_ = (pluckWrite_ + 1) % kPluckMaxDelay;
        l = r = std::clamp(delayed * 1.3f, -1.5f, 1.5f);
        break;
    }
    case CephModel::Formant: {
        const float exc = blepSaw(phases_[0], increment_);
        phases_[0] += increment_;
        if (phases_[0] >= 1.0) {
            phases_[0] -= 1.0;
        }
        const float pos = t * static_cast<float>(kVowels.size() - 1);
        const int v0 = std::clamp(static_cast<int>(pos), 0, static_cast<int>(kVowels.size()) - 2);
        const float frac = pos - static_cast<float>(v0);
        const VowelDef& a = kVowels[static_cast<std::size_t>(v0)];
        const VowelDef& b = kVowels[static_cast<std::size_t>(v0 + 1)];
        const float throat = 0.65f + 0.90f * color_; // 0.65x .. 1.55x
        const float maxHz = static_cast<float>(rate_) * 0.44f;
        float sum = 0.0f;
        constexpr float kQ = 0.14f; // k = 1/Q (~7.1 resonance)
        if (t != formantT_) { // the bands move only when TIMBRE (or MOD) does
            formantT_ = t;
            for (std::size_t i = 0; i < 3; ++i) {
                const float fHz = std::clamp((a.freq[i] + (b.freq[i] - a.freq[i]) * frac) * throat, 80.0f, maxHz);
                formantG_[i] = static_cast<float>(std::tan(kPi * static_cast<double>(fHz) / static_cast<double>(rate_)));
            }
        }
        for (std::size_t i = 0; i < 3; ++i) {
            const float g = formantG_[i];
            const float amp = a.gain[i] + (b.gain[i] - a.gain[i]) * frac;
            sum += formants_[i].processBandpass(exc, g, kQ) * amp;
        }
        l = r = blockDc(std::tanh(sum * 0.85f)); // saturating an uneven wave makes an offset: removed
        break;
    }
    case CephModel::Ring: {
        const double modRatio = 0.5 + 7.5 * static_cast<double>(t);
        const double modDt = std::min(increment_ * modRatio, 0.48);
        const float carSin = static_cast<float>(std::sin(phases_[0] * kTwoPi));
        const float carSaw = blepSaw(phases_[0], increment_);
        const float car = carSin * (1.0f - color_) + carSaw * color_;
        const float mod = static_cast<float>(std::sin(phases_[1] * kTwoPi));
        l = r = car * mod;
        phases_[0] += increment_;
        if (phases_[0] >= 1.0) {
            phases_[0] -= 1.0;
        }
        phases_[1] += modDt;
        if (phases_[1] >= 1.0) {
            phases_[1] -= std::floor(phases_[1]);
        }
        break;
    }
    default: break;
    }

    outL = l;
    outR = r;
}

void CephVoice::render(float* out, int frames) noexcept
{
    if (!active_ || frames <= 0) {
        return;
    }
    const float crushHalf = crushLevels_ > 0 ? static_cast<float>(crushLevels_ / 2) : 0.0f;
    for (int i = 0; i < frames; ++i) {
        if (gain_ < gainTarget_) {
            gain_ = std::min(gain_ + gainStep_, gainTarget_);
        } else if (gain_ > gainTarget_) {
            gain_ = std::max(gain_ - gainStep_, gainTarget_);
        }
        if (shaper_.active()) {
            shaper_.tick();
            if ((i & 15) == 0 && shaper_.pitchSemitones() != shaperPitch_) {
                shaperPitch_ = shaper_.pitchSemitones();
                updateIncrement();
            }
        }
        const float envLevel = env_.next();
        float l = 0.0f;
        float r = 0.0f;
        stepSample(l, r);
        if (crushLevels_ == 2) {
            l = l >= 0.0f ? 0.5f : -0.5f; // CRUSH F: two levels, the sign (decision 0053)
            r = r >= 0.0f ? 0.5f : -0.5f;
        } else if (crushLevels_ > 0) {
            l = std::clamp(std::round(l * crushHalf) / crushHalf, -1.0f, 1.0f);
            r = std::clamp(std::round(r * crushHalf) / crushHalf, -1.0f, 1.0f);
        }
        const float amp = kLevel * gain_ * envLevel * fade_;
        l *= amp;
        r *= amp;
        shaper_.process(l, r, envLevel);
        out[2 * i] += l;
        out[2 * i + 1] += r;
        if (env_.finished()) {
            active_ = false;
            return;
        }
        if (fadeStep_ > 0.0f) {
            fade_ -= fadeStep_;
            if (fade_ <= 0.0f) {
                active_ = false;
                return;
            }
        }
    }
}

float CephVoice::previewSample(const CephParams& p, double phase) noexcept
{
    const float t = static_cast<float>(p.timbre) / 255.0f;
    const float c = static_cast<float>(p.color) / 255.0f;
    switch (p.model) {
    case CephModel::Chord: {
        const ChordDef& ch = kChords[static_cast<std::size_t>(indexForByte(p.timbre, static_cast<int>(kChords.size())))];
        float sum = 0.0f;
        for (int s : ch.semi) {
            const double ph = std::fmod(phase * kSemitoneRatio[static_cast<std::size_t>(s + 12)], 1.0);
            sum += static_cast<float>(std::sin(ph * kTwoPi)) * (1.0f - c) + static_cast<float>(2.0 * ph - 1.0) * c;
        }
        return std::clamp(sum * 0.35f, -1.0f, 1.0f);
    }
    case CephModel::Fold: {
        const float base = static_cast<float>(std::sin(phase * kTwoPi));
        return wavefold(base * (1.0f + 7.0f * t) + (c - 0.5f) * 1.4f);
    }
    case CephModel::Sync: {
        const double sp = std::fmod(phase * (1.0 + 7.0 * static_cast<double>(t)), 1.0);
        const float saw = static_cast<float>(2.0 * sp - 1.0);
        const float pls = sp < 0.5 ? 1.0f : -1.0f;
        return saw * (1.0f - c) + pls * c;
    }
    case CephModel::Super: {
        constexpr std::array<double, 5> spread = {0.96, 0.98, 1.0, 1.02, 1.04};
        float sum = 0.0f;
        for (std::size_t i = 0; i < 5; ++i) {
            const double ph = std::fmod(phase * (1.0 + (spread[i] - 1.0) * (0.2 + 1.8 * t)) + i * 0.17, 1.0);
            sum += static_cast<float>(2.0 * ph - 1.0) * (i == 2 ? 1.0f : (0.15f + 0.85f * c));
        }
        return std::clamp(sum * 0.32f, -1.0f, 1.0f);
    }
    case CephModel::Fm2: {
        const FmRatioDef& rd = kFmRatios[static_cast<std::size_t>(indexForByte(p.color, static_cast<int>(kFmRatios.size())))];
        const double mod = std::sin(phase * rd.ratio * kTwoPi);
        return static_cast<float>(std::sin(phase * kTwoPi + mod * static_cast<double>(t * t) * 5.0));
    }
    case CephModel::Pluck: {
        // Damped plucked-string visual: sharp harmonics decaying across the cycle.
        const double env = std::exp(-phase * (3.5 - 2.5 * static_cast<double>(t)));
        const double sig = std::sin(phase * kTwoPi * 2.0) + 0.5 * static_cast<double>(c) * std::sin(phase * kTwoPi * 5.0);
        return std::clamp(static_cast<float>(sig * env * 0.75), -1.0f, 1.0f);
    }
    case CephModel::Formant: {
        // Windowed formant burst preview showing harmonic emphasis.
        const double f1 = 2.0 + 4.0 * static_cast<double>(t);
        const double f2 = (5.0 + 7.0 * static_cast<double>(c));
        const double w = 0.5 - 0.5 * std::cos(phase * kTwoPi);
        return std::clamp(static_cast<float>(w * (0.65 * std::sin(phase * kTwoPi * f1) + 0.35 * std::sin(phase * kTwoPi * f2))),
                          -1.0f, 1.0f);
    }
    case CephModel::Ring: {
        const double modRatio = 0.5 + 7.5 * static_cast<double>(t);
        const float car = static_cast<float>(std::sin(phase * kTwoPi)) * (1.0f - c) + static_cast<float>(2.0 * phase - 1.0) * c;
        return car * static_cast<float>(std::sin(phase * modRatio * kTwoPi));
    }
    default: return 0.0f;
    }
}

} // namespace tracker::engine
