// M4.2: MIDI clock out (24 PPQN, start/stop) and following an external clock (decision 0034).

#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/realtime.hpp"
#include "tracker/engine/tick_clock.hpp"

#include <doctest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

using namespace tracker;
using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

constexpr int kRate = 48000;
constexpr int kBlock = 256;
// The long runs: ten minutes in optimised builds (the M4 exit criterion's length), one in
// Debug, where rendering is ~20x slower.
#ifdef NDEBUG
constexpr double kLongRun = 600.0;
#else
constexpr double kLongRun = 60.0;
#endif

struct Rig {
    std::unique_ptr<Engine> engine = std::make_unique<Engine>(kRate);
    Document doc{engine.get()};
    std::vector<float> buf = std::vector<float>(kBlock * 2);

    // An empty song: the clock ticks whether or not anything sounds, and silence renders fast.
    explicit Rig(int bpm = 120)
    {
        REQUIRE(doc.edit(setTempo(doc.song(), static_cast<std::uint16_t>(bpm))));
        while (doc.pending() > 0) {
            doc.flush();
            engine->process(nullptr, 0);
        }
    }
    void block() { engine->process(buf.data(), kBlock); }
    std::vector<MidiOutEvent> drain()
    {
        std::vector<MidiOutEvent> out;
        MidiOutEvent e;
        while (engine->popMidiOut(e)) {
            out.push_back(e);
        }
        return out;
    }
};

std::vector<std::uint64_t> ticksOf(const std::vector<MidiOutEvent>& events)
{
    std::vector<std::uint64_t> t;
    for (const MidiOutEvent& e : events) {
        if (e.kind == MidiOutEvent::Kind::Tick) {
            t.push_back(e.frame);
        }
    }
    return t;
}

// A deterministic jitter in [-amount, amount] samples.
struct Jitter {
    std::uint32_t x = 12345u;
    int next(int amount)
    {
        x ^= x << 13;
        x ^= x >> 17;
        x ^= x << 5;
        return amount == 0 ? 0 : static_cast<int>(x % static_cast<std::uint32_t>(2 * amount + 1)) - amount;
    }
};

} // namespace

TEST_CASE("clock out: Start, then 24 ticks per beat at the engine's own tick frames, then Stop")
{
    Rig r(120); // 120 BPM: a tick is exactly 1000 samples
    r.engine->setClockOut(true);
    r.block();
    CHECK(r.drain().empty()); // stopped: no clock
    r.engine->post({Command::Type::Play, 0.0f});
    const std::uint64_t playFrame = r.engine->framesOut(); // the play begins with the next block
    for (int b = 0; b < 400; ++b) {
        r.block();
    }
    r.engine->post({Command::Type::Stop});
    r.block();
    const auto events = r.drain();
    REQUIRE(events.size() > 3);
    CHECK(events.front().kind == MidiOutEvent::Kind::Start);
    CHECK(events.front().frame == playFrame);
    CHECK(events.back().kind == MidiOutEvent::Kind::Stop);
    const auto ticks = ticksOf(events);
    CHECK(ticks.front() == playFrame);
    for (std::size_t i = 1; i < ticks.size(); ++i) {
        REQUIRE(ticks[i] - ticks[i - 1] == 1000);
    }
    CHECK(ticks.size() == 400 * kBlock / 1000 + 1); // 102 400 frames of play: ticks 0..102
}

TEST_CASE("clock out: nothing while previewing a phrase, or when it is off; a new play restarts it")
{
    Rig r;
    r.engine->setClockOut(true);
    Command phrase{Command::Type::PlayPhrase, 0.0f, 0};
    r.engine->post(phrase);
    for (int b = 0; b < 50; ++b) {
        r.block();
    }
    CHECK(r.drain().empty());

    r.engine->post({Command::Type::Play, 0.0f});
    for (int b = 0; b < 20; ++b) {
        r.block();
    }
    r.engine->post({Command::Type::Play, 0.0f}); // play again from the top
    r.block();
    const auto events = r.drain();
    int starts = 0;
    int stops = 0;
    for (const MidiOutEvent& e : events) {
        starts += e.kind == MidiOutEvent::Kind::Start ? 1 : 0;
        stops += e.kind == MidiOutEvent::Kind::Stop ? 1 : 0;
    }
    CHECK(starts == 2);
    CHECK(stops == 1); // between the two plays

    r.engine->setClockOut(false);
    for (int b = 0; b < 20; ++b) {
        r.block();
    }
    CHECK(r.drain().empty());
}

namespace {

// A master clock heard by the follower `latency` frames after it happened
// (MIDI arrives when the master's beat is heard; our audio is rendered ahead).
struct Master {
    double period;     // samples per tick
    double next;       // frame of the next tick
    std::int64_t index = -1;
    std::vector<std::uint64_t> ticks{}; // a default: Clang warns about aggregates that leave a field out
};

struct FollowResult {
    double meanError = 0.0;  // |ours - master| per tick, after settling (outside a tempo jump's 2 beats)
    double maxError = 0.0;
    std::size_t compared = 0;
    float bpm = 0.0f;
    double jumpPeak = 0.0;   // the largest error in the 2 beats after a tempo jump
    double jumpEnd = 0.0;    // the largest error in the beat after those 2
};

// Runs a follower against `master` for `seconds`. The master starts after 0.1 s;
// `tempoAt`/`newPeriod` change its tempo once; `jitter` is per-tick arrival
// jitter in samples. Errors are measured from tick `settle` on.
FollowResult follow(Rig& r, Master master, double seconds, int jitter, std::size_t settle, double tempoAt = -1.0,
                    double newPeriod = 0.0, int latency = 512)
{
    r.engine->setClockFollow(true);
    r.engine->setClockOut(true); // to observe our ticks
    Jitter j;
    const auto startFrame = static_cast<std::uint64_t>(0.1 * kRate);
    bool started = false;
    std::vector<std::uint64_t> ours;
    const auto total = static_cast<std::uint64_t>(seconds * kRate);
    master.next = static_cast<double>(startFrame) + master.period; // the first clock after Start is tick 0
    while (r.engine->framesOut() < total) {
        const std::uint64_t heard = r.engine->framesOut() > static_cast<std::uint64_t>(latency) ? r.engine->framesOut() - latency : 0;
        if (!started && heard >= startFrame) {
            r.engine->postClockIn({ClockInEvent::Kind::Start, startFrame});
            started = true;
        }
        while (started && master.next <= static_cast<double>(heard)) {
            const auto frame = static_cast<std::uint64_t>(std::llround(master.next));
            master.ticks.push_back(frame);
            r.engine->postClockIn({ClockInEvent::Kind::Tick, static_cast<std::uint64_t>(static_cast<std::int64_t>(frame) + j.next(jitter))});
            if (tempoAt > 0.0 && master.next >= tempoAt * kRate && master.period != newPeriod) {
                master.period = newPeriod;
            }
            master.next += master.period;
        }
        r.block();
        for (std::uint64_t t : ticksOf(r.drain())) {
            ours.push_back(t);
        }
    }
    FollowResult res;
    const std::size_t n = std::min(ours.size(), master.ticks.size());
    std::size_t jumpTick = n;
    for (std::size_t k = 0; k < n && tempoAt > 0.0; ++k) {
        if (static_cast<double>(master.ticks[k]) >= tempoAt * kRate) {
            jumpTick = k;
            break;
        }
    }
    for (std::size_t k = settle; k < n; ++k) {
        const double e = std::fabs(static_cast<double>(ours[k]) - static_cast<double>(master.ticks[k]));
        if (k >= jumpTick && k < jumpTick + 2 * kTicksPerBeat) {
            res.jumpPeak = std::max(res.jumpPeak, e);
            continue;
        }
        if (k >= jumpTick + 2 * kTicksPerBeat && k < jumpTick + 3 * kTicksPerBeat) {
            res.jumpEnd = std::max(res.jumpEnd, e);
        }
        res.meanError += e;
        res.maxError = std::max(res.maxError, e);
        ++res.compared;
    }
    res.meanError /= static_cast<double>(std::max<std::size_t>(1, res.compared));
    res.bpm = r.engine->externalBpm();
    // Every master tick has a tick of ours (none lost, none extra, beyond the last few in flight).
    CHECK(ours.size() + 4 >= master.ticks.size());
    CHECK(ours.size() <= master.ticks.size() + 4);
    return res;
}

} // namespace

TEST_CASE("clock in: a steady master is followed tick for tick, from its first clock")
{
    Rig r(90); // the song's own tempo differs: the master's rules
    const FollowResult f = follow(r, Master{1000.0, 0.0}, 10.0, 0, 48);
    MESSAGE("steady 120 BPM: mean error ", f.meanError, " samples, max ", f.maxError);
    CHECK(f.compared > 400);
    CHECK(f.maxError <= 2.0);
    CHECK(f.bpm == doctest::Approx(120.0f).epsilon(0.001));
}

TEST_CASE("clock in: jittery MIDI (1 ms) stays locked; a sudden tempo jump is caught within two beats")
{
    Rig r;
    // 125 BPM (960 samples per tick), +-48 samples (1 ms) of arrival jitter, then 150 BPM at once after 6 s.
    const FollowResult f = follow(r, Master{960.0, 0.0}, 12.0, 48, 96, 6.0, 800.0);
    MESSAGE("jitter 1 ms, 125 -> 150 BPM: mean error ", f.meanError, " samples, max ", f.maxError, "; at the jump: peak ",
            f.jumpPeak, ", the beat after two ", f.jumpEnd);
    CHECK(f.meanError < 24.0);  // under half a millisecond on average
    CHECK(f.maxError < 100.0);  // about 2 ms, outside the jump
    CHECK(f.jumpPeak < 960.0);  // a 20 % jump in one tick: at most 20 ms behind, briefly
    CHECK(f.jumpEnd < 48.0);    // locked again (1 ms) within two beats
    CHECK(f.bpm == doctest::Approx(150.0f).epsilon(0.01));
}

TEST_CASE("clock in: a burst of ticks (a USB hiccup) never runs faster than the tempo range, and locks again")
{
    Rig r;
    r.engine->setClockFollow(true);
    r.engine->setClockOut(true); // to observe our ticks
    // A 120 BPM master (1000 samples per tick, tick k due at start + 1000 (k + 1)).
    // Twice a tick is held up and arrives one frame before the next: at the very
    // start (no tempo known yet) and in the middle of the song.
    const std::uint64_t start = 4096;
    std::vector<std::uint64_t> master;
    for (int k = 0; k < 400; ++k) {
        master.push_back(start + 1000 * static_cast<std::uint64_t>(k + 1));
    }
    master[0] = master[1] - 1;
    master[150] = master[151] - 1;
    std::size_t sent = 0;
    bool started = false;
    std::vector<std::uint64_t> ours;
    std::size_t mostPerBlock = 0;
    float fastest = 0.0f;
    while (r.engine->framesOut() < start + 400 * 1000) {
        const std::uint64_t now = r.engine->framesOut();
        if (!started && now >= start) {
            r.engine->postClockIn({ClockInEvent::Kind::Start, start});
            started = true;
        }
        while (started && sent < master.size() && master[sent] <= now) {
            r.engine->postClockIn({ClockInEvent::Kind::Tick, master[sent++]});
        }
        r.block();
        const auto t = ticksOf(r.drain());
        mostPerBlock = std::max(mostPerBlock, t.size());
        ours.insert(ours.end(), t.begin(), t.end());
        fastest = std::max(fastest, r.engine->externalBpm());
    }
    CHECK(fastest <= static_cast<float>(kMaxTempo) + 0.5f);
    CHECK(mostPerBlock <= 3); // a 256-frame block at 999 BPM holds at most 3 ticks
    // Locked again: our ticks keep pace with the master's to the end, close in time.
    REQUIRE(ours.size() >= 300);
    CHECK(ours.size() + 4 >= master.size());
    CHECK(ours.size() <= master.size() + 4);
    double worst = 0.0;
    for (std::size_t k = 200; k < std::min(ours.size(), master.size()); ++k) {
        worst = std::max(worst, std::fabs(static_cast<double>(ours[k]) - static_cast<double>(master[k])));
    }
    CHECK(worst < 50.0);
}

TEST_CASE("clock in: ten minutes against a jittery master: no drift; the master's Stop stops the song")
{
    Rig r;
    const FollowResult f = follow(r, Master{48000.0 * 60.0 / (133.0 * kTicksPerBeat), 0.0}, kLongRun, 48, 96);
    MESSAGE((kLongRun / 60.0), " min at 133 BPM, 1 ms jitter: mean error ", f.meanError, " samples, max ", f.maxError, " over ",
            f.compared, " ticks");
    CHECK(static_cast<double>(f.compared) > kLongRun * 133.0 / 60.0 * kTicksPerBeat - 200.0); // all but the settling ticks
    CHECK(f.meanError < 24.0);
    CHECK(f.maxError < 100.0);
    r.engine->postClockIn({ClockInEvent::Kind::Stop, r.engine->framesOut()});
    r.block();
    CHECK(r.engine->playMode() == PlayMode::Stopped);
}

TEST_CASE("our clock out drives another engine's clock in for ten minutes (master and follower)")
{
    Rig master(137);
    Rig follower(90);
    master.engine->setClockOut(true);
    follower.engine->setClockFollow(true);
    follower.engine->setClockOut(true);
    master.engine->post({Command::Type::Play, 0.0f});
    constexpr std::uint64_t kLatency = 700; // frames between the master's tick and the follower hearing it
    std::vector<MidiOutEvent> inFlight;
    std::vector<std::uint64_t> masterTicks;
    std::vector<std::uint64_t> followerTicks;
    const std::uint32_t allocations = rt::allocationsInRealtime();
    while (master.engine->framesOut() < static_cast<std::uint64_t>(kLongRun * kRate)) {
        master.block();
        for (const MidiOutEvent& e : master.drain()) {
            inFlight.push_back(e);
            if (e.kind == MidiOutEvent::Kind::Tick) {
                masterTicks.push_back(e.frame);
            }
        }
        // Deliver what the follower has "heard" by now; both engines share one frame count.
        std::size_t used = 0;
        for (const MidiOutEvent& e : inFlight) {
            if (e.frame + kLatency > follower.engine->framesOut()) {
                break;
            }
            const ClockInEvent::Kind kind = e.kind == MidiOutEvent::Kind::Start ? ClockInEvent::Kind::Start
                                            : e.kind == MidiOutEvent::Kind::Stop ? ClockInEvent::Kind::Stop
                                                                                   : ClockInEvent::Kind::Tick;
            // MIDI Start comes just before the first clock, which is tick 0.
            follower.engine->postClockIn({kind, kind == ClockInEvent::Kind::Start && e.frame > 0 ? e.frame - 1 : e.frame});
            ++used;
        }
        inFlight.erase(inFlight.begin(), inFlight.begin() + static_cast<std::ptrdiff_t>(used));
        {
            rt::ScopedRealtime realtime;
            follower.engine->process(follower.buf.data(), kBlock);
        }
        for (std::uint64_t t : ticksOf(follower.drain())) {
            followerTicks.push_back(t);
        }
    }
    CHECK(rt::allocationsInRealtime() == allocations);
    MESSAGE("master ticks ", masterTicks.size(), ", follower ticks ", followerTicks.size());
    const std::size_t n = std::min(masterTicks.size(), followerTicks.size());
    REQUIRE(static_cast<double>(n) > kLongRun * 137.0 / 60.0 * kTicksPerBeat * 0.99);
    double worst = 0.0;
    double sum = 0.0;
    for (std::size_t k = 96; k < n; ++k) {
        const double e = std::fabs(static_cast<double>(followerTicks[k]) - static_cast<double>(masterTicks[k]));
        worst = std::max(worst, e);
        sum += e;
    }
    MESSAGE("master 137 BPM -> follower over ", (kLongRun / 60.0), " min: mean ", sum / static_cast<double>(n - 96), " samples, worst ", worst);
    CHECK(worst <= 2.0);
    CHECK(follower.engine->externalBpm() == doctest::Approx(137.0f).epsilon(0.001));
}

TEST_CASE("clock out: a play-once pass (export) sends Stop where the song ends, after its last tick")
{
    Rig r(130); // 130 BPM: ticks of ~923 frames, so the end falls inside a block
    REQUIRE(r.doc.edit(setSongCell(r.doc.song(), 0, 0, 0)));
    REQUIRE(r.doc.edit(setChainStep(r.doc.song(), 0, 0, ChainStep{1, 0})));
    while (r.doc.pending() > 0) {
        r.doc.flush();
        r.engine->process(nullptr, 0);
    }
    r.engine->setClockOut(true);
    r.engine->post({Command::Type::PlaySongOnce, 0.0f});
    const std::uint64_t playFrame = r.engine->framesOut();
    std::vector<MidiOutEvent> events;
    for (int b = 0; b < 2000 && !r.engine->songEnded(); ++b) {
        r.block();
        for (const MidiOutEvent& e : r.drain()) {
            events.push_back(e);
        }
    }
    REQUIRE(r.engine->songEnded());
    r.block();
    for (const MidiOutEvent& e : r.drain()) {
        events.push_back(e);
    }
    const std::uint64_t endFrame = playFrame + r.engine->songLengthFrames();
    REQUIRE(endFrame % kBlock != 0); // the case that went wrong: the end is mid-block

    REQUIRE(events.size() > 3);
    CHECK(events.front().kind == MidiOutEvent::Kind::Start);
    int stops = 0;
    for (const MidiOutEvent& e : events) {
        stops += e.kind == MidiOutEvent::Kind::Stop ? 1 : 0;
    }
    CHECK(stops == 1);
    const MidiOutEvent& stop = events.back();
    CHECK(stop.kind == MidiOutEvent::Kind::Stop);
    CHECK(stop.frame == endFrame);
    const auto ticks = ticksOf(events);
    REQUIRE_FALSE(ticks.empty());
    CHECK(ticks.back() <= stop.frame); // no clock after Stop
}
