#pragma once

// The song: every piece of musical data, as plain fixed-size structs
// (DESIGN.md §4). No pointers, no heap, no constructors with side effects:
// a Song can be copied with memcpy, compared with ==, and mirrored to the
// audio thread (DESIGN.md §5.3). Default-constructed = an empty project.
//
// Layout is pinned by static_asserts at the bottom of this file. Changing a
// struct changes the file format (PLAN.md §5.2 item 5): bump the format
// version and keep a loader for the old one.

#include "tracker/engine/model/constants.hpp"

#include <array>
#include <cstdint>
#include <type_traits>

namespace tracker::engine::model {

// --- Song arrangement -----------------------------------------------------------

// One row of the Song screen: a chain id (or kEmpty) per track.
struct SongRow {
    std::array<std::uint8_t, kTrackCount> chain = filled<kTrackCount>(kEmpty);
    bool operator==(const SongRow&) const = default;
};

// --- Chain -----------------------------------------------------------------------

struct ChainStep {
    std::uint8_t phrase = kEmpty;  // phrase id 00-FE, or kEmpty
    std::int8_t transpose = 0;     // semitones, -128..127 (shown as hex 00-FF)
    bool operator==(const ChainStep&) const = default;
};

struct Chain {
    std::array<ChainStep, kChainSteps> steps{};
    bool operator==(const Chain&) const = default;
};

// --- Phrase (DESIGN.md §4.1: Note | Inst | Vol | FX | CMD) -------------------------

struct PhraseStep {
    std::uint8_t note = kNoteEmpty;    // 0-119, kNoteOff, kNoteEmpty
    std::uint8_t instrument = kEmpty;  // 00-7F, kEmpty = keep current
    std::uint8_t volume = 0;           // 00-FF, only meaningful with kStepHasVolume
    std::uint8_t flags = 0;            // kStepHasVolume
    std::uint8_t fxAddress = kEmpty;   // slot.param (see fxAddress()), kEmpty = none
    std::uint8_t fxValue = 0;
    std::uint8_t cmd = kCmdNone;       // command id, kCmdNone = none
    std::uint8_t cmdValue = 0;
    bool operator==(const PhraseStep&) const = default;
};

struct Phrase {
    std::array<PhraseStep, kPhraseSteps> steps{};
    bool operator==(const Phrase&) const = default;
};

// --- Table (runs once per tick) ----------------------------------------------------

struct TableStep {
    std::uint8_t volume = 0;          // only meaningful with kStepHasVolume
    std::uint8_t flags = 0;
    std::int8_t transpose = 0;        // semitones relative to the playing note
    std::uint8_t fxAddress = kEmpty;
    std::uint8_t fxValue = 0;
    std::uint8_t cmd = kCmdNone;
    std::uint8_t cmdValue = 0;
    std::uint8_t rate = 0;            // step 0 only: ticks per row - 1 (decision 0044); 0 in the other steps
    bool operator==(const TableStep&) const = default;
};

struct Table {
    std::array<TableStep, kTableSteps> steps{};
    bool operator==(const Table&) const = default;
};

inline constexpr int kMaxTableTicksPerRow = 16;

// How many ticks each row of `t` lasts: 1 (the default, every tick) to 16.
constexpr int tableTicksPerRow(const Table& t) noexcept
{
    const int r = t.steps[0].rate + 1;
    return r > kMaxTableTicksPerRow ? kMaxTableTicksPerRow : r;
}

// --- Groove ----------------------------------------------------------------------

// Ticks per step, played in order until the first 0, then looping.
// An all-zero groove is unused and plays as kDefaultTicksPerStep.
struct Groove {
    std::array<std::uint8_t, kGrooveSteps> ticks{};
    bool operator==(const Groove&) const = default;
};

// --- Instrument (DESIGN.md §6) ---------------------------------------------------

enum class InstrumentType : std::uint8_t {
    None = 0,
    Sample,
    Pulse,
    Wave,
    Noise,
    MidiOut,
    Ceph,
    Shark, // decision 0073: the supersaw, spun out of CEPH
};

// Every type uses the same 64-byte block (DESIGN.md §6: changing type never
// reallocates). The meaning of `params` depends on `type`; typed accessors
// arrive with each instrument (M1.4, M3.1, M4.3).
struct Instrument {
    InstrumentType type = InstrumentType::None;
    std::array<std::uint8_t, 3> reserved{};             // must stay 0
    std::array<char, kNameLength> name{};
    std::array<std::uint8_t, 48> params{};
    bool operator==(const Instrument&) const = default;
};

// --- Rack (DESIGN.md §4.2, §5.4) ------------------------------------------------

enum class EffectType : std::uint8_t {
    None = 0,
    Filter,
    Drive,
    BitCrush,
    Eq,
    Compressor,
    Chorus,
    Delay,
    Duck,      // decision 0064: ducks this track when another track sounds
    Tremolo,   // decision 0067: tempo-synced level or pan movement
    Gate,      // decision 0067: gate and transient shaper
    Resonator, // decision 0067: a comb tuned to a note
    Phaser,    // decision 0067: phaser or flanger
};

struct RackSlot {
    EffectType type = EffectType::None;          // unused for slot 0 (channel strip)
    std::array<std::uint8_t, 15> reserved{};     // must stay 0
    std::array<std::uint8_t, kRackParams> params{};
    bool operator==(const RackSlot&) const = default;
};

struct Rack {
    RackSlot strip = defaultStrip();             // slot 0
    std::array<RackSlot, kRackSlots> slots{};    // slots 1-8

    static constexpr RackSlot defaultStrip() noexcept
    {
        RackSlot s;
        s.params[kStripVolume] = 0xC0;
        s.params[kStripPan] = 0x80;  // centre
        s.params[kStripSendA] = 0x00;
        s.params[kStripSendB] = 0x00;
        s.params[kStripWidth] = 0xFF;
        return s;
    }
    bool operator==(const Rack&) const = default;
};

// --- Samples ---------------------------------------------------------------------

// A reference to a file in the project's samples/ folder. The audio data itself
// lives outside the song (DESIGN.md §5.3) and is loaded by name.
struct SampleSlot {
    std::array<char, kSampleFileLength> file{}; // empty = unused
    bool operator==(const SampleSlot&) const = default;
};

// --- Project settings ------------------------------------------------------------

struct ProjectSettings {
    std::array<char, kProjectNameLength> name{};
    std::uint16_t tempo = kDefaultTempo;
    std::int8_t transpose = 0;
    std::uint8_t reserved = 0;
    std::uint32_t randomSeed = 0x00C0FFEE; // seeds every random element (DESIGN.md §5.4)
    bool operator==(const ProjectSettings&) const = default;
};

// --- Mixer (M3.5, decision 0030) --------------------------------------------------
// The two send busses and the master, each with up to 16 parameters in a
// rack-slot shaped block (the type byte is unused). Reached from the FX column
// as slots 9 (send A), A (send B) and B (master).

inline constexpr int kBusA = 0;   // delay
inline constexpr int kBusB = 1;   // reverb
inline constexpr int kMaster = 2;
inline constexpr int kMixerSlots = 3;
inline constexpr int kFxSlotBusA = 9; // FX column slot digits for the mixer
inline constexpr int kFxSlotMaster = 0x0B;

struct Mixer {
    std::array<RackSlot, kMixerSlots> slots = defaults();

    static constexpr std::array<RackSlot, kMixerSlots> defaults() noexcept
    {
        std::array<RackSlot, kMixerSlots> m{};
        // Send A, delay: TIME, FEEDBACK, TONE, RETURN.
        m[kBusA].params[0] = 0xA0;
        m[kBusA].params[1] = 0x80;
        m[kBusA].params[2] = 0xC0;
        m[kBusA].params[3] = 0xC0;
        // Send B, reverb: SIZE, DAMP, PREDELAY, RETURN.
        m[kBusB].params[0] = 0xA0;
        m[kBusB].params[1] = 0x80;
        m[kBusB].params[2] = 0x20;
        m[kBusB].params[3] = 0xC0;
        // Master: LOW, MID, MID FREQ, HIGH (flat), DRIVE 0 dB, CEILING 0 dB, RELEASE, VOLUME full.
        m[kMaster].params[0] = 0x80;
        m[kMaster].params[1] = 0x80;
        m[kMaster].params[2] = 0x80;
        m[kMaster].params[3] = 0x80;
        m[kMaster].params[4] = 0x00;
        m[kMaster].params[5] = 0xFF;
        m[kMaster].params[6] = 0x80;
        m[kMaster].params[7] = 0xFF;
        return m;
    }
    bool operator==(const Mixer&) const = default;
};

// --- Drawn waves (M3.7, decision 0032) ---------------------------------------------
// Single-cycle waves for the Wave instrument, drawn on the Wave screen: up to
// 16 frames of 64 signed points each. A Wave instrument plays frame 0, or morphs
// through the frames in use. All zeros (the default) is a silent wave.

struct DrawnWave {
    std::uint8_t frameCount = 0; // frames in use, 1-16 (0 reads as 1)
    std::array<std::uint8_t, 15> reserved{};
    std::array<std::array<std::int8_t, kWaveLength>, kWaveFrames> frames{};

    int framesInUse() const noexcept { return frameCount < 1 ? 1 : frameCount > kWaveFrames ? kWaveFrames : frameCount; }
    bool operator==(const DrawnWave&) const = default;
};

// --- Slice starts (decision 0056) -----------------------------------------------------
// Where each slice of a Sample instrument begins, as 16-bit points into the sample (like
// START and END), little-endian. Slice k's start is entry k (entry 0 is unused: slice 0
// starts at START). 0000 means "where equal slices would put it", so a song without them
// plays exactly as before.

struct SliceStarts {
    std::array<std::uint8_t, 2 * kSliceCount> bytes{};

    std::uint16_t at(int k) const noexcept
    {
        const auto i = static_cast<std::size_t>(2 * k);
        return static_cast<std::uint16_t>(bytes[i] | (bytes[i + 1] << 8));
    }
    bool operator==(const SliceStarts&) const = default;
};

// --- Phrase settings (decision 0060) ---------------------------------------------------
// Per phrase: how many steps it plays, how its rows are grouped into beats on screen, and a
// command every note plays with when its step has none of its own. All zeros means 16 steps
// in 4s and no command, so a song without them plays exactly as before.

struct PhraseSettings {
    std::uint8_t length = 0;       // steps played, 1-16; 0 = 16
    std::uint8_t beat = 0;         // rows per beat line on screen, 1-16; 0 = 4
    std::uint8_t cmd = kCmdNone;   // the phrase's command for every note without one
    std::uint8_t cmdValue = 0;

    int steps() const noexcept { return length >= 1 && length <= kPhraseSteps ? length : kPhraseSteps; }
    int beatRows() const noexcept { return beat >= 1 && beat <= kPhraseSteps ? beat : 4; }
    // As a new phrase's: 16 steps in 4s and no command, whatever bytes say so.
    bool plain() const noexcept { return steps() == kPhraseSteps && beatRows() == 4 && cmd == kCmdNone; }
    bool operator==(const PhraseSettings&) const = default;
};

// --- Voice settings (decision 0072) ----------------------------------------------------
// Per instrument, for the synth types (PULSE, WAVE, NOISE, CEPH): a filter, an LFO, a pitch
// envelope and a pan, on the VOICE screen. All zeros is "nothing": the filter off (and, when
// turned on, wide open), no LFO, no pitch envelope, centre. So a song without them, or an
// instrument that never had them, sounds exactly as before.

enum class VoiceFilter : std::uint8_t { Off = 0, Low, High, Band, Count };
enum class LfoTarget : std::uint8_t { Off = 0, Pitch, Level, Cutoff, Pan, Timbre, Count }; // TIMBRE: CEPH only
enum class LfoShape : std::uint8_t { Sine = 0, Triangle, Square, Saw, Random, Count };

struct VoiceSettings {
    std::uint8_t filter = 0;      // VoiceFilter
    std::uint8_t cutoffDrop = 0;  // FF - CUTOFF: 0 is wide open (20 kHz), FF fully closed (20 Hz)
    std::uint8_t resonance = 0;
    std::int8_t filterEnv = 0;    // how far the volume envelope moves the cutoff, +- 6 octaves at +-127
    std::uint8_t lfoTarget = 0;   // LfoTarget
    std::uint8_t lfoRate = 0;     // free: 0.05-30 Hz; synced: one of the 12 note values
    std::uint8_t lfoDepth = 0;
    std::uint8_t lfoShape = 0;    // LfoShape
    std::uint8_t lfoSync = 0;     // 0 free (Hz), 1 a note value at the tempo
    std::int8_t pitchAmount = 0;  // semitones at the note's start, -48..+48
    std::uint8_t pitchTime = 0;   // how fast it falls back: 5 ms .. 2 s
    std::int8_t pan = 0;          // -127 left .. +127 right
    std::array<std::uint8_t, 4> reserved{}; // must stay 0

    std::uint8_t cutoff() const noexcept { return static_cast<std::uint8_t>(0xFF - cutoffDrop); }
    bool plain() const noexcept { return *this == VoiceSettings{}; }
    bool operator==(const VoiceSettings&) const = default;
};

// --- SHARK settings (decision 0073) ------------------------------------------------------
// A SHARK instrument's own settings, in their own pool so switching type keeps every type's
// settings (the instrument block has no room left). VOICES 00 means "never set": the
// Instrument screen writes the defaults when an instrument first becomes a SHARK.

struct SharkParams {
    std::uint8_t volume = 0;
    std::uint8_t voices = 0;     // saws, odd: 1, 3, 5, 7 or 9 (00: never set)
    std::uint8_t detune = 0;     // spread of the outer saws: (v/FF)^2 semitones each way
    std::uint8_t mix = 0;        // level of the saws around the centre one: 00 none .. FF equal
    std::uint8_t spread = 0;     // stereo width: 00 mono .. FF the outer saws hard left and right
    std::int8_t fineTune = 0;    // 1/128 semitone
    std::array<std::uint8_t, 2> reserved{}; // must stay 0
    bool operator==(const SharkParams&) const = default;
};

// --- The song --------------------------------------------------------------------

struct Song {
    ProjectSettings project{};
    std::array<SongRow, kSongRows> rows{};
    std::array<Chain, kChainCount> chains{};
    std::array<Phrase, kPhraseCount> phrases{};
    std::array<Instrument, kInstrumentCount> instruments{};
    std::array<Table, kTableCount> tables{};
    std::array<Groove, kGrooveCount> grooves = defaultGrooves();
    std::array<Rack, kTrackCount> racks{};
    std::array<SampleSlot, kSampleSlots> samples{};
    Mixer mixer{};
    std::array<DrawnWave, kWaveCount> waves{};
    std::array<SliceStarts, kInstrumentCount> slices{}; // decision 0056
    std::array<PhraseSettings, kPhraseCount> phraseSettings{}; // decision 0060
    std::array<VoiceSettings, kInstrumentCount> voices{};      // decision 0072
    std::array<SharkParams, kInstrumentCount> sharks{};        // decision 0073

    static constexpr std::array<Groove, kGrooveCount> defaultGrooves() noexcept
    {
        std::array<Groove, kGrooveCount> g{};
        g[0].ticks[0] = kDefaultTicksPerStep; // groove 00: 6 ticks per step
        return g;
    }
    bool operator==(const Song&) const = default;
};

// --- Layout pins -------------------------------------------------------------------
// Sizes are part of the file format and of the audio-thread mirror.

static_assert(sizeof(SongRow) == 8);
static_assert(sizeof(ChainStep) == 2 && sizeof(Chain) == 32);
static_assert(sizeof(PhraseStep) == 8 && sizeof(Phrase) == 128);
static_assert(sizeof(TableStep) == 8 && sizeof(Table) == 128);
static_assert(sizeof(Groove) == 16);
static_assert(sizeof(Instrument) == 64);
static_assert(sizeof(RackSlot) == 32 && sizeof(Rack) == 288);
static_assert(sizeof(SampleSlot) == 64);
static_assert(sizeof(ProjectSettings) == 24);
static_assert(sizeof(Mixer) == 96);
static_assert(sizeof(DrawnWave) == 16 + kWaveFrames * kWaveLength);
static_assert(sizeof(SliceStarts) == 2 * kSliceCount && alignof(SliceStarts) == 1);
static_assert(sizeof(PhraseSettings) == 4 && alignof(PhraseSettings) == 1);
static_assert(sizeof(VoiceSettings) == 16 && alignof(VoiceSettings) == 1);
static_assert(sizeof(SharkParams) == 8 && alignof(SharkParams) == 1);

// Byte-aligned except ProjectSettings (u16/u32), so no hidden padding anywhere:
static_assert(alignof(PhraseStep) == 1 && alignof(Chain) == 1 && alignof(Rack) == 1);
static_assert(sizeof(Song) == sizeof(ProjectSettings) + kSongRows * sizeof(SongRow) + kChainCount * sizeof(Chain) +
                                  kPhraseCount * sizeof(Phrase) + kInstrumentCount * sizeof(Instrument) +
                                  kTableCount * sizeof(Table) + kGrooveCount * sizeof(Groove) +
                                  kTrackCount * sizeof(Rack) + kSampleSlots * sizeof(SampleSlot) + sizeof(Mixer) +
                                  kWaveCount * sizeof(DrawnWave) + kInstrumentCount * sizeof(SliceStarts) +
                                  kPhraseCount * sizeof(PhraseSettings) + kInstrumentCount * sizeof(VoiceSettings) +
                                  kInstrumentCount * sizeof(SharkParams),
              "Song must have no padding between pools");

// DESIGN.md §5.3: the song is small plain data.
static_assert(sizeof(Song) < 1024 * 1024, "the song must stay under 1 MB");
static_assert(std::is_trivially_copyable_v<Song>, "the song must be copyable as plain bytes");
static_assert(std::is_standard_layout_v<Song>);

} // namespace tracker::engine::model
