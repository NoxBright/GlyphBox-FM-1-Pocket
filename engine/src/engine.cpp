#include "tracker/engine/engine.hpp"

#include "tracker/engine/denormals.hpp"
#include "tracker/engine/rack/effect_info.hpp"
#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/rack/effects.hpp"
#include "tracker/engine/synth/ceph_params.hpp"
#include "tracker/engine/synth/chip_params.hpp"
#include "tracker/engine/synth/midi_params.hpp"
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
    : sampleRate_(sampleRate > 0 ? usableSampleRate(sampleRate) : 48000),
      mirror_(std::make_unique<model::Song>()),
      sequencer_(sampleRate_)
{
    gainStep_ = kToneAmplitude / (kFadeSeconds * static_cast<float>(sampleRate_));
    WaveTables::instance(); // built here, on the UI thread, never on the audio thread
    SincTables::instance();
    for (BeatRepeat& r : repeats_) {
        r.buffer.assign(static_cast<std::size_t>(sampleRate_) * 2, 0.0f); // a second: 0B's longest slice
    }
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
    midiForget();
    // Nothing is sounding until the audio thread says otherwise (0 would read as note C-0).
    for (std::size_t i = 0; i < trackInfo_.size(); ++i) {
        trackInfo_[i].store((std::uint32_t{model::kEmpty} << 16) | (std::uint32_t{model::kEmpty} << 8) | model::kEmpty,
                            std::memory_order_relaxed);
        chainInfo_[i].store(model::kEmpty, std::memory_order_relaxed);
        liveQueued_[i].store(kLiveNone, std::memory_order_relaxed);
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
    midiAllOff(framesRendered_);
    midiForget(); // a play sends program, bend and volume afresh: the same MIDI every time
    for (MidiTrack& mt : midiTracks_) {
        mt.programOverride = -1; // ZP lasts until the next play
    }
    for (TrackVoices& tv : voices_) {
        tv.reset();
    }
    for (BeatRepeat& r : repeats_) {
        r.phase = BeatRepeat::Phase::Idle;
        r.startAt = -1;
        r.liveGain = 1.0f;
        r.oldOut = 0;
    }
    returnA_ = Glide{};
    returnB_ = Glide{};
    masterVolume_ = Glide{};
    playArmed_ = true;
    songEnded_.store(false, std::memory_order_release);
    if (clockOutStarted_) {
        pushClockOut(MidiOutEvent::Kind::Stop, framesRendered_); // a new play restarts the master clock
        clockOutStarted_ = false;
    }
    follow_.playing = false;
    resetRacks();
}

// --- MIDI clock (M4.2, decision 0034) ---------------------------------------------------

void Engine::pushClockOut(MidiOutEvent::Kind kind, std::uint64_t frame) noexcept
{
    if (clockOutOn_.load(std::memory_order_relaxed)) {
        MidiOutEvent e;
        e.kind = kind;
        e.frame = frame;
        midiOut_.tryPush(e); // nobody taking them: they are dropped, never block
    }
}

// --- MIDI out instruments (M4.3, decision 0035) -----------------------------------------

void Engine::pushMidi(std::uint64_t frame, std::uint8_t status, std::uint8_t a, std::uint8_t b, std::uint8_t size) noexcept
{
    if (notesOutOn_.load(std::memory_order_relaxed)) {
        MidiOutEvent e;
        e.kind = MidiOutEvent::Kind::Message;
        e.size = size;
        e.bytes = {status, a, b};
        e.frame = frame;
        midiOut_.tryPush(e); // nobody taking them: dropped, never block
    }
}

void Engine::midiForget() noexcept
{
    midiProgram_.fill(-1);
    midiBend_.fill(-1);
    midiLevel_.fill(-1);
}

// Notes on and off, counted per channel and note (M5.D4): when two tracks hold
// the same note on the same channel, the note-off goes out only when the last
// of them lets go, so one track never cuts off another's note.
void Engine::midiNoteOn(std::uint8_t channel, std::uint8_t note, std::uint8_t velocity, std::uint64_t frame) noexcept
{
    pushMidi(frame, static_cast<std::uint8_t>(0x90 | channel), note, velocity);
    std::uint8_t& held = midiHeld_[static_cast<std::size_t>(channel) * 128 + note];
    held = static_cast<std::uint8_t>(std::min(255, held + 1));
}

void Engine::midiNoteOff(std::uint8_t channel, std::uint8_t note, std::uint64_t frame) noexcept
{
    std::uint8_t& held = midiHeld_[static_cast<std::size_t>(channel) * 128 + note];
    if (held > 0) {
        --held;
    }
    if (held == 0) {
        pushMidi(frame, static_cast<std::uint8_t>(0x80 | channel), note, 0x40);
    }
}

void Engine::midiRelease(MidiTrack& mt, std::uint64_t frame) noexcept
{
    if (mt.note >= 0) {
        midiNoteOff(mt.channel, static_cast<std::uint8_t>(mt.note), frame);
        mt.note = -1;
    }
}

void Engine::midiAllOff(std::uint64_t frame) noexcept
{
    for (MidiTrack& mt : midiTracks_) {
        midiRelease(mt, frame);
    }
    midiHeld_.fill(0);
}

// The sounding note follows the track's pitch offset and level: bend within the
// range, new notes beyond it, and the volume CC.
void Engine::midiModulate(MidiTrack& mt, std::int16_t pitch, std::uint8_t level, std::uint64_t frame) noexcept
{
    const std::uint8_t ch = mt.channel;
    if (mt.volumeCc != 0) {
        const int value = midiLevel(mt.volume, level);
        if (midiLevel_[ch] != value) {
            pushMidi(frame, static_cast<std::uint8_t>(0xB0 | ch), mt.volumeCc, static_cast<std::uint8_t>(value));
            midiLevel_[ch] = value;
        }
    }
    const MidiPitch p = midiPitch(mt.base, pitch, mt.bendRange);
    if (mt.bendRange != 0 && midiBend_[ch] != p.bend) {
        pushMidi(frame, static_cast<std::uint8_t>(0xE0 | ch), static_cast<std::uint8_t>(p.bend & 0x7F),
                 static_cast<std::uint8_t>(p.bend >> 7));
        midiBend_[ch] = p.bend;
    }
    if (mt.note >= 0 && mt.note != p.note) {
        // Legato: the new note starts before the old one ends.
        midiNoteOn(ch, p.note, mt.velocity, frame);
        midiNoteOff(ch, static_cast<std::uint8_t>(mt.note), frame);
        mt.note = p.note;
    }
}

// What a step means for MIDI: one note per track, like every voice.
void Engine::midiEvent(const StepEvent& e) noexcept
{
    MidiTrack& mt = midiTracks_[e.track];
    const std::uint64_t at = framesRendered_ + e.frame;
    const model::Instrument* inst = e.instrument < model::kInstrumentCount ? &mirror_->instruments[e.instrument] : nullptr;
    const bool midi = inst != nullptr && inst->type == model::InstrumentType::MidiOut;
    if (midi && e.midiCc >= 0) {
        const MidiParams p = readMidiParams(*inst);
        pushMidi(at, static_cast<std::uint8_t>(0xB0 | p.channel), p.cc, static_cast<std::uint8_t>(e.midiCc));
    }
    if (midi && e.midiProgram >= 0) {
        // ZP (decision 0047): this track's notes use the program from now on. With a note on the
        // step it goes out with the note (after the old note's release); without one, at once.
        mt.programOverride = e.midiProgram;
        if (e.action != StepEvent::NoteAction::NoteOn) {
            const std::uint8_t ch = readMidiParams(*inst).channel;
            if (midiProgram_[ch] != e.midiProgram) {
                pushMidi(at, static_cast<std::uint8_t>(0xC0 | ch), static_cast<std::uint8_t>(e.midiProgram), 0, 2);
                midiProgram_[ch] = e.midiProgram;
            }
        }
    }
    switch (e.action) {
    case StepEvent::NoteAction::NoteOn: {
        if (e.legato && mt.note >= 0 && midi) {
            mt.base = e.note; // 0G: the pitch offset carries it from the old note (MIDI to MIDI only)
            if (e.hasVolume) {
                mt.volume = e.volume;
            }
            break;
        }
        midiRelease(mt, at);
        if (!midi) {
            return;
        }
        const MidiParams p = readMidiParams(*inst);
        mt.channel = p.channel;
        mt.base = e.note;
        mt.bendRange = p.bendRange;
        mt.volumeCc = p.volumeCc;
        mt.volume = e.hasVolume ? e.volume : std::uint8_t{0xFF};
        // The level scales the velocity too, so a fading retrigger (0R) plays softer.
        mt.velocity = static_cast<std::uint8_t>(std::max(1, midiVelocity(e.hasVolume, e.volume, p) * e.level / 0xFF));
        const int program = mt.programOverride >= 0 ? mt.programOverride : p.program - 1; // -1: none
        if (program >= 0 && midiProgram_[p.channel] != program) {
            pushMidi(at, static_cast<std::uint8_t>(0xC0 | p.channel), static_cast<std::uint8_t>(program), 0, 2);
            midiProgram_[p.channel] = program;
        }
        midiModulate(mt, e.pitch, e.level, at); // bend and volume before the note
        const MidiPitch pitch = midiPitch(mt.base, e.pitch, mt.bendRange);
        midiNoteOn(p.channel, pitch.note, mt.velocity, at);
        mt.note = pitch.note;
        return;
    }
    case StepEvent::NoteAction::NoteOff: midiRelease(mt, at); return;
    case StepEvent::NoteAction::None:
        if (e.hasVolume) {
            mt.volume = e.volume;
        }
        break;
    }
    if (mt.note >= 0) {
        midiModulate(mt, e.pitch, e.level, at);
    }
}

// A tick of ours started at `frame`: tell clock out, and let the follower compare.
void Engine::clockTicked(std::uint64_t frame, bool song) noexcept
{
    if (song) {
        if (!clockOutStarted_) {
            pushClockOut(MidiOutEvent::Kind::Start, frame);
            clockOutStarted_ = true;
        }
        pushClockOut(MidiOutEvent::Kind::Tick, frame);
    }
    if (follow_.playing) {
        ++follow_.ourTicks;
        follow_.ours[static_cast<std::size_t>(follow_.ourTicks % Follower::kHistory)] = frame;
        steerClock();
    }
}

// The newest tick both clocks have played: how far apart they were. Our next
// ticks get shorter or longer to close a quarter of the gap per tick.
void Engine::steerClock() noexcept
{
    Follower& f = follow_;
    if (f.period <= 0.0) {
        return;
    }
    const std::int64_t k = std::min(f.masterTicks, f.ourTicks);
    if (k < 0 || f.masterTicks - k >= Follower::kHistory || f.ourTicks - k >= Follower::kHistory) {
        // Nothing to compare (yet): at least run at the master's tempo.
        sequencer_.setExternalTickLength(static_cast<std::uint64_t>(f.period * 256.0 + 0.5));
        return;
    }
    const double ours = static_cast<double>(f.ours[static_cast<std::size_t>(k % Follower::kHistory)]);
    const double master = static_cast<double>(f.master[static_cast<std::size_t>(k % Follower::kHistory)]);
    const double error = ours - master;
    f.correction = std::clamp(-0.25 * error, -0.1 * f.period, 0.1 * f.period);
    const double length = f.period + f.correction; // within 10 % of a clamped period
    sequencer_.setExternalTickLength(static_cast<std::uint64_t>(std::max(16.0, length) * 256.0 + 0.5));
}

// A tick length in frames, kept to the song tempo range (kMinTempo-kMaxTempo BPM).
double Engine::clampTickPeriod(double frames) const noexcept
{
    const double perMinute = static_cast<double>(sampleRate_) * 60.0 / kTicksPerBeat;
    return std::clamp(frames, perMinute / model::kMaxTempo, perMinute / model::kMinTempo);
}

void Engine::applyClockIn() noexcept
{
    ClockInEvent e;
    Follower& f = follow_;
    const bool following = clockFollowOn_.load(std::memory_order_relaxed);
    while (clockIn_.tryPop(e)) {
        if (!following) {
            continue;
        }
        switch (e.kind) {
        case ClockInEvent::Kind::Tick: {
            if (f.haveLast && e.frame >= f.lastMaster) {
                const double interval = static_cast<double>(e.frame - f.lastMaster);
                // A gap (the master paused its clock) or a burst (ticks held up, then
                // arriving together) starts the tempo estimate afresh. Before there is
                // an estimate, the song's own tempo is the guide. Right after a restart
                // the old estimate is no guide, or every tick would restart it again.
                const double guide = f.period > 0.0 ? f.period : clampTickPeriod(static_cast<double>(sampleRate_) * 60.0 /
                                                                                   (mirror_->project.tempo * kTicksPerBeat));
                if (!f.refit && (interval < 0.25 * guide || interval > 4.0 * guide)) {
                    f.recentCount = 0;
                    f.refit = true;
                } else {
                    f.refit = false;
                }
            }
            // Tempo: the slope of a line through the last kFit ticks (least squares), which
            // averages out arrival jitter and follows a tempo change within a beat.
            if (f.recentCount == Follower::kFit) {
                std::copy(f.recent.begin() + 1, f.recent.end(), f.recent.begin());
                --f.recentCount;
            }
            f.recent[static_cast<std::size_t>(f.recentCount++)] = e.frame;
            if (f.recentCount >= 2) {
                const double n = f.recentCount;
                const double meanI = (n - 1.0) / 2.0;
                const double base = static_cast<double>(f.recent[0]);
                double meanX = 0.0;
                for (int i = 0; i < f.recentCount; ++i) {
                    meanX += static_cast<double>(f.recent[static_cast<std::size_t>(i)]) - base;
                }
                meanX /= n;
                double sxy = 0.0;
                double sxx = 0.0;
                for (int i = 0; i < f.recentCount; ++i) {
                    const double di = i - meanI;
                    sxy += di * (static_cast<double>(f.recent[static_cast<std::size_t>(i)]) - base - meanX);
                    sxx += di * di;
                }
                if (sxy > 0.0) {
                    // Within the tempos a song can have: a burst of ticks (a USB
                    // hiccup) must not ask for hundreds of ticks in one block.
                    f.period = clampTickPeriod(sxy / sxx);
                    externalBpm_.store(static_cast<float>(60.0 * sampleRate_ / (f.period * kTicksPerBeat)), std::memory_order_relaxed);
                }
            }
            f.lastMaster = e.frame;
            f.haveLast = true;
            if (f.playing) {
                f.masterTicks = f.awaitingFirst ? 0 : f.masterTicks + 1;
                f.awaitingFirst = false;
                f.master[static_cast<std::size_t>(f.masterTicks % Follower::kHistory)] = e.frame;
                steerClock();
            }
            break;
        }
        case ClockInEvent::Kind::Start:
        case ClockInEvent::Kind::Continue: {
            // Play the song so that our tick 0 lands where the master's first clock is due.
            const double period = f.period > 0.0 ? f.period
                                                 : static_cast<double>(sampleRate_) * 60.0 / (mirror_->project.tempo * kTicksPerBeat);
            const auto due = static_cast<std::uint64_t>(static_cast<double>(e.frame) + period);
            resetForPlay();
            sequencer_.play(*mirror_, 0);
            const std::uint64_t startsAt = framesRendered_; // the next sub-block rendered: where the play begins
            sequencer_.delayFirstTick(due > startsAt ? static_cast<std::uint32_t>(std::min<std::uint64_t>(due - startsAt, 1u << 20)) : 0u);
            sequencer_.setExternalTickLength(static_cast<std::uint64_t>(period * 256.0 + 0.5));
            f.playing = true;
            f.awaitingFirst = true;
            f.masterTicks = -1;
            f.ourTicks = -1;
            f.correction = 0.0;
            break;
        }
        case ClockInEvent::Kind::Stop:
            if (f.playing) {
                f.playing = false;
                sequencer_.stop();
                endRepeats();
            }
            break;
        }
    }
    if (!following && (f.playing || f.haveLast)) {
        f = Follower{};
        sequencer_.setExternalTickLength(0);
        externalBpm_.store(0.0f, std::memory_order_relaxed);
    }
}

void Engine::applySampleSwaps() noexcept
{
    SampleSwap swap;
    while (sampleSwaps_.tryPop(swap)) {
        if (swap.slot >= kSampleBankSlots) {
            continue;
        }
        const SampleData* old = samples_[swap.slot];
        samples_[swap.slot] = swap.data;
        if (swap.slot >= kAuditionSlot && swap.data != nullptr) {
            auditionSlot_ = swap.slot; // the next audition plays the newest
        }
        if (old != nullptr) {
            for (TrackVoices& tv : voices_) { // nothing may play it once the UI can free it
                tv.main().dropSample(old);
                tv.tail().dropSample(old);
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
                tv.main().replaceWave(old, swap.tables);
                tv.tail().replaceWave(old, swap.tables);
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
        case Command::Type::PlayPhraseOnce:
            resetForPlay();
            sequencer_.playPhrase(*mirror_, c.track, static_cast<int>(c.value), c.type == Command::Type::PlayPhraseOnce);
            break;
        case Command::Type::PlayChain:
            resetForPlay();
            sequencer_.playChain(*mirror_, c.track, static_cast<int>(c.value));
            break;
        case Command::Type::PlayTable:
            resetForPlay();
            sequencer_.playTable(*mirror_, c.track, c.instrument, static_cast<int>(c.value), c.table);
            break;
        case Command::Type::LiveQueue:
        case Command::Type::LiveQueueRow:
            if (sequencer_.mode() != PlayMode::Live) {
                resetForPlay(); // live play starts like any play: the same way every time
            }
            if (c.type == Command::Type::LiveQueue) {
                sequencer_.queueLive(*mirror_, c.track, static_cast<int>(c.value), c.atPhrase);
            } else {
                sequencer_.queueLiveRow(*mirror_, static_cast<int>(c.value));
            }
            break;
        case Command::Type::AuditionSample: {
            // The File screen's WAV, as it is: its own pitch, start to end, a fresh Sample
            // instrument's volume, no envelope to speak of (decision 0065).
            if (c.track >= voices_.size()) {
                break;
            }
            TrackVoices& tv = voices_[c.track];
            if (tv.main().active()) {
                tv.moveMainToTail(); // fade the last one out: no click
                tv.tail().release();
            }
            tv.main().stop();
            const SampleData* data = samples_[static_cast<std::size_t>(auditionSlot_)];
            if (data == nullptr) {
                break;
            }
            const SampleParams p{}; // root C-4, START 0000, END FFFF, no loop
            tv.instrumentGain = volumeGain(p.volume);
            tv.columnGain = 1.0f;
            tv.level = 0xFF;
            tv.main().startSample(data, p, p.rootNote, tv.instrumentGain, sampleRate_, 0, EnvelopeParams{});
            tv.note = p.rootNote;
            break;
        }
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
            if (clockOutStarted_) {
                pushClockOut(MidiOutEvent::Kind::Stop, framesRendered_);
                clockOutStarted_ = false;
            }
            follow_.playing = false;
            sequencer_.stop();
            for (TrackVoices& tv : voices_) {
                tv.main().release(); // also ends previews, which the sequencer does not own
            }
            endRepeats();
            midiAllOff(framesRendered_);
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
                     paramValue(info.params[6], params[6]), snap);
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
        liveQueued_[static_cast<std::size_t>(i)].store(p.queued, std::memory_order_relaxed);
        liveAtPhrase_[static_cast<std::size_t>(i)].store(p.queuedAtPhrase, std::memory_order_relaxed);
        const std::uint32_t packed = (p.playing ? 0x01000000u : 0u) | (std::uint32_t{p.songRow} << 16) |
                                     (std::uint32_t{p.chainStep} << 8) | std::uint32_t{p.phraseStep};
        positions_[static_cast<std::size_t>(i)].store(packed, std::memory_order_relaxed);
        const TrackVoices& tv = voices_[static_cast<std::size_t>(i)];
        const std::uint8_t note = tv.main().active() && !tv.main().releasing() ? tv.note : model::kEmpty;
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
    p.queued = liveQueued_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed);
    p.queuedAtPhrase = liveAtPhrase_[static_cast<std::size_t>(track)].load(std::memory_order_relaxed);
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

void Engine::idle() noexcept
{
    applyEdits();
    applySampleSwaps();
    applyEffectSwaps();
    applyWaveSwaps();
    Command c;
    while (commands_.tryPop(c)) {
    }
    ClockInEvent e;
    while (clockIn_.tryPop(e)) {
    }
}

void Engine::process(float* out, int frames) noexcept
{
    const ScopedFlushDenormals flush; // decaying tails never slow the CPU (M5.B3)
    applyEdits(); // even for an empty block, so edits never wait for audio
    applySampleSwaps();
    applyEffectSwaps();
    applyWaveSwaps();
    if (frames <= 0 || out == nullptr) {
        return;
    }
    applyCommands();
    applyClockIn();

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
        framesOut_ += static_cast<std::uint64_t>(n);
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
    if (e.cmd == model::kCmdBeatRepeat) {
        startRepeat(e.track, static_cast<int>(e.frame), e.cmdValue); // 0B, from this frame (decision 0067)
    }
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
    midiEvent(e);
    // Level FF is exactly unity, so songs without commands render as before.
    const auto levelGain = [](std::uint8_t level) { return level == 0xFF ? 1.0f : static_cast<float>(level) / 255.0f; };

    switch (e.action) {
    case StepEvent::NoteAction::NoteOn: {
        if (e.legato && tv.main().active() && !tv.main().releasing()) {
            // 0G: same voice, new note; the pitch offset carries it from the old one.
            tv.main().setNote(e.note);
            tv.note = e.note;
            if (e.hasVolume) {
                tv.columnGain = volumeGain(e.volume);
            }
            break;
        }
        // The old note becomes the tail and fades out: no click on retrigger.
        if (tv.main().active()) {
            tv.moveMainToTail(); // swap roles: no copy (the old tail, if any, is cut)
            tv.tail().release();
        }
        tv.main().stop();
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
            tv.main().startSample(data, p, e.note, tv.instrumentGain * tv.columnGain * levelGain(e.level), sampleRate_,
                                e.sampleOffset, readEnvelope(inst), &mirror_->slices[e.instrument]);
        } else if (isChip(inst.type)) {
            const ChipParams p = readChipParams(inst);
            tv.instrumentGain = volumeGain(p.volume);
            const DrawnWaveTables* drawn = inst.type == model::InstrumentType::Wave && isDrawnWave(p.shape)
                                               ? waves_[static_cast<std::size_t>(p.shape - kWaveDrawnFirst)]
                                               : nullptr;
            tv.main().startChip(inst.type, p, readEnvelope(inst), e.note,
                              tv.instrumentGain * tv.columnGain * levelGain(e.level), sampleRate_, drawn,
                              &mirror_->voices[e.instrument], beatFrames());
        } else if (inst.type == model::InstrumentType::Ceph) {
            const CephParams p = readCephParams(inst);
            tv.instrumentGain = volumeGain(p.volume);
            tv.main().startCeph(p, readEnvelope(inst), e.note,
                              tv.instrumentGain * tv.columnGain * levelGain(e.level), sampleRate_,
                              &mirror_->voices[e.instrument], beatFrames());
        } else if (inst.type == model::InstrumentType::Shark) {
            const model::SharkParams& p = mirror_->sharks[e.instrument];
            tv.instrumentGain = volumeGain(p.volume);
            tv.main().startShark(p, std::min<std::uint8_t>(inst.params[instrument_param::kCrush], 0x0F), readEnvelope(inst), e.note,
                               tv.instrumentGain * tv.columnGain * levelGain(e.level), sampleRate_,
                               &mirror_->voices[e.instrument], beatFrames());
        } else {
            break; // NONE, and MIDI (its notes go out as MIDI): silence
        }
        tv.note = e.note;
        break;
    }
    case StepEvent::NoteAction::NoteOff:
        tv.main().release();
        return;
    case StepEvent::NoteAction::None:
        if (e.hasVolume) {
            tv.columnGain = volumeGain(e.volume);
        }
        break;
    }
    if (!tv.main().active()) {
        return;
    }
    // Command modulation applies to the sounding note (from its first sample on a NoteOn).
    tv.main().setPitch(static_cast<double>(e.pitch) / 16.0);
    if (e.action == StepEvent::NoteAction::None || e.legato) {
        if (e.hasVolume || e.level != tv.level) {
            tv.level = e.level;
            tv.main().setGain(tv.instrumentGain * tv.columnGain * levelGain(e.level)); // glides: no zipper
        }
    }
}

// The beat's length now: the running clock's while playing (tempo commands, MIDI clock in),
// else the song's tempo, so a preview or an audition follows the tempo as set, not the last play's.
double Engine::beatFrames() const noexcept
{
    if (sequencer_.playing()) {
        return sequencer_.beatFrames();
    }
    const int bpm = std::max<int>(1, mirror_->project.tempo);
    return static_cast<double>(sampleRate_) * 60.0 / bpm;
}

// --- 0B, beat repeat (decision 0067) -------------------------------------------------------

// Stop ends every 0B at once, a waiting one too; a track that was replaying fades its own
// (releasing) sound back in rather than jump to it.
void Engine::endRepeats() noexcept
{
    for (BeatRepeat& r : repeats_) {
        if (r.phase == BeatRepeat::Phase::Replay) {
            r.oldPos = r.pos; // the slice playing fades out instead of stopping dead
            r.oldLength = r.length;
            r.oldOut = kRepeatFade;
        }
        r.phase = BeatRepeat::Phase::Idle; // the track's own (releasing) sound ramps back in
        r.startAt = -1;
        r.left = 0;
    }
}

void Engine::startRepeat(int track, int frame, std::uint8_t value) noexcept
{
    BeatRepeat& r = repeats_[static_cast<std::size_t>(track)];
    const double ticks = model::kRepeatSliceTicks[static_cast<std::size_t>(model::repeatSlice(value))];
    const double frames = ticks * beatFrames() / kTicksPerBeat;
    r.nextLength = static_cast<int>(std::clamp(frames, static_cast<double>(2 * kRepeatFade),
                                               static_cast<double>(r.buffer.size() / 2)));
    r.nextTimes = model::repeatTimes(value);
    r.startAt = std::clamp(frame, 0, kSubBlock - 1);
}

void Engine::applyRepeat(int track, float* stereo, int frames) noexcept
{
    BeatRepeat& r = repeats_[static_cast<std::size_t>(track)];
    constexpr float kStep = 1.0f / kRepeatFade;
    const auto edge = [](int at, int length) { // a slice's window: its first and last frames fade
        return std::min({1.0f, static_cast<float>(at + 1) / kRepeatFade, static_cast<float>(length - at) / kRepeatFade});
    };
    for (int f = 0; f < frames; ++f) {
        if (f == r.startAt) {
            if (r.phase == BeatRepeat::Phase::Replay) {
                // A new 0B mid-replay: that replay fades out over the new recording. It reads
                // ahead of where the recording writes, so it still hears its own slice.
                r.oldPos = r.pos;
                r.oldLength = r.length;
                r.oldOut = kRepeatFade;
            }
            r.phase = BeatRepeat::Phase::Record;
            r.length = r.nextLength;
            r.left = r.nextTimes - 1;
            r.pos = 0;
            r.startAt = -1;
        }
        float* s = stereo + 2 * f;
        const float live[2] = {s[0], s[1]};
        // The track's own sound, toward whole (idle, recording) or nothing (replaying).
        r.liveGain = r.phase == BeatRepeat::Phase::Replay ? std::max(0.0f, r.liveGain - kStep) : std::min(1.0f, r.liveGain + kStep);
        float out[2] = {live[0] * r.liveGain, live[1] * r.liveGain};
        switch (r.phase) {
        case BeatRepeat::Phase::Idle: break;
        case BeatRepeat::Phase::Record:
            // What is recorded is the track's own sound, whole, whatever is heard meanwhile.
            r.buffer[static_cast<std::size_t>(2 * r.pos)] = live[0];
            r.buffer[static_cast<std::size_t>(2 * r.pos + 1)] = live[1];
            if (++r.pos >= r.length) {
                r.phase = BeatRepeat::Phase::Replay;
                r.pos = 0;
            }
            break;
        case BeatRepeat::Phase::Replay: {
            // The slice again, in place of the track's sound, its edges faded.
            const float w = edge(r.pos, r.length);
            out[0] += r.buffer[static_cast<std::size_t>(2 * r.pos)] * w;
            out[1] += r.buffer[static_cast<std::size_t>(2 * r.pos + 1)] * w;
            if (++r.pos >= r.length) {
                r.pos = 0;
                if (--r.left <= 0) {
                    r.phase = BeatRepeat::Phase::Idle; // the slice's own end faded it out
                }
            }
            break;
        }
        }
        if (r.oldOut > 0) { // a replay cut short, fading out
            const int at = r.oldPos + (kRepeatFade - r.oldOut);
            const bool overwritten = r.phase == BeatRepeat::Phase::Record && at < r.pos;
            if (at < r.oldLength && !overwritten) {
                const float w = static_cast<float>(r.oldOut) / kRepeatFade * edge(at, r.oldLength);
                out[0] += r.buffer[static_cast<std::size_t>(2 * at)] * w;
                out[1] += r.buffer[static_cast<std::size_t>(2 * at + 1)] * w;
            }
            --r.oldOut;
        }
        s[0] = out[0];
        s[1] = out[1];
    }
    if (r.startAt >= frames) {
        r.startAt = -1; // never past a sub-block (startRepeat keeps it inside one)
    }
}

void Engine::renderVoices(int from, int to) noexcept
{
    if (to <= from) {
        return;
    }
    // Every track's voices first, then every track's rack: a DUCK on any track hears its
    // source's voices for these very samples, whichever of the two comes first (decision 0064).
    // Whether each track's note was sounding is taken before it renders: a click can end
    // inside this stretch, and a FOLLOW resonator still has to hear its note.
    std::array<bool, model::kTrackCount> sounding{};
    for (std::size_t t = 0; t < voices_.size(); ++t) {
        TrackVoices& tv = voices_[t];
        float* buf = trackBuffers_[t].data() + static_cast<std::ptrdiff_t>(from) * 2;
        float* key = duckKeys_[t].data() + from;
        sounding[t] = tv.main().active();
        if (tv.main().active() || tv.tail().active()) {
            tv.soundedThisBlock = true; // checked before rendering: a voice may finish inside
            tv.main().render(buf, to - from);
            tv.tail().render(buf, to - from);
            for (int f = 0; f < to - from; ++f) {
                key[f] = std::max(std::fabs(buf[2 * f]), std::fabs(buf[2 * f + 1]));
            }
        } else {
            std::fill_n(key, to - from, 0.0f);
        }
    }
    for (std::size_t t = 0; t < voices_.size(); ++t) {
        TrackVoices& tv = voices_[t];
        float* buf = trackBuffers_[t].data() + static_cast<std::ptrdiff_t>(from) * 2;
        // Rack slots 1-8 in order, on this stretch (events between stretches are
        // sample-accurate). They run even on a silent track: delays and reverbs ring on.
        for (int s = 0; s < model::kRackSlots; ++s) {
            if (Effect* e = activeEffect(static_cast<int>(t), s)) {
                switch (e->type()) {
                case model::EffectType::Duck: {
                    auto* duck = static_cast<Duck*>(e);
                    duck->listen(duckKeys_[static_cast<std::size_t>(duck->source())].data() + from);
                    break;
                }
                case model::EffectType::Tremolo: static_cast<Tremolo*>(e)->setBeatFrames(beatFrames()); break;
                case model::EffectType::Resonator:
                    static_cast<Resonator*>(e)->setTrackNote(sounding[t] && tv.note < model::kNoteCount ? tv.note : -1);
                    break;
                default: break;
                }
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
    // Live mode is song playback too: it sends clock.
    const auto songLike = [](PlayMode m) { return m == PlayMode::Song || m == PlayMode::Live; };
    const bool wasPlayingSong = songLike(sequencer_.mode());
    lastEventCount_ = sequencer_.advance(*mirror_, frames, events_);
    eventsTotal_.fetch_add(static_cast<std::uint64_t>(lastEventCount_), std::memory_order_relaxed);
    const bool songTicks = wasPlayingSong || songLike(sequencer_.mode());
    for (std::uint32_t at : sequencer_.tickFrames()) {
        clockTicked(framesRendered_ + at, songTicks);
    }
    if (wasPlayingSong && !songLike(sequencer_.mode()) && clockOutStarted_) {
        // A play-once pass ended inside this sub-block: Stop goes where it ended, after
        // the ticks before it, not at the sub-block's start (ahead of them).
        const std::uint64_t at = sequencer_.songEnded() ? sequencer_.endFrame() : 0;
        pushClockOut(MidiOutEvent::Kind::Stop, framesRendered_ + at);
        clockOutStarted_ = false;
    }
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
        if (repeats_[t].busy()) {
            tv.soundedThisBlock = true; // a replay sounds even when the track has gone quiet
            applyRepeat(static_cast<int>(t), trackBuffers_[t].data(), frames);
        }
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
