#pragma once

// Settings of the chip instruments (Pulse, Wave, Noise) and the envelope every
// instrument type shares (DESIGN.md §6, decision 0026). They live in the
// instrument's 48-byte parameter block, each type in its own region so that
// switching an instrument's type keeps every type's settings:
//
//   bytes  0-10  Sample (sample_params.hpp)
//   bytes 12-15  Pulse: volume, duty, sweep (signed), fine (signed)
//   bytes 16-19  Wave:  volume, wave (0-7 built in, 8-17h drawn waves 0-F), fine (signed), morph
//   bytes 20-22  Noise: volume, mode, fine (signed)
//   bytes 24-26  Sample again: reverse, normalise, slices (sample_params.hpp)
//   bytes 32-36  every type: attack, decay, sustain drop, release, crush
//   byte  37     every type: the instrument table, 00 = none, 01-80 = table 00-7F (decision 0042)
//   byte  38     every type: envelope repeat, 00 off, 01 on (decision 0046)
//
// The envelope bytes are stored so that all zeros means "no envelope": attack
// and decay 0 (instant), sustain FF (stored as FF - sustain), release 0 (the
// usual 5 ms de-click). Songs made before M3.1 therefore sound exactly as
// before.

#include "tracker/engine/model/song.hpp"

#include <array>
#include <cstdint>
#include <string_view>

namespace tracker::engine {

struct EnvelopeParams {
    std::uint8_t attack = 0;   // 00-FF: (v/FF)^2 x 10 s
    std::uint8_t decay = 0;    // 00-FF: (v/FF)^2 x 10 s, from full to the sustain level
    std::uint8_t sustain = 0xFF;
    std::uint8_t release = 0;  // 00 = 5 ms de-click; otherwise (v/FF)^2 x 10 s from the level reached (decision 0041)
    bool repeat = false;       // attack and decay cycle while the note is held (decision 0046)
    bool operator==(const EnvelopeParams&) const = default;
};

// Seconds for an envelope time byte.
constexpr double envelopeSeconds(std::uint8_t v) noexcept
{
    const double x = static_cast<double>(v) / 255.0;
    return x * x * 10.0;
}

enum class NoiseMode : std::uint8_t { Long = 0, Short, White, Pink, Brown, Metal, Crackle, Count }; // 3-6: decision 0072

inline constexpr int kWaveShapeCount = 8;   // built-in shapes 0-7
inline constexpr int kWaveDrawnFirst = 8;   // shapes 8 .. 8+15 play drawn waves 0-F (decision 0032)
inline constexpr int kWaveChoices = kWaveDrawnFirst + model::kWaveCount;
constexpr bool isDrawnWave(int shape) noexcept { return shape >= kWaveDrawnFirst && shape < kWaveChoices; }
inline constexpr std::array<std::string_view, kWaveShapeCount> kWaveShapeNames = {
    "SINE", "TRIANGLE", "SAW", "SQUARE", "PULSE 25", "PULSE 12", "ORGAN", "HOLLOW"};
inline constexpr std::array<std::string_view, 7> kNoiseModeNames = {"LONG", "SHORT", "WHITE", "PINK", "BROWN", "METAL", "CRACKLE"};

struct ChipParams {
    std::uint8_t volume = 0xC0;
    std::uint8_t shape = 0x80;  // Pulse: duty (80 = 50 %); Wave: shape 0-7; Noise: mode 0-2
    std::int8_t sweep = 0;      // Pulse only: semitones per second x 4 (signed)
    std::int8_t fineTune = 0;   // 1/128 semitone
    std::uint8_t crush = 0;     // 0 = clean; 1-F: fewer amplitude levels (deliberate lo-fi)
    std::uint8_t morph = 0;     // Wave only: 00 stays on frame 0; else sweeps frame 0 -> last in (v/FF)^2 x 10 s
    bool operator==(const ChipParams&) const = default;
};

namespace instrument_param {
inline constexpr int kPulse = 12; // volume, duty, sweep, fine
inline constexpr int kWave = 16;  // volume, shape, fine, morph
inline constexpr int kNoise = 20; // volume, mode, fine
inline constexpr int kAttack = 32;
inline constexpr int kDecay = 33;
inline constexpr int kSustainDrop = 34; // FF - sustain
inline constexpr int kRelease = 35;
inline constexpr int kCrush = 36;
inline constexpr int kTable = 37; // 00 = none, else table + 1
inline constexpr int kEnvRepeat = 38; // 00 = off, 01 = attack and decay repeat while held (decision 0046)
} // namespace instrument_param

// The table every note of `inst` starts (decision 0042), or -1 for none.
constexpr int instrumentTable(const model::Instrument& inst) noexcept
{
    const int v = inst.params[static_cast<std::size_t>(instrument_param::kTable)];
    return v >= 1 && v <= model::kTableCount ? v - 1 : -1;
}

bool isChip(model::InstrumentType t) noexcept;

EnvelopeParams readEnvelope(const model::Instrument& inst) noexcept;
void writeEnvelope(model::Instrument& inst, const EnvelopeParams& e) noexcept;

// The chip settings of `inst` as its type reads them (defaults for other types).
ChipParams readChipParams(const model::Instrument& inst) noexcept;
void writeChipParams(model::Instrument& inst, const ChipParams& p) noexcept;

// Byte offset of a chip setting for the instrument's type, or -1.
// field: 0 volume, 1 shape (duty / wave / mode), 2 sweep (Pulse), 3 fine, 4 morph (Wave).
int chipParamOffset(model::InstrumentType t, int field) noexcept;

// True if the type's region holds nothing yet (never used as that type).
bool chipRegionEmpty(const model::Instrument& inst, model::InstrumentType t) noexcept;

// A chip instrument of `type` with default settings.
model::Instrument makeChipInstrument(model::InstrumentType type, std::string_view name) noexcept;

} // namespace tracker::engine
