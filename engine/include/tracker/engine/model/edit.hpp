#pragma once

// Edit ops (DESIGN.md §5.3, decision 0012).
//
// Every change to a Song is a byte patch: up to 8 bytes at a fixed offset
// inside the Song, carrying both the bytes before and after. One op is 24
// bytes of plain data, so it travels through the lock-free queue to the audio
// thread, which applies the identical patch to its mirror. Swapping before and
// after inverts it, which is all undo needs.
//
// Build ops with the typed helpers below (they compute offsets and capture the
// current bytes); never hand-craft offsets.

#include "tracker/engine/model/song.hpp"

#include <array>
#include <cstdint>
#include <span>
#include <string_view>
#include <type_traits>
#include <vector>

namespace tracker::engine::model {

struct EditOp {
    static constexpr std::size_t kMaxBytes = 8;

    std::uint32_t offset = 0; // byte offset inside Song
    std::uint8_t length = 0;  // 1..kMaxBytes
    std::array<std::uint8_t, kMaxBytes> after{};
    std::array<std::uint8_t, kMaxBytes> before{};

    bool operator==(const EditOp&) const = default;
};

static_assert(std::is_trivially_copyable_v<EditOp>);
static_assert(sizeof(EditOp) == 24);

// --- Core ----------------------------------------------------------------------

// True if the op addresses bytes inside a Song.
bool isValid(const EditOp& op) noexcept;

// Writes op.after into the song. Returns false (and changes nothing) for an
// invalid op. Real-time safe: no allocation.
bool apply(Song& song, const EditOp& op) noexcept;

// The op that undoes `op`.
EditOp invert(const EditOp& op) noexcept;

// Generic builder: an op that sets `bytes` (1..8) at `offset`, with `before`
// captured from `song`. Returns an op with length 0 if out of range.
EditOp makeEdit(const Song& song, std::uint32_t offset, std::span<const std::uint8_t> bytes) noexcept;

// Splits a longer write into consecutive ops of at most 8 bytes, skipping
// chunks that would not change anything.
std::vector<EditOp> makeEdits(const Song& song, std::uint32_t offset, std::span<const std::uint8_t> bytes);

// --- Typed builders ------------------------------------------------------------
// Each returns an op whose `before` is the song's current value.

EditOp setSongCell(const Song& s, int row, int track, std::uint8_t chain) noexcept;
EditOp setChainStep(const Song& s, int chain, int step, ChainStep value) noexcept;
EditOp setPhraseStep(const Song& s, int phrase, int step, PhraseStep value) noexcept;
EditOp setTableStep(const Song& s, int table, int step, TableStep value) noexcept;
EditOp setGrooveTicks(const Song& s, int groove, int step, std::uint8_t ticks) noexcept;
EditOp setInstrumentType(const Song& s, int instrument, InstrumentType type) noexcept;
EditOp setInstrumentParam(const Song& s, int instrument, int param, std::uint8_t value) noexcept;
EditOp setRackEffect(const Song& s, int track, int slot, EffectType type) noexcept; // slot 1-8
EditOp setRackParam(const Song& s, int track, int slot, int param, std::uint8_t value) noexcept; // slot 0-8
EditOp setTempo(const Song& s, std::uint16_t bpm) noexcept;
EditOp setMixerParam(const Song& s, int slot, int param, std::uint8_t value) noexcept; // slot kBusA, kBusB, kMaster
// Drawn waves (decision 0032).
EditOp setWavePoint(const Song& s, int wave, int frame, int point, std::int8_t value) noexcept;
EditOp setWaveFrameCount(const Song& s, int wave, int count) noexcept; // 1-16
std::vector<EditOp> setWaveFrame(const Song& s, int wave, int frame, std::span<const std::int8_t> points); // 64 points
EditOp setProjectTranspose(const Song& s, std::int8_t semitones) noexcept;
// Where slice `k` (1 to kSliceCount - 1) of an instrument starts: a 16-bit point, 0 = even.
EditOp setSliceStart(const Song& s, int instrument, int k, std::uint16_t point) noexcept;
// A phrase's settings (decision 0060): its length in steps (1-16), its beat (rows per beat
// line, 1-16), and the command every note without one plays with (kCmdNone: none).
EditOp setPhraseLength(const Song& s, int phrase, int steps) noexcept;
EditOp setPhraseBeat(const Song& s, int phrase, int rows) noexcept;
EditOp setPhraseCommand(const Song& s, int phrase, std::uint8_t cmd, std::uint8_t value) noexcept;
// All of a phrase's settings at once (a clone copies them with the steps).
EditOp setPhraseSettings(const Song& s, int phrase, const PhraseSettings& settings) noexcept;
// Decision 0072: one byte of an instrument's voice settings (offsetof(VoiceSettings, ...)).
EditOp setVoiceByte(const Song& s, int instrument, std::size_t field, std::uint8_t value) noexcept;
// Decision 0073: one byte of an instrument's SHARK settings (offsetof(SharkParams, ...)).
EditOp setSharkByte(const Song& s, int instrument, std::size_t field, std::uint8_t value) noexcept;

// Several bytes (1-8) of an instrument's parameter block at once, e.g. a
// 16-bit sample point. `param` is the first byte's index (0-47).
EditOp setInstrumentParams(const Song& s, int instrument, int param, std::span<const std::uint8_t> bytes) noexcept;

// A whole instrument (type, name and all parameters), as several ops.
std::vector<EditOp> setInstrument(const Song& s, int instrument, const Instrument& value);

std::vector<EditOp> setInstrumentName(const Song& s, int instrument, std::string_view name);
std::vector<EditOp> setProjectName(const Song& s, std::string_view name);
std::vector<EditOp> setSampleFile(const Song& s, int slot, std::string_view file);

// --- What an op touched ----------------------------------------------------------

enum class Pool : std::uint8_t { Project, Rows, Chains, Phrases, Instruments, Tables, Grooves, Racks, Samples, Mixer, Waves, Invalid };

struct EditTarget {
    Pool pool = Pool::Invalid;
    int index = -1; // row / chain / phrase / instrument / table / groove / track / sample slot
};

// Which pool entry an offset falls in (the first byte of an op decides).
EditTarget classify(std::uint32_t offset) noexcept;

} // namespace tracker::engine::model
