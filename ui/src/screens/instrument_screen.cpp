#include "tracker/ui/screens/instrument_screen.hpp"

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/note.hpp"
#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/synth/ceph_params.hpp"
#include "tracker/engine/synth/ceph_voice.hpp"
#include "tracker/engine/synth/shark_params.hpp"
#include "tracker/engine/synth/shark_voice.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/chip_voice.hpp"
#include "tracker/engine/synth/midi_params.hpp"
#include "tracker/engine/synth/wave_tables.hpp"
#include "tracker/ui/layout.hpp"
#include "tracker/ui/screens/screen_util.hpp"
#include "tracker/ui/text.hpp"
#include "tracker/ui/widgets.hpp"

#include <algorithm>
#include <cstddef>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace tracker::ui {

namespace {

using namespace layout;
using namespace engine::model;
using namespace screen_util;
using engine::ChipParams;
using engine::EnvelopeParams;
using engine::LoopMode;
using engine::Resampler;
using engine::SampleParams;
using F = InstrumentScreen::Field;

constexpr int kDecodeRow = kRows - 1;
constexpr int kLabelCol = 0;
constexpr int kValueCol = 8;
constexpr int kEnvLabelCol = 26;
constexpr int kEnvValueCol = 30;
constexpr int kBarCells = 12;
constexpr int kWaveTopRow = 15;
constexpr int kWaveRows = 8;

// Screen row of each field (the Sample layout; chips/CEPH move VOLUME up a row).
constexpr int kFieldRow[InstrumentScreen::FieldCount] = {2, 5, 6, 7, 8, 10, 11, 12, 13, 6, 7, 10, 5, 6, 7, 8, 14, 7,
                                                         5, 6, 7, 8, 10, 11, 10, 9, 3,
                                                         6, 7, 8, 9, 10,
                                                         6, 7, 8, 9};
constexpr std::string_view kFieldLabel[InstrumentScreen::FieldCount] = {
    "TYPE",  "SAMPLE", "VOLUME", "ROOT", "FINE",  "START", "END", "LOOP",
    "LOOP ST", "SHAPE", "SWEEP", "CRUSH", "ATT", "DEC", "SUS", "REL", "INTERP", "MORPH",
    "CHANNEL", "VEL", "PROGRAM", "BEND", "CC", "VOL CC", "TBL", "RPT", "NAME",
    "MODEL", "TIMBRE", "COLOR", "MOD", "MOD DEC",
    "VOICES", "DETUNE", "MIX", "SPREAD"};

constexpr int kNoneFields[] = {F::Type, F::Name};
constexpr int kSampleFields[] = {F::Type,      F::Name, F::Sample, F::Volume, F::Root,    F::Fine,    F::Start,   F::End,    F::Loop,
                                 F::LoopStart, F::Interp, F::Attack, F::Decay,   F::Sustain, F::Release, F::Repeat, F::Table};
constexpr int kPulseFields[] = {F::Type,   F::Name, F::Volume, F::Shape,   F::Sweep,   F::Fine,   F::Crush,
                                F::Attack, F::Decay,  F::Sustain, F::Release, F::Repeat, F::Table};
constexpr int kWaveFields[] = {F::Type,   F::Name, F::Volume, F::Shape,   F::Morph,   F::Fine,   F::Crush,
                               F::Attack, F::Decay,  F::Sustain, F::Release, F::Repeat, F::Table};
constexpr int kNoiseFields[] = {F::Type,   F::Name, F::Volume, F::Shape,   F::Fine,   F::Crush,
                                F::Attack, F::Decay,  F::Sustain, F::Release, F::Repeat, F::Table};

constexpr int kMidiFields[] = {F::Type, F::Name, F::Channel, F::Velocity, F::Program, F::Bend, F::Cc, F::VolumeCc, F::Table};

constexpr int kCephFields[] = {F::Type,   F::Name,   F::Volume,   F::CephModel, F::Timbre, F::Color,   F::Mod,   F::ModDecay,
                               F::Fine,   F::Crush,  F::Attack,   F::Decay,     F::Sustain, F::Release, F::Repeat, F::Table};

constexpr int kSharkFields[] = {F::Type,        F::Name,   F::Volume, F::SharkVoices, F::SharkDetune, F::SharkMix,
                                F::SharkSpread, F::Fine,   F::Crush,  F::Attack,      F::Decay,       F::Sustain,
                                F::Release,     F::Repeat, F::Table};

constexpr std::array<InstrumentType, 8> kTypeOrder = {InstrumentType::MidiOut, InstrumentType::None,
                                                      InstrumentType::Sample,  InstrumentType::Wave,
                                                      InstrumentType::Ceph,    InstrumentType::Shark,
                                                      InstrumentType::Pulse,   InstrumentType::Noise};

bool isSharkField(int f) noexcept { return f >= F::SharkVoices && f <= F::SharkSpread; }

bool isMidiField(int f) noexcept { return f >= F::Channel && f <= F::VolumeCc; }

// A MIDI setting's byte, its range, and its default.
struct MidiField {
    int offset;
    int lo;
    int hi;
};
MidiField midiField(int f) noexcept
{
    namespace mp = engine::midi_param;
    switch (f) {
    case F::Channel: return {mp::kChannel, 0, 0x0F};
    case F::Velocity: return {mp::kVelocity, 1, 0x7F};
    case F::Program: return {mp::kProgram, 0, 0x80};
    case F::Bend: return {mp::kBendRange, 0, mp::kMaxBendRange};
    case F::Cc: return {mp::kCc, 0, 0x7F};
    default: return {mp::kVolumeCc, 0, 0x7F};
    }
}
std::uint8_t midiDefault(int f) noexcept
{
    const engine::MidiParams d;
    switch (f) {
    case F::Channel: return d.channel;
    case F::Velocity: return d.velocity;
    case F::Program: return d.program;
    case F::Bend: return d.bendRange;
    case F::Cc: return d.cc;
    default: return d.volumeCc;
    }
}

bool isEnvelope(int f) noexcept { return f >= F::Attack && f <= F::Release; }
// The right-hand column: the envelope and the instrument table.
bool isRight(int f) noexcept { return isEnvelope(f) || f == F::Table || f == F::Repeat; }

int rowOf(int f, InstrumentType t) noexcept
{
    if ((engine::isChip(t) || t == InstrumentType::Ceph || t == InstrumentType::Shark) && f == F::Volume) {
        return 5;
    }
    if (t == InstrumentType::Shark) { // VOLUME, VOICES, DETUNE, MIX, SPREAD, then FINE and CRUSH
        if (f == F::Fine) {
            return 10;
        }
        if (f == F::Crush) {
            return 11;
        }
    }
    if (t == InstrumentType::Ceph) {
        if (f == F::Fine) {
            return 11;
        }
        if (f == F::Crush) {
            return 12;
        }
    }
    return kFieldRow[f];
}

int valueColOf(int f) noexcept { return isRight(f) ? kEnvValueCol : kValueCol; }

std::string_view typeName(InstrumentType t) noexcept
{
    switch (t) {
    case InstrumentType::Sample: return "SAMPLE";
    case InstrumentType::Pulse: return "PULSE";
    case InstrumentType::Wave: return "WAVE";
    case InstrumentType::Noise: return "NOISE";
    case InstrumentType::MidiOut: return "MIDI";
    case InstrumentType::Ceph: return "CEPH";
    case InstrumentType::Shark: return "SHARK";
    default: return "NONE";
    }
}

std::string_view shapeLabel(InstrumentType t) noexcept
{
    return t == InstrumentType::Pulse ? "DUTY" : t == InstrumentType::Wave ? "WAVE" : "MODE";
}

std::string_view shapeName(InstrumentType t, std::uint8_t shape, char (&buf)[8]) noexcept
{
    if (t == InstrumentType::Wave) {
        if (engine::isDrawnWave(shape)) {
            std::snprintf(buf, sizeof(buf), "DRAWN %X", static_cast<unsigned>(shape - engine::kWaveDrawnFirst));
            return {buf, 7};
        }
        return engine::kWaveShapeNames[std::min<std::size_t>(shape, engine::kWaveShapeNames.size() - 1)];
    }
    if (t == InstrumentType::Noise) {
        return engine::kNoiseModeNames[std::min<std::size_t>(shape, engine::kNoiseModeNames.size() - 1)];
    }
    std::snprintf(buf, sizeof(buf), "%02X", static_cast<unsigned>(shape));
    return {buf, 2};
}

const Instrument& current(const ScreenContext& ctx, int id) noexcept
{
    return ctx.doc.song().instruments[static_cast<std::size_t>(id)];
}

bool isSample(const Instrument& inst) noexcept { return inst.type == InstrumentType::Sample; }

void write16(ScreenContext& ctx, int instrument, int param, std::uint16_t v)
{
    const std::uint8_t bytes[2] = {static_cast<std::uint8_t>(v & 0xFF), static_cast<std::uint8_t>(v >> 8)};
    ctx.doc.edit(setInstrumentParams(ctx.doc.song(), instrument, param, bytes));
}

void write8(ScreenContext& ctx, int instrument, int param, std::uint8_t v)
{
    ctx.doc.edit(setInstrumentParam(ctx.doc.song(), instrument, param, v));
}

void writeShark(ScreenContext& ctx, int instrument, std::size_t field, std::uint8_t v)
{
    ctx.doc.edit(setSharkByte(ctx.doc.song(), instrument, field, v));
}

void writeSharkAll(ScreenContext& ctx, int instrument, const engine::model::SharkParams& p)
{
    using SP = engine::model::SharkParams;
    writeShark(ctx, instrument, offsetof(SP, volume), p.volume);
    writeShark(ctx, instrument, offsetof(SP, voices), p.voices);
    writeShark(ctx, instrument, offsetof(SP, detune), p.detune);
    writeShark(ctx, instrument, offsetof(SP, mix), p.mix);
    writeShark(ctx, instrument, offsetof(SP, spread), p.spread);
    writeShark(ctx, instrument, offsetof(SP, fineTune), static_cast<std::uint8_t>(p.fineTune));
}

std::string_view hex4(std::uint16_t v, char (&buf)[5]) noexcept
{
    std::snprintf(buf, sizeof(buf), "%04X", static_cast<unsigned>(v));
    return {buf, 4};
}

} // namespace

std::span<const int> InstrumentScreen::fieldsFor(InstrumentType type) noexcept
{
    switch (type) {
    case InstrumentType::Sample: return kSampleFields;
    case InstrumentType::Pulse: return kPulseFields;
    case InstrumentType::Wave: return kWaveFields;
    case InstrumentType::Noise: return kNoiseFields;
    case InstrumentType::MidiOut: return kMidiFields;
    case InstrumentType::Ceph: return kCephFields;
    case InstrumentType::Shark: return kSharkFields;
    default: return kNoneFields;
    }
}

int InstrumentScreen::fieldOn(int field, InstrumentType type) noexcept
{
    const std::span<const int> fields = fieldsFor(type);
    return std::find(fields.begin(), fields.end(), field) != fields.end() ? field : Type;
}

void InstrumentScreen::open(int instrument, int track) noexcept
{
    instrument_ = std::clamp(instrument, 0, kInstrumentCount - 1);
    track_ = std::clamp(track, 0, kTrackCount - 1);
}

// NONE -> SAMPLE -> PULSE -> WAVE -> NOISE -> MIDI. Each type keeps its own bytes; a
// type used for the first time starts from its defaults.
void InstrumentScreen::changeType(ScreenContext& ctx, int delta)
{
    const Instrument& inst = current(ctx, instrument_);
    const auto at = std::find(kTypeOrder.begin(), kTypeOrder.end(), inst.type);
    const int index = at == kTypeOrder.end() ? 0 : static_cast<int>(at - kTypeOrder.begin());
    const int next = std::clamp(index + delta, 0, static_cast<int>(kTypeOrder.size()) - 1);
    if (next == index) {
        return;
    }
    Instrument made = inst;
    made.type = kTypeOrder[static_cast<std::size_t>(next)];
    if (made.type == InstrumentType::Sample) {
        bool empty = true;
        for (int b = 0; b <= engine::sample_param::kResampler; ++b) {
            empty = empty && made.params[static_cast<std::size_t>(b)] == 0;
        }
        if (empty) {
            engine::writeSampleParams(made, SampleParams{});
        }
    } else if (engine::isChip(made.type) && engine::chipRegionEmpty(made, made.type)) {
        ChipParams d;
        d.shape = made.type == InstrumentType::Pulse ? std::uint8_t{0x80} : std::uint8_t{0};
        d.crush = engine::readChipParams(made).crush;
        engine::writeChipParams(made, d);
    } else if (made.type == InstrumentType::MidiOut && engine::midiRegionEmpty(made)) {
        engine::writeMidiParams(made, engine::MidiParams{});
    } else if (made.type == InstrumentType::Ceph && engine::cephRegionEmpty(made)) {
        engine::CephParams d;
        d.crush = engine::readCephParams(made).crush;
        engine::writeCephParams(made, d);
    }
    ctx.doc.edit(setInstrument(ctx.doc.song(), instrument_, made));
    if (made.type == InstrumentType::Shark && ctx.doc.song().sharks[static_cast<std::size_t>(instrument_)].voices == 0) {
        // Its settings have their own pool (decision 0073): a first SHARK starts from the defaults.
        writeSharkAll(ctx, instrument_, engine::sharkDefaults());
    }
}

void InstrumentScreen::change(ScreenContext& ctx, int small, int big, bool isBig)
{
    const Instrument& inst = current(ctx, instrument_);
    const int step = isBig ? big : small;
    namespace sp = engine::sample_param;
    namespace ip = engine::instrument_param;

    if (field_ == Type) {
        changeType(ctx, step > 0 ? 1 : -1);
        return;
    }
    if (field_ == F::Table) {
        // Stored as table + 1 (00 = none): one below table 00 is none.
        const int now = inst.params[static_cast<std::size_t>(ip::kTable)];
        write8(ctx, instrument_, ip::kTable, static_cast<std::uint8_t>(std::clamp(now + step, 0, kTableCount)));
        return;
    }
    if (field_ == F::Repeat) {
        write8(ctx, instrument_, ip::kEnvRepeat, step > 0 ? std::uint8_t{1} : std::uint8_t{0});
        return;
    }
    if (isMidiField(field_)) {
        const MidiField m = midiField(field_);
        const int now = inst.params[static_cast<std::size_t>(m.offset)];
        write8(ctx, instrument_, m.offset, static_cast<std::uint8_t>(std::clamp(now + step, m.lo, m.hi)));
        return;
    }
    if (isEnvelope(field_)) {
        const int offset = field_ == Attack ? ip::kAttack : field_ == Decay ? ip::kDecay : field_ == Sustain ? ip::kSustainDrop : ip::kRelease;
        // Sustain is stored as FF - sustain: a step up in sustain is a step down in the byte.
        const int now = inst.params[static_cast<std::size_t>(offset)];
        const int v = field_ == Sustain ? now - step : now + step;
        write8(ctx, instrument_, offset, static_cast<std::uint8_t>(std::clamp(v, 0, 0xFF)));
        return;
    }
    if (engine::isChip(inst.type)) {
        const ChipParams p = engine::readChipParams(inst);
        auto put = [&](int fieldIndex, int v) {
            const int o = engine::chipParamOffset(inst.type, fieldIndex);
            if (o >= 0) {
                write8(ctx, instrument_, o, static_cast<std::uint8_t>(v));
            }
        };
        switch (field_) {
        case Volume: put(0, std::clamp(p.volume + step, 0, 0xFF)); break;
        case Shape:
            if (inst.type == InstrumentType::Pulse) {
                put(1, std::clamp(p.shape + step, 1, 0xFF));
            } else {
                const int count = inst.type == InstrumentType::Wave ? engine::kWaveChoices : static_cast<int>(engine::NoiseMode::Count);
                put(1, std::clamp(p.shape + (step > 0 ? 1 : -1), 0, count - 1));
            }
            break;
        case Sweep: put(2, static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(p.sweep + step, -128, 127)))); break;
        case Fine: put(3, static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(p.fineTune + step, -128, 127)))); break;
        case Crush: write8(ctx, instrument_, ip::kCrush, static_cast<std::uint8_t>(std::clamp(p.crush + (step > 0 ? 1 : -1), 0, 15))); break;
        case F::Morph: put(4, std::clamp(p.morph + step, 0, 0xFF)); break;
        default: break;
        }
        return;
    }
    if (inst.type == InstrumentType::Shark) {
        using SP = engine::model::SharkParams;
        const SP& p = ctx.doc.song().sharks[static_cast<std::size_t>(instrument_)];
        auto byte = [&](std::size_t field, int v) { writeShark(ctx, instrument_, field, static_cast<std::uint8_t>(std::clamp(v, 0, 0xFF))); };
        switch (field_) {
        case Volume: byte(offsetof(SP, volume), p.volume + step); break;
        case F::SharkVoices: // odd counts: 1, 3, 5, 7, 9
            byte(offsetof(SP, voices), std::clamp(engine::sharkVoices(p) + (step > 0 ? 2 : -2), 1, engine::kSharkMaxVoices));
            break;
        case F::SharkDetune: byte(offsetof(SP, detune), p.detune + step); break;
        case F::SharkMix: byte(offsetof(SP, mix), p.mix + step); break;
        case F::SharkSpread: byte(offsetof(SP, spread), p.spread + step); break;
        case Fine:
            writeShark(ctx, instrument_, offsetof(SP, fineTune),
                       static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(p.fineTune + step, -128, 127))));
            break;
        case Crush:
            write8(ctx, instrument_, ip::kCrush,
                   static_cast<std::uint8_t>(std::clamp(inst.params[ip::kCrush] + (step > 0 ? 1 : -1), 0, 15)));
            break;
        default: break;
        }
        return;
    }
    if (inst.type == InstrumentType::Ceph) {
        namespace cp = engine::ceph_param;
        const engine::CephParams p = engine::readCephParams(inst);
        switch (field_) {
        case Volume: write8(ctx, instrument_, cp::kVolume, static_cast<std::uint8_t>(std::clamp(p.volume + step, 0, 0xFF))); break;
        case F::CephModel:
            // Over the retired 03 (SUPER, now the SHARK instrument: decision 0073).
            write8(ctx, instrument_, cp::kModel, static_cast<std::uint8_t>(engine::cephNextModel(static_cast<int>(p.model), step > 0 ? 1 : -1)));
            break;
        case F::Timbre: write8(ctx, instrument_, cp::kTimbre, static_cast<std::uint8_t>(std::clamp(p.timbre + step, 0, 0xFF))); break;
        case F::Color: write8(ctx, instrument_, cp::kColor, static_cast<std::uint8_t>(std::clamp(p.color + step, 0, 0xFF))); break;
        case F::Mod:
            write8(ctx, instrument_, cp::kMod,
                   static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(p.mod + step, -128, 127))));
            break;
        case F::ModDecay: write8(ctx, instrument_, cp::kModDecay, static_cast<std::uint8_t>(std::clamp(p.modDecay + step, 0, 0xFF))); break;
        case Fine:
            write8(ctx, instrument_, cp::kFine,
                   static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(p.fineTune + step, -128, 127))));
            break;
        case Crush: write8(ctx, instrument_, ip::kCrush, static_cast<std::uint8_t>(std::clamp(p.crush + (step > 0 ? 1 : -1), 0, 15))); break;
        default: break;
        }
        return;
    }
    if (!isSample(inst)) {
        return;
    }
    const SampleParams p = engine::readSampleParams(inst);
    switch (field_) {
    case Sample: write8(ctx, instrument_, sp::kSlot, static_cast<std::uint8_t>(std::clamp(p.sampleSlot + step, 0, kSampleSlots - 1))); break;
    case Volume: write8(ctx, instrument_, sp::kVolume, static_cast<std::uint8_t>(std::clamp(p.volume + step, 0, 0xFF))); break;
    case Root: write8(ctx, instrument_, sp::kRootNote, static_cast<std::uint8_t>(std::clamp(p.rootNote + step, 0, kNoteCount - 1))); break;
    case Fine:
        write8(ctx, instrument_, sp::kFineTune,
               static_cast<std::uint8_t>(static_cast<std::int8_t>(std::clamp(p.fineTune + step, -128, 127))));
        break;
    case Start: write16(ctx, instrument_, sp::kStart, static_cast<std::uint16_t>(std::clamp(p.start + step, 0, 0xFFFF))); break;
    case End: write16(ctx, instrument_, sp::kEnd, static_cast<std::uint16_t>(std::clamp(p.end + step, 0, 0xFFFF))); break;
    case Loop:
        write8(ctx, instrument_, sp::kLoopMode, static_cast<std::uint8_t>(p.loop == LoopMode::Off ? LoopMode::Forward : LoopMode::Off));
        break;
    case LoopStart:
        write16(ctx, instrument_, sp::kLoopStart, static_cast<std::uint16_t>(std::clamp(p.loopStart + step, 0, 0xFFFF)));
        break;
    case F::Interp:
        write8(ctx, instrument_, sp::kResampler,
               static_cast<std::uint8_t>(p.resampler == Resampler::Cubic ? Resampler::Sinc : Resampler::Cubic));
        break;
    default: break;
    }
}

void InstrumentScreen::reset(ScreenContext& ctx)
{
    const Instrument& inst = current(ctx, instrument_);
    namespace sp = engine::sample_param;
    namespace ip = engine::instrument_param;
    if (isEnvelope(field_)) {
        const int offset = field_ == Attack ? ip::kAttack : field_ == Decay ? ip::kDecay : field_ == Sustain ? ip::kSustainDrop : ip::kRelease;
        write8(ctx, instrument_, offset, 0); // the default: no envelope
        return;
    }
    if (field_ == F::Table) {
        write8(ctx, instrument_, ip::kTable, 0); // none
        return;
    }
    if (field_ == F::Repeat) {
        write8(ctx, instrument_, ip::kEnvRepeat, 0); // off
        return;
    }
    if (isMidiField(field_)) {
        write8(ctx, instrument_, midiField(field_).offset, midiDefault(field_));
        return;
    }
    if (engine::isChip(inst.type)) {
        const ChipParams d;
        auto put = [&](int fieldIndex, std::uint8_t v) {
            const int o = engine::chipParamOffset(inst.type, fieldIndex);
            if (o >= 0) {
                write8(ctx, instrument_, o, v);
            }
        };
        switch (field_) {
        case Volume: put(0, d.volume); break;
        case Shape: put(1, inst.type == InstrumentType::Pulse ? std::uint8_t{0x80} : std::uint8_t{0}); break;
        case Sweep: put(2, 0); break;
        case Fine: put(3, 0); break;
        case Crush: write8(ctx, instrument_, ip::kCrush, 0); break;
        case F::Morph: put(4, 0); break;
        default: break;
        }
        return;
    }
    if (inst.type == InstrumentType::Shark) {
        using SP = engine::model::SharkParams;
        constexpr SP d = engine::sharkDefaults();
        switch (field_) {
        case Volume: writeShark(ctx, instrument_, offsetof(SP, volume), d.volume); break;
        case F::SharkVoices: writeShark(ctx, instrument_, offsetof(SP, voices), d.voices); break;
        case F::SharkDetune: writeShark(ctx, instrument_, offsetof(SP, detune), d.detune); break;
        case F::SharkMix: writeShark(ctx, instrument_, offsetof(SP, mix), d.mix); break;
        case F::SharkSpread: writeShark(ctx, instrument_, offsetof(SP, spread), d.spread); break;
        case Fine: writeShark(ctx, instrument_, offsetof(SP, fineTune), 0); break;
        case Crush: write8(ctx, instrument_, ip::kCrush, 0); break;
        default: break;
        }
        return;
    }
    if (inst.type == InstrumentType::Ceph) {
        namespace cp = engine::ceph_param;
        const engine::CephParams d;
        switch (field_) {
        case Volume: write8(ctx, instrument_, cp::kVolume, d.volume); break;
        case F::CephModel: write8(ctx, instrument_, cp::kModel, static_cast<std::uint8_t>(d.model)); break;
        case F::Timbre: write8(ctx, instrument_, cp::kTimbre, d.timbre); break;
        case F::Color: write8(ctx, instrument_, cp::kColor, d.color); break;
        case F::Mod: write8(ctx, instrument_, cp::kMod, static_cast<std::uint8_t>(d.mod)); break;
        case F::ModDecay: write8(ctx, instrument_, cp::kModDecay, d.modDecay); break;
        case Fine: write8(ctx, instrument_, cp::kFine, static_cast<std::uint8_t>(d.fineTune)); break;
        case Crush: write8(ctx, instrument_, ip::kCrush, 0); break;
        default: break;
        }
        return;
    }
    if (!isSample(inst)) {
        return;
    }
    const SampleParams d; // defaults
    switch (field_) {
    case Volume: write8(ctx, instrument_, sp::kVolume, d.volume); break;
    case Root: write8(ctx, instrument_, sp::kRootNote, d.rootNote); break;
    case Fine: write8(ctx, instrument_, sp::kFineTune, 0); break;
    case Start: write16(ctx, instrument_, sp::kStart, d.start); break;
    case End: write16(ctx, instrument_, sp::kEnd, d.end); break;
    case Loop: write8(ctx, instrument_, sp::kLoopMode, 0); break;
    case LoopStart: write16(ctx, instrument_, sp::kLoopStart, d.loopStart); break;
    case F::Interp: write8(ctx, instrument_, sp::kResampler, 0); break;
    default: break;
    }
}

void InstrumentScreen::handle(const Action& a, ScreenContext& ctx)
{
    if (names_.isOpen()) {
        if (names_.handle(a) == NameEditor::Result::Done) {
            ctx.doc.edit(setInstrumentName(ctx.doc.song(), instrument_, names_.text()));
        }
        return;
    }
    const InstrumentType type = current(ctx, instrument_).type;
    // Another instrument (open, L/R), an undo or a load can change the type under
    // the cursor: never act on a setting this type does not have.
    field_ = fieldOn(field_, type);
    const std::span<const int> fields = fieldsFor(type);
    const auto at = std::find(fields.begin(), fields.end(), field_);
    const int index = at == fields.end() ? 0 : static_cast<int>(at - fields.begin());
    switch (a.type) {
    case ActionType::Move:
        if (a.dir == Direction::Up) {
            field_ = fields[static_cast<std::size_t>(std::max(0, index - 1))];
        } else if (a.dir == Direction::Down) {
            field_ = fields[static_cast<std::size_t>(std::min(static_cast<int>(fields.size()) - 1, index + 1))];
        } else if (fields.size() > 1) {
            // Left/Right: the other column, at the nearest row.
            const bool toEnvelope = a.dir == Direction::Right && !isRight(field_);
            const bool toLeft = a.dir == Direction::Left && isRight(field_);
            if (toEnvelope || toLeft) {
                const int row = rowOf(field_, type);
                int best = field_;
                int bestDistance = 1000;
                for (int f : fields) {
                    if (isRight(f) == toEnvelope && f != Type) {
                        const int d = std::abs(rowOf(f, type) - row);
                        if (d < bestDistance) {
                            bestDistance = d;
                            best = f;
                        }
                    }
                }
                field_ = best;
            }
        }
        break;
    case ActionType::PageJump:
        if (a.dir == Direction::Up) {
            field_ = Type;
        } else if (a.dir == Direction::Down) {
            field_ = fields.back();
        }
        break;
    case ActionType::PrevItem: instrument_ = std::max(0, instrument_ - 1); break;
    case ActionType::NextItem: instrument_ = std::min(kInstrumentCount - 1, instrument_ + 1); break;
    case ActionType::Confirm:
        if (field_ == F::Name) {
            names_.open(fixedText(current(ctx, instrument_).name), static_cast<int>(kNameLength));
        } else if (field_ == Type && type == InstrumentType::None) {
            changeType(ctx, 1); // A on TYPE NONE: make it a Sample instrument
        }
        break;
    case ActionType::ValueChange: {
        const bool isBig = a.dir == Direction::Up || a.dir == Direction::Down;
        const int sign = (a.dir == Direction::Right || a.dir == Direction::Up) ? 1 : -1;
        const bool point = field_ == Start || field_ == End || field_ == LoopStart;
        const int small = point ? 0x0100 : 1;
        const int big = point ? 0x1000 : (field_ == Root ? 12 : 16);
        change(ctx, sign * small, sign * big, isBig);
        break;
    }
    case ActionType::Cut:
        if (field_ == F::Name) {
            ctx.doc.edit(setInstrumentName(ctx.doc.song(), instrument_, {}));
        } else {
            reset(ctx);
        }
        break;
    default: break;
    }
    // A type change can leave the cursor on a setting the new type does not have.
    field_ = fieldOn(field_, current(ctx, instrument_).type);
}

void InstrumentScreen::play(ScreenContext& ctx)
{
    const Instrument& inst = current(ctx, instrument_);
    const int note = isSample(inst) ? engine::readSampleParams(inst).rootNote : 48;
    ctx.transport.previewNote(track_, instrument_, note);
}

// --- Drawing ------------------------------------------------------------------------

namespace {

void waveformBox(Framebuffer& fb, int& x0, int& w, int& top, int& h)
{
    x0 = kCentre.x + 1;
    w = kCentre.w - 2;
    top = cellY(kWaveTopRow);
    h = kWaveRows * kCellH - 2;
    fb.rectOutline({x0 - 1, top - 1, w + 2, h + 2}, Colour::Grid);
}

void drawWaveform(Framebuffer& fb, const engine::SampleData* data, const SampleParams& p)
{
    int x0 = 0;
    int w = 0;
    int top = 0;
    int h = 0;
    waveformBox(fb, x0, w, top, h);
    const int mid = top + h / 2;
    if (data == nullptr || data->frames == 0) {
        return;
    }
    for (int x = 0; x < w; ++x) {
        const auto from = static_cast<std::uint32_t>(static_cast<std::uint64_t>(x) * data->frames / static_cast<std::uint64_t>(w));
        const auto to = std::max(from + 1, static_cast<std::uint32_t>(static_cast<std::uint64_t>(x + 1) * data->frames / static_cast<std::uint64_t>(w)));
        float lo = 0.0f;
        float hi = 0.0f;
        for (std::uint32_t f = from; f < to && f < data->frames; ++f) {
            const float v = data->at(f, 0);
            lo = std::min(lo, v);
            hi = std::max(hi, v);
        }
        const int yTop = mid - static_cast<int>(std::clamp(hi, -1.0f, 1.0f) * static_cast<float>(h / 2));
        const int yBot = mid - static_cast<int>(std::clamp(lo, -1.0f, 1.0f) * static_cast<float>(h / 2));
        fb.vline(x0 + x, yTop, std::max(1, yBot - yTop + 1), Colour::Text);
    }
    auto markerX = [&](std::uint16_t point) {
        const auto frame = engine::pointToFrame(point, data->frames);
        return x0 + static_cast<int>(static_cast<std::uint64_t>(frame) * static_cast<std::uint64_t>(w - 1) /
                                     std::max<std::uint64_t>(1, data->frames));
    };
    fb.vline(markerX(p.start), top, h, Colour::Play);
    fb.vline(markerX(p.end), top, h, Colour::Warn);
    if (p.loop == LoopMode::Forward) {
        // Dotted and drawn last, so it stays visible where it meets the start (a loop from the top).
        const int x = markerX(p.loopStart);
        for (int y = top; y < top + h; y += 2) {
            fb.set(x, y, Colour::Accent2);
        }
    }
}

// Two cycles of a pulse or wave, or a stretch of noise, as the voice makes them;
// a drawn wave shows two cycles of its first frame's points.
void drawChipWave(Framebuffer& fb, InstrumentType type, const ChipParams& p, const Song& song)
{
    int x0 = 0;
    int w = 0;
    int top = 0;
    int h = 0;
    waveformBox(fb, x0, w, top, h);
    const int mid = top + h / 2;
    fb.hline(x0, mid, w, Colour::Grid);
    if (type == InstrumentType::Wave && engine::isDrawnWave(p.shape)) {
        const auto& points = song.waves[static_cast<std::size_t>(p.shape - engine::kWaveDrawnFirst)].frames[0];
        int prevY = mid;
        for (int x = 0; x < w; ++x) {
            const int i = (x * 2 * kWaveLength / w) % kWaveLength;
            const int y = mid - points[static_cast<std::size_t>(i)] * (h / 2 - 1) / 128;
            const int a = std::min(prevY, y);
            const int b = std::max(prevY, y);
            fb.vline(x0 + x, x == 0 ? y : a, x == 0 ? 1 : b - a + 1, Colour::Text);
            prevY = y;
        }
        return;
    }
    // Rendered at a rate that puts two cycles of C-4 across the box.
    const int rate = std::max(64, static_cast<int>(std::lround(261.6256 * w / 2.0)));
    engine::ChipVoice v;
    ChipParams q = p;
    q.volume = 0xFF;
    v.start(type, q, EnvelopeParams{}, 48, 1.0f, rate);
    std::vector<float> buf(static_cast<std::size_t>(w) * 2, 0.0f);
    v.render(buf.data(), w);
    int prevY = mid;
    for (int x = 0; x < w; ++x) {
        const float s = std::clamp(buf[static_cast<std::size_t>(2 * x)] / engine::ChipVoice::kLevel, -1.2f, 1.2f);
        const int y = mid - static_cast<int>(s * static_cast<float>(h / 2 - 1) / 1.2f);
        const int a = std::min(prevY, y);
        const int b = std::max(prevY, y);
        fb.vline(x0 + x, x == 0 ? y : a, x == 0 ? 1 : b - a + 1, Colour::Text);
        prevY = y;
    }
}

void drawCephWave(Framebuffer& fb, const engine::CephParams& p)
{
    int x0 = 0;
    int w = 0;
    int top = 0;
    int h = 0;
    waveformBox(fb, x0, w, top, h);
    const int mid = top + h / 2;
    fb.hline(x0, mid, w, Colour::Grid);
    int prevY = mid;
    for (int x = 0; x < w; ++x) {
        const double phase = std::fmod(static_cast<double>(x) * 2.0 / static_cast<double>(std::max(1, w)), 1.0);
        const float s = std::clamp(engine::CephVoice::previewSample(p, phase), -1.0f, 1.0f);
        const int y = mid - static_cast<int>(s * static_cast<float>(h / 2 - 1));
        const int a = std::min(prevY, y);
        const int b = std::max(prevY, y);
        fb.vline(x0 + x, x == 0 ? y : a, x == 0 ? 1 : b - a + 1, Colour::Text);
        prevY = y;
    }
}

void drawSharkWave(Framebuffer& fb, const engine::model::SharkParams& p)
{
    int x0 = 0;
    int w = 0;
    int top = 0;
    int h = 0;
    waveformBox(fb, x0, w, top, h);
    const int mid = top + h / 2;
    fb.hline(x0, mid, w, Colour::Grid);
    int prevY = mid;
    for (int x = 0; x < w; ++x) {
        const double phase = static_cast<double>(x) * 2.0 / static_cast<double>(std::max(1, w));
        const float s = std::clamp(engine::SharkVoice::previewSample(p, phase), -1.0f, 1.0f);
        const int y = mid - static_cast<int>(s * static_cast<float>(h / 2 - 1));
        const int a = std::min(prevY, y);
        const int b = std::max(prevY, y);
        fb.vline(x0 + x, x == 0 ? y : a, x == 0 ? 1 : b - a + 1, Colour::Text);
        prevY = y;
    }
}

void drawDecode(Framebuffer& fb, int field, const Instrument& inst, const engine::SampleData* data,
                const engine::model::SharkParams& shark)
{
    const int r = kDecodeRow;
    char text[40];
    if (field == InstrumentScreen::Name) {
        drawTextAt(fb, 0, r, "A: TYPE A NAME  B+A: CLEAR IT", Colour::Label);
        return;
    }
    if (field == InstrumentScreen::Type) {
        switch (inst.type) {
        case InstrumentType::Sample: drawTextAt(fb, 0, r, "SAMPLE: PLAYS A SAMPLE SLOT", Colour::Label); break;
        case InstrumentType::Pulse: drawTextAt(fb, 0, r, "PULSE: SQUARE WAVE WITH A DUTY", Colour::Label); break;
        case InstrumentType::Wave: drawTextAt(fb, 0, r, "WAVE: 8 BUILT-IN OR 16 DRAWN WAVES", Colour::Label); break;
        case InstrumentType::Noise: drawTextAt(fb, 0, r, "NOISE: LFSR OR FILTERED WHITE", Colour::Label); break;
        case InstrumentType::MidiOut: drawTextAt(fb, 0, r, "MIDI: NOTES GO TO THE MIDI OUT PORT", Colour::Label); break;
        case InstrumentType::Ceph: drawTextAt(fb, 0, r, "CEPH: 7-MODEL MACRO SYNTHESIZER", Colour::Label); break;
        case InstrumentType::Shark: drawTextAt(fb, 0, r, "SHARK: A STACK OF DETUNED SAWS", Colour::Label); break;
        default: drawTextAt(fb, 0, r, "NONE: SILENT. A MAKES IT A SAMPLE", Colour::Label); break;
        }
        return;
    }
    if (field == InstrumentScreen::Repeat) {
        const EnvelopeParams e = engine::readEnvelope(inst);
        if (!e.repeat) {
            drawTextAt(fb, 0, r, "OFF: ATTACK, DECAY, THEN SUSTAIN", Colour::Label);
        } else if (e.decay == 0 || e.sustain == 0xFF) {
            drawTextAt(fb, 0, r, "ON, BUT NEEDS DECAY AND SUS BELOW FF", Colour::Warn);
        } else {
            drawTextAt(fb, 0, r, "ATTACK AND DECAY CYCLE WHILE HELD", Colour::Text);
        }
        return;
    }
    if (field == InstrumentScreen::Table) {
        const int table = engine::instrumentTable(inst);
        if (table < 0) {
            drawTextAt(fb, 0, r, "NONE: TABLES START WITH 0Z", Colour::Label);
        } else {
            std::snprintf(text, sizeof(text), "EVERY NOTE STARTS TABLE %02X", static_cast<unsigned>(table));
            drawTextAt(fb, 0, r, text, Colour::Text);
        }
        return;
    }
    if (isEnvelope(field)) {
        const EnvelopeParams e = engine::readEnvelope(inst);
        if (field == InstrumentScreen::Sustain) {
            std::snprintf(text, sizeof(text), "SUSTAIN LEVEL %d%%", e.sustain * 100 / 255);
        } else {
            const std::uint8_t v = field == InstrumentScreen::Attack ? e.attack : field == InstrumentScreen::Decay ? e.decay : e.release;
            const char* name = field == InstrumentScreen::Attack ? "ATTACK" : field == InstrumentScreen::Decay ? "DECAY" : "RELEASE";
            if (v == 0) {
                std::snprintf(text, sizeof(text), "%s %s", name, field == InstrumentScreen::Release ? "5 MS (DE-CLICK)" : "INSTANT");
            } else {
                std::snprintf(text, sizeof(text), "%s %.3f S", name, engine::envelopeSeconds(v));
            }
        }
        drawTextAt(fb, 0, r, text, Colour::Text);
        return;
    }
    if (inst.type == InstrumentType::MidiOut) {
        const engine::MidiParams p = engine::readMidiParams(inst);
        switch (field) {
        case InstrumentScreen::Channel: std::snprintf(text, sizeof(text), "MIDI CHANNEL %d", p.channel + 1); break;
        case InstrumentScreen::Velocity: std::snprintf(text, sizeof(text), "VELOCITY %d (A VOLUME VALUE: VOL/2)", p.velocity); break;
        case InstrumentScreen::Program:
            if (p.program == 0) {
                std::snprintf(text, sizeof(text), "NONE: THE SYNTH KEEPS ITS SOUND");
            } else {
                std::snprintf(text, sizeof(text), "PROGRAM %d, SENT BEFORE A NOTE", p.program - 1);
            }
            break;
        case InstrumentScreen::Bend:
            if (p.bendRange == 0) {
                std::snprintf(text, sizeof(text), "OFF: PITCH MOVES IN SEMITONES");
            } else {
                std::snprintf(text, sizeof(text), "SET THE SYNTH'S BEND RANGE TO %d ST", p.bendRange);
            }
            break;
        case InstrumentScreen::Cc: std::snprintf(text, sizeof(text), "0M SETS CONTROLLER %d", p.cc); break;
        case InstrumentScreen::VolumeCc:
            if (p.volumeCc == 0) {
                std::snprintf(text, sizeof(text), "OFF: LEVEL ONLY SETS VELOCITY");
            } else {
                std::snprintf(text, sizeof(text), "LEVEL CHANGES SET CONTROLLER %d", p.volumeCc);
            }
            break;
        default: text[0] = '\0'; break;
        }
        drawTextAt(fb, 0, r, std::string_view(text).substr(0, static_cast<std::size_t>(kCols)), Colour::Text);
        return;
    }
    if (engine::isChip(inst.type)) {
        const ChipParams p = engine::readChipParams(inst);
        switch (field) {
        case InstrumentScreen::Volume: {
            const float g = engine::volumeGain(p.volume);
            std::snprintf(text, sizeof(text), g <= 0.0f ? "SILENT" : "%+.1f DB", 20.0 * std::log10(std::max(1e-9, static_cast<double>(g))));
            break;
        }
        case InstrumentScreen::Shape:
            if (inst.type == InstrumentType::Pulse) {
                std::snprintf(text, sizeof(text), "DUTY %.1f%%   40=25%% 80=50%% C0=75%%", p.shape * 100.0 / 256.0);
            } else {
                std::snprintf(text, sizeof(text), "%s",
                              inst.type == InstrumentType::Noise   ? "LONG: HISS  SHORT: BUZZ  WHITE: SOFT"
                              : engine::isDrawnWave(p.shape) ? "DRAWN: EDIT IT ON THE WAVE SCREEN"
                                                             : "BAND-LIMITED: CLEAN AT EVERY PITCH");
            }
            break;
        case InstrumentScreen::Sweep: std::snprintf(text, sizeof(text), "%+.2f SEMITONES PER SECOND", p.sweep / 4.0); break;
        case InstrumentScreen::Morph:
            if (!engine::isDrawnWave(p.shape)) {
                std::snprintf(text, sizeof(text), "FOR DRAWN WAVES ONLY");
            } else if (p.morph == 0) {
                std::snprintf(text, sizeof(text), "OFF: PLAYS FRAME 0");
            } else {
                std::snprintf(text, sizeof(text), "FRAME 0 TO LAST IN %.2f S", engine::envelopeSeconds(p.morph));
            }
            break;
        case InstrumentScreen::Fine: std::snprintf(text, sizeof(text), "%+d CENTS", p.fineTune * 100 / 128); break;
        case InstrumentScreen::Crush:
            if (p.crush == 0) {
                std::snprintf(text, sizeof(text), "OFF: CLEAN");
            } else {
                std::snprintf(text, sizeof(text), "%d LEVELS (LO-FI ON PURPOSE)", 1 << std::max(1, 16 - p.crush));
            }
            break;
        default: text[0] = '\0'; break;
        }
        drawTextAt(fb, 0, r, std::string_view(text).substr(0, static_cast<std::size_t>(kCols)), Colour::Text);
        return;
    }
    if (inst.type == InstrumentType::Shark) {
        const engine::model::SharkParams& p = shark;
        switch (field) {
        case InstrumentScreen::Volume: {
            const float g = engine::volumeGain(p.volume);
            std::snprintf(text, sizeof(text), g <= 0.0f ? "SILENT" : "%+.1f DB", 20.0 * std::log10(std::max(1e-9, static_cast<double>(g))));
            break;
        }
        case InstrumentScreen::SharkVoices:
            std::snprintf(text, sizeof(text), engine::sharkVoices(p) == 1 ? "ONE SAW: NO DETUNE" : "%d SAWS (A+L/R: 2 AT A TIME)",
                          engine::sharkVoices(p));
            break;
        case InstrumentScreen::SharkDetune:
            std::snprintf(text, sizeof(text), "OUTER SAWS %.0f CENTS EACH WAY", 100.0 * engine::sharkDetuneSemitones(p.detune / 255.0));
            break;
        case InstrumentScreen::SharkMix: std::snprintf(text, sizeof(text), "SIDE SAWS AT %d%% OF THE CENTRE", p.mix * 100 / 255); break;
        case InstrumentScreen::SharkSpread:
            std::snprintf(text, sizeof(text), p.spread == 0 ? "MONO" : "STEREO WIDTH %d%%", p.spread * 100 / 255);
            break;
        case InstrumentScreen::Fine: std::snprintf(text, sizeof(text), "%+d CENTS", p.fineTune * 100 / 128); break;
        case InstrumentScreen::Crush: {
            const int crush = std::min<int>(inst.params[engine::instrument_param::kCrush], 15);
            if (crush == 0) {
                std::snprintf(text, sizeof(text), "OFF: CLEAN");
            } else {
                std::snprintf(text, sizeof(text), "%d LEVELS (LO-FI ON PURPOSE)", 1 << std::max(1, 16 - crush));
            }
            break;
        }
        default: text[0] = '\0'; break;
        }
        drawTextAt(fb, 0, r, std::string_view(text).substr(0, static_cast<std::size_t>(kCols)), Colour::Text);
        return;
    }
    if (inst.type == InstrumentType::Ceph) {
        const engine::CephParams p = engine::readCephParams(inst);
        switch (field) {
        case InstrumentScreen::Volume: {
            const float g = engine::volumeGain(p.volume);
            std::snprintf(text, sizeof(text), g <= 0.0f ? "SILENT" : "%+.1f DB", 20.0 * std::log10(std::max(1e-9, static_cast<double>(g))));
            break;
        }
        case InstrumentScreen::CephModel:
            std::snprintf(text, sizeof(text), "MODEL: %.*s (A+L/R TO SWITCH)",
                          static_cast<int>(engine::cephModelName(p.model).size()), engine::cephModelName(p.model).data());
            break;
        case InstrumentScreen::Timbre: {
            const std::string_view lbl = engine::cephTimbreLabel(p.model);
            if (p.model == engine::CephModel::Chord) {
                const std::string_view ch = engine::CephVoice::chordName(p.timbre);
                std::snprintf(text, sizeof(text), "%.*s: %.*s", static_cast<int>(lbl.size()), lbl.data(),
                              static_cast<int>(ch.size()), ch.data());
            } else {
                std::snprintf(text, sizeof(text), "%.*s: %d%%", static_cast<int>(lbl.size()), lbl.data(), p.timbre * 100 / 255);
            }
            break;
        }
        case InstrumentScreen::Color: {
            const std::string_view lbl = engine::cephColorLabel(p.model);
            if (p.model == engine::CephModel::Fm2) {
                const std::string_view rt = engine::CephVoice::fmRatioName(p.color);
                std::snprintf(text, sizeof(text), "%.*s: %.*s", static_cast<int>(lbl.size()), lbl.data(),
                              static_cast<int>(rt.size()), rt.data());
            } else {
                std::snprintf(text, sizeof(text), "%.*s: %d%%", static_cast<int>(lbl.size()), lbl.data(), p.color * 100 / 255);
            }
            break;
        }
        case InstrumentScreen::Mod:
            if (p.mod == 0) {
                std::snprintf(text, sizeof(text), "OFF: TIMBRE ENV DEPTH");
            } else {
                std::snprintf(text, sizeof(text), "%+d%% TIMBRE ENV DEPTH", p.mod * 100 / 127);
            }
            break;
        case InstrumentScreen::ModDecay:
            std::snprintf(text, sizeof(text), "MOD ENV DECAY %.2f S", engine::cephModDecaySeconds(p.modDecay));
            break;
        case InstrumentScreen::Fine: std::snprintf(text, sizeof(text), "%+d CENTS", p.fineTune * 100 / 128); break;
        case InstrumentScreen::Crush:
            if (p.crush == 0) {
                std::snprintf(text, sizeof(text), "OFF: CLEAN");
            } else {
                std::snprintf(text, sizeof(text), "%d LEVELS (LO-FI ON PURPOSE)", 1 << std::max(1, 16 - p.crush));
            }
            break;
        default: text[0] = '\0'; break;
        }
        drawTextAt(fb, 0, r, std::string_view(text).substr(0, static_cast<std::size_t>(kCols)), Colour::Text);
        return;
    }
    const SampleParams p = engine::readSampleParams(inst);
    const std::uint32_t frames = data ? data->frames : 0;
    switch (field) {
    case InstrumentScreen::Sample:
        if (data) {
            std::snprintf(text, sizeof(text), "%u FRAMES  %d HZ", static_cast<unsigned>(frames), data->sampleRate);
            drawTextAt(fb, 0, r, text, Colour::Text);
        } else {
            drawTextAt(fb, 0, r, "EMPTY SLOT: NOTHING WILL SOUND", Colour::Warn);
        }
        break;
    case InstrumentScreen::Volume: {
        const float g = engine::volumeGain(p.volume);
        if (g <= 0.0f) {
            drawTextAt(fb, 0, r, "SILENT", Colour::Label);
        } else {
            std::snprintf(text, sizeof(text), "%+.1f DB", 20.0 * std::log10(static_cast<double>(g)));
            drawTextAt(fb, 0, r, text, Colour::Text);
        }
        break;
    }
    case InstrumentScreen::Root:
        drawTextAt(fb, 0, r, noteText(p.rootNote).view(), Colour::Value);
        drawTextAt(fb, 4, r, "PLAYS THE SAMPLE AT ITS OWN SPEED", Colour::Label);
        break;
    case InstrumentScreen::Fine:
        std::snprintf(text, sizeof(text), "%+d CENTS", p.fineTune * 100 / 128);
        drawTextAt(fb, 0, r, text, Colour::Text);
        break;
    case InstrumentScreen::Start:
    case InstrumentScreen::End:
    case InstrumentScreen::LoopStart: {
        const std::uint16_t point = field == InstrumentScreen::Start ? p.start : field == InstrumentScreen::End ? p.end : p.loopStart;
        std::snprintf(text, sizeof(text), "FRAME %u OF %u", static_cast<unsigned>(engine::pointToFrame(point, frames)),
                      static_cast<unsigned>(frames));
        drawTextAt(fb, 0, r, text, Colour::Text);
        if (field == InstrumentScreen::LoopStart && p.loop == LoopMode::Off) {
            drawTextAt(fb, 27, r, "LOOP OFF", Colour::Empty);
        }
        break;
    }
    case InstrumentScreen::Loop:
        drawTextAt(fb, 0, r, p.loop == LoopMode::Forward ? "REPEATS LOOP ST..END UNTIL RELEASED" : "PLAYS ONCE, START TO END",
                   Colour::Label);
        break;
    case InstrumentScreen::Interp:
        drawTextAt(fb, 0, r, p.resampler == Resampler::Sinc ? "SINC: CLEANEST, NO ALIASING UP HIGH" : "CUBIC: LIGHT, A LITTLE GRIT UP HIGH",
                   Colour::Label);
        break;
    default: break;
    }
}

} // namespace

void InstrumentScreen::draw(Framebuffer& fb, const ScreenContext& ctx) const
{
    const Song& song = ctx.doc.song();
    const Instrument& inst = current(ctx, instrument_);
    const InstrumentType type = inst.type;
    const int field = fieldOn(field_, type); // a stale cursor (undo, load, another instrument) shows on TYPE
    drawTextAt(fb, 0, 0, "INSTRUMENT", Colour::Title);
    drawTextAt(fb, 11, 0, hex2(static_cast<std::uint8_t>(instrument_)).view(), Colour::Value);

    auto label = [&](int f, std::string_view text) {
        drawTextAt(fb, isRight(f) ? kEnvLabelCol : kLabelCol, rowOf(f, type), text,
                   f == field ? Colour::Text : Colour::Label);
    };
    label(Type, "TYPE");
    drawTextAt(fb, kValueCol, kFieldRow[Type], typeName(type), Colour::Name);
    label(F::Name, "NAME");
    const std::string_view name = fixedText(inst.name);
    drawTextAt(fb, kValueCol, kFieldRow[F::Name], name.empty() ? std::string_view("--") : name,
               name.empty() ? Colour::Empty : Colour::Value);

    // Cursor text: copied into `stable` within each statement (hex2() returns by value).
    char stable[12] = {};
    std::string_view cursorText;
    auto put = [&](std::string_view s) {
        const std::size_t n = std::min(s.size(), sizeof(stable));
        std::copy_n(s.data(), n, stable);
        cursorText = std::string_view(stable, n);
    };
    if (field == Type) {
        put(typeName(type));
    } else if (field == F::Name) {
        put(name.empty() ? std::string_view("--") : name);
    }

    if (type != InstrumentType::None) {
        // The instrument table, every type (decision 0042): "--" for none.
        const int table = engine::instrumentTable(inst);
        label(F::Table, kFieldLabel[F::Table]);
        if (table < 0) {
            drawTextAt(fb, kEnvValueCol, rowOf(F::Table, type), "--", Colour::Empty);
        } else {
            drawTextAt(fb, kEnvValueCol, rowOf(F::Table, type), hex2(static_cast<std::uint8_t>(table)).view(), Colour::Value);
        }
        if (field == F::Table) {
            put(table < 0 ? std::string_view("--") : hex2(static_cast<std::uint8_t>(table)).view());
        }
    }

    const engine::SampleData* data = nullptr;
    if (type != InstrumentType::None && type != InstrumentType::MidiOut) {
        // The envelope, every type.
        const EnvelopeParams e = engine::readEnvelope(inst);
        const std::uint8_t env[4] = {e.attack, e.decay, e.sustain, e.release};
        for (int i = 0; i < 4; ++i) {
            const int f = Attack + i;
            label(f, kFieldLabel[f]);
            const bool neutral = (f == Sustain) ? env[i] == 0xFF : env[i] == 0;
            drawTextAt(fb, kEnvValueCol, rowOf(f, type), hex2(env[i]).view(), neutral ? Colour::Empty : Colour::Value);
            if (f == field) {
                put(hex2(env[i]).view());
            }
        }
        label(F::Repeat, kFieldLabel[F::Repeat]);
        const std::string_view rpt = e.repeat ? "ON" : "--";
        drawTextAt(fb, kEnvValueCol, rowOf(F::Repeat, type), rpt, e.repeat ? Colour::Name : Colour::Empty);
        if (field == F::Repeat) {
            put(rpt);
        }
    }

    if (isSample(inst)) {
        const SampleParams p = engine::readSampleParams(inst);
        data = ctx.samples ? ctx.samples->get(p.sampleSlot) : nullptr;
        char buf[5];
        for (int f : kSampleFields) {
            if (f != Type && f != F::Name && !isEnvelope(f)) {
                label(f, kFieldLabel[f]);
            }
        }
        drawTextAt(fb, kValueCol, kFieldRow[Sample], hex2(p.sampleSlot).view(), Colour::Value);
        // A damaged file can name a slot past 7F: show none rather than read past the slots.
        const std::string_view file = p.sampleSlot < kSampleSlots ? fixedText(song.samples[p.sampleSlot].file) : std::string_view("--");
        drawTextAt(fb, kValueCol + 3, kFieldRow[Sample], file.substr(0, 14),
                   data ? Colour::Text : Colour::Warn);
        drawParam(fb, kValueCol, kFieldRow[Volume], "", 0, p.volume, kBarCells);
        drawTextAt(fb, kValueCol, kFieldRow[Root], noteText(p.rootNote).view(), Colour::Value);
        drawTextAt(fb, kValueCol, kFieldRow[Fine], hex2(static_cast<std::uint8_t>(p.fineTune)).view(),
                   p.fineTune == 0 ? Colour::Empty : Colour::Value);
        auto point = [&](int f, std::uint16_t v) {
            drawTextAt(fb, kValueCol, kFieldRow[f], hex4(v, buf), Colour::Value);
            drawValueBar(fb, cellX(kValueCol + 5), cellY(kFieldRow[f]), static_cast<std::uint8_t>(v >> 8),
                         kBarCells * kCellW, Colour::Scope);
        };
        point(Start, p.start);
        point(End, p.end);
        drawTextAt(fb, kValueCol, kFieldRow[Loop], p.loop == LoopMode::Forward ? "FORWARD" : "OFF", Colour::Name);
        point(LoopStart, p.loopStart);
        const std::string_view resampler = p.resampler == Resampler::Sinc ? "SINC" : "CUBIC";
        drawTextAt(fb, kValueCol, kFieldRow[F::Interp], resampler, p.resampler == Resampler::Sinc ? Colour::Name : Colour::Empty);
        if (p.loop == LoopMode::Off) {
            drawTextAt(fb, kValueCol, kFieldRow[LoopStart], hex4(p.loopStart, buf), Colour::Empty);
        }
        drawWaveform(fb, data, p);
        switch (field) {
        case Sample: put(hex2(p.sampleSlot).view()); break;
        case Volume: put(hex2(p.volume).view()); break;
        case Root: put(noteText(p.rootNote).view()); break;
        case Fine: put(hex2(static_cast<std::uint8_t>(p.fineTune)).view()); break;
        case Start: put(hex4(p.start, buf)); break;
        case End: put(hex4(p.end, buf)); break;
        case Loop: put(p.loop == LoopMode::Forward ? "FORWARD" : "OFF"); break;
        case LoopStart: put(hex4(p.loopStart, buf)); break;
        case F::Interp: put(resampler); break;
        default: break;
        }
    } else if (engine::isChip(type)) {
        const ChipParams p = engine::readChipParams(inst);
        char sbuf[8];
        label(Volume, "VOLUME");
        drawParam(fb, kValueCol, rowOf(Volume, type), "", 0, p.volume, kBarCells);
        label(Shape, shapeLabel(type));
        const std::string_view shape = shapeName(type, p.shape, sbuf);
        drawTextAt(fb, kValueCol, rowOf(Shape, type), shape, type == InstrumentType::Pulse ? Colour::Value : Colour::Name);
        if (type == InstrumentType::Pulse) {
            drawValueBar(fb, cellX(kValueCol + 3), cellY(rowOf(Shape, type)), p.shape, kBarCells * kCellW, Colour::Scope);
            label(Sweep, "SWEEP");
            drawTextAt(fb, kValueCol, rowOf(Sweep, type), hex2(static_cast<std::uint8_t>(p.sweep)).view(),
                       p.sweep == 0 ? Colour::Empty : Colour::Value);
        }
        label(Fine, "FINE");
        drawTextAt(fb, kValueCol, rowOf(Fine, type), hex2(static_cast<std::uint8_t>(p.fineTune)).view(),
                   p.fineTune == 0 ? Colour::Empty : Colour::Value);
        label(Crush, "CRUSH");
        drawTextAt(fb, kValueCol, rowOf(Crush, type), hexDigit(p.crush), p.crush == 0 ? Colour::Empty : Colour::Value);
        if (type == InstrumentType::Wave) {
            label(Morph, "MORPH");
            drawTextAt(fb, kValueCol, rowOf(Morph, type), hex2(p.morph).view(), p.morph == 0 ? Colour::Empty : Colour::Value);
        }
        drawChipWave(fb, type, p, song);
        switch (field) {
        case Volume: put(hex2(p.volume).view()); break;
        case Shape: put(shape); break;
        case Sweep: put(hex2(static_cast<std::uint8_t>(p.sweep)).view()); break;
        case Fine: put(hex2(static_cast<std::uint8_t>(p.fineTune)).view()); break;
        case Crush: put(hexDigit(p.crush)); break;
        case F::Morph: put(hex2(p.morph).view()); break;
        default: break;
        }
    } else if (type == InstrumentType::MidiOut) {
        const engine::MidiParams p = engine::readMidiParams(inst);
        // Value text of each MIDI setting: "--" for off; the channel in decimal, 1-16.
        auto text = [&](int f, char (&buf)[4]) -> std::string_view {
            int v = -1;
            switch (f) {
            case Channel: std::snprintf(buf, sizeof(buf), "%d", p.channel + 1); return buf;
            case Program: v = p.program == 0 ? -1 : p.program - 1; break;
            case Bend: v = p.bendRange == 0 ? -1 : p.bendRange; break;
            case VolumeCc: v = p.volumeCc == 0 ? -1 : p.volumeCc; break;
            case Velocity: v = p.velocity; break;
            default: v = p.cc; break;
            }
            if (v < 0) {
                std::snprintf(buf, sizeof(buf), "--");
            } else {
                std::snprintf(buf, sizeof(buf), "%02X", static_cast<unsigned>(v));
            }
            return buf;
        };
        for (int f : kMidiFields) {
            if (f == Type || f == F::Name || f == F::Table) {
                continue;
            }
            label(f, kFieldLabel[f]);
            char buf[4];
            const std::string_view v = text(f, buf);
            const Colour colour = f == Channel ? Colour::Name : v == "--" ? Colour::Empty : Colour::Value;
            drawTextAt(fb, kValueCol, rowOf(f, type), v, colour);
            if (f == field) {
                put(v);
            }
        }
        drawValueBar(fb, cellX(kValueCol + 3), cellY(rowOf(Velocity, type)), static_cast<std::uint8_t>(p.velocity * 2), kBarCells * kCellW,
                     Colour::Scope);
        drawTextAt(fb, 0, kWaveTopRow, "NOTES GO TO THE MIDI OUT PORT", Colour::Label);
        drawTextAt(fb, 0, kWaveTopRow + 1, "(CHOOSE THE PORT ON SETTINGS)", Colour::Label);
    } else if (type == InstrumentType::Shark) {
        const engine::model::SharkParams& p = song.sharks[static_cast<std::size_t>(instrument_)];
        const int crush = std::min<int>(inst.params[engine::instrument_param::kCrush], 15);
        char voices[2] = {static_cast<char>('0' + engine::sharkVoices(p)), '\0'};
        label(Volume, "VOLUME");
        drawParam(fb, kValueCol, rowOf(Volume, type), "", 0, p.volume, kBarCells);
        label(F::SharkVoices, "VOICES");
        drawTextAt(fb, kValueCol, rowOf(F::SharkVoices, type), voices, Colour::Name);
        label(F::SharkDetune, "DETUNE");
        drawParam(fb, kValueCol, rowOf(F::SharkDetune, type), "", 0, p.detune, kBarCells);
        label(F::SharkMix, "MIX");
        drawParam(fb, kValueCol, rowOf(F::SharkMix, type), "", 0, p.mix, kBarCells);
        label(F::SharkSpread, "SPREAD");
        drawParam(fb, kValueCol, rowOf(F::SharkSpread, type), "", 0, p.spread, kBarCells);
        label(Fine, "FINE");
        drawTextAt(fb, kValueCol, rowOf(Fine, type), hex2(static_cast<std::uint8_t>(p.fineTune)).view(),
                   p.fineTune == 0 ? Colour::Empty : Colour::Value);
        label(Crush, "CRUSH");
        drawTextAt(fb, kValueCol, rowOf(Crush, type), hexDigit(static_cast<std::uint8_t>(crush)), crush == 0 ? Colour::Empty : Colour::Value);
        drawSharkWave(fb, p);
        switch (field) {
        case Volume: put(hex2(p.volume).view()); break;
        case F::SharkVoices: put(std::string_view(voices, 1)); break;
        case F::SharkDetune: put(hex2(p.detune).view()); break;
        case F::SharkMix: put(hex2(p.mix).view()); break;
        case F::SharkSpread: put(hex2(p.spread).view()); break;
        case Fine: put(hex2(static_cast<std::uint8_t>(p.fineTune)).view()); break;
        case Crush: put(hexDigit(static_cast<std::uint8_t>(crush))); break;
        default: break;
        }
    } else if (type == InstrumentType::Ceph) {
        const engine::CephParams p = engine::readCephParams(inst);
        const std::string_view modelName = engine::cephModelName(p.model);
        label(Volume, "VOLUME");
        drawParam(fb, kValueCol, rowOf(Volume, type), "", 0, p.volume, kBarCells);
        label(F::CephModel, "MODEL");
        drawTextAt(fb, kValueCol, rowOf(F::CephModel, type), modelName, Colour::Name);
        label(F::Timbre, "TIMBRE");
        drawParam(fb, kValueCol, rowOf(F::Timbre, type), "", 0, p.timbre, kBarCells);
        label(F::Color, "COLOR");
        drawParam(fb, kValueCol, rowOf(F::Color, type), "", 0, p.color, kBarCells);
        label(F::Mod, "MOD");
        drawTextAt(fb, kValueCol, rowOf(F::Mod, type), hex2(static_cast<std::uint8_t>(p.mod)).view(),
                   p.mod == 0 ? Colour::Empty : Colour::Value);
        label(F::ModDecay, "MOD DEC");
        drawParam(fb, kValueCol, rowOf(F::ModDecay, type), "", 0, p.modDecay, kBarCells);
        label(Fine, "FINE");
        drawTextAt(fb, kValueCol, rowOf(Fine, type), hex2(static_cast<std::uint8_t>(p.fineTune)).view(),
                   p.fineTune == 0 ? Colour::Empty : Colour::Value);
        label(Crush, "CRUSH");
        drawTextAt(fb, kValueCol, rowOf(Crush, type), hexDigit(p.crush), p.crush == 0 ? Colour::Empty : Colour::Value);
        drawCephWave(fb, p);
        switch (field) {
        case Volume: put(hex2(p.volume).view()); break;
        case F::CephModel: put(modelName); break;
        case F::Timbre: put(hex2(p.timbre).view()); break;
        case F::Color: put(hex2(p.color).view()); break;
        case F::Mod: put(hex2(static_cast<std::uint8_t>(p.mod)).view()); break;
        case F::ModDecay: put(hex2(p.modDecay).view()); break;
        case Fine: put(hex2(static_cast<std::uint8_t>(p.fineTune)).view()); break;
        case Crush: put(hexDigit(p.crush)); break;
        default: break;
        }
    }

    fb.hline(kCentre.x, cellY(kDecodeRow) - 2, kCentre.w, Colour::Grid);
    if (names_.isOpen()) {
        // The grid covers the waveform; the cursor is in the grid.
        names_.draw(fb, kValueCol, kFieldRow[F::Name], static_cast<int>(kNameLength) + 1, (kCols - NameEditor::kBoxCols) / 2, kWaveTopRow);
        drawTextAt(fb, 0, kDecodeRow, names_.help(), Colour::Text);
        return;
    }
    drawCursor(fb, valueColOf(field), rowOf(field, type), cursorText);
    drawDecode(fb, field, inst, data, song.sharks[static_cast<std::size_t>(instrument_)]);
}

} // namespace tracker::ui
