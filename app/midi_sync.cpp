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
    quit_.store(true);
    if (sender_.joinable()) {
        sender_.join();
    }
    engine_.setClockOut(false);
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
    const double offset = (static_cast<double>(frame) - static_cast<double>(a)) * 1.0e9 / rate_ + static_cast<double>(latencyNs_);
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
    const double frames = (static_cast<double>(ns) - static_cast<double>(t) - static_cast<double>(latencyNs_)) * rate_ / 1.0e9;
    frame = static_cast<std::uint64_t>(std::max(0.0, static_cast<double>(a) + frames));
    return true;
}

bool MidiSync::startClockOut(int outputIndex, std::string& error)
{
    out_ = platform::MidiOut::open(outputIndex, error);
    if (!out_) {
        return false;
    }
    engine_.setClockOut(true);
    sender_ = std::thread([this] { sendLoop(); });
    return true;
}

bool MidiSync::startClockIn(int inputIndex, std::string& error)
{
    in_ = platform::MidiIn::open(inputIndex, &MidiSync::onMidiIn, this, error);
    if (!in_) {
        return false;
    }
    engine_.setClockFollow(true);
    return true;
}

// Sends each clock event when its frame is heard: wakes at least every
// millisecond, sleeps precisely up to the next one due.
void MidiSync::sendLoop()
{
    std::vector<engine::ClockOutEvent> pending;
    pending.reserve(1024);
    std::size_t head = 0;
    while (!quit_.load(std::memory_order_relaxed)) {
        engine::ClockOutEvent e;
        while (engine_.popClockOut(e)) {
            if (pending.size() < 4096) { // no audio clock to time them by: keep only so many
                pending.push_back(e);
            }
        }
        const std::uint64_t now = platform::nowNs();
        std::uint64_t wakeAt = now + 1'000'000;
        while (head < pending.size()) {
            std::uint64_t due = 0;
            if (!wallFor(pending[head].frame, due)) {
                break; // no audio clock yet
            }
            if (due > now + 100'000) { // more than 0.1 ms away: not yet
                wakeAt = std::min(wakeAt, due);
                break;
            }
            const std::uint8_t byte = pending[head].kind == engine::ClockOutEvent::Kind::Start  ? kStart
                                      : pending[head].kind == engine::ClockOutEvent::Kind::Stop ? kStop
                                                                                                  : kClock;
            out_->send(&byte, 1);
            sent_.fetch_add(1, std::memory_order_relaxed);
            ++head;
        }
        if (head == pending.size()) {
            pending.clear();
            head = 0;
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
