#include "midi_sync.hpp"

#include "tracker/platform/platform.hpp"

#include <algorithm>
#include <vector>

namespace tracker::app {

namespace {

constexpr std::uint8_t kClock = 0xF8;
constexpr std::uint8_t kStart = 0xFA;
constexpr std::uint8_t kContinue = 0xFB;
constexpr std::uint8_t kStop = 0xFC;

} // namespace

MidiSync::MidiSync(engine::Engine& engine, const AudioClock& clock, int sampleRate, std::int64_t latencyNs)
    : engine_(engine), clock_(clock), rate_(sampleRate), latencyNs_(latencyNs)
{
}

MidiSync::~MidiSync()
{
    stopMidiOut();
    stopClockIn();
}

void MidiSync::stopMidiOut()
{
    engine_.setClockOut(false);
    engine_.setMidiNotesOut(false);
    quit_.store(true);
    if (sender_.joinable()) {
        sender_.join();
    }
    quit_.store(false);
    if (out_) {
        // Nothing left hanging on the synths: All Notes Off on every channel.
        for (std::uint8_t ch = 0; ch < 16; ++ch) {
            const std::uint8_t off[3] = {static_cast<std::uint8_t>(0xB0 | ch), 0x7B, 0x00};
            out_->send(off, 3);
        }
    }
    out_.reset();
    engine::MidiOutEvent e;
    while (engine_.popMidiOut(e)) {
        // events queued for the old port: dropped
    }
}

void MidiSync::stopClockIn()
{
    engine_.setClockFollow(false);
    in_.reset(); // no input callback after this
}

bool MidiSync::wallFor(std::uint64_t frame, std::uint64_t& ns) const noexcept
{
    std::uint64_t a = 0;
    std::uint64_t t = 0;
    if (!clock_.read(a, t)) {
        return false;
    }
    const double offset = (static_cast<double>(frame) - static_cast<double>(a)) * 1.0e9 / rate_ + static_cast<double>(latencyNs_.load(std::memory_order_relaxed));
    ns = static_cast<std::uint64_t>(std::max(0.0, static_cast<double>(t) + offset));
    return true;
}

bool MidiSync::frameAt(std::uint64_t ns, std::uint64_t& frame) const noexcept
{
    std::uint64_t a = 0;
    std::uint64_t t = 0;
    if (!clock_.read(a, t)) {
        return false;
    }
    const double frames = (static_cast<double>(ns) - static_cast<double>(t) - static_cast<double>(latencyNs_.load(std::memory_order_relaxed))) * rate_ / 1.0e9;
    frame = static_cast<std::uint64_t>(std::max(0.0, static_cast<double>(a) + frames));
    return true;
}

bool MidiSync::startMidiOut(int outputIndex, bool clock, std::string& error)
{
    stopMidiOut();
    out_ = platform::MidiOut::open(outputIndex, error);
    if (!out_) {
        return false;
    }
    engine_.setMidiNotesOut(true);
    engine_.setClockOut(clock);
    sender_ = std::thread([this] { sendLoop(); });
    return true;
}

bool MidiSync::startClockIn(int inputIndex, std::string& error)
{
    stopClockIn();
    in_ = platform::MidiIn::open(inputIndex, &MidiSync::onMidiIn, this, error);
    if (!in_) {
        return false;
    }
    engine_.setClockFollow(true);
    return true;
}

bool MidiOutQueue::push(const engine::MidiOutEvent& e)
{
    if (waiting() >= kMaxWaiting) {
        return false;
    }
    if (events_.capacity() == 0) {
        events_.reserve(1024);
    }
    events_.push_back(e);
    return true;
}

void MidiOutQueue::sortWaiting()
{
    std::stable_sort(events_.begin() + static_cast<std::ptrdiff_t>(head_), events_.end(),
                     [](const engine::MidiOutEvent& a, const engine::MidiOutEvent& b) { return a.frame < b.frame; });
}

void MidiOutQueue::pop() noexcept
{
    ++head_;
    if (head_ == events_.size()) {
        events_.clear();
        head_ = 0;
    } else if (head_ >= kCompactAt) {
        events_.erase(events_.begin(), events_.begin() + static_cast<std::ptrdiff_t>(head_));
        head_ = 0;
    }
}

// Sends each event when its frame is heard: wakes at least every millisecond,
// sleeps precisely up to the next one due. The engine queues a sub-block's
// clock ticks before its notes, so new events are put in frame order first
// (stable: events at one frame keep the engine's order, note offs before ons).
void MidiSync::sendLoop()
{
    MidiOutQueue pending;
    while (!quit_.load(std::memory_order_relaxed)) {
        engine::MidiOutEvent e;
        bool fresh = false;
        while (engine_.popMidiOut(e)) {
            fresh = pending.push(e) || fresh;
        }
        if (fresh) {
            pending.sortWaiting();
        }
        const std::uint64_t now = platform::nowNs();
        std::uint64_t wakeAt = now + 1'000'000;
        while (!pending.empty()) {
            const engine::MidiOutEvent& next = pending.front();
            std::uint64_t due = 0;
            if (!wallFor(next.frame, due)) {
                break; // no audio clock yet
            }
            if (due > now + 100'000) { // more than 0.1 ms away: not yet
                wakeAt = std::min(wakeAt, due);
                break;
            }
            if (next.kind == engine::MidiOutEvent::Kind::Message) {
                out_->send(next.bytes.data(), next.size);
            } else {
                const std::uint8_t byte = next.kind == engine::MidiOutEvent::Kind::Start ? kStart
                                          : next.kind == engine::MidiOutEvent::Kind::Stop ? kStop
                                                                                          : kClock;
                out_->send(&byte, 1);
            }
            sent_.fetch_add(1, std::memory_order_relaxed);
            pending.pop();
        }
        const std::uint64_t after = platform::nowNs();
        if (wakeAt > after) {
            platform::sleepNs(wakeAt - after);
        }
    }
}

void MidiSync::onMidiIn(void* user, const std::uint8_t* bytes, std::size_t count)
{
    auto* self = static_cast<MidiSync*>(user);
    const std::uint64_t now = platform::nowNs();
    for (std::size_t i = 0; i < count; ++i) {
        engine::ClockInEvent e;
        switch (bytes[i]) {
        case kClock: e.kind = engine::ClockInEvent::Kind::Tick; break;
        case kStart: e.kind = engine::ClockInEvent::Kind::Start; break;
        case kContinue: e.kind = engine::ClockInEvent::Kind::Continue; break;
        case kStop: e.kind = engine::ClockInEvent::Kind::Stop; break;
        default: continue; // not clock
        }
        if (!self->frameAt(now, e.frame)) {
            return; // audio not running yet: nothing to line up with
        }
        self->engine_.postClockIn(e);
        self->received_.fetch_add(1, std::memory_order_relaxed);
    }
}

} // namespace tracker::app
