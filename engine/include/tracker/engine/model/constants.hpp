#pragma once

// Sizes and byte encodings of the song data (DESIGN.md §4, decision 0011).
// Every pool is fixed-size and addressed by a hex byte.

#include <array>
#include <cstddef>
#include <cstdint>

namespace tracker::engine::model {

// --- Pool sizes --------------------------------------------------------------
inline constexpr int kTrackCount = 8;
inline constexpr int kSongRows = 256;      // rows 00-FF
inline constexpr int kChainCount = 255;    // ids 00-FE (FF = empty)
inline constexpr int kPhraseCount = 255;   // ids 00-FE (FF = empty)
inline constexpr int kChainSteps = 16;
inline constexpr int kPhraseSteps = 16;
inline constexpr int kInstrumentCount = 128; // ids 00-7F
inline constexpr int kTableCount = 128;      // ids 00-7F
inline constexpr int kTableSteps = 16;
inline constexpr int kGrooveCount = 32;      // ids 00-1F
inline constexpr int kGrooveSteps = 16;
inline constexpr int kRackSlots = 8;         // effect slots 1-8 (slot 0 = channel strip)
inline constexpr int kRackParams = 16;       // parameters 0-F per slot
inline constexpr int kSampleSlots = 128;     // ids 00-7F
inline constexpr int kWaveCount = 16;        // drawn waves 0-F (decision 0032)
inline constexpr int kWaveFrames = 16;       // frames per drawn wave, to morph through
inline constexpr int kWaveLength = 64;       // points per frame, signed 8-bit

// --- Byte encodings ----------------------------------------------------------
// "Nothing here" for every id-like byte: song cells, chain steps, instrument
// column, FX address.
inline constexpr std::uint8_t kEmpty = 0xFF;

// Notes: 0-119 = C-0 .. B-9, plus two specials.
inline constexpr std::uint8_t kNoteCount = 120;
inline constexpr std::uint8_t kNoteOff = 0xFE;   // "OFF": release the voice
inline constexpr std::uint8_t kNoteEmpty = 0xFF; // "---"

// CMD column: id 0 = no command. The command ids are in commands.hpp (decision 0019).
inline constexpr std::uint8_t kCmdNone = 0x00;

// FX column address: high nibble = rack slot (0 = channel strip, 1-8 = effect
// slots, 9-B = send A, send B, master),
// low nibble = parameter 0-F. kEmpty = no FX on this step.
constexpr std::uint8_t fxAddress(int slot, int param) noexcept
{
    return static_cast<std::uint8_t>(((slot & 0x0F) << 4) | (param & 0x0F));
}
constexpr int fxSlot(std::uint8_t address) noexcept { return address >> 4; }
constexpr int fxParam(std::uint8_t address) noexcept { return address & 0x0F; }
constexpr bool fxAddressValid(std::uint8_t address) noexcept
{
    return address != kEmpty && fxSlot(address) <= 0x0B; // 0 strip, 1-8 effects, 9-B mixer (decision 0030)
}

// Channel strip (rack slot 0) parameters.
inline constexpr int kStripVolume = 0;
inline constexpr int kStripPan = 1;
inline constexpr int kStripSendA = 2;
inline constexpr int kStripSendB = 3;
inline constexpr int kStripWidth = 4;

// Step flags (PhraseStep::flags, TableStep::flags).
inline constexpr std::uint8_t kStepHasVolume = 0x01; // volume 00-FF is set; clear = blank "--"

// Groove: 0 ticks marks the end of a groove's steps.
inline constexpr std::uint8_t kDefaultTicksPerStep = 6; // 24 PPQN / 6 = 4 steps per beat

inline constexpr std::uint16_t kDefaultTempo = 128; // BPM
inline constexpr std::uint16_t kMinTempo = 20;
inline constexpr std::uint16_t kMaxTempo = 999;

// Fixed-length names, padded with '\0' (not necessarily terminated).
inline constexpr std::size_t kNameLength = 12;
inline constexpr std::size_t kProjectNameLength = 16;
inline constexpr int kSliceCount = 64; // a Sample instrument's SLICES, at most (decision 0056)
inline constexpr std::size_t kSampleFileLength = 64; // file name inside the project's samples/ folder

template <std::size_t N>
constexpr std::array<std::uint8_t, N> filled(std::uint8_t value) noexcept
{
    std::array<std::uint8_t, N> a{};
    for (auto& v : a) {
        v = value;
    }
    return a;
}

} // namespace tracker::engine::model
