#pragma once

// MIDI clock between the engine and MIDI ports (M4.2, decision 0034).
//
// The engine works in output frames; MIDI works in wall-clock time. AudioClock
// ties the two together: every audio callback publishes the frame it starts
// handing out and when. A frame is heard about one device buffer (plus a
// user offset) after its callback.
//
// Clock out: a thread takes the engine's Start / Tick / Stop events and sends
// FA / F8 / FC when their frame is heard. MIDI out instruments' notes, program
// changes, bends and controllers (M4.3) go out the same way, on the same port.
// Clock in: each FA / FB / F8 / FC that arrives is stamped with the frame being
// heard at that moment and passed to the engine, which follows it.

#include "tracker/engine/engine.hpp"
#include "tracker/platform/midi.hpp"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <thread>
#include <vector>

namespace tracker::app {

class AudioClock {
public:
    // Audio thread, at the start of each callback: the first frame it hands out, and now.
    void publish(std::uint64_t frame, std::uint64_t nowNs) noexcept
    {
        version_.fetch_add(1, std::memory_order_acq_rel); // odd: being written
        frame_.store(frame, std::memory_order_relaxed);
        ns_.store(nowNs, std::memory_order_relaxed);
        running_.store(true, std::memory_order_relaxed);
        version_.fetch_add(1, std::memory_order_release); // even: consistent
    }
    // When the device has stopped (closed, or about to reopen): read() is false again until a
    // new device's first callback, so nothing is timed against a clock that is no longer running.
    void clear() noexcept
    {
        // Written like a publish (the version only grows), so a read that began before this
        // can never pass its check with half the old stamp and half of what follows.
        version_.fetch_add(1, std::memory_order_acq_rel);
        frame_.store(0, std::memory_order_relaxed);
        ns_.store(0, std::memory_order_relaxed);
        running_.store(false, std::memory_order_relaxed);
        version_.fetch_add(1, std::memory_order_release);
    }
    // Any thread. False until the first callback (and after clear()).
    bool read(std::uint64_t& frame, std::uint64_t& ns) const noexcept
    {
        for (int tries = 0; tries < 100; ++tries) {
            const std::uint64_t v = version_.load(std::memory_order_acquire);
            if ((v & 1u) != 0) {
                continue;
            }
            frame = frame_.load(std::memory_order_relaxed);
            ns = ns_.load(std::memory_order_relaxed);
            const bool running = running_.load(std::memory_order_relaxed);
            std::atomic_thread_fence(std::memory_order_acquire);
            if (version_.load(std::memory_order_relaxed) == v) {
                return running;
            }
        }
        return false;
    }

private:
    std::atomic<std::uint64_t> version_{0};
    std::atomic<std::uint64_t> frame_{0};
    std::atomic<std::uint64_t> ns_{0};
    std::atomic<bool> running_{false}; // a device has published, and not been cleared since
};

// The sender's queue: events waiting to be sent, in frame order. Sent events
// are dropped as it goes, so a queue that never quite empties (a large buffer
// or a positive offset keeps some always waiting) still takes new events.
class MidiOutQueue {
public:
    static constexpr std::size_t kMaxWaiting = 4096; // more: dropped (no audio clock to send them by)
    static constexpr std::size_t kCompactAt = 256;   // sent events kept before they are dropped

    bool push(const engine::MidiOutEvent& e); // false: full, not kept
    void sortWaiting();                       // frame order; events at one frame keep their order
    bool empty() const noexcept { return head_ == events_.size(); }
    const engine::MidiOutEvent& front() const noexcept { return events_[head_]; }
    void pop() noexcept;
    std::size_t waiting() const noexcept { return events_.size() - head_; }
    std::size_t stored() const noexcept { return events_.size(); } // waiting plus sent ones not yet dropped

private:
    std::vector<engine::MidiOutEvent> events_;
    std::size_t head_ = 0;
};

class MidiSync {
public:
    // `latencyNs`: from a callback to its first frame being heard (device buffer + offset).
    MidiSync(engine::Engine& engine, const AudioClock& clock, int sampleRate, std::int64_t latencyNs);
    ~MidiSync(); // stops the sender thread and closes the ports
    MidiSync(const MidiSync&) = delete;
    MidiSync& operator=(const MidiSync&) = delete;

    // Opens a port and turns that direction on in the engine. MIDI out sends
    // MIDI out instruments' notes, and the clock if `clock`.
    bool startMidiOut(int outputIndex, bool clock, std::string& error);
    bool startClockIn(int inputIndex, std::string& error);
    // Closes a port (Settings screen, M4.6). Stopping MIDI out sends All Notes Off first.
    void stopMidiOut();
    void stopClockIn();
    bool midiOutOpen() const noexcept { return out_ != nullptr; }
    bool clockInOpen() const noexcept { return in_ != nullptr; }
    // Clock out on or off while the port stays open.
    void setClockOut(bool on) { engine_.setClockOut(on && out_ != nullptr); }
    // A new device buffer or offset (any time).
    void setLatencyNs(std::int64_t ns) noexcept { latencyNs_.store(ns, std::memory_order_relaxed); }

    // Messages sent and received so far (for the exit report): clock and notes out, clock in.
    std::uint64_t sent() const noexcept { return sent_.load(); }
    std::uint64_t received() const noexcept { return received_.load(); }

    // Wall time a frame is heard, and the frame heard at a wall time (false before audio runs).
    bool wallFor(std::uint64_t frame, std::uint64_t& ns) const noexcept;
    bool frameAt(std::uint64_t ns, std::uint64_t& frame) const noexcept;

private:
    static void onMidiIn(void* user, const std::uint8_t* bytes, std::size_t count);
    void sendLoop();

    engine::Engine& engine_;
    const AudioClock& clock_;
    int rate_;
    std::atomic<std::int64_t> latencyNs_;
    std::unique_ptr<platform::MidiOut> out_;
    std::unique_ptr<platform::MidiIn> in_;
    std::thread sender_;
    std::atomic<bool> quit_{false};
    std::atomic<std::uint64_t> sent_{0};
    std::atomic<std::uint64_t> received_{0};
};

} // namespace tracker::app
