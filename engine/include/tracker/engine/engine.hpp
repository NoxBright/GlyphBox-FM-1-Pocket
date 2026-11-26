#pragma once

// The audio engine (DESIGN.md §5.2-5.4). For M0.6 it only plays a test tone,
// but its shape is the final one:
//
//   UI thread    --post(Command)-->  [SPSC queue]  --> audio thread
//   UI thread    --postEdit(op)--->  [SPSC queue]  --> audio thread (song mirror)
//   audio thread --ScopeFrame----->  [SPSC queue]  --> UI thread (popScope)
//   audio thread --peak levels---->  [atomics]     --> UI thread (takeLevels)
//
// process() runs on the audio thread: no allocation, no locks, no I/O.
// Output is float32 interleaved stereo and fully deterministic.
//
// The engine owns a mirror of the song (DESIGN.md §5.3). It is only ever
// changed by edit ops, applied at the start of each process() call, so the
// audio thread never reads data the UI thread is writing.
//
// Allocate the engine on the heap: it is about 970 KB (MSVC x64, 2026-11-26), most of it
// the 16 voices (8 tracks x main and tail), each CEPH voice carrying PLUCK's 47 KB string,
// plus the song mirror and the queues. A unit test reports the figure.

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sample/sample_data.hpp"
#include "tracker/engine/sample/sample_voice.hpp"
#include "tracker/engine/voice.hpp"
#include "tracker/engine/rack/bus_effects.hpp"
#include "tracker/engine/rack/effect.hpp"
#include "tracker/engine/sequencer.hpp"
#include "tracker/engine/spsc_queue.hpp"

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>
#include <vector>
#include <span>

namespace tracker::engine {

struct Command {
    enum class Type : std::uint8_t {
        ToneOn,
        ToneOff,
        SetToneFrequency, // value = Hz
        Play,             // value = song row to start from
        PlayPhrase,       // value = phrase id, track = which track plays it
        PreviewNote,      // value = note, track, instrument: audition one note (held until Stop)
        PlayTable,        // value = note, track, instrument, table: audition a table (until Stop)
        PlayChain,        // value = chain, track: loop one chain on one track
        Stop,             // stops the sequencer and releases every voice
        PlaySongOnce,     // value = song row: one pass of the song, then stop (export, M4.1)
        LiveQueue,        // track, value = song row (or kLiveStop / kLiveNone), atPhrase: live mode (M4.4)
        LiveQueueRow,     // value = song row: queue the row on every track, live
        PlayPhraseOnce,   // value = phrase id, track: one pass of the phrase, then stop (BOUNCE, decision 0063)
        AuditionSample,   // track: play the audition slot's sample as it is, until Stop (decision 0065)
    };
    Type type = Type::ToneOff;
    float value = 0.0f;
    std::uint8_t track = 0;
    std::uint8_t instrument = 0;
    std::uint8_t table = 0;
    bool atPhrase = false; // LiveQueue: change at the next phrase, not the chain's end (decision 0043)
};

// A short slice of the output for the oscilloscope: 64 samples of the mono
// mix (-127..127), spanning 256 frames, aligned to a rising zero crossing.
struct ScopeFrame {
    std::array<std::int8_t, 64> samples{};
};

// Puts a sample in a slot of the engine's bank (see SampleLibrary).
struct SampleSwap {
    std::uint8_t slot = 0;
    const SampleData* data = nullptr;
};

// Puts an effect in a rack slot (see RackHost). `slot` is 0-7 for slots 1-8.
// Puts a drawn wave's tables in the engine (see WaveHost).
struct WaveSwap {
    std::uint8_t wave = 0;
    const DrawnWaveTables* tables = nullptr;
};

struct EffectSwap {
    std::uint8_t track = 0;
    std::uint8_t slot = 0;
    Effect* effect = nullptr;
};

// Per-track outputs for stem export (M4.1): tracks 1-8 after their channel
// strip (what each adds to the master), then the send A and send B returns.
// Summed, they are the master's input: master EQ, limiter and volume are not in
// them. Each buffer is interleaved stereo with room for one process() call.
struct StemTaps {
    static constexpr int kCount = model::kTrackCount + 2;
    static constexpr int kSendA = model::kTrackCount;
    static constexpr int kSendB = model::kTrackCount + 1;
    std::array<float*, kCount> buffers{}; // null: not wanted
};

// MIDI clock (M4.2, decision 0034). Frames count the engine's output from its
// creation: frame k is the k-th frame process() ever handed out.
//
// Clock out: while the song plays (and clock out is on) the engine reports a
// Start before its first tick, one Tick per tick (24 per beat) and a Stop, each
// at the frame it happens; the app sends them as MIDI bytes when that frame is
// heard.
//
// MIDI out instruments (M4.3, decision 0035) add Message events: a note on or
// off, program change, pitch bend or controller, with notes out on. Both kinds
// share one queue; events of one sub-block may arrive out of frame order (its
// clock ticks come before its notes), so the sender orders them by frame.
struct MidiOutEvent {
    enum class Kind : std::uint8_t { Start, Tick, Stop, Message };
    Kind kind = Kind::Tick;
    std::uint8_t size = 0;                  // Message: 2 or 3 bytes
    std::array<std::uint8_t, 3> bytes{};    // Message: status and data
    std::uint64_t frame = 0;
};

// Clock in: the app stamps each incoming clock message with the frame being
// heard when it arrived. With clock follow on, Start (or Continue) plays the
// song from row 00 so that its first tick lands on the master's first clock,
// Stop stops, and every Tick steers the engine's tick length: a smoothed
// period plus a correction that pulls the engine's ticks onto the master's.
struct ClockInEvent {
    enum class Kind : std::uint8_t { Start, Continue, Tick, Stop };
    Kind kind = Kind::Tick;
    std::uint64_t frame = 0;
};

struct Levels {
    float peakLeft = 0.0f;  // linear, 0..1+ since the last takeLevels()
    float peakRight = 0.0f;
};

class Engine {
public:
    static constexpr float kToneAmplitude = 0.2f;   // about -14 dBFS
    static constexpr float kFadeSeconds = 0.005f;   // 5 ms on/off ramp: no clicks
    static constexpr int kScopeDecimation = 4;      // 64 samples x 4 = 256 frames

    static constexpr std::size_t kEditQueueCapacity = 4096;
    static constexpr int kSubBlock = 256; // frames per internal render chunk (always rendered whole)
    // Every track's event on every tick a sub-block can hold, at the shortest tick (999 BPM at the
    // lowest rate: 20 frames, so 13 or 14 ticks in 256), plus a release for each track.
    static constexpr int kMaxEventsPerSubBlock = 128;
    static_assert(kMaxEventsPerSubBlock >=
                      (kSubBlock / (kMinSampleRate * 60 / (model::kMaxTempo * kTicksPerBeat)) + 1) * model::kTrackCount +
                          model::kTrackCount,
                  "a sub-block's events fit at the lowest rate and the highest tempo");
    static constexpr float kClipThreshold = 0.9f;    // safety clipper: unity below, soft curve to 1.0 above

    // Allocates the song mirror: construct on the UI thread, before audio starts.
    explicit Engine(int sampleRate);

    // --- UI thread -----------------------------------------------------------
    bool post(const Command& c) noexcept { return commands_.tryPush(c); } // false if the queue is full
    bool postEdit(const model::EditOp& op) noexcept { return edits_.tryPush(op); } // false if full
    bool popScope(ScopeFrame& out) noexcept { return scope_.tryPop(out); }

    // Sample hand-off (used by SampleLibrary, not directly). The engine never
    // frees a sample: the one it replaces comes back through popRetiredSample().
    bool postSample(std::uint8_t slot, const SampleData* data) noexcept { return sampleSwaps_.tryPush({slot, data}); }
    bool popRetiredSample(const SampleData*& out) noexcept { return retired_.tryPop(out); }

    // Rack effect hand-off (used by RackHost, not directly). Same protocol as samples.
    bool postEffect(const EffectSwap& s) noexcept { return effectSwaps_.tryPush(s); }
    bool popRetiredEffect(Effect*& out) noexcept { return retiredEffects_.tryPop(out); }
    // Drawn-wave tables (WaveHost): swapped in at the next block, the old ones handed back.
    bool postWave(std::uint8_t wave, const DrawnWaveTables* t) noexcept { return waveSwaps_.tryPush({wave, t}); }
    bool popRetiredWave(const DrawnWaveTables*& out) noexcept { return retiredWaves_.tryPop(out); }
    Levels takeLevels() noexcept;

    // Number of edit ops the audio thread has applied so far.
    std::uint64_t editsApplied() const noexcept { return editsApplied_.load(std::memory_order_acquire); }

    // The engine's copy of the song. Only safe to read while process() is not
    // running (tests, or after the audio device has stopped).
    const model::Song& mirror() const noexcept { return *mirror_; }

    // A live rack value as playing (FX column changes included): slot 0 = strip,
    // 1-8 = effects. Any thread; updated every block.
    std::uint8_t liveRackParam(int track, int slot, int param) const noexcept
    {
        if (track < 0 || track >= model::kTrackCount || slot < 0 || slot > model::kRackSlots || param < 0 ||
            param >= model::kRackParams) {
            return 0;
        }
        return liveParams_[static_cast<std::size_t>((track * (model::kRackSlots + 1) + slot) * model::kRackParams + param)]
            .load(std::memory_order_relaxed);
    }

    // A live mixer value (slot kBusA, kBusB, kMaster). Any thread.
    std::uint8_t liveMixerParam(int slot, int param) const noexcept
    {
        if (slot < 0 || slot >= model::kMixerSlots || param < 0 || param >= model::kRackParams) {
            return 0;
        }
        return liveMixerParams_[static_cast<std::size_t>(slot * model::kRackParams + param)].load(std::memory_order_relaxed);
    }

    // A track's peak output level (after its strip) since the last call. Any thread.
    float takeTrackPeak(int track) noexcept;

    // How much the master limiter is turning the mix down, in dB. Any thread.
    float limiterReductionDb() const noexcept { return limiterReduction_.load(std::memory_order_relaxed); }

    // What the sequencer is playing. Any thread.
    PlayMode playMode() const noexcept { return static_cast<PlayMode>(mode_.load(std::memory_order_relaxed)); }

    // Where each track is playing (for the play markers). Any thread.
    TrackPosition playPosition(int track) const noexcept;

    // The note a track's voice is sounding (not releasing), or kEmpty. Any thread.
    std::uint8_t soundingNote(int track) const noexcept;

    // --- MIDI clock (M4.2) -----------------------------------------------------
    // Clock out events are queued only while this is on (any thread).
    void setClockOut(bool on) noexcept { clockOutOn_.store(on, std::memory_order_relaxed); }
    // MIDI out instruments' messages are queued only while this is on (any thread).
    void setMidiNotesOut(bool on) noexcept { notesOutOn_.store(on, std::memory_order_relaxed); }
    // UI or MIDI thread: the app's sender takes clock and notes (single consumer).
    bool popMidiOut(MidiOutEvent& out) noexcept { return midiOut_.tryPop(out); }
    // Follow an external clock (any thread). Off: the song's tempo rules again.
    void setClockFollow(bool on) noexcept { clockFollowOn_.store(on, std::memory_order_relaxed); }
    // From the MIDI input thread only (single producer).
    bool postClockIn(const ClockInEvent& e) noexcept { return clockIn_.tryPush(e); }
    // The followed clock's tempo in BPM, 0 if none yet. Any thread.
    float externalBpm() const noexcept { return externalBpm_.load(std::memory_order_relaxed); }
    // Frames handed out so far (the clock's frame count). Audio thread, or tests.
    std::uint64_t framesOut() const noexcept { return framesOut_; }

    // A PlaySongOnce pass has reached the end of the song. Any thread.
    bool songEnded() const noexcept { return songEnded_.load(std::memory_order_acquire); }
    // Frames from the play start to the end of that pass (valid once songEnded();
    // read on the thread that calls process()).
    std::uint64_t songLengthFrames() const noexcept { return songLength_; }

    // Sequencer events produced so far (telemetry and tests).
    std::uint64_t eventsTotal() const noexcept { return eventsTotal_.load(std::memory_order_relaxed); }
    // The events of the last sub-block rendered, frames counted from its start. Read on
    // the thread that calls process(), after a call of at most kSubBlock frames (offline
    // renders, BOUNCE).
    std::span<const StepEvent> lastEvents() const noexcept
    {
        return {events_.data(), static_cast<std::size_t>(lastEventCount_)};
    }

    // --- Audio thread --------------------------------------------------------
    void process(float* interleavedStereo, int frames) noexcept;
    // With no audio device (--no-audio, or a device that failed to reopen): the UI thread
    // calls this once a frame instead. Edits and swaps are taken, so the queues never fill;
    // playback commands are dropped, so none plays late if a device opens again.
    void idle() noexcept;

    // The sample in a bank slot, as the audio thread sees it (null if none).
    // Audio thread, or tests while process() is not running.
    const SampleData* sample(int slot) const noexcept
    {
        return slot >= 0 && slot < kSampleBankSlots ? samples_[static_cast<std::size_t>(slot)] : nullptr;
    }

    int sampleRate() const noexcept { return sampleRate_; }

    // Stem outputs for the following process() calls, or null (offline export
    // only: set it between process() calls, on the thread that calls process(),
    // and call process() with whole multiples of kSubBlock frames).
    void setStemTaps(const StemTaps* taps) noexcept { taps_ = taps; }

    // The frame of the last process() call where a play (song, chain, phrase,
    // table) began, or -1: lets a live capture start exactly where an export
    // does. Read on the thread that calls process(), right after it.
    int playStartedAt() const noexcept { return playStartedAt_; }

private:
    void applyEdits() noexcept;
    void applySampleSwaps() noexcept;
    void applyEffectSwaps() noexcept;
    void applyWaveSwaps() noexcept;
    void resetRacks() noexcept;
    void resetForPlay() noexcept;
    void applyClockIn() noexcept;
    void clockTicked(std::uint64_t frame, bool song) noexcept;
    void steerClock() noexcept;
    double clampTickPeriod(double frames) const noexcept;
    void pushClockOut(MidiOutEvent::Kind kind, std::uint64_t frame) noexcept;
    void pushMidi(std::uint64_t frame, std::uint8_t status, std::uint8_t a, std::uint8_t b, std::uint8_t size = 3) noexcept;
    void midiEvent(const StepEvent& e) noexcept;
    void midiAllOff(std::uint64_t frame) noexcept;
    void rackParamChanged(int track, int slot, int param) noexcept;
    void mixerParamChanged(int slot, int param, bool snap) noexcept;
    void renderMaster(int frames) noexcept;
    Effect* activeEffect(int track, int slot) const noexcept; // slot 0-7
    void applyCommands() noexcept;
    void publishPositions() noexcept;
    void publishRack() noexcept;
    void renderSubBlock(float* out, int frames, float& peakL, float& peakR) noexcept;
    void renderVoices(int from, int to) noexcept;
    void handleEvent(const StepEvent& e) noexcept;
    void renderTone(float* mix, int frames) noexcept;
    void captureScope(float mono) noexcept;
    static void raisePeak(std::atomic<std::uint32_t>& slot, float value) noexcept;

    int sampleRate_;
    std::unique_ptr<model::Song> mirror_;
    SpscQueue<model::EditOp, kEditQueueCapacity> edits_;
    std::atomic<std::uint64_t> editsApplied_{0};
    SpscQueue<Command, 64> commands_;
    SpscQueue<SampleSwap, 256> sampleSwaps_;
    SpscQueue<const SampleData*, 256> retired_; // > SampleLibrary::kMaxInFlight: never full
    SpscQueue<EffectSwap, 128> effectSwaps_;
    SpscQueue<Effect*, 128> retiredEffects_;    // > RackHost::kMaxInFlight: never full
    SpscQueue<WaveSwap, 128> waveSwaps_;
    SpscQueue<const DrawnWaveTables*, 128> retiredWaves_; // > WaveHost::kMaxInFlight: never full
    SpscQueue<ScopeFrame, 8> scope_;
    std::atomic<std::uint32_t> peakLeftBits_{0};
    std::atomic<std::uint32_t> peakRightBits_{0};
    std::array<std::atomic<std::uint32_t>, model::kTrackCount> positions_{};
    std::array<std::atomic<std::uint32_t>, model::kTrackCount> trackInfo_{}; // phrase << 8 | sounding note
    std::array<std::atomic<std::uint8_t>, model::kTrackCount> chainInfo_{};
    std::array<std::atomic<std::int16_t>, model::kTrackCount> liveQueued_{};
    std::array<std::atomic<bool>, model::kTrackCount> liveAtPhrase_{};
    std::atomic<std::uint8_t> mode_{0};
    std::array<std::atomic<std::uint8_t>, model::kTrackCount*(model::kRackSlots + 1) * model::kRackParams> liveParams_{};
    std::array<std::atomic<std::uint8_t>, model::kMixerSlots * model::kRackParams> liveMixerParams_{};
    std::array<std::atomic<std::uint32_t>, model::kTrackCount> trackPeakBits_{};
    std::atomic<float> limiterReduction_{0.0f};

    // Audio-thread state.
    std::array<const SampleData*, kSampleBankSlots> samples_{}; // the song's slots, then the audition slots
    int auditionSlot_ = kAuditionSlot;                           // the one filled last
    std::array<const DrawnWaveTables*, model::kWaveCount> waves_{};
    // Racks as they play: the song's racks, changed by FX columns, reset on play.
    std::array<model::Rack, model::kTrackCount> live_{};
    std::array<std::array<Effect*, model::kRackSlots>, model::kTrackCount> effects_{};
    // The mixer as it plays (decision 0030): busses and master, built in the constructor.
    model::Mixer liveMixer_{};
    std::unique_ptr<BusDelay> busDelay_;
    std::unique_ptr<Reverb> reverb_;
    std::unique_ptr<Eq> masterEq_;
    Limiter limiter_;
    bool masterEqActive_ = false; // stays off (bit-exact) until an EQ band leaves 0 dB
    struct Glide {
        float value = -1.0f; // -1: not set yet (start at the target)
        float target = 0.0f;
        float step = 0.0f;
        void aim(float t, int frames) noexcept;
        float next() noexcept;
    };
    Glide returnA_, returnB_, masterVolume_;
    std::array<float, kSubBlock * 2> busA_{};
    std::array<float, kSubBlock * 2> busB_{};
    Sequencer sequencer_;
    std::array<StepEvent, kMaxEventsPerSubBlock> events_{};
    int lastEventCount_ = 0;
    std::uint64_t framesRendered_ = 0; // always a multiple of kSubBlock
    std::array<float, kSubBlock * 2> held_{}; // the last sub-block rendered ...
    int heldAt_ = 0;                          // ... the next frame of it to hand out ...
    int heldFrames_ = 0;                      // ... and how many are left
    bool playArmed_ = false;                  // a play starts with the next sub-block rendered
    int playStartedAt_ = -1;                  // frame of the last process() call where a play started
    const StemTaps* taps_ = nullptr;
    int tapOffset_ = 0;                // frames into the current process() call
    std::atomic<bool> songEnded_{false};
    std::uint64_t playStartFrame_ = 0; // framesRendered_ when the last play began
    std::uint64_t framesOut_ = 0;      // frames handed out by process()

    // MIDI clock.
    SpscQueue<MidiOutEvent, 2048> midiOut_;
    SpscQueue<ClockInEvent, 1024> clockIn_;
    std::atomic<bool> clockOutOn_{false};
    std::atomic<bool> notesOutOn_{false};
    // MIDI out instruments: what each track is sounding, and what each channel was last sent.
    struct MidiTrack {
        int note = -1;                  // MIDI note sounding, -1 = none
        std::uint8_t channel = 0;
        std::uint8_t base = 0;          // our note, before pitch offsets
        std::uint8_t velocity = 0x64;
        std::uint8_t volume = 0xFF;     // Volume column, for the volume CC
        std::uint8_t bendRange = 0;
        std::uint8_t volumeCc = 0;
        int programOverride = -1;       // ZP: the program this track's notes use from now on, -1 = the instrument's
    };
    void midiNoteOn(std::uint8_t channel, std::uint8_t note, std::uint8_t velocity, std::uint64_t frame) noexcept;
    void midiNoteOff(std::uint8_t channel, std::uint8_t note, std::uint64_t frame) noexcept;
    void midiRelease(MidiTrack& mt, std::uint64_t frame) noexcept;
    void midiModulate(MidiTrack& mt, std::int16_t pitch, std::uint8_t level, std::uint64_t frame) noexcept;
    void midiForget() noexcept;
    std::array<MidiTrack, model::kTrackCount> midiTracks_{};
    std::array<std::uint8_t, 16 * 128> midiHeld_{}; // tracks holding each [channel][note] (M5.D4)
    std::array<int, 16> midiProgram_{}; // last program sent per channel, -1 = unknown
    std::array<int, 16> midiBend_{};    // last bend sent, -1 = unknown
    std::array<int, 16> midiLevel_{};   // last volume CC value sent, -1 = unknown
    std::atomic<bool> clockFollowOn_{false};
    std::atomic<float> externalBpm_{0.0f};
    bool clockOutStarted_ = false;      // a Start went out for the song playing now
    struct Follower {
        static constexpr int kHistory = 64;
        double period = 0.0;            // smoothed master tick length, samples (0: unknown)
        std::uint64_t lastMaster = 0;   // frame of the last master tick
        bool haveLast = false;
        bool playing = false;           // following a master's Start
        bool awaitingFirst = false;     // the next master tick is its tick 0
        std::int64_t masterTicks = -1;  // index of the last master tick since Start
        std::int64_t ourTicks = -1;     // index of our last tick since the followed play began
        std::array<std::uint64_t, kHistory> master{};
        std::array<std::uint64_t, kHistory> ours{};
        double correction = 0.0;        // samples per tick, pulling our ticks onto the master's
        // The master's recent ticks, for its tempo: a straight line fitted through the last kFit.
        static constexpr int kFit = 24;
        std::array<std::uint64_t, kFit> recent{};
        int recentCount = 0;
        bool refit = false;             // the fit just restarted: don't judge the next interval by the old period
    } follow_;
    std::uint64_t songLength_ = 0;

    // One playing voice and one fading tail per track (DESIGN.md §5.4). The track's
    // state is plain data, reset by assignment; the two voices are slots that swap roles
    // on a new note, so a voice (with PLUCK's string inside) is never copied.
    struct TrackState {
        float instrumentGain = 1.0f; // volume of the instrument that started `main`
        float columnGain = 1.0f;     // Volume column of the step that started `main` (or changed it)
        std::uint8_t level = 0xFF;   // command level (fades, tremolo, cut, retrigger)
        std::uint8_t note = model::kEmpty; // note of `main`
        float stripLeft = 0.0f;      // current channel-strip gains, gliding to their targets
        float stripRight = 0.0f;
        float stripLeftStep = 0.0f;
        float stripRightStep = 0.0f;
        float stripLeftTarget = -1.0f; // -1: not yet set
        float stripRightTarget = -1.0f;
        Glide sendA;
        Glide sendB;
        bool soundedThisBlock = false; // any voice rendered during the current sub-block
    };
    struct TrackVoices : TrackState {
        std::array<Voice, 2> slots{};
        std::uint8_t mainSlot = 0;
        Voice& main() noexcept { return slots[mainSlot]; }
        Voice& tail() noexcept { return slots[mainSlot ^ 1u]; }
        const Voice& main() const noexcept { return slots[mainSlot]; }
        const Voice& tail() const noexcept { return slots[mainSlot ^ 1u]; }
        // The note playing becomes the tail (which it cuts); `main` is then free for the next.
        void moveMainToTail() noexcept { mainSlot ^= 1u; }
        void reset() noexcept
        {
            static_cast<TrackState&>(*this) = TrackState{};
            slots[0].stop();
            slots[1].stop();
            mainSlot = 0;
        }
    };
    std::array<TrackVoices, model::kTrackCount> voices_{};
    std::array<std::array<float, kSubBlock * 2>, model::kTrackCount> trackBuffers_{};
    // Each track's voices before its rack, as a level (the louder side), for DUCK (decision 0064).
    std::array<std::array<float, kSubBlock>, model::kTrackCount> duckKeys_{};

    // 0B, beat repeat (decision 0067): each track's sound after its rack, from the step that
    // asked, recorded for one slice while it plays, then that slice again in place of the
    // track's sound. The buffers (a second of audio a track) are made with the engine.
    struct BeatRepeat {
        enum class Phase : std::uint8_t { Idle, Record, Replay };
        std::vector<float> buffer; // interleaved stereo
        Phase phase = Phase::Idle;
        int startAt = -1;   // frame of the current sub-block where a 0B starts, -1: none
        int nextLength = 0; // the slice it asked for, in frames
        int nextTimes = 0;  // and how many times it is heard
        int length = 0;
        int pos = 0;
        int left = 0;       // replays still to come
        // The track's own sound: heard whole while idle or recording, not at all while a slice
        // replays. It always ramps from where it is (1/64 a frame), so no change is a jump.
        float liveGain = 1.0f;
        int oldPos = 0;     // a replay cut short (a new 0B, or Stop): where it was...
        int oldLength = 0;
        int oldOut = 0;     // ...and the frames it still fades out over
        bool busy() const noexcept { return phase != Phase::Idle || startAt >= 0 || liveGain < 1.0f || oldOut > 0; }
    };
    static constexpr int kRepeatFade = 64; // frames each edge of a slice fades over: no clicks
    std::array<BeatRepeat, model::kTrackCount> repeats_{};
    void startRepeat(int track, int frame, std::uint8_t value) noexcept;
    void endRepeats() noexcept; // Stop, from the transport or MIDI clock
    double beatFrames() const noexcept; // a beat in frames, playing or not
    void applyRepeat(int track, float* stereo, int frames) noexcept;
    std::array<float, kSubBlock * 2> mix_{};
    std::atomic<std::uint64_t> eventsTotal_{0};
    double phase_ = 0.0;          // 0..1
    double frequency_ = 440.0;
    float gain_ = 0.0f;           // current, ramps toward target
    float gainTarget_ = 0.0f;
    float gainStep_ = 0.0f;       // per frame
    ScopeFrame scopeFrame_{};
    int scopeFill_ = 0;
    int scopeDecim_ = 0;
    int scopeWait_ = 0;           // frames spent waiting for a trigger
    bool scopeArmed_ = true;
    float scopePrev_ = 0.0f;
};

} // namespace tracker::engine
