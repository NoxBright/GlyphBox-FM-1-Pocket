#include "tracker/engine/sequencer.hpp"

#include <algorithm>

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

Sequencer::Sequencer(int sampleRate) noexcept : sampleRate_(sampleRate), clock_(sampleRate, kDefaultTempo) {}

// Clears every track's position, keeping note-on flags so sounding notes are
// released at frame 0 of the next advance(), before any new note.
void Sequencer::resetTracks(const Song& song) noexcept
{
    clock_.reset(sampleRate_, song.project.tempo);
    bool anySounding = false;
    for (Track& t : tracks_) {
        const bool wasSounding = t.noteOn;
        anySounding = anySounding || wasSounding;
        t = Track{};
        t.noteOn = wasSounding;
    }
    releasePending_ = anySounding;
}

void Sequencer::playPhrase(const Song& song, int track, int phrase) noexcept
{
    resetTracks(song);
    if (track < 0 || track >= kTrackCount || phrase < 0 || phrase >= kPhraseCount) {
        playing_ = false;
        return;
    }
    Track& t = tracks_[static_cast<std::size_t>(track)];
    t.previewPhrase = phrase;
    t.active = true;
    playing_ = true;
}

void Sequencer::play(const Song& song, int row) noexcept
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
    }
    playing_ = true;
    releasePending_ = release;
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
    p.phrase = p.playing ? t.phrase : kEmpty;
    return p;
}

void Sequencer::emit(const StepEvent& e) noexcept
{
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
    const Groove& g = song.grooves[0];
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
    const int track = static_cast<int>(&t - tracks_.data());
    if (++t.phraseStep < kPhraseSteps) {
        return;
    }
    t.phraseStep = 0;
    t.grooveStep = 0; // the groove restarts with each phrase
    if (t.previewPhrase >= 0) {
        return; // phrase preview: loop the same phrase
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

    // Chain finished: next song row, or back to the top of this block.
    const int next = t.songRow + 1;
    int row = next;
    if (next >= kSongRows || !validChain(cellAt(song, next, track))) {
        // Loop to the top of this block. If our own cell was emptied by an edit,
        // the block is whatever filled run ends just above it.
        const int from = validChain(cellAt(song, t.songRow, track)) ? t.songRow : t.songRow - 1;
        row = (from >= 0 && validChain(cellAt(song, from, track))) ? blockStart(song, from, track) : -1;
    }
    if (row < 0 || !enterChainAt(song, t, row)) {
        t.active = false; // the song changed under us and there is nothing left to play
    }
}

void Sequencer::emitStep(const Song& song, int index, Track& t, std::uint32_t frame) noexcept
{
    std::uint8_t phraseId = kEmpty;
    int transpose = 0;
    if (t.previewPhrase >= 0) {
        phraseId = static_cast<std::uint8_t>(t.previewPhrase);
    } else {
        const std::uint8_t chainId = cellAt(song, t.songRow, index);
        if (!validChain(chainId)) {
            return; // emptied by an edit since the step began: play nothing
        }
        const ChainStep& cs = song.chains[chainId].steps[static_cast<std::size_t>(t.chainStep)];
        phraseId = cs.phrase;
        transpose = cs.transpose;
    }
    t.phrase = phraseId;
    if (!validPhrase(phraseId)) {
        return;
    }
    const PhraseStep& ps = song.phrases[phraseId].steps[static_cast<std::size_t>(t.phraseStep)];

    if (ps.instrument != kEmpty) {
        t.instrument = ps.instrument;
    }

    StepEvent e;
    e.frame = frame;
    e.track = static_cast<std::uint8_t>(index);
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
        t.noteOn = true;
    } else if (ps.note == kNoteOff) {
        e.action = StepEvent::NoteAction::NoteOff;
        t.noteOn = false;
    }

    const bool anything = e.action != StepEvent::NoteAction::None || e.hasVolume || ps.fxAddress != kEmpty ||
                          ps.cmd != kCmdNone || ps.instrument != kEmpty;
    if (anything) {
        emit(e);
    }
}

void Sequencer::tick(const Song& song, std::uint32_t frame) noexcept
{
    for (int i = 0; i < kTrackCount; ++i) {
        Track& t = tracks_[static_cast<std::size_t>(i)];
        if (!t.active) {
            continue;
        }
        if (t.ticksLeft == 0) {
            if (t.started) {
                advanceStep(song, t);
                if (!t.active) {
                    continue;
                }
            }
            t.started = true;
            t.ticksLeft = stepTicks(song, t);
            emitStep(song, i, t, frame);
        }
        --t.ticksLeft;
    }
    ++ticks_;
}

int Sequencer::advance(const Song& song, int frames, std::span<StepEvent> out) noexcept
{
    out_ = out;
    outCount_ = 0;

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
            clock_.setTempo(song.project.tempo); // tempo edits apply from this tick on
            clock_.startTick();
            tick(song, static_cast<std::uint32_t>(done));
        }
        const std::uint64_t step = std::min(clock_.samplesUntilTick(), total - done);
        clock_.advance(step);
        done += step;
    }
    return outCount_;
}

} // namespace tracker::engine
