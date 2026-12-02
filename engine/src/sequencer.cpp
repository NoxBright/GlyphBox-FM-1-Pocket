#include "tracker/engine/sequencer.hpp"

#include "tracker/engine/model/commands.hpp"
#include "tracker/engine/synth/chip_params.hpp"

#include <algorithm>
#include <array>

namespace tracker::engine {

using namespace model;

namespace {

std::uint8_t cellAt(const Song& song, int row, int track) noexcept
{
    return song.rows[static_cast<std::size_t>(row)].chain[static_cast<std::size_t>(track)];
}

bool validChain(std::uint8_t id) noexcept { return id < kChainCount; }
bool validPhrase(std::uint8_t id) noexcept { return id < kPhraseCount; }

// First row of the block of filled cells that contains `row` (row must be filled).
int blockStart(const Song& song, int row, int track) noexcept
{
    while (row > 0 && validChain(cellAt(song, row - 1, track))) {
        --row;
    }
    return row;
}

} // namespace

Sequencer::Sequencer(int sampleRate) noexcept
    : sampleRate_(sampleRate > 0 ? usableSampleRate(sampleRate) : 48000), clock_(sampleRate_, kDefaultTempo)
{
}

// Clears every track's position, keeping note-on flags so sounding notes are
// released at frame 0 of the next advance(), before any new note.
void Sequencer::resetTracks(const Song& song) noexcept
{
    clock_.reset(sampleRate_, song.project.tempo);
    tempoOverride_ = 0;
    rng_ = song.project.randomSeed != 0 ? song.project.randomSeed : 0x9E3779B9u;
    once_ = false;
    songEnded_ = false;
    bool anySounding = false;
    for (Track& t : tracks_) {
        const bool wasSounding = t.noteOn;
        anySounding = anySounding || wasSounding;
        t = Track{};
        t.noteOn = wasSounding;
    }
    releasePending_ = anySounding;
}

void Sequencer::playPhrase(const Song& song, int track, int phrase, bool once) noexcept
{
    resetTracks(song);
    if (track < 0 || track >= kTrackCount || phrase < 0 || phrase >= kPhraseCount) {
        playing_ = false;
        return;
    }
    Track& t = tracks_[static_cast<std::size_t>(track)];
    t.previewPhrase = phrase;
    t.active = true;
    t.inSong = once; // play once: this track must finish a pass
    playing_ = true;
    once_ = once;
    mode_ = PlayMode::Phrase;
}

void Sequencer::playChain(const Song& song, int track, int chain) noexcept
{
    resetTracks(song);
    if (track < 0 || track >= kTrackCount || chain < 0 || chain >= kChainCount ||
        !validPhrase(song.chains[static_cast<std::size_t>(chain)].steps[0].phrase)) {
        playing_ = false;
        return;
    }
    Track& t = tracks_[static_cast<std::size_t>(track)];
    t.previewChain = chain;
    t.active = true;
    playing_ = true;
    mode_ = PlayMode::Chain;
}

void Sequencer::playTable(const Song& song, int track, int instrument, int note, int table) noexcept
{
    resetTracks(song);
    if (track < 0 || track >= kTrackCount || table < 0 || table >= kTableCount || instrument < 0 ||
        instrument >= kInstrumentCount) {
        playing_ = false;
        return;
    }
    Track& t = tracks_[static_cast<std::size_t>(track)];
    t.previewNote = std::clamp(note, 0, kNoteCount - 1);
    t.previewTable = table;
    t.instrument = static_cast<std::uint8_t>(instrument);
    t.active = true;
    playing_ = true;
    mode_ = PlayMode::Table;
}

void Sequencer::play(const Song& song, int row, bool once) noexcept
{
    row = std::clamp(row, 0, kSongRows - 1);
    resetTracks(song);
    const bool release = releasePending_;
    for (Track& t : tracks_) {
        t.songRow = row;
    }
    for (int i = 0; i < kTrackCount; ++i) {
        Track& t = tracks_[static_cast<std::size_t>(i)];
        t.active = validChain(cellAt(song, row, i)) && enterChainAt(song, t, row);
        t.inSong = t.active;
    }
    playing_ = true;
    once_ = once;
    mode_ = PlayMode::Song;
    releasePending_ = release;
}

// --- Live mode (M4.4, decision 0036) ------------------------------------------------

void Sequencer::startLive(const Song& song) noexcept
{
    resetTracks(song);
    const bool release = releasePending_;
    playing_ = true;
    mode_ = PlayMode::Live;
    releasePending_ = release;
}

void Sequencer::queueLive(const Song& song, int track, int row, bool atPhrase) noexcept
{
    if (track < 0 || track >= kTrackCount || row >= kSongRows || row < kLiveStop) {
        return;
    }
    if (mode() != PlayMode::Live) {
        startLive(song);
    }
    Track& t = tracks_[static_cast<std::size_t>(track)];
    t.queued = (row == kLiveStop && !t.active) ? kLiveNone : row;
    t.queuedAtPhrase = atPhrase && t.queued != kLiveNone;
}

// Live: the queued change (a chain or a stop) happens now, at the end of the track's chain or phrase.
void Sequencer::takeLiveQueue(const Song& song, Track& t) noexcept
{
    const int queued = t.queued;
    t.queued = kLiveNone;
    t.queuedAtPhrase = false;
    if (queued == kLiveStop) {
        t.active = false; // its note is released by tick()
    } else if (!enterChainAt(song, t, queued >= 0 ? queued : t.songRow)) {
        t.active = false; // the cell was emptied by an edit
    }
}

void Sequencer::queueLiveRow(const Song& song, int row) noexcept
{
    if (row < 0 || row >= kSongRows) {
        return;
    }
    for (int i = 0; i < kTrackCount; ++i) {
        queueLive(song, i, validChain(cellAt(song, row, i)) ? row : kLiveStop);
    }
}

// Idle tracks with a queued chain start together, on the lead track's next
// phrase start (the lowest-numbered track playing), or at once if none plays.
void Sequencer::liveStarts(const Song& song) noexcept
{
    const Track* lead = nullptr;
    for (const Track& t : tracks_) {
        if (t.active) {
            lead = &t;
            break;
        }
    }
    const bool now = lead == nullptr || (lead->ticksLeft == 0 && lead->phraseStep == 0);
    if (!now) {
        return;
    }
    for (Track& t : tracks_) {
        if (!t.active && t.queued >= 0) {
            const int row = t.queued;
            t = Track{};
            t.active = enterChainAt(song, t, row);
        }
    }
}

void Sequencer::stop() noexcept
{
    if (playing_) {
        releasePending_ = true;
    }
    playing_ = false;
}

TrackPosition Sequencer::position(int track) const noexcept
{
    TrackPosition p;
    if (track < 0 || track >= kTrackCount) {
        return p;
    }
    const Track& t = tracks_[static_cast<std::size_t>(track)];
    p.playing = playing_ && t.active && t.started;
    p.songRow = static_cast<std::uint8_t>(t.songRow);
    p.chainStep = static_cast<std::uint8_t>(t.chainStep);
    p.phraseStep = static_cast<std::uint8_t>(t.phraseStep);
    p.phrase = p.playing && t.previewNote < 0 ? t.phrase : kEmpty;
    p.table = p.playing && t.table >= 0 ? static_cast<std::uint8_t>(t.table) : kEmpty;
    p.chain = !p.playing || t.previewPhrase >= 0 || t.previewNote >= 0 ? kEmpty
              : t.previewChain >= 0                                    ? static_cast<std::uint8_t>(t.previewChain)
                                                                       : chainAt_[static_cast<std::size_t>(track)];
    p.tableRow = static_cast<std::uint8_t>(t.tableRow);
    p.queued = playing_ && mode_ == PlayMode::Live ? static_cast<std::int16_t>(t.queued) : kLiveNone;
    p.queuedAtPhrase = p.queued != kLiveNone && t.queuedAtPhrase;
    return p;
}

void Sequencer::emit(const StepEvent& e) noexcept
{
    // Remember the note's volume: a new note sets it (none = full), a volume alone changes it.
    if (e.track < kTrackCount) {
        int& v = tracks_[e.track].noteVolume;
        if (e.action == StepEvent::NoteAction::NoteOn && !e.legato) {
            v = e.hasVolume ? e.volume : -1;
        } else if (e.hasVolume) {
            v = e.volume;
        }
    }
    if (outCount_ < static_cast<int>(out_.size())) {
        out_[static_cast<std::size_t>(outCount_++)] = e;
    } else {
        ++dropped_;
    }
}

// Point the track at the first playable step of the chain in song row `row`.
// Returns false if the chain has no playable step.
bool Sequencer::enterChainAt(const Song& song, Track& t, int row) noexcept
{
    const std::uint8_t chainId = cellAt(song, row, static_cast<int>(&t - tracks_.data()));
    if (!validChain(chainId)) {
        return false;
    }
    const Chain& chain = song.chains[chainId];
    if (!validPhrase(chain.steps[0].phrase)) {
        return false; // a chain must start with a phrase
    }
    t.songRow = row;
    t.chainStep = 0;
    t.phraseStep = 0;
    t.grooveStep = 0;
    return true;
}

int Sequencer::stepTicks(const Song& song, Track& t) noexcept
{
    const Groove& g = song.grooves[static_cast<std::size_t>(t.groove)];
    if (g.ticks[0] == 0) {
        return kDefaultTicksPerStep;
    }
    if (t.grooveStep >= kGrooveSteps || g.ticks[static_cast<std::size_t>(t.grooveStep)] == 0) {
        t.grooveStep = 0;
    }
    return g.ticks[static_cast<std::size_t>(t.grooveStep++)];
}

// Move a track to its next step: phrase -> chain -> song row, with looping.
void Sequencer::advanceStep(const Song& song, Track& t) noexcept
{
    // ZB: end the phrase now; the next one starts at the hop's step.
    const int hop = t.hopTo;
    t.hopTo = -1;
    if (hop >= 0) {
        t.phraseStep = kPhraseSteps - 1;
    }
    advanceStepInner(song, t);
    if (hop >= 0 && t.active) {
        t.phraseStep = hop;
    }
}

void Sequencer::advanceStepInner(const Song& song, Track& t) noexcept
{
    const int track = static_cast<int>(&t - tracks_.data());
    // The phrase ends after its LENGTH (decision 0060); 16 unless set.
    const int length = validPhrase(t.phrase) ? song.phraseSettings[t.phrase].steps() : kPhraseSteps;
    if (++t.phraseStep < length) {
        return;
    }
    t.phraseStep = 0;
    t.grooveStep = 0; // the groove restarts with each phrase
    if (t.previewPhrase >= 0) {
        t.wrapped = true; // phrase preview: loop the same phrase (played once, the pass ends here)
        return;
    }
    if (mode_ == PlayMode::Live && t.queuedAtPhrase && t.queued != kLiveNone) {
        takeLiveQueue(song, t); // asked to change at the next phrase (decision 0043)
        return;
    }
    if (t.previewChain >= 0) {
        // Chain preview: the next step with a phrase, or back to the first.
        const Chain& chain = song.chains[static_cast<std::size_t>(t.previewChain)];
        const int next = t.chainStep + 1;
        t.chainStep = next < kChainSteps && validPhrase(chain.steps[static_cast<std::size_t>(next)].phrase) ? next : 0;
        return;
    }

    const std::uint8_t chainId = cellAt(song, t.songRow, track);
    if (validChain(chainId)) {
        const Chain& chain = song.chains[chainId];
        const int nextChainStep = t.chainStep + 1;
        if (nextChainStep < kChainSteps &&
            validPhrase(chain.steps[static_cast<std::size_t>(nextChainStep)].phrase)) {
            t.chainStep = nextChainStep;
            return;
        }
    }

    if (mode_ == PlayMode::Live) {
        // Live: the chain ends; the queued one follows, or a stop, or it loops.
        takeLiveQueue(song, t);
        return;
    }

    // Chain finished: next song row, or back to the top of this block.
    const int next = t.songRow + 1;
    int row = next;
    if (next >= kSongRows || !validChain(cellAt(song, next, track))) {
        // Loop to the top of this block. If our own cell was emptied by an edit,
        // the block is whatever filled run ends just above it.
        const int from = validChain(cellAt(song, t.songRow, track)) ? t.songRow : t.songRow - 1;
        row = (from >= 0 && validChain(cellAt(song, from, track))) ? blockStart(song, from, track) : -1;
        t.wrapped = true;
    }
    if (row < 0 || !enterChainAt(song, t, row)) {
        t.active = false; // the song changed under us and there is nothing left to play
    }
}

// Fills `e` from the track's current phrase step (no state changes besides the
// instrument and the phrase marker). Returns false if the step asks for nothing.
bool Sequencer::readStep(const Song& song, int index, Track& t, StepEvent& e) noexcept
{
    std::uint8_t phraseId = kEmpty;
    int transpose = 0;
    if (t.previewPhrase >= 0) {
        phraseId = static_cast<std::uint8_t>(t.previewPhrase);
    } else {
        const std::uint8_t chainId =
            t.previewChain >= 0 ? static_cast<std::uint8_t>(t.previewChain) : cellAt(song, t.songRow, index);
        chainAt_[static_cast<std::size_t>(index)] = chainId;
        if (!validChain(chainId)) {
            return false; // emptied by an edit since the step began: play nothing
        }
        const ChainStep& cs = song.chains[chainId].steps[static_cast<std::size_t>(t.chainStep)];
        phraseId = cs.phrase;
        transpose = cs.transpose;
    }
    t.phrase = phraseId;
    if (!validPhrase(phraseId)) {
        return false;
    }
    const PhraseSettings& settings = song.phraseSettings[phraseId];
    if (t.phraseStep >= settings.steps()) {
        t.phraseStep = settings.steps() - 1; // a hop (ZB) past a shorter phrase's end: its last step
    }
    const PhraseStep& ps = song.phrases[phraseId].steps[static_cast<std::size_t>(t.phraseStep)];

    if (ps.instrument != kEmpty) {
        t.instrument = ps.instrument;
    }
    e.instrument = t.instrument;
    e.hasVolume = (ps.flags & kStepHasVolume) != 0;
    e.volume = ps.volume;
    e.fxAddress = ps.fxAddress;
    e.fxValue = ps.fxValue;
    e.cmd = ps.cmd;
    e.cmdValue = ps.cmdValue;
    if (ps.note < kNoteCount) {
        const int note = ps.note + transpose + song.project.transpose;
        e.action = StepEvent::NoteAction::NoteOn;
        e.note = static_cast<std::uint8_t>(std::clamp(note, 0, kNoteCount - 1));
    } else if (ps.note == kNoteOff) {
        e.action = StepEvent::NoteAction::NoteOff;
    }
    // The phrase's command (decision 0060): every note whose step has no command of its own.
    if (e.action == StepEvent::NoteAction::NoteOn && e.cmd == kCmdNone && settings.cmd != kCmdNone) {
        e.cmd = settings.cmd;
        e.cmdValue = settings.cmdValue;
    }
    return e.action != StepEvent::NoteAction::None || e.hasVolume || ps.fxAddress != kEmpty ||
           e.cmd != kCmdNone || ps.instrument != kEmpty;
}

namespace {

// One cycle of a sine, -127..127, in 64 steps: integer, so vibrato and tremolo
// are identical on every platform.
constexpr std::array<int, 64> kSine = {
    0,    12,   25,   37,   49,   60,   71,   81,   90,   98,   106,  112,  117,  122,  125,  126,
    127,  126,  125,  122,  117,  112,  106,  98,   90,   81,   71,   60,   49,   37,   25,   12,
    0,    -12,  -25,  -37,  -49,  -60,  -71,  -81,  -90,  -98,  -106, -112, -117, -122, -125, -126,
    -127, -126, -125, -122, -117, -112, -106, -98,  -90,  -81,  -71,  -60,  -49,  -37,  -25,  -12};

constexpr int kMaxPitch = kNoteCount * 16; // 1/16 semitones

} // namespace

std::uint32_t Sequencer::random() noexcept
{
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
}

// A new note: pitch and level start fresh; arpeggio, vibrato and tremolo stop
// unless the step's own command starts them again. The instrument's own table
// starts with it (decision 0042); a 0Z on the step then replaces it.
void Sequencer::startNote(const Song& song, Track& t, StepEvent& e) noexcept
{
    t.baseNote = e.note;
    t.pitch = 0;
    t.level = 0xFF;
    t.rise = 0;
    t.glide = 0;
    t.arpX = t.arpY = t.arpTick = 0;
    t.vibSpeed = t.vibDepth = t.vibPhase = 0;
    t.tremSpeed = t.tremDepth = t.tremPhase = 0;
    t.table = -1; // a table lasts until the next note (unless that note starts one)
    t.tableTranspose = 0;
    if (e.instrument < kInstrumentCount) {
        const int own = instrumentTable(song.instruments[e.instrument]);
        if (own >= 0) {
            t.table = own;
            t.tableRow = 0;
            t.tableJump = -1;
            t.tableFresh = true;
        }
    }
    t.noteOn = true;
}

void Sequencer::applyCommand(Track& t, StepEvent& e, std::uint8_t cmd, std::uint8_t v) noexcept
{
    const int x = v >> 4;
    const int y = v & 0x0F;
    switch (cmd) {
    case kCmdArpeggio: t.arpX = x; t.arpY = y; t.arpTick = 0; break;
    case kCmdSlideUp: t.slide = v; break;
    case kCmdSlideDown: t.slide = -static_cast<int>(v); break;
    case kCmdVibrato: t.vibSpeed = x; t.vibDepth = y; t.vibPhase = 0; break;
    case kCmdFadeIn: t.fade = v; break;
    case kCmdFadeOut: t.fade = -static_cast<int>(v); t.rise = 0; break;
    case kCmdTremolo: t.tremSpeed = x; t.tremDepth = y; t.tremPhase = 0; break;
    case kCmdCut: t.cutLevel = x * 17; t.cutAt = y; break;
    case kCmdRetrigger: t.retrigEvery = y; t.retrigFade = x * 16; break;
    case kCmdKill: t.killAt = v; break;
    case kCmdOffset: e.sampleOffset = v; break;
    case kCmdMidiCc: e.midiCc = static_cast<std::int16_t>(std::min<int>(v, 0x7F)); break;
    case kCmdProgram: e.midiProgram = static_cast<std::int16_t>(std::min<int>(v, 0x7F)); break;
    case kCmdHop: t.hopTo = y; break;
    case kCmdTempo:
        if (v >= kMinTempo) {
            tempoOverride_ = v;
        }
        break;
    case kCmdGroove:
        if (v < kGrooveCount) {
            t.groove = v;
            t.grooveStep = 0;
        }
        break;
    case kCmdTable:
        if (v < kTableCount) {
            t.table = v;
            t.tableRow = 0;
            t.tableJump = -1;
            t.tableFresh = true;
        }
        break;
    default: break; // glide, delay and chance act on the note itself
    }
}

// Effects that fire at a given tick of the step. Returns true if `e` changed.
bool Sequencer::tickCommands(Track& t, StepEvent& e) noexcept
{
    bool any = false;
    if (t.retrigEvery > 0 && t.tickInStep > 0 && t.tickInStep % t.retrigEvery == 0 && t.noteOn &&
        e.action == StepEvent::NoteAction::None) {
        e.action = StepEvent::NoteAction::NoteOn;
        e.retrigger = true;
        e.note = t.baseNote;
        e.instrument = t.instrument;
        if (!e.hasVolume && t.noteVolume >= 0) {
            e.hasVolume = true; // the step's volume column, not full volume again
            e.volume = static_cast<std::uint8_t>(t.noteVolume);
        }
        t.level = std::max(0, t.level - t.retrigFade);
        any = true;
    }
    if (t.tickInStep == t.cutAt) {
        if (t.cutLevel == 0) {
            if (t.noteOn) {
                e.action = StepEvent::NoteAction::NoteOff;
                t.noteOn = false;
                any = true;
            }
        } else {
            t.level = t.cutLevel;
        }
        t.rise = 0;
    }
    if (t.tickInStep == t.killAt) {
        if (t.noteOn) {
            e.action = StepEvent::NoteAction::NoteOff;
            t.noteOn = false;
            any = true;
        }
        t.slide = t.fade = t.glide = t.retrigEvery = t.rise = 0;
        t.arpX = t.arpY = 0;
        t.vibDepth = t.tremDepth = 0;
        t.table = -1;
        t.tableTranspose = 0;
    }
    return any;
}

// One row of the track's table per tick. Volume and FX go out with the event,
// transpose joins the pitch offset, and the CMD acts as on a phrase step,
// except: ZB jumps to a row of this table, 0C and 0X act on this tick, and
// 0Q and 0Y (which need a note to hold back) and 0G (which needs a new note to
// glide to) do nothing; 0S acts only on a tick where a note starts or retriggers.
bool Sequencer::tickTable(const Song& song, Track& t, StepEvent& e) noexcept
{
    if (t.table < 0) {
        return false;
    }
    const Table& table = song.tables[static_cast<std::size_t>(t.table)];
    if (!t.tableFresh) {
        if (t.tableWait > 0) {
            --t.tableWait; // a slower table (decision 0044): the row holds, its transpose stays
            return false;
        }
        t.tableRow = t.tableJump >= 0 ? t.tableJump : (t.tableRow + 1) % kTableSteps;
    }
    t.tableFresh = false;
    t.tableJump = -1;
    t.tableWait = tableTicksPerRow(table) - 1;
    const TableStep& ts = table.steps[static_cast<std::size_t>(t.tableRow)];
    t.tableTranspose = ts.transpose;
    bool any = false;
    if ((ts.flags & kStepHasVolume) != 0) {
        e.hasVolume = true;
        e.volume = ts.volume;
        any = true;
    }
    if (ts.fxAddress != kEmpty) {
        e.fxAddress = ts.fxAddress;
        e.fxValue = ts.fxValue;
        any = true;
    }
    switch (ts.cmd) {
    case kCmdNone:
    case kCmdDelay:
    case kCmdChance: break;
    case kCmdHop: t.tableJump = ts.cmdValue & 0x0F; break;
    case kCmdCut:
        t.cutLevel = (ts.cmdValue >> 4) * 17;
        t.cutAt = t.tickInStep;
        break;
    case kCmdKill: t.killAt = t.tickInStep; break;
    case kCmdMidiCc:
    case kCmdProgram:
        applyCommand(t, e, ts.cmd, ts.cmdValue);
        any = true;
        break;
    case kCmdBeatRepeat: // 0B: the engine starts the repeat from this event (decision 0067)
        e.cmd = ts.cmd;
        e.cmdValue = ts.cmdValue;
        any = true;
        break;
    case kCmdTable:
        if (ts.cmdValue < kTableCount) {
            applyCommand(t, e, ts.cmd, ts.cmdValue); // switch tables: its row 0 plays next tick
            t.tableFresh = false;
            t.tableRow = kTableSteps - 1;
            t.tableWait = 0;
        } // no such table: the running one carries on undisturbed
        break;
    default: applyCommand(t, e, ts.cmd, ts.cmdValue); break;
    }
    return any;
}

// Advances the moving effects by one tick and puts the track's pitch offset and
// level in `e`. Returns true if they differ from what the voice last got.
bool Sequencer::modulate(Track& t, StepEvent& e) noexcept
{
    if (t.tickInStep > 0) {
        t.pitch = std::clamp(t.pitch + t.slide, -kMaxPitch, kMaxPitch);
        t.level = std::clamp(t.level + t.fade, 0, 0xFF);
    }
    if (t.rise > 0) { // 0I on a new note (decision 0076): silent on its first tick, then up to full
        if (t.riseFresh) {
            t.riseFresh = false;
        } else {
            t.level = std::min(0xFF, t.level + t.rise);
            t.rise = t.level == 0xFF ? 0 : t.rise;
        }
    }
    if (t.glide > 0 && !e.legato) {
        t.pitch = t.pitch > 0 ? std::max(0, t.pitch - t.glide) : std::min(0, t.pitch + t.glide);
        if (t.pitch == 0) {
            t.glide = 0;
        }
    }
    int pitch = t.pitch + t.tableTranspose * 16;
    if (t.arpX != 0 || t.arpY != 0) {
        const int arp[3] = {0, t.arpX, t.arpY};
        pitch += arp[t.arpTick % 3] * 16;
        ++t.arpTick;
    }
    if (t.vibDepth != 0) {
        pitch += kSine[static_cast<std::size_t>(t.vibPhase & 63)] * t.vibDepth / 64;
        t.vibPhase += t.vibSpeed;
    }
    int level = t.level;
    if (t.tremDepth != 0) {
        const int dip = (kSine[static_cast<std::size_t>(t.tremPhase & 63)] + 127) * t.tremDepth * 8 / 254;
        level = std::max(0, level - dip);
        t.tremPhase += t.tremSpeed;
    }
    e.pitch = static_cast<std::int16_t>(std::clamp(pitch, -kMaxPitch, kMaxPitch));
    e.level = static_cast<std::uint8_t>(level);
    return e.pitch != t.sentPitch || e.level != t.sentLevel;
}

// The end of a play-once pass: release every note now and stop.
void Sequencer::endSong(std::uint32_t frame) noexcept
{
    for (int i = 0; i < kTrackCount; ++i) {
        Track& t = tracks_[static_cast<std::size_t>(i)];
        if (t.noteOn) {
            StepEvent e;
            e.frame = frame;
            e.track = static_cast<std::uint8_t>(i);
            e.action = StepEvent::NoteAction::NoteOff;
            e.instrument = t.instrument;
            emit(e);
            t.noteOn = false;
        }
        t.active = false;
    }
    playing_ = false;
    songEnded_ = true;
    endFrame_ = frame;
}

void Sequencer::tick(const Song& song, std::uint32_t frame) noexcept
{
    // Tracks whose step ends on this tick move on first, so a play-once pass can
    // end before any of them plays the step it moved to. Moving touches only the
    // track itself, so doing it before the main loop changes nothing else.
    for (Track& t : tracks_) {
        if (t.active && t.previewNote < 0 && t.ticksLeft == 0 && t.started) {
            advanceStep(song, t);
        }
    }
    // A track that just stopped (live: told to; any mode: an edit left it nothing
    // to play) releases its note, or it would hang until Stop.
    for (int i = 0; i < kTrackCount; ++i) {
        Track& t = tracks_[static_cast<std::size_t>(i)];
        if (!t.active && t.noteOn && t.previewNote < 0) {
            StepEvent e;
            e.frame = frame;
            e.track = static_cast<std::uint8_t>(i);
            e.action = StepEvent::NoteAction::NoteOff;
            e.instrument = t.instrument;
            emit(e);
            t.noteOn = false;
        }
    }
    if (mode_ == PlayMode::Live) {
        liveStarts(song);
    }
    if (once_ && (mode_ == PlayMode::Song || mode_ == PlayMode::Phrase)) {
        bool done = true;
        for (const Track& t : tracks_) {
            done = done && (!t.inSong || !t.active || t.wrapped);
        }
        if (done) {
            endSong(frame);
            return;
        }
    }
    for (int i = 0; i < kTrackCount; ++i) {
        Track& t = tracks_[static_cast<std::size_t>(i)];
        if (!t.active) {
            continue;
        }
        StepEvent e;
        e.frame = frame;
        e.track = static_cast<std::uint8_t>(i);
        e.instrument = t.instrument;
        bool playNow = false; // a step (or a delayed one) takes effect on this tick

        if (t.previewNote >= 0) {
            if (!t.started) {
                // Table preview: one note with the table, and nothing after it.
                t.started = true;
                t.ticksLeft = 1 << 30;
                e.action = StepEvent::NoteAction::NoteOn;
                e.note = static_cast<std::uint8_t>(t.previewNote);
                e.cmd = kCmdTable;
                e.cmdValue = static_cast<std::uint8_t>(t.previewTable);
                playNow = true;
            }
        } else if (t.ticksLeft == 0) {
            // A started track already moved to its next step above.
            t.started = true;
            t.ticksLeft = stepTicks(song, t);
            t.tickInStep = 0;
            t.slide = t.fade = 0;
            t.delayAt = t.cutAt = t.killAt = -1;
            t.retrigEvery = 0;

            if (readStep(song, i, t, e)) {
                // 0Y: decide now whether the note plays (deterministic per seed).
                if (e.cmd == kCmdChance && e.action == StepEvent::NoteAction::NoteOn && e.cmdValue != 0xFF &&
                    (random() & 0xFF) >= e.cmdValue) {
                    e.action = StepEvent::NoteAction::None;
                }
                if (e.cmd == kCmdDelay && e.cmdValue > 0) {
                    t.delayed = e; // 0Q: the whole step waits (past the step's end: never plays)
                    t.delayAt = e.cmdValue;
                    e = StepEvent{};
                    e.frame = frame;
                    e.track = static_cast<std::uint8_t>(i);
                    e.instrument = t.instrument;
                } else {
                    playNow = true;
                }
            }
        } else if (t.tickInStep == t.delayAt) {
            const std::uint32_t f = e.frame;
            e = t.delayed;
            e.frame = f;
            playNow = true;
        }

        bool any = playNow;
        if (playNow) {
            if (e.action == StepEvent::NoteAction::NoteOn) {
                if (e.cmd == kCmdGlide && e.cmdValue > 0 && t.noteOn) {
                    // 0G: keep the voice, move its pitch from the old note to the new one.
                    t.pitch = std::clamp((t.baseNote - e.note) * 16 + t.pitch, -kMaxPitch, kMaxPitch);
                    t.baseNote = e.note;
                    t.glide = e.cmdValue;
                    e.legato = true;
                } else {
                    startNote(song, t, e);
                    if (e.cmd == kCmdTable && e.cmdValue >= kTableCount) {
                        t.table = -1; // 0Z with no such table on a note: this note plays without one
                    }
                }
            } else if (e.action == StepEvent::NoteAction::NoteOff) {
                t.noteOn = false;
            }
            if (e.cmd == kCmdFadeIn && e.cmdValue > 0 && e.action == StepEvent::NoteAction::NoteOn && !e.legato) {
                // 0I on a new note (decision 0076): it starts silent and rises xx a tick until full
                t.level = 0;
                t.rise = e.cmdValue;
                t.riseFresh = true;
            } else {
                applyCommand(t, e, e.cmd, e.cmdValue);
            }
        }
        any = tickTable(song, t, e) || any;
        any = tickCommands(t, e) || any;
        any = modulate(t, e) || any;
        if (any) {
            t.sentPitch = e.pitch;
            t.sentLevel = e.level;
            emit(e);
        }
        ++t.tickInStep;
        --t.ticksLeft;
    }
    ++ticks_;
}

int Sequencer::advance(const Song& song, int frames, std::span<StepEvent> out) noexcept
{
    out_ = out;
    outCount_ = 0;
    tickCount_ = 0;

    if (releasePending_) {
        for (int i = 0; i < kTrackCount; ++i) {
            Track& t = tracks_[static_cast<std::size_t>(i)];
            if (t.noteOn) {
                StepEvent e;
                e.track = static_cast<std::uint8_t>(i);
                e.action = StepEvent::NoteAction::NoteOff;
                e.instrument = t.instrument;
                emit(e);
                t.noteOn = false;
            }
        }
        releasePending_ = false;
    }

    if (!playing_ || frames <= 0) {
        return outCount_;
    }

    std::uint64_t done = 0;
    const auto total = static_cast<std::uint64_t>(frames);
    while (done < total) {
        if (clock_.samplesUntilTick() == 0) {
            // Tempo edits (or ZT) apply from this tick on; a followed external clock overrides both.
            if (externalLength256_ != 0) {
                clock_.setLength256(externalLength256_);
            } else {
                clock_.setTempo(tempoOverride_ != 0 ? static_cast<std::uint16_t>(tempoOverride_) : song.project.tempo);
            }
            clock_.startTick();
            if (tickCount_ < static_cast<int>(tickFrames_.size())) {
                tickFrames_[static_cast<std::size_t>(tickCount_++)] = static_cast<std::uint32_t>(done);
            }
            tick(song, static_cast<std::uint32_t>(done));
            if (!playing_) {
                break; // a play-once pass ended on this tick
            }
        }
        const std::uint64_t step = std::min(clock_.samplesUntilTick(), total - done);
        clock_.advance(step);
        done += step;
    }
    return outCount_;
}

} // namespace tracker::engine
