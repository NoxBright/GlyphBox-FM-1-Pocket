#include "tracker/engine/model/edit.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <string_view>

namespace tracker::engine::model {

namespace {

// Offsets of each pool inside Song (Song is standard layout, so offsetof is valid).
constexpr std::uint32_t kProject = offsetof(Song, project);
constexpr std::uint32_t kRows = offsetof(Song, rows);
constexpr std::uint32_t kChains = offsetof(Song, chains);
constexpr std::uint32_t kPhrases = offsetof(Song, phrases);
constexpr std::uint32_t kInstruments = offsetof(Song, instruments);
constexpr std::uint32_t kTables = offsetof(Song, tables);
constexpr std::uint32_t kGrooves = offsetof(Song, grooves);
constexpr std::uint32_t kRacks = offsetof(Song, racks);
constexpr std::uint32_t kSamples = offsetof(Song, samples);
constexpr std::uint32_t kMixerAt = offsetof(Song, mixer);
constexpr std::uint32_t kWavesAt = offsetof(Song, waves);
constexpr std::uint32_t kSlicesAt = offsetof(Song, slices);
constexpr std::uint32_t kPhraseSettingsAt = offsetof(Song, phraseSettings);
constexpr std::uint32_t kVoicesAt = offsetof(Song, voices);
constexpr std::uint32_t kSharksAt = offsetof(Song, sharks);

const std::uint8_t* bytesOf(const Song& s) noexcept { return reinterpret_cast<const std::uint8_t*>(&s); }
std::uint8_t* bytesOf(Song& s) noexcept { return reinterpret_cast<std::uint8_t*>(&s); }

template <typename T>
EditOp editValue(const Song& s, std::uint32_t offset, const T& value) noexcept
{
    static_assert(std::is_trivially_copyable_v<T> && sizeof(T) <= EditOp::kMaxBytes);
    std::uint8_t raw[sizeof(T)];
    std::memcpy(raw, &value, sizeof(T));
    return makeEdit(s, offset, std::span<const std::uint8_t>(raw, sizeof(T)));
}

bool inRange(int v, int count) noexcept { return v >= 0 && v < count; }

std::uint32_t at(std::uint32_t base, int index, std::size_t stride) noexcept
{
    return base + static_cast<std::uint32_t>(index) * static_cast<std::uint32_t>(stride);
}

EditOp none() noexcept { return EditOp{}; } // length 0: invalid, apply() rejects it

std::vector<EditOp> setText(const Song& s, std::uint32_t offset, std::size_t capacity, std::string_view text)
{
    std::vector<std::uint8_t> bytes(capacity, 0);
    if (!text.empty()) { // an empty string_view may hold a null pointer: no memcpy from it
        std::memcpy(bytes.data(), text.data(), std::min(capacity, text.size()));
    }
    return makeEdits(s, offset, bytes);
}

} // namespace

bool isValid(const EditOp& op) noexcept
{
    return op.length >= 1 && op.length <= EditOp::kMaxBytes && op.offset <= sizeof(Song) - op.length;
}

bool apply(Song& song, const EditOp& op) noexcept
{
    if (!isValid(op)) {
        return false;
    }
    std::memcpy(bytesOf(song) + op.offset, op.after.data(), op.length);
    return true;
}

EditOp invert(const EditOp& op) noexcept
{
    EditOp r = op;
    r.after = op.before;
    r.before = op.after;
    return r;
}

EditOp makeEdit(const Song& song, std::uint32_t offset, std::span<const std::uint8_t> bytes) noexcept
{
    EditOp op;
    if (bytes.empty() || bytes.size() > EditOp::kMaxBytes || offset > sizeof(Song) - bytes.size()) {
        return op;
    }
    op.offset = offset;
    op.length = static_cast<std::uint8_t>(bytes.size());
    std::memcpy(op.after.data(), bytes.data(), bytes.size());
    std::memcpy(op.before.data(), bytesOf(song) + offset, bytes.size());
    return op;
}

std::vector<EditOp> makeEdits(const Song& song, std::uint32_t offset, std::span<const std::uint8_t> bytes)
{
    std::vector<EditOp> ops;
    for (std::size_t done = 0; done < bytes.size(); done += EditOp::kMaxBytes) {
        const std::size_t n = std::min(EditOp::kMaxBytes, bytes.size() - done);
        const EditOp op = makeEdit(song, offset + static_cast<std::uint32_t>(done), bytes.subspan(done, n));
        if (op.length == 0) {
            return {}; // out of range: all or nothing
        }
        if (op.before != op.after) {
            ops.push_back(op);
        }
    }
    return ops;
}

// --- Typed builders ----------------------------------------------------------------

EditOp setSongCell(const Song& s, int row, int track, std::uint8_t chain) noexcept
{
    if (!inRange(row, kSongRows) || !inRange(track, kTrackCount)) {
        return none();
    }
    return editValue(s, at(kRows, row, sizeof(SongRow)) + static_cast<std::uint32_t>(track), chain);
}

EditOp setChainStep(const Song& s, int chain, int step, ChainStep value) noexcept
{
    if (!inRange(chain, kChainCount) || !inRange(step, kChainSteps)) {
        return none();
    }
    return editValue(s, at(at(kChains, chain, sizeof(Chain)) + offsetof(Chain, steps), step, sizeof(ChainStep)), value);
}

EditOp setPhraseStep(const Song& s, int phrase, int step, PhraseStep value) noexcept
{
    if (!inRange(phrase, kPhraseCount) || !inRange(step, kPhraseSteps)) {
        return none();
    }
    return editValue(s, at(at(kPhrases, phrase, sizeof(Phrase)) + offsetof(Phrase, steps), step, sizeof(PhraseStep)),
                     value);
}

EditOp setTableStep(const Song& s, int table, int step, TableStep value) noexcept
{
    if (!inRange(table, kTableCount) || !inRange(step, kTableSteps)) {
        return none();
    }
    return editValue(s, at(at(kTables, table, sizeof(Table)) + offsetof(Table, steps), step, sizeof(TableStep)),
                     value);
}

EditOp setGrooveTicks(const Song& s, int groove, int step, std::uint8_t ticks) noexcept
{
    if (!inRange(groove, kGrooveCount) || !inRange(step, kGrooveSteps)) {
        return none();
    }
    return editValue(s, at(kGrooves, groove, sizeof(Groove)) + offsetof(Groove, ticks) + static_cast<std::uint32_t>(step),
                     ticks);
}

EditOp setInstrumentType(const Song& s, int instrument, InstrumentType type) noexcept
{
    if (!inRange(instrument, kInstrumentCount)) {
        return none();
    }
    return editValue(s, at(kInstruments, instrument, sizeof(Instrument)) + offsetof(Instrument, type), type);
}

EditOp setInstrumentParam(const Song& s, int instrument, int param, std::uint8_t value) noexcept
{
    if (!inRange(instrument, kInstrumentCount) || !inRange(param, static_cast<int>(Instrument{}.params.size()))) {
        return none();
    }
    return editValue(s,
                     at(kInstruments, instrument, sizeof(Instrument)) + offsetof(Instrument, params) +
                         static_cast<std::uint32_t>(param),
                     value);
}

namespace {

std::uint32_t rackSlotOffset(int track, int slot) noexcept
{
    const std::uint32_t rack = at(kRacks, track, sizeof(Rack));
    return slot == 0 ? rack + offsetof(Rack, strip)
                     : at(rack + offsetof(Rack, slots), slot - 1, sizeof(RackSlot));
}

} // namespace

EditOp setRackEffect(const Song& s, int track, int slot, EffectType type) noexcept
{
    if (!inRange(track, kTrackCount) || slot < 1 || slot > kRackSlots) {
        return none();
    }
    return editValue(s, rackSlotOffset(track, slot) + offsetof(RackSlot, type), type);
}

EditOp setRackParam(const Song& s, int track, int slot, int param, std::uint8_t value) noexcept
{
    if (!inRange(track, kTrackCount) || slot < 0 || slot > kRackSlots || !inRange(param, kRackParams)) {
        return none();
    }
    return editValue(s, rackSlotOffset(track, slot) + offsetof(RackSlot, params) + static_cast<std::uint32_t>(param),
                     value);
}

EditOp setMixerParam(const Song& s, int slot, int param, std::uint8_t value) noexcept
{
    if (!inRange(slot, kMixerSlots) || !inRange(param, kRackParams)) {
        return none();
    }
    return editValue(s, at(kMixerAt + offsetof(Mixer, slots), slot, sizeof(RackSlot)) + offsetof(RackSlot, params) +
                            static_cast<std::uint32_t>(param),
                     value);
}

EditOp setWavePoint(const Song& s, int wave, int frame, int point, std::int8_t value) noexcept
{
    if (!inRange(wave, kWaveCount) || !inRange(frame, kWaveFrames) || !inRange(point, kWaveLength)) {
        return none();
    }
    return editValue(s, at(kWavesAt, wave, sizeof(DrawnWave)) + offsetof(DrawnWave, frames) +
                            static_cast<std::uint32_t>(frame * kWaveLength + point),
                     value);
}

EditOp setWaveFrameCount(const Song& s, int wave, int count) noexcept
{
    if (!inRange(wave, kWaveCount) || count < 1 || count > kWaveFrames) {
        return none();
    }
    return editValue(s, at(kWavesAt, wave, sizeof(DrawnWave)) + offsetof(DrawnWave, frameCount), static_cast<std::uint8_t>(count));
}

std::vector<EditOp> setWaveFrame(const Song& s, int wave, int frame, std::span<const std::int8_t> points)
{
    if (!inRange(wave, kWaveCount) || !inRange(frame, kWaveFrames) || points.size() != static_cast<std::size_t>(kWaveLength)) {
        return {};
    }
    return makeEdits(s, at(kWavesAt, wave, sizeof(DrawnWave)) + offsetof(DrawnWave, frames) + static_cast<std::uint32_t>(frame * kWaveLength),
                     std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(points.data()), points.size()));
}

EditOp setTempo(const Song& s, std::uint16_t bpm) noexcept
{
    bpm = std::clamp(bpm, kMinTempo, kMaxTempo);
    return editValue(s, kProject + offsetof(ProjectSettings, tempo), bpm);
}

EditOp setSliceStart(const Song& s, int instrument, int k, std::uint16_t point) noexcept
{
    if (!inRange(instrument, kInstrumentCount) || k < 1 || k >= kSliceCount) {
        return {};
    }
    const std::uint8_t bytes[2] = {static_cast<std::uint8_t>(point & 0xFF), static_cast<std::uint8_t>(point >> 8)};
    return makeEdit(s, at(kSlicesAt, instrument, sizeof(SliceStarts)) + static_cast<std::uint32_t>(2 * k), bytes);
}

EditOp setPhraseLength(const Song& s, int phrase, int steps) noexcept
{
    if (!inRange(phrase, kPhraseCount) || steps < 1 || steps > kPhraseSteps) {
        return {};
    }
    const std::uint8_t b[1] = {static_cast<std::uint8_t>(steps)};
    return makeEdit(s, at(kPhraseSettingsAt, phrase, sizeof(PhraseSettings)) + offsetof(PhraseSettings, length), b);
}

EditOp setPhraseBeat(const Song& s, int phrase, int rows) noexcept
{
    if (!inRange(phrase, kPhraseCount) || rows < 1 || rows > kPhraseSteps) {
        return {};
    }
    const std::uint8_t b[1] = {static_cast<std::uint8_t>(rows)};
    return makeEdit(s, at(kPhraseSettingsAt, phrase, sizeof(PhraseSettings)) + offsetof(PhraseSettings, beat), b);
}

EditOp setPhraseCommand(const Song& s, int phrase, std::uint8_t cmd, std::uint8_t value) noexcept
{
    if (!inRange(phrase, kPhraseCount)) {
        return {};
    }
    const std::uint8_t b[2] = {cmd, cmd == kCmdNone ? std::uint8_t{0} : value};
    return makeEdit(s, at(kPhraseSettingsAt, phrase, sizeof(PhraseSettings)) + offsetof(PhraseSettings, cmd), b);
}

EditOp setPhraseSettings(const Song& s, int phrase, const PhraseSettings& settings) noexcept
{
    if (!inRange(phrase, kPhraseCount)) {
        return {};
    }
    const std::uint8_t b[4] = {settings.length, settings.beat, settings.cmd, settings.cmdValue};
    return makeEdit(s, at(kPhraseSettingsAt, phrase, sizeof(PhraseSettings)), b);
}

EditOp setVoiceByte(const Song& s, int instrument, std::size_t field, std::uint8_t value) noexcept
{
    if (!inRange(instrument, kInstrumentCount) || field >= offsetof(VoiceSettings, reserved)) {
        return {};
    }
    const std::uint8_t b[1] = {value};
    return makeEdit(s, at(kVoicesAt, instrument, sizeof(VoiceSettings)) + static_cast<std::uint32_t>(field), b);
}

EditOp setSharkByte(const Song& s, int instrument, std::size_t field, std::uint8_t value) noexcept
{
    if (!inRange(instrument, kInstrumentCount) || field >= offsetof(SharkParams, reserved)) {
        return {};
    }
    const std::uint8_t b[1] = {value};
    return makeEdit(s, at(kSharksAt, instrument, sizeof(SharkParams)) + static_cast<std::uint32_t>(field), b);
}

EditOp setProjectTranspose(const Song& s, std::int8_t semitones) noexcept
{
    return editValue(s, kProject + offsetof(ProjectSettings, transpose), semitones);
}

EditOp setInstrumentParams(const Song& s, int instrument, int param, std::span<const std::uint8_t> bytes) noexcept
{
    const int count = static_cast<int>(Instrument{}.params.size());
    if (!inRange(instrument, kInstrumentCount) || param < 0 || bytes.empty() ||
        param + static_cast<int>(bytes.size()) > count) {
        return none();
    }
    return makeEdit(s,
                    at(kInstruments, instrument, sizeof(Instrument)) + offsetof(Instrument, params) +
                        static_cast<std::uint32_t>(param),
                    bytes);
}

std::vector<EditOp> setInstrument(const Song& s, int instrument, const Instrument& value)
{
    if (!inRange(instrument, kInstrumentCount)) {
        return {};
    }
    const auto* bytes = reinterpret_cast<const std::uint8_t*>(&value);
    return makeEdits(s, at(kInstruments, instrument, sizeof(Instrument)),
                     std::span<const std::uint8_t>(bytes, sizeof(Instrument)));
}

std::vector<EditOp> setInstrumentName(const Song& s, int instrument, std::string_view name)
{
    if (!inRange(instrument, kInstrumentCount)) {
        return {};
    }
    return setText(s, at(kInstruments, instrument, sizeof(Instrument)) + offsetof(Instrument, name), kNameLength, name);
}

std::vector<EditOp> setProjectName(const Song& s, std::string_view name)
{
    return setText(s, kProject + offsetof(ProjectSettings, name), kProjectNameLength, name);
}

std::vector<EditOp> setSampleFile(const Song& s, int slot, std::string_view file)
{
    if (!inRange(slot, kSampleSlots)) {
        return {};
    }
    return setText(s, at(kSamples, slot, sizeof(SampleSlot)) + offsetof(SampleSlot, file), kSampleFileLength, file);
}

// --- Classification -------------------------------------------------------------------

EditTarget classify(std::uint32_t offset) noexcept
{
    struct Range {
        std::uint32_t begin;
        std::uint32_t end;
        std::uint32_t stride;
        Pool pool;
    };
    constexpr Range kRanges[] = {
        {kProject, kRows, sizeof(ProjectSettings), Pool::Project},
        {kRows, kChains, sizeof(SongRow), Pool::Rows},
        {kChains, kPhrases, sizeof(Chain), Pool::Chains},
        {kPhrases, kInstruments, sizeof(Phrase), Pool::Phrases},
        {kInstruments, kTables, sizeof(Instrument), Pool::Instruments},
        {kTables, kGrooves, sizeof(Table), Pool::Tables},
        {kGrooves, kRacks, sizeof(Groove), Pool::Grooves},
        {kRacks, kSamples, sizeof(Rack), Pool::Racks},
        {kSamples, kMixerAt, sizeof(SampleSlot), Pool::Samples},
        {kMixerAt, kWavesAt, sizeof(RackSlot), Pool::Mixer},
        {kWavesAt, kSlicesAt, sizeof(DrawnWave), Pool::Waves},
        {kSlicesAt, kPhraseSettingsAt, sizeof(SliceStarts), Pool::Instruments}, // an instrument's slices
        {kPhraseSettingsAt, kVoicesAt, sizeof(PhraseSettings), Pool::Phrases}, // a phrase's settings
        {kVoicesAt, kSharksAt, sizeof(VoiceSettings), Pool::Instruments}, // an instrument's voice
        {kSharksAt, static_cast<std::uint32_t>(sizeof(Song)), sizeof(SharkParams), Pool::Instruments}, // a SHARK's settings
    };
    for (const Range& r : kRanges) {
        if (offset >= r.begin && offset < r.end) {
            return {r.pool, static_cast<int>((offset - r.begin) / r.stride)};
        }
    }
    return {};
}

} // namespace tracker::engine::model
