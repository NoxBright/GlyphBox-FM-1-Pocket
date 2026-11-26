#include "tracker/engine/rack/effect_info.hpp"

#include "tracker/engine/rack/drive.hpp"
#include "tracker/engine/rack/effects.hpp"

#include <cmath>

namespace tracker::engine {

namespace {

using model::EffectType;

constexpr ParamInfo P(std::string_view name, std::string_view unit, float min, float max, Curve curve,
                      std::uint8_t def) noexcept
{
    return ParamInfo{name, unit, min, max, curve, def, {}};
}

constexpr ParamInfo Steps(std::string_view name, std::array<std::string_view, 12> steps, int count,
                          std::uint8_t def) noexcept
{
    return ParamInfo{name, "", 0.0f, static_cast<float>(count - 1), Curve::Stepped, def, steps};
}

// A parameter whose 00 turns its part of the effect off: it reads OFF there.
constexpr ParamInfo Off(ParamInfo p) noexcept
{
    p.zeroText = "OFF";
    return p;
}

constexpr EffectInfo kNone{EffectType::None, "EMPTY", 0, {}};

constexpr EffectInfo kFilter{EffectType::Filter, "FILTER", 3, {{
    Steps("MODE", {"LOW", "HIGH", "BAND"}, 3, 0x00),
    P("CUTOFF", "HZ", 20.0f, 20000.0f, Curve::Exponential, 0xFF),
    P("RESONANCE", "%", 0.0f, 100.0f, Curve::Linear, 0x20),
}}};

constexpr EffectInfo kDrive{EffectType::Drive, "DRIVE", 4, {{
    P("GAIN", "DB", 0.0f, 36.0f, Curve::Decibels, 0x40),
    P("TONE", "HZ", 500.0f, 20000.0f, Curve::Exponential, 0xFF),
    P("MIX", "%", 0.0f, 100.0f, Curve::Linear, 0xFF),
    P("OUTPUT", "DB", -24.0f, 0.0f, Curve::Decibels, 0xC0),
}}};

constexpr EffectInfo kBitCrush{EffectType::BitCrush, "CRUSH", 3, {{
    P("BITS", "", 1.0f, 16.0f, Curve::Stepped, 0xFF),
    P("RATE", "HZ", 300.0f, 48000.0f, Curve::Exponential, 0xFF),
    P("MIX", "%", 0.0f, 100.0f, Curve::Linear, 0xFF),
}}};

constexpr EffectInfo kEq{EffectType::Eq, "EQ", 4, {{
    P("LOW", "DB", -15.0f, 15.0f, Curve::Centered, 0x80),
    P("MID", "DB", -15.0f, 15.0f, Curve::Centered, 0x80),
    P("MID FREQ", "HZ", 200.0f, 5000.0f, Curve::Exponential, 0x80),
    P("HIGH", "DB", -15.0f, 15.0f, Curve::Centered, 0x80),
}}};

constexpr EffectInfo kCompressor{EffectType::Compressor, "COMP", 5, {{
    P("THRESHOLD", "DB", -48.0f, 0.0f, Curve::Decibels, 0xC0),
    P("RATIO", ":1", 1.0f, 20.0f, Curve::Exponential, 0x60),
    P("ATTACK", "MS", 0.1f, 100.0f, Curve::Exponential, 0x80),
    P("RELEASE", "MS", 10.0f, 1000.0f, Curve::Exponential, 0x80),
    P("MAKEUP", "DB", 0.0f, 24.0f, Curve::Decibels, 0x00),
}}};

constexpr EffectInfo kChorus{EffectType::Chorus, "CHORUS", 4, {{
    P("RATE", "HZ", 0.05f, 5.0f, Curve::Exponential, 0x60),
    P("DEPTH", "%", 0.0f, 100.0f, Curve::Linear, 0x80),
    P("MIX", "%", 0.0f, 100.0f, Curve::Linear, 0x80),
    P("FEEDBACK", "%", 0.0f, 90.0f, Curve::Linear, 0x00),
}}};

// Ducking (decision 0064): SOURCE is the track whose sound pushes this one down.
constexpr EffectInfo kDuck{EffectType::Duck, "DUCK", 5, {{
    P("SOURCE", "", 1.0f, 8.0f, Curve::Stepped, 0x00),
    P("AMOUNT", "%", 0.0f, 100.0f, Curve::Linear, 0xC0),
    P("THRESHOLD", "DB", -48.0f, 0.0f, Curve::Decibels, 0xC0),
    P("ATTACK", "MS", 0.1f, 50.0f, Curve::Exponential, 0x40),
    P("RELEASE", "MS", 10.0f, 1000.0f, Curve::Exponential, 0x80),
}}};

// Decision 0067. TREMOLO's RATE is a note value at the playing tempo (kTremoloBeats).
constexpr EffectInfo kTremolo{EffectType::Tremolo, "TREM", 4, {{
    Steps("MODE", {"LEVEL", "PAN"}, 2, 0x00),
    Steps("RATE", {"1/1", "1/2", "1/4.", "1/4", "1/8.", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32", "1/64"}, 12, 0xAA),
    P("DEPTH", "%", 0.0f, 100.0f, Curve::Linear, 0x80),
    Steps("SHAPE", {"SINE", "TRI", "SQUARE", "SAW"}, 4, 0x00),
}}};

constexpr EffectInfo kGate{EffectType::Gate, "GATE", 4, {{
    Off(P("THRESHOLD", "DB", -72.0f, 0.0f, Curve::Decibels, 0x00)), // 00: the gate stays open
    P("ATTACK", "DB", -12.0f, 12.0f, Curve::Centered, 0x80),
    P("SUSTAIN", "DB", -12.0f, 12.0f, Curve::Centered, 0x80),
    P("RELEASE", "MS", 5.0f, 500.0f, Curve::Exponential, 0x80),
}}};

constexpr EffectInfo kResonator{EffectType::Resonator, "RESO", 5, {{
    ParamInfo{"NOTE", "", 0.0f, 119.0f, Curve::Note, 0x67, {}},
    Steps("FOLLOW", {"OFF", "ON"}, 2, 0x00),
    P("DECAY", "MS", 10.0f, 5000.0f, Curve::Exponential, 0x80),
    P("TONE", "HZ", 500.0f, 20000.0f, Curve::Exponential, 0xC0),
    P("MIX", "%", 0.0f, 100.0f, Curve::Linear, 0x80),
}}};

constexpr EffectInfo kPhaser{EffectType::Phaser, "PHASER", 5, {{
    Steps("MODE", {"PHASER", "FLANGER"}, 2, 0x00),
    P("RATE", "HZ", 0.05f, 10.0f, Curve::Exponential, 0x60),
    P("DEPTH", "%", 0.0f, 100.0f, Curve::Linear, 0xC0),
    P("FEEDBACK", "%", 0.0f, 90.0f, Curve::Linear, 0x60),
    P("MIX", "%", 0.0f, 100.0f, Curve::Linear, 0x80),
}}};

constexpr EffectInfo kDelay{EffectType::Delay, "DELAY", 4, {{
    P("TIME", "MS", 10.0f, 500.0f, Curve::Exponential, 0xA0),
    P("FEEDBACK", "%", 0.0f, 95.0f, Curve::Linear, 0x60),
    P("MIX", "%", 0.0f, 100.0f, Curve::Linear, 0x60),
    P("TONE", "HZ", 500.0f, 20000.0f, Curve::Exponential, 0xC0),
}}};

constexpr EffectInfo kStrip{EffectType::None, "STRIP", 5, {{
    P("VOLUME", "DB", 0.0f, 1.0f, Curve::Volume, 0xC0),
    P("PAN", "", -100.0f, 100.0f, Curve::Centered, 0x80),
    P("DELAY", "DB", 0.0f, 1.0f, Curve::Volume, 0x00),  // how much goes to the delay (decision 0061)
    P("REVERB", "DB", 0.0f, 1.0f, Curve::Volume, 0x00), // and to the reverb
    P("WIDTH", "%", 0.0f, 100.0f, Curve::Linear, 0xFF),
}}};

constexpr EffectInfo kBusADelay{EffectType::None, "DELAY", 4, {{
    P("TIME", "MS", 20.0f, 1000.0f, Curve::Exponential, 0xA0),
    P("FEEDBACK", "%", 0.0f, 95.0f, Curve::Linear, 0x80),
    P("TONE", "HZ", 500.0f, 20000.0f, Curve::Exponential, 0xC0),
    P("RETURN", "DB", 0.0f, 1.0f, Curve::Volume, 0xC0),
}}};

constexpr EffectInfo kBusBReverb{EffectType::None, "REVERB", 4, {{
    P("SIZE", "%", 0.0f, 100.0f, Curve::Linear, 0xA0),
    P("DAMP", "%", 0.0f, 100.0f, Curve::Linear, 0x80),
    P("PREDELAY", "MS", 0.0f, 100.0f, Curve::Linear, 0x20),
    P("RETURN", "DB", 0.0f, 1.0f, Curve::Volume, 0xC0),
}}};

constexpr EffectInfo kMasterInfo{EffectType::None, "MASTER", 8, {{
    P("LOW", "DB", -15.0f, 15.0f, Curve::Centered, 0x80),
    P("MID", "DB", -15.0f, 15.0f, Curve::Centered, 0x80),
    P("MID FREQ", "HZ", 200.0f, 5000.0f, Curve::Exponential, 0x80),
    P("HIGH", "DB", -15.0f, 15.0f, Curve::Centered, 0x80),
    P("DRIVE", "DB", 0.0f, 24.0f, Curve::Decibels, 0x00),
    P("CEILING", "DB", -12.0f, 0.0f, Curve::Decibels, 0xFF),
    P("RELEASE", "MS", 10.0f, 1000.0f, Curve::Exponential, 0x80),
    P("VOLUME", "DB", 0.0f, 1.0f, Curve::Volume, 0xFF),
}}};

} // namespace

const EffectInfo& mixerInfo(int slot) noexcept
{
    return slot == model::kBusA ? kBusADelay : slot == model::kBusB ? kBusBReverb : kMasterInfo;
}

const EffectInfo& effectInfo(EffectType type) noexcept
{
    switch (type) {
    case EffectType::Filter: return kFilter;
    case EffectType::Drive: return kDrive;
    case EffectType::BitCrush: return kBitCrush;
    case EffectType::Eq: return kEq;
    case EffectType::Compressor: return kCompressor;
    case EffectType::Chorus: return kChorus;
    case EffectType::Delay: return kDelay;
    case EffectType::Duck: return kDuck;
    case EffectType::Tremolo: return kTremolo;
    case EffectType::Gate: return kGate;
    case EffectType::Resonator: return kResonator;
    case EffectType::Phaser: return kPhaser;
    default: return kNone;
    }
}

const EffectInfo& stripInfo() noexcept { return kStrip; }

float decibelsToGain(float db) noexcept { return std::pow(10.0f, db / 20.0f); }

float paramValue(const ParamInfo& p, std::uint8_t v) noexcept
{
    const float x = static_cast<float>(v) / 255.0f;
    switch (p.curve) {
    case Curve::Exponential: return p.min * std::pow(p.max / p.min, x);
    case Curve::Stepped:
    case Curve::Note: return std::round(p.min + (p.max - p.min) * x);
    case Curve::Centered: return (static_cast<float>(v) - 128.0f) / 128.0f * p.max; // 80 = exactly 0
    case Curve::Volume: {
        const float g = x * x; // the (v/FF)^2 volume curve
        return g <= 0.0f ? -120.0f : 20.0f * std::log10(g);
    }
    case Curve::Linear:
    case Curve::Decibels:
    default: return p.min + (p.max - p.min) * x;
    }
}

model::RackSlot defaultSlot(EffectType type) noexcept
{
    model::RackSlot s;
    s.type = type;
    const EffectInfo& info = effectInfo(type);
    for (int i = 0; i < info.paramCount; ++i) {
        s.params[static_cast<std::size_t>(i)] = info.params[static_cast<std::size_t>(i)].defaultValue;
    }
    return s;
}

std::unique_ptr<Effect> createEffect(EffectType type)
{
    switch (type) {
    case EffectType::Filter: return std::make_unique<Filter>();
    case EffectType::Drive: return std::make_unique<Drive>();
    case EffectType::BitCrush: return std::make_unique<BitCrush>();
    case EffectType::Eq: return std::make_unique<Eq>();
    case EffectType::Compressor: return std::make_unique<Compressor>();
    case EffectType::Chorus: return std::make_unique<Chorus>();
    case EffectType::Delay: return std::make_unique<Delay>();
    case EffectType::Duck: return std::make_unique<Duck>();
    case EffectType::Tremolo: return std::make_unique<Tremolo>();
    case EffectType::Gate: return std::make_unique<Gate>();
    case EffectType::Resonator: return std::make_unique<Resonator>();
    case EffectType::Phaser: return std::make_unique<Phaser>();
    default: return nullptr;
    }
}

} // namespace tracker::engine
