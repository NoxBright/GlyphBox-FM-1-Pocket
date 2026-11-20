#pragma once

// Settings of the MIDI out instrument (M4.3, decision 0035). They live in the
// instrument's 48-byte block, in a region of their own so that switching type
// keeps every type's settings (see chip_params.hpp for the other regions):
//
//   byte 40  channel     0-F (MIDI channels 1-16)
//   byte 41  velocity    01-7F: the velocity of notes without a Volume value
//   byte 42  program     00 = none; 01-80 = program change 0-127, sent before a note when it differs
//   byte 43  bend range  00 = no pitch bend; 01-18 = the synth's bend range in semitones
//   byte 44  CC          the controller number the 0M command sets (00-7F)
//   byte 45  volume CC   00 = none; else the controller that follows level changes (fades, tremolo, ...)
//
// The pure functions below turn the engine's notes, volumes and pitch offsets
// into MIDI values; the engine sends them (engine.cpp).

#include "tracker/engine/model/song.hpp"

#include <algorithm>
#include <cstdint>

namespace tracker::engine {

namespace midi_param {
inline constexpr int kChannel = 40;
inline constexpr int kVelocity = 41;
inline constexpr int kProgram = 42;
inline constexpr int kBendRange = 43;
inline constexpr int kCc = 44;
inline constexpr int kVolumeCc = 45;
inline constexpr int kFirst = kChannel;
inline constexpr int kLast = kVolumeCc;
inline constexpr int kMaxBendRange = 24;
} // namespace midi_param

struct MidiParams {
    std::uint8_t channel = 0;     // 0-15
    std::uint8_t velocity = 0x64; // 1-127 (100)
    std::uint8_t program = 0;     // 0 = none, else program + 1
    std::uint8_t bendRange = 0;   // semitones, 0 = no bend
    std::uint8_t cc = 0x01;       // 0M sets this controller (01: mod wheel)
    std::uint8_t volumeCc = 0;    // 0 = none (07: volume, 0B: expression)
    bool operator==(const MidiParams&) const = default;
};

constexpr MidiParams readMidiParams(const model::Instrument& inst) noexcept
{
    namespace mp = midi_param;
    MidiParams p;
    p.channel = static_cast<std::uint8_t>(inst.params[mp::kChannel] & 0x0F);
    p.velocity = static_cast<std::uint8_t>(std::clamp<int>(inst.params[mp::kVelocity], 1, 0x7F));
    p.program = static_cast<std::uint8_t>(std::min<int>(inst.params[mp::kProgram], 0x80));
    p.bendRange = static_cast<std::uint8_t>(std::min<int>(inst.params[mp::kBendRange], mp::kMaxBendRange));
    p.cc = static_cast<std::uint8_t>(inst.params[mp::kCc] & 0x7F);
    p.volumeCc = static_cast<std::uint8_t>(inst.params[mp::kVolumeCc] & 0x7F);
    return p;
}

constexpr void writeMidiParams(model::Instrument& inst, const MidiParams& p) noexcept
{
    namespace mp = midi_param;
    inst.params[mp::kChannel] = p.channel;
    inst.params[mp::kVelocity] = p.velocity;
    inst.params[mp::kProgram] = p.program;
    inst.params[mp::kBendRange] = p.bendRange;
    inst.params[mp::kCc] = p.cc;
    inst.params[mp::kVolumeCc] = p.volumeCc;
}

// True if the MIDI region holds nothing yet (never used as a MIDI instrument).
constexpr bool midiRegionEmpty(const model::Instrument& inst) noexcept
{
    for (int b = midi_param::kFirst; b <= midi_param::kLast; ++b) {
        if (inst.params[static_cast<std::size_t>(b)] != 0) {
            return false;
        }
    }
    return true;
}

// Our note 0 is C-0; MIDI note 60 is C-4 (middle C, as most DAWs name it).
constexpr std::uint8_t midiNote(int note) noexcept { return static_cast<std::uint8_t>(std::clamp(note + 12, 0, 127)); }

// A step's Volume value (00-FF) as a velocity (1-127); without one, the instrument's.
constexpr std::uint8_t midiVelocity(bool hasVolume, std::uint8_t volume, const MidiParams& p) noexcept
{
    return hasVolume ? static_cast<std::uint8_t>(std::max(1, volume >> 1)) : p.velocity;
}

// A volume and level as a controller value 0-127 (FF and FF: 127).
constexpr std::uint8_t midiLevel(std::uint8_t volume, std::uint8_t level) noexcept
{
    return static_cast<std::uint8_t>((static_cast<int>(volume) * level / 0xFF) >> 1);
}

// The engine's pitch offset (1/16 semitones) as a MIDI note and a 14-bit bend.
//   No bend range: the offset rounds to whole semitones (an arpeggio plays new notes).
//   Within the bend range: the note stays, the bend carries the whole offset.
//   Beyond it: whole semitones move the note, the bend carries the rest.
struct MidiPitch {
    std::uint8_t note = 60;
    std::uint16_t bend = 0x2000; // centre
    bool operator==(const MidiPitch&) const = default;
};

constexpr MidiPitch midiPitch(int note, int pitch16, int bendRange) noexcept
{
    MidiPitch out;
    int semis = 0;
    double rest = 0.0; // semitones left for the bend
    if (bendRange > 0 && (pitch16 < 0 ? -pitch16 : pitch16) <= bendRange * 16) {
        rest = pitch16 / 16.0;
    } else {
        semis = pitch16 >= 0 ? (pitch16 + 8) / 16 : -((-pitch16 + 8) / 16);
        rest = (pitch16 - semis * 16) / 16.0;
    }
    out.note = midiNote(note + semis);
    if (bendRange > 0) {
        const double v = 8192.0 + rest / bendRange * 8192.0;
        out.bend = static_cast<std::uint16_t>(std::clamp(static_cast<int>(v + (v >= 0 ? 0.5 : -0.5)), 0, 16383));
    }
    return out;
}

} // namespace tracker::engine
