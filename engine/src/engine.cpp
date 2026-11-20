#include "tracker/engine/engine.hpp"

#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/wave_tables.hpp"

#include "tracker/engine/sample/sample_params.hpp"
#include "tracker/engine/sample/sinc_tables.hpp"

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <bit>
#include <cmath>

namespace tracker::engine {

namespace {

constexpr double kTwoPi = 6.283185307179586;

} // namespace

Engine::Engine(int sampleRate)
    : sampleRate_(sampleRate > 0 ? sampleRate : 48000),
      mirror_(std::make_unique<model::Song>()),
      sequencer_(sampleRate_)
{
    gainStep_ = kToneAmplitude / (kFadeSeconds * static_cast<float>(sampleRate_));
    WaveTables::instance(); // built here, on the UI thread, never on the audio thread
    SincTables::instance();
    live_ = mirror_->racks;
    liveMixer_ = mirror_->mixer;
    busDelay_ = std::make_unique<BusDelay>();
    reverb_ = std::make_unique<Reverb>();
    masterEq_ = std::make_unique<Eq>();
    busDelay_->reset(sampleRate_, liveMixer_.slots[model::kBusA].params.data());
    reverb_->reset(sampleRate_, liveMixer_.slots[model::kBusB].params.data());
    masterEq_->reset(sampleRate_, liveMixer_.slots[model::kMaster].params.data());
    limiter_.reset(sampleRate_);
    for (int p = 4; p < 7; ++p) {
        mixerParamChanged(model::kMaster, p, true);
    }
    publishRack(); // live rack values readable before the first block
    // Nothing is sounding until the audio thread says otherwise (0 would read as note C-0).
    for (std::size_t i = 0; i < trackInfo_.size(); ++i) {
        trackInfo_[i].store((std::uint32_t{model::kEmpty} << 16) | (std::uint32_t{model::kEmpty} << 8) | model::kEmpty,
                            std::memory_order_relaxed);
        chainInfo_[i].store(model::kEmpty, std::memory_order_relaxed);
    }
}

Effect* Engine::activeEffect(int track, int slot) const noexcept
{
    Effect* e = effects_[static_cast<std::size_t>(track)][static_cast<std::size_t>(slot)];
    // Between a type edit and its swap the slot passes sound through.
    return e != nullptr && e->type() == live_[static_cast<std::size_t>(track)].slots[static_cast<std::size_t>(slot)].type ? e : nullptr;
}

void Engine::applyEffectSwaps() noexcept
{
    EffectSwap swap;
    while (effectSwaps_.tryPop(swap)) {
        if (swap.track >= model::kTrackCount || swap.slot >= model::kRackSlots) {
            continue;
        }
        Effect*& slot = effects_[swap.track][swap.slot];
        Effect* old = slot;
        slot = swap.effect;
        if (slot != nullptr) {
            slot->reset(sampleRate_, live_[swap.track].slots[swap.slot].params.data());
        }
        if (old != nullptr) {
            retiredEffects_.tryPush(old); // sized so it never fills
        }
    }
}

// A live rack parameter changed (Rack edit or FX column): tell the effect.
void Engine::rackParamChanged(int track, int slot, int param) noexcept
{
    if (track < 0 || track >= model::kTrackCount || slot < 1 || slot > model::kRackSlots || param >= model::kRackParams) {
        return; // the strip is read from live_ every block
    }
    if (Effect* e = activeEffect(track, slot - 1)) {
        e->setParam(param, live_[static_cast<std::size_t>(track)].slots[static_cast<std::size_t>(slot - 1)].params[static_cast<std::size_t>(param)], false);
    }
}

// Play starts every rack and the mixer from the song's values, with effect
// memories cleared (DESIGN.md §5.4): deterministic from any start.
void Engine::resetRacks() noexcept
{
    live_ = mirror_->racks;
    liveMixer_ = mirror_->mixer;
    busDelay_->reset(sampleRate_, liveMixer_.slots[model::kBusA].params.data());
    reverb_->reset(sampleRate_, liveMixer_.slots[model::kBusB].params.data());
    masterEq_->reset(sampleRate_, liveMixer_.slots[model::kMaster].params.data());
    limiter_.reset(sampleRate_);
    masterEqActive_ = false;
    for (int slot = 0; slot < model::kMixerSlots; ++slot) {
        for (int p = 0; p < model::kRackParams; ++p) {
            mixerParamChanged(slot, p, true);
        }
    }
    for (int t = 0; t < model::kTrackCount; ++t) {
        for (int s = 0; s < model::kRackSlots; ++s) {
            if (Effect* e = activeEffect(t, s)) {
                e->reset(sampleRate_, live_[static_cast<std::size_t>(t)].slots[static_cast<std::size_t>(s)].params.data());
            }
        }
    }
}

// Every play starts the same way, whatever played before (M4.1): voices silent,
// strips and returns at their targets, effects cleared, sub-blocks counted from
// here. An export of a song is therefore bit-identical to playing it live.
void Engine::resetForPlay() noexcept
{
    for (TrackVoices& tv : voices_) {
        tv = TrackVoices{};
    }
    returnA_ = Glide{};
    returnB_ = Glide{};
    masterVolume_ = Glide{};
    playArmed_ = true;
    songEnded_.store(false, std::memory_order_release);
    resetRacks();
}

void Engine::applySampleSwaps() noexcept
{
    SampleSwap swap;
    while (sampleSwaps_.tryPop(swap)) {
        if (swap.slot >= model::kSampleSlots) {
            continue;
        }
        const SampleData* old = samples_[swap.slot];
        samples_[swap.slot] = swap.data;
        if (old != nullptr) {
            for (TrackVoices& tv : voices_) { // nothing may play it once the UI can free it
                tv.main.dropSample(old);
                tv.tail.dropSample(old);
            }
            retired_.tryPush(old); // cannot fail: at most SampleLibrary::kMaxInFlight are outstanding
        }
    }
}

void Engine::applyWaveSwaps() noexcept
{
    WaveSwap swap;
    while (waveSwaps_.tryPop(swap)) {
        if (swap.wave >= model::kWaveCount) {
            continue;
        }
        const DrawnWaveTables* old = waves_[swap.wave];
        waves_[swap.wave] = swap.tables;
        if (old != nullptr) {
            for (TrackVoices& tv : voices_) { // playing notes follow the edit
                tv.main.replaceWave(old, swap.tables);
                tv.tail.replaceWave(old, swap.tables);
            }
            retiredWaves_.tryPush(old); // sized so it never fills
        }
    }
}

void Engine::applyEdits() noexcept
{
    // Drain everything queued so far: edits always land at a block boundary.
    model::EditOp op;
    std::uint64_t applied = 0;
    while (edits_.tryPop(op)) {
        if (!model::apply(*mirror_, op)) {
            continue;
        }
        ++applied;
        // A rack edit changes what plays now: copy the bytes into the live racks too.
        const model::EditTarget target = model::classify(op.offset);
        if (target.pool == model::Pool::Mixer) {
            const std::size_t rel = op.offset - offsetof(model::Song, mixer);
            if (rel + op.length <= sizeof(liveMixer_)) {
                std::memcpy(reinterpret_cast<std::uint8_t*>(&liveMixer_) + rel, op.after.data(), op.length);
                const int slot = static_cast<int>(rel / sizeof(model::RackSlot));
                const std::size_t first = rel % sizeof(model::RackSlot);
                const std::size_t paramsAt = offsetof(model::RackSlot, params);
                for (std::size_t b = first; b < first + op.length && b < sizeof(model::RackSlot); ++b) {
                    if (b >= paramsAt) {
                        mixerParamChanged(slot, static_cast<int>(b - paramsAt), false);
                    }
                }
            }
        }
        if (target.pool == model::Pool::Racks) {
            const std::size_t base = offsetof(model::Song, racks);
            const std::size_t rel = op.offset - base;
            if (rel + op.length <= sizeof(live_)) {
                std::memcpy(reinterpret_cast<std::uint8_t*>(live_.data()) + rel, op.after.data(), op.length);
                const std::size_t inRack = rel % sizeof(model::Rack);
                const int slot = static_cast<int>(inRack / sizeof(model::RackSlot)); // 0 = strip
                const std::size_t first = inRack % sizeof(model::RackSlot);
                const std::size_t paramsAt = offsetof(model::RackSlot, params);
                for (std::size_t b = first; b < first + op.length && b < sizeof(model::RackSlot); ++b) {
                    if (b >= paramsAt) {
                        rackParamChanged(target.index, slot, static_cast<int>(b - paramsAt));
                    }
                }
            }
        }
    }
    if (applied != 0) {
        editsApplied_.fetch_add(applied, std::memory_order_release);
    }
}

Levels Engine::takeLevels() noexcept
{
    return {std::bit_cast<float>(peakLeftBits_.exchange(0, std::memory_order_relaxed)),
            std::bit_cast<float>(peakRightBits_.exchange(0, std::memory_order_relaxed))};
}

void Engine::raisePeak(std::atomic<std::uint32_t>& slot, float value) noexcept
{
    // Non-negative floats order the same as their bit patterns.
    const std::uint32_t bits = std::bit_cast<std::uint32_t>(value);
    std::uint32_t current = slot.load(std::memory_order_relaxed);
    while (bits > current && !slot.compare_exchange_weak(current, bits, std::memory_order_relaxed)) {
    }
}

void Engine::applyCommands() noexcept
{
    Command c;
    while (commands_.tryPop(c)) {
        switch (c.type) {
        case Command::Type::ToneOn: gainTarget_ = kToneAmplitude; break;
        case Command::Type::ToneOff: gainTarget_ = 0.0f; break;
        case Command::Type::SetToneFrequency:
            frequency_ = std::clamp(static_cast<double>(c.value), 20.0, sampleRate_ * 0.45);
            break;
        case Command::Type::Play:
            resetForPlay();
            sequencer_.play(*mirror_, static_cast<int>(c.value));
            break;
        case Command::Type::PlaySongOnce:
            resetForPlay();
            sequencer_.play(*mirror_, static_cast<int>(c.value), true);
            break;
        case Command::Type::PlayPhrase:
            resetForPlay();
            sequencer_.playPhrase(*mirror_, c.track, static_cast<int>(c.value));
            break;
        case Command::Type::PlayChain:
            resetForPlay();
            sequencer_.playChain(*mirror_, c.track, static_cast<int>(c.value));
            break;
        case Command::Type::PlayTable:
            resetForPlay();
            sequencer_.playTable(*mirror_, c.track, c.instrument, static_cast<int>(c.value), c.table);
            break;
        case Command::Type::PreviewNote: {
            StepEvent e;
            e.track = c.track;
            e.action = StepEvent::NoteAction::NoteOn;
            e.note = static_cast<std::uint8_t>(std::clamp(static_cast<int>(c.value), 0, model::kNoteCount - 1));
            e.instrument = c.instrument;
            handleEvent(e); // starts at the beginning of this block
            break;
        }
        case Command::Type::Stop:
            sequencer_.stop();
            for (TrackVoices& tv : voices_) {
                tv.main.release(); // also ends previews, which the sequencer does not own
            }
            break;
        }
    }
}

float Engine::takeTrackPeak(int track) noexcept
{
    if (track < 0 || track >= model::kTrackCount) {
        return 0.0f;
    }
    return std::bit_cast<float>(trackPeakBits_[static_cast<std::size_t>(track)].exchange(0, std::memory_order_relaxed));
}

void Engine::Glide::aim(float t, int frames) noexcept
{
    if (value < 0.0f) {
        value = t; // first use: no ramp from silence
    }
    if (t != target || step == 0.0f) {
        target = t;
        step = std::fabs(target - value) / static_cast<float>(std::max(1, frames));
    }
}

float Engine::Glide::next() noexcept
{
    if (value < target) {
        value = std::min(value + step, target);
    } else if (value > target) {
        value = std::max(value - step, target);
    }
    return value;
}

// A live mixer value changed (edit, FX column, play reset): tell the processor.
void Engine::mixerParamChanged(int slot, int param, bool snap) noexcept
{
    if (slot < 0 || slot >= model::kMixerSlots || param < 0 || param >= model::kRackParams) {
        return;
    }
    const auto& params = liveMixer_.slots[static_cast<std::size_t>(slot)].params;
    const std::uint8_t v = params[static_cast<std::size_t>(param)];
    if (slot == model::kBusA) {
        busDelay_->setParam(param, v, snap);
    } else if (slot == model::kBusB) {
        reverb_->setParam(param, v, snap);
    } else if (param < 4) {
        masterEq_->setParam(param, v, snap);
        masterEqActive_ = masterEqActive_ || ((param == 2) ? false : v != 0x80);
    } else if (param < 7) {
        const EffectInfo& info = mixerInfo(model::kMaster);
        limiter_.set(paramValue(info.params[4], params[4]), paramValue(info.params[5], params[5]),
                     paramValue(info.params[6], params[6]));
    }
}

void Engine::publishRack() noexcept
{
    for (int slot = 0; slot < model::kMixerSlots; ++slot) {
        for (int p = 0; p < model::kRackParams; ++p) {
            liveMixerParams_[static_cast<std::size_t>(slot * model::kRackParams + p)].store(
                liveMixer_.slots[static_cast<std::size_t>(slot)].params[static_cast<std::size_t>(p)], std::memory_order_relaxed);
        }
    }
    for (int t = 0; t < model::kTrackCount; ++t) {
        const model::Rack& r = live_[static_cast<std::size_t>(t)];
        for (int slot = 0; slot <= model::kRackSlots; ++slot) {
            const auto& params = slot == 0 ? r.strip.params : r.slots[static_cast<std::size_t>(slot - 1)].params;
            for (int p = 0; p < model::kRackParams; ++p) {
                liveParams_[static_cast<std::size_t>((t * (model::kRackSlots + 1) + slot) * model::kRackParams + p)].store(
                    params[static_cast<std::size_t>(p)], std::memory_order_relaxed);
            }
        }
    }
}

void Engine::publishPositions() noexcept
{
    publishRack();
    mode_.store(static_cast<std::uint8_t>(sequencer_.mode()), std::memory_order_relaxed);
    for (int i = 0; i < model::kTrackCount; ++i) {
        const TrackPosition p = sequencer_.position(i);
        const std::uint32_t packed = (p.playing ? 0x01000000u : 0u) | (std::uint32_t{p.songRow} << 16) |
                                     (std::uint32_t{p.chainStep} << 8) | std::uint32_t{p.phraseStep};
        positions_[static_cast<std::size_t>(i)].store(packed, std::memory_order_relaxed);
        const TrackVoices& tv = voices_[static_cast<std::size_t>(i)];
        const std::uint8_t note = tv.main.active() && !tv.main.releasing() ? tv.note : model::kEmpty;
        chainInfo_[static_cast<std::size_t>(i)].store(p.chain, std::memory_order_relaxed);
        trackInfo_[static_cast<std::size_t>(i)].store((std::uint32_t{p.tableRow} << 24) | (std::uint32_t{p.table} << 16) |
                                                          (std::uint32_t{p.phrase} << 8) | note,
                                                       std::memory_order_relaxed);
    }
}

std::uint8_t Engine::soundingNote(int track) const noexcept
{
    if (track < 0 || track >= model::kTrackCount) {
        return model::kEmpty;
    }
    return static_cast<std::uint8_t>(trackInfo_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed));
}

TrackPosition Engine::playPosition(int track) const noexcept
{
    TrackPosition p;
    if (track < 0 || track >= model::kTrackCount) {
        return p;
    }
    const std::uint32_t v = positions_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed);
    p.playing = (v & 0x01000000u) != 0;
    p.songRow = static_cast<std::uint8_t>(v >> 16);
    p.chainStep = static_cast<std::uint8_t>(v >> 8);
    p.phraseStep = static_cast<std::uint8_t>(v);
    const std::uint32_t info = trackInfo_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed);
    p.phrase = p.playing ? static_cast<std::uint8_t>(info >> 8) : model::kEmpty;
    p.table = static_cast<std::uint8_t>(info >> 16);
    p.tableRow = static_cast<std::uint8_t>((info >> 24) & 0x0F);
    p.chain = chainInfo_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed);
    return p;
}

void Engine::captureScope(float mono) noexcept
{
    if (scopeArmed_) {
        // Wait for a rising zero crossing so the trace stands still; give up
        // after one capture span so silence still produces frames.
        const bool rising = scopePrev_ < 0.0f && mono >= 0.0f;
        scopePrev_ = mono;
        if (!rising && ++scopeWait_ < 64 * kScopeDecimation) {
            return;
        }
        scopeArmed_ = false;
        scopeWait_ = 0;
        scopeDecim_ = 0;
        scopeFill_ = 0;
    }
    if (scopeDecim_++ % kScopeDecimation != 0) {
        return;
    }
    const float scaled = std::clamp(mono * 127.0f, -127.0f, 127.0f);
    scopeFrame_.samples[static_cast<std::size_t>(scopeFill_++)] = static_cast<std::int8_t>(scaled);
    if (scopeFill_ == static_cast<int>(scopeFrame_.samples.size())) {
        scope_.tryPush(scopeFrame_); // if the UI is behind, drop the frame
        scopeArmed_ = true;
        scopePrev_ = mono;
    }
}

void Engine::process(float* out, int frames) noexcept
{
    applyEdits(); // even for an empty block, so edits never wait for audio
    applySampleSwaps();
    applyEffectSwaps();
    applyWaveSwaps();
    if (frames <= 0 || out == nullptr) {
        return;
    }
    applyCommands();

    // The engine always renders whole sub-blocks of kSubBlock frames and hands
    // out what the device asks for, keeping the rest for the next call (M4.1).
    // Every sub-block therefore sees the same events, edits and commands
    // whatever the device's buffer size, so the output is identical for any
    // buffer size, and a play starts at a sub-block boundary: an export equals
    // live playback. Commands and edits take effect from the next sub-block
    // rendered, at most kSubBlock - 1 frames after the frames already rendered.
    playStartedAt_ = -1;
    float peakL = 0.0f;
    float peakR = 0.0f;
    int done = 0;
    while (done < frames) {
        if (heldFrames_ == 0) {
            if (playArmed_) {
                playStartedAt_ = done; // the play's first frame is the first of this sub-block
                playStartFrame_ = framesRendered_;
                playArmed_ = false;
            }
            tapOffset_ = done;
            renderSubBlock(held_.data(), kSubBlock, peakL, peakR);
            framesRendered_ += static_cast<std::uint64_t>(kSubBlock);
            heldAt_ = 0;
            heldFrames_ = kSubBlock;
        }
        const int n = std::min(heldFrames_, frames - done);
        std::copy_n(held_.data() + static_cast<std::ptrdiff_t>(heldAt_) * 2, n * 2, out + static_cast<std::ptrdiff_t>(done) * 2);
        heldAt_ += n;
        heldFrames_ -= n;
        done += n;
    }
    publishPositions();
    raisePeak(peakLeftBits_, peakL);
    raisePeak(peakRightBits_, peakR);
}

// --- Voices -----------------------------------------------------------------------

void Engine::handleEvent(const StepEvent& e) noexcept
{
    if (e.track >= model::kTrackCount) {
        return;
    }
    TrackVoices& tv = voices_[e.track];
    // FX column: set one live rack parameter (strip or effect) until changed or play restarts.
    if (model::fxAddressValid(e.fxAddress)) {
        const int slot = model::fxSlot(e.fxAddress);
        const int param = model::fxParam(e.fxAddress);
        if (slot >= model::kFxSlotBusA) {
            const int m = slot - model::kFxSlotBusA; // 9 send A, A send B, B master
            liveMixer_.slots[static_cast<std::size_t>(m)].params[static_cast<std::size_t>(param)] = e.fxValue;
            mixerParamChanged(m, param, false);
        } else {
            model::Rack& rack = live_[e.track];
            (slot == 0 ? rack.strip : rack.slots[static_cast<std::size_t>(slot - 1)]).params[static_cast<std::size_t>(param)] = e.fxValue;
            rackParamChanged(e.track, slot, param);
        }
    }
    // Level FF is exactly unity, so songs without commands render as before.
    const auto levelGain = [](std::uint8_t level) { return level == 0xFF ? 1.0f : static_cast<float>(level) / 255.0f; };

    switch (e.action) {
    case StepEvent::NoteAction::NoteOn: {
        if (e.legato && tv.main.active() && !tv.main.releasing()) {
            // 0G: same voice, new note; the pitch offset carries it from the old one.
            tv.main.setNote(e.note);
            tv.note = e.note;
            if (e.hasVolume) {
                tv.columnGain = volumeGain(e.volume);
            }
            break;
        }
        // The old note becomes the tail and fades out: no click on retrigger.
        if (tv.main.active()) {
            tv.tail = tv.main;
            tv.tail.release();
        }
        tv.main.stop();
        if (e.instrument >= model::kInstrumentCount) {
            break; // no instrument chosen yet: silence
        }
        const model::Instrument& inst = mirror_->instruments[e.instrument];
        tv.columnGain = e.hasVolume ? volumeGain(e.volume) : 1.0f;
        tv.level = e.level;
        if (inst.type == model::InstrumentType::Sample) {
            const SampleParams p = readSampleParams(inst);
            const SampleData* data = p.sampleSlot < model::kSampleSlots ? samples_[p.sampleSlot] : nullptr;
            tv.instrumentGain = volumeGain(p.volume);
            tv.main.startSample(data, p, e.note, tv.instrumentGain * tv.columnGain * levelGain(e.level), sampleRate_,
                                e.sampleOffset, readEnvelope(inst));
        } else if (isChip(inst.type)) {
            const ChipParams p = readChipParams(inst);
            tv.instrumentGain = volumeGain(p.volume);
            const DrawnWaveTables* drawn = inst.type == model::InstrumentType::Wave && isDrawnWave(p.shape)
                                               ? waves_[static_cast<std::size_t>(p.shape - kWaveDrawnFirst)]
                                               : nullptr;
            tv.main.startChip(inst.type, p, readEnvelope(inst), e.note,
                              tv.instrumentGain * tv.columnGain * levelGain(e.level), sampleRate_, drawn);
        } else {
            break; // NONE (and MIDI, M4): silence
        }
        tv.note = e.note;
        break;
    }
    case StepEvent::NoteAction::NoteOff:
        tv.main.release();
        return;
    case StepEvent::NoteAction::None:
        if (e.hasVolume) {
            tv.columnGain = volumeGain(e.volume);
        }
        break;
    }
    if (!tv.main.active()) {
        return;
    }
    // Command modulation applies to the sounding note (from its first sample on a NoteOn).
    tv.main.setPitch(static_cast<double>(e.pitch) / 16.0);
    if (e.action == StepEvent::NoteAction::None || e.legato) {
        if (e.hasVolume || e.level != tv.level) {
            tv.level = e.level;
            tv.main.setGain(tv.instrumentGain * tv.columnGain * levelGain(e.level)); // glides: no zipper
        }
    }
}

void Engine::renderVoices(int from, int to) noexcept
{
    if (to <= from) {
        return;
    }
    for (std::size_t t = 0; t < voices_.size(); ++t) {
        TrackVoices& tv = voices_[t];
        float* buf = trackBuffers_[t].data() + static_cast<std::ptrdiff_t>(from) * 2;
        if (tv.main.active() || tv.tail.active()) {
            tv.soundedThisBlock = true; // checked before rendering: a voice may finish inside
            tv.main.render(buf, to - from);
            tv.tail.render(buf, to - from);
        }
        // Rack slots 1-8 in order, on this stretch (events between stretches are
        // sample-accurate). They run even on a silent track: delays and reverbs ring on.
        for (int s = 0; s < model::kRackSlots; ++s) {
            if (Effect* e = activeEffect(static_cast<int>(t), s)) {
                e->process(buf, to - from);
                tv.soundedThisBlock = true;
            }
        }
    }
}

namespace {

// Channel-strip pan as a balance: centre (80) leaves both sides at unity,
// 00 silences the right, FF silences the left.
void panGains(std::uint8_t pan, float& left, float& right) noexcept
{
    if (pan <= 0x80) {
        left = 1.0f;
        right = static_cast<float>(pan) / 128.0f;
    } else {
        right = 1.0f;
        left = static_cast<float>(0xFF - pan) / 127.0f;
    }
}

// Unity below the threshold; above it a smooth curve that never exceeds 1.0.
// A safety net, not a mastering limiter (that arrives with the master bus in M3.5).
float safetyClip(float x) noexcept
{
    const float a = std::fabs(x);
    if (a <= Engine::kClipThreshold) {
        return x;
    }
    const float room = 1.0f - Engine::kClipThreshold;
    const float shaped = Engine::kClipThreshold + room * std::tanh((a - Engine::kClipThreshold) / room);
    return x < 0.0f ? -shaped : shaped;
}

void glide(float& value, float target, float step) noexcept
{
    if (value < target) {
        value = std::min(value + step, target);
    } else if (value > target) {
        value = std::max(value - step, target);
    }
}

} // namespace

// Send busses back into the mix, then the master: EQ, limiter, volume (decision 0030).
// With the default mixer every step is exactly a no-op.
void Engine::renderMaster(int frames) noexcept
{
    busDelay_->process(busA_.data(), frames);
    reverb_->process(busB_.data(), frames);
    const auto& a = liveMixer_.slots[model::kBusA].params;
    const auto& b = liveMixer_.slots[model::kBusB].params;
    const auto& m = liveMixer_.slots[model::kMaster].params;
    returnA_.aim(volumeGain(a[3]), kSubBlock);
    returnB_.aim(volumeGain(b[3]), kSubBlock);
    auto tap = [&](int which) {
        return taps_ != nullptr && taps_->buffers[static_cast<std::size_t>(which)] != nullptr
                   ? taps_->buffers[static_cast<std::size_t>(which)] + static_cast<std::ptrdiff_t>(tapOffset_) * 2
                   : nullptr;
    };
    float* stemA = tap(StemTaps::kSendA);
    float* stemB = tap(StemTaps::kSendB);
    for (int f = 0; f < frames; ++f) {
        const float ga = returnA_.next();
        const float gb = returnB_.next();
        for (int c = 0; c < 2; ++c) {
            const auto i = static_cast<std::size_t>(2 * f + c);
            const float ra = busA_[i] * ga;
            const float rb = busB_[i] * gb;
            mix_[i] += ra + rb;
            if (stemA != nullptr) {
                stemA[i] = ra;
            }
            if (stemB != nullptr) {
                stemB[i] = rb;
            }
        }
    }
    if (masterEqActive_) {
        masterEq_->process(mix_.data(), frames);
    }
    limiter_.process(mix_.data(), frames);
    limiterReduction_.store(limiter_.gainReductionDb(), std::memory_order_relaxed);
    masterVolume_.aim(volumeGain(m[7]), kSubBlock);
    if (masterVolume_.value != 1.0f || masterVolume_.target != 1.0f) {
        for (int f = 0; f < frames; ++f) {
            const float g = masterVolume_.next();
            mix_[static_cast<std::size_t>(2 * f)] *= g;
            mix_[static_cast<std::size_t>(2 * f + 1)] *= g;
        }
    }
}

void Engine::renderSubBlock(float* out, int frames, float& peakL, float& peakR) noexcept
{
    lastEventCount_ = sequencer_.advance(*mirror_, frames, events_);
    eventsTotal_.fetch_add(static_cast<std::uint64_t>(lastEventCount_), std::memory_order_relaxed);
    if (sequencer_.songEnded() && !songEnded_.load(std::memory_order_relaxed)) {
        songLength_ = framesRendered_ - playStartFrame_ + sequencer_.endFrame();
        songEnded_.store(true, std::memory_order_release);
    }

    for (std::size_t t = 0; t < voices_.size(); ++t) {
        std::fill_n(trackBuffers_[t].begin(), frames * 2, 0.0f);
        voices_[t].soundedThisBlock = false;
    }

    // Render voices up to each event, apply it, carry on: sample-accurate.
    int pos = 0;
    for (int i = 0; i < lastEventCount_; ++i) {
        const StepEvent& e = events_[static_cast<std::size_t>(i)];
        const int at = std::min(static_cast<int>(e.frame), frames);
        renderVoices(pos, at);
        pos = std::max(pos, at);
        handleEvent(e);
    }
    renderVoices(pos, frames);

    // Channel strips into the master bus and the two send busses.
    std::fill_n(mix_.begin(), frames * 2, 0.0f);
    std::fill_n(busA_.begin(), frames * 2, 0.0f);
    std::fill_n(busB_.begin(), frames * 2, 0.0f);
    for (std::size_t t = 0; t < voices_.size(); ++t) {
        TrackVoices& tv = voices_[t];
        const model::RackSlot& strip = live_[t].strip;
        float* stem = taps_ != nullptr && taps_->buffers[t] != nullptr ? taps_->buffers[t] + static_cast<std::ptrdiff_t>(tapOffset_) * 2 : nullptr;
        if (stem != nullptr) {
            std::fill_n(stem, frames * 2, 0.0f);
        }
        float panL = 1.0f;
        float panR = 1.0f;
        panGains(strip.params[model::kStripPan], panL, panR);
        const float vol = volumeGain(strip.params[model::kStripVolume]);
        const float targetL = vol * panL;
        const float targetR = vol * panR;
        if (tv.stripLeftTarget < 0.0f) { // first block: start at the target, no ramp from silence
            tv.stripLeft = targetL;
            tv.stripRight = targetR;
        }
        if (targetL != tv.stripLeftTarget || targetR != tv.stripRightTarget) {
            // Glide over one sub-block's worth of frames, at a fixed rate per frame.
            tv.stripLeftStep = std::fabs(targetL - tv.stripLeft) / static_cast<float>(kSubBlock);
            tv.stripRightStep = std::fabs(targetR - tv.stripRight) / static_cast<float>(kSubBlock);
            tv.stripLeftTarget = targetL;
            tv.stripRightTarget = targetR;
        }
        tv.sendA.aim(volumeGain(strip.params[model::kStripSendA]), kSubBlock);
        tv.sendB.aim(volumeGain(strip.params[model::kStripSendB]), kSubBlock);
        if (!tv.soundedThisBlock) {
            tv.stripLeft = targetL; // silent this block: nothing to mix, and no glide needed
            tv.stripRight = targetR;
            tv.sendA.value = tv.sendA.target;
            tv.sendB.value = tv.sendB.target;
            continue;
        }
        float* in = trackBuffers_[t].data();
        const std::uint8_t width = strip.params[model::kStripWidth];
        if (width != 0xFF) { // narrow the stereo image: side x width (FF leaves it untouched)
            const float w = static_cast<float>(width) / 255.0f;
            for (int f = 0; f < frames; ++f) {
                const float mid = 0.5f * (in[2 * f] + in[2 * f + 1]);
                const float side = 0.5f * (in[2 * f] - in[2 * f + 1]) * w;
                in[2 * f] = mid + side;
                in[2 * f + 1] = mid - side;
            }
        }
        float peak = 0.0f;
        for (int f = 0; f < frames; ++f) {
            glide(tv.stripLeft, targetL, tv.stripLeftStep);
            glide(tv.stripRight, targetR, tv.stripRightStep);
            const float l = in[2 * f] * tv.stripLeft;
            const float rr = in[2 * f + 1] * tv.stripRight;
            mix_[static_cast<std::size_t>(2 * f)] += l;
            mix_[static_cast<std::size_t>(2 * f + 1)] += rr;
            if (stem != nullptr) {
                stem[2 * f] = l;
                stem[2 * f + 1] = rr;
            }
            const float a = tv.sendA.next();
            const float b = tv.sendB.next();
            busA_[static_cast<std::size_t>(2 * f)] += l * a; // post-fader sends
            busA_[static_cast<std::size_t>(2 * f + 1)] += rr * a;
            busB_[static_cast<std::size_t>(2 * f)] += l * b;
            busB_[static_cast<std::size_t>(2 * f + 1)] += rr * b;
            peak = std::max(peak, std::max(std::fabs(l), std::fabs(rr)));
        }
        raisePeak(trackPeakBits_[t], peak);
    }

    renderMaster(frames);

    renderTone(mix_.data(), frames);

    for (int f = 0; f < frames; ++f) {
        const float l = safetyClip(mix_[static_cast<std::size_t>(2 * f)]);
        const float r = safetyClip(mix_[static_cast<std::size_t>(2 * f + 1)]);
        out[2 * f] = l;
        out[2 * f + 1] = r;
        peakL = std::max(peakL, std::fabs(l));
        peakR = std::max(peakR, std::fabs(r));
        captureScope(0.5f * (l + r));
    }
}

// The M0 test tone, added to the master bus.
void Engine::renderTone(float* mix, int frames) noexcept
{
    const double increment = frequency_ / static_cast<double>(sampleRate_);
    for (int i = 0; i < frames; ++i) {
        if (gain_ < gainTarget_) {
            gain_ = std::min(gain_ + gainStep_, gainTarget_);
        } else if (gain_ > gainTarget_) {
            gain_ = std::max(gain_ - gainStep_, gainTarget_);
        }

        float s = 0.0f;
        if (gain_ > 0.0f) {
            s = gain_ * static_cast<float>(std::sin(kTwoPi * phase_));
            phase_ += increment;
            phase_ -= std::floor(phase_);
        } else {
            phase_ = 0.0; // restart at zero: the next fade-in starts cleanly
        }

        mix[2 * i] += s;
        mix[2 * i + 1] += s;
    }
}

} // namespace tracker::engine
