#pragma once

// The v1 command table (DESIGN.md §4.3, decisions 0005 and 0019).
//
// A CMD cell is stored as two bytes: a command id and a value. The id is the
// file's representation and never changes meaning once the table is frozen
// (end of M2); the 2-character code is how it is shown, Renoise style. Codes
// keep Renoise's meaning where Renoise has one.
//
// Lifetime of an effect:
//   step   - acts during the step it is on only (slides, fades, delay,
//            retrigger, cut, kill, chance, sample offset)
//   note   - keeps going until the next note on the track, or the same
//            command with value 00 (arpeggio, vibrato, tremolo)
//   track  - stays until changed or playback restarts (groove, tempo)
// A new note resets the pitch offset left by slides and the level left by fades.

#include <array>
#include <cstdint>
#include <string_view>

namespace tracker::engine::model {

enum CommandId : std::uint8_t {
    kCmdArpeggio = 0x01,  // 0A xy  cycle note, +x, +y semitones, one per tick
    kCmdSlideUp = 0x02,   // 0U xx  pitch up xx/16 semitone per tick
    kCmdSlideDown = 0x03, // 0D xx  pitch down xx/16 semitone per tick
    kCmdGlide = 0x04,     // 0G xx  glide to this step's note, xx/16 semitone per tick, no retrigger
    kCmdVibrato = 0x05,   // 0V xy  vibrato speed x, depth y
    kCmdFadeIn = 0x06,    // 0I xx  level up xx per tick (level 00-FF, FF = full)
    kCmdFadeOut = 0x07,   // 0O xx  level down xx per tick
    kCmdTremolo = 0x08,   // 0T xy  tremolo speed x, depth y
    kCmdCut = 0x09,       // 0C xy  level to x/F at tick y (x = 0: release the note)
    kCmdDelay = 0x0A,     // 0Q xx  play the step xx ticks late
    kCmdRetrigger = 0x0B, // 0R xy  replay the note every y ticks, level down x/16 each time
    kCmdChance = 0x0C,    // 0Y xx  play the note with chance xx/FF (FF = always)
    kCmdKill = 0x0D,      // 0X xx  release the note and stop its effects at tick xx
    kCmdOffset = 0x0E,    // 0S xx  start the sample xx/256 of the way into its region (80 = halfway)
    kCmdHop = 0x0F,       // ZB xx  after this step, next phrase from step x (xx & 0F)
    kCmdTempo = 0x10,     // ZT xx  playback tempo xx BPM (14-FF; the song's tempo is unchanged)
    kCmdGroove = 0x11,    // ZG xx  this track uses groove xx from the next step
    kCmdTable = 0x12,     // 0Z xx  run table xx on this track until the next note (decision 0020)
    kCmdMidiCc = 0x13,    // 0M xx  MIDI instruments: set the instrument's CC to xx (00-7F; decision 0035)
    kCmdProgram = 0x14,   // ZP xx  MIDI instruments: program xx (00-7F) for this track from here (decision 0047)
    kCmdBeatRepeat = 0x15, // 0B xy  repeat the track's sound from here: slice x (kRepeatSlices), heard y times (decision 0067)
};

// 0B's slice lengths by x (0 = 1/16, the usual): a note value, and its length in ticks (24 a beat).
inline constexpr int kRepeatSliceCount = 10;
inline constexpr std::array<std::string_view, kRepeatSliceCount> kRepeatSliceNames = {
    "1/16", "1/4", "1/8", "1/16", "1/32", "1/64", "1/4T", "1/8T", "1/16T", "1/32T"};
inline constexpr std::array<float, kRepeatSliceCount> kRepeatSliceTicks = {6.0f, 24.0f, 12.0f, 6.0f, 3.0f,
                                                                           1.5f, 16.0f, 8.0f,  4.0f, 2.0f};
// x past 9 is the last; y 0 or 1 is heard twice (the first time, then once again).
constexpr int repeatSlice(std::uint8_t value) noexcept { return (value >> 4) < kRepeatSliceCount ? (value >> 4) : kRepeatSliceCount - 1; }
constexpr int repeatTimes(std::uint8_t value) noexcept { return (value & 0x0F) < 2 ? 2 : (value & 0x0F); }

enum class CommandValue : std::uint8_t { Byte, TwoDigits }; // xx, or x and y

struct CommandInfo {
    std::uint8_t id;
    char code[3];          // 2 characters + terminator
    std::string_view name; // upper case, at most 12 characters
    CommandValue value;
};

// Sorted by code (the order A + Left/Right steps through).
inline constexpr std::array<CommandInfo, 21> kCommands = {{
    {kCmdArpeggio, "0A", "ARPEGGIO", CommandValue::TwoDigits},
    {kCmdBeatRepeat, "0B", "BEAT REPEAT", CommandValue::TwoDigits},
    {kCmdCut, "0C", "CUT", CommandValue::TwoDigits},
    {kCmdSlideDown, "0D", "SLIDE DOWN", CommandValue::Byte},
    {kCmdGlide, "0G", "GLIDE", CommandValue::Byte},
    {kCmdFadeIn, "0I", "FADE IN", CommandValue::Byte},
    {kCmdMidiCc, "0M", "MIDI CC", CommandValue::Byte},
    {kCmdFadeOut, "0O", "FADE OUT", CommandValue::Byte},
    {kCmdDelay, "0Q", "DELAY", CommandValue::Byte},
    {kCmdRetrigger, "0R", "RETRIGGER", CommandValue::TwoDigits},
    {kCmdOffset, "0S", "SAMPLE START", CommandValue::Byte},
    {kCmdTremolo, "0T", "TREMOLO", CommandValue::TwoDigits},
    {kCmdSlideUp, "0U", "SLIDE UP", CommandValue::Byte},
    {kCmdVibrato, "0V", "VIBRATO", CommandValue::TwoDigits},
    {kCmdKill, "0X", "KILL", CommandValue::Byte},
    {kCmdChance, "0Y", "CHANCE", CommandValue::Byte},
    {kCmdTable, "0Z", "TABLE", CommandValue::Byte},
    {kCmdHop, "ZB", "HOP", CommandValue::Byte},
    {kCmdGroove, "ZG", "GROOVE", CommandValue::Byte},
    {kCmdProgram, "ZP", "MIDI PROGRAM", CommandValue::Byte},
    {kCmdTempo, "ZT", "TEMPO", CommandValue::Byte},
}};

// The table entry for `id`, or null for an unknown id (shown as "??").
constexpr const CommandInfo* commandInfo(std::uint8_t id) noexcept
{
    for (const CommandInfo& c : kCommands) {
        if (c.id == id) {
            return &c;
        }
    }
    return nullptr;
}

// Index of `id` in kCommands, or -1.
constexpr int commandIndex(std::uint8_t id) noexcept
{
    for (std::size_t i = 0; i < kCommands.size(); ++i) {
        if (kCommands[i].id == id) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

} // namespace tracker::engine::model
