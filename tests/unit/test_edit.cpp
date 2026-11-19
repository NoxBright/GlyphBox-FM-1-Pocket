#include "tracker/engine/document.hpp"
#include "tracker/engine/engine.hpp"
#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/realtime.hpp"

#include <doctest.h>

#include <atomic>
#include <cstring>
#include <memory>
#include <thread>
#include <vector>

using namespace tracker::engine;
using namespace tracker::engine::model;

namespace {

// Deterministic pseudo-random numbers for the fuzz tests.
struct Lcg {
    std::uint32_t state;
    std::uint32_t next() noexcept
    {
        state = state * 1664525u + 1013904223u;
        return state >> 8;
    }
    int below(int n) noexcept { return static_cast<int>(next() % static_cast<std::uint32_t>(n)); }
    std::uint8_t byte() noexcept { return static_cast<std::uint8_t>(next()); }
};

// One random edit of any kind, built against the current song.
EditOp randomEdit(const Song& s, Lcg& r)
{
    switch (r.below(9)) {
    case 0: return setSongCell(s, r.below(kSongRows), r.below(kTrackCount), r.byte());
    case 1:
        return setChainStep(s, r.below(kChainCount), r.below(kChainSteps),
                            ChainStep{r.byte(), static_cast<std::int8_t>(r.byte())});
    case 2:
        return setPhraseStep(s, r.below(kPhraseCount), r.below(kPhraseSteps),
                             PhraseStep{static_cast<std::uint8_t>(r.below(kNoteCount)), r.byte(), r.byte(),
                                        static_cast<std::uint8_t>(r.below(2)), fxAddress(r.below(9), r.below(16)),
                                        r.byte(), r.byte(), r.byte()});
    case 3:
        return setTableStep(s, r.below(kTableCount), r.below(kTableSteps),
                            TableStep{r.byte(), 1, static_cast<std::int8_t>(r.byte()), r.byte(), r.byte(), r.byte(),
                                      r.byte(), 0});
    case 4: return setGrooveTicks(s, r.below(kGrooveCount), r.below(kGrooveSteps), r.byte());
    case 5:
        return setInstrumentType(s, r.below(kInstrumentCount), static_cast<InstrumentType>(r.below(6)));
    case 6: return setInstrumentParam(s, r.below(kInstrumentCount), r.below(48), r.byte());
    case 7: return setRackParam(s, r.below(kTrackCount), r.below(kRackSlots + 1), r.below(kRackParams), r.byte());
    default: return setTempo(s, static_cast<std::uint16_t>(60 + r.below(200)));
    }
}

bool sameBytes(const Song& a, const Song& b) { return std::memcmp(&a, &b, sizeof(Song)) == 0; }

} // namespace

TEST_CASE("typed builders write exactly the field they name")
{
    auto song = std::make_unique<Song>();

    REQUIRE(apply(*song, setSongCell(*song, 0x10, 3, 0x42)));
    CHECK(song->rows[0x10].chain[3] == 0x42);

    REQUIRE(apply(*song, setChainStep(*song, 0x07, 5, ChainStep{0x21, -12})));
    CHECK(song->chains[0x07].steps[5] == ChainStep{0x21, -12});

    const PhraseStep step{48, 0x01, 0xC0, kStepHasVolume, fxAddress(1, 2), 0x40, 0x0A, 0x37};
    REQUIRE(apply(*song, setPhraseStep(*song, 0xFE, 15, step)));
    CHECK(song->phrases[0xFE].steps[15] == step);

    REQUIRE(apply(*song, setGrooveTicks(*song, 3, 1, 5)));
    CHECK(song->grooves[3].ticks[1] == 5);

    REQUIRE(apply(*song, setInstrumentType(*song, 0x7F, InstrumentType::Wave)));
    REQUIRE(apply(*song, setInstrumentParam(*song, 0x7F, 47, 0x99)));
    CHECK(song->instruments[0x7F].type == InstrumentType::Wave);
    CHECK(song->instruments[0x7F].params[47] == 0x99);

    REQUIRE(apply(*song, setRackEffect(*song, 7, 8, EffectType::Delay)));
    REQUIRE(apply(*song, setRackParam(*song, 7, 8, 15, 0x77)));
    REQUIRE(apply(*song, setRackParam(*song, 2, 0, kStripSendA, 0x80)));
    CHECK(song->racks[7].slots[7].type == EffectType::Delay);
    CHECK(song->racks[7].slots[7].params[15] == 0x77);
    CHECK(song->racks[2].strip.params[kStripSendA] == 0x80);

    REQUIRE(apply(*song, setTempo(*song, 140)));
    CHECK(song->project.tempo == 140);
    REQUIRE(apply(*song, setTempo(*song, 5000)));
    CHECK(song->project.tempo == kMaxTempo); // clamped

    // Nothing else changed: undo those fields and compare with a fresh song.
    auto fresh = std::make_unique<Song>();
    song->rows[0x10].chain[3] = kEmpty;
    song->chains[0x07].steps[5] = ChainStep{};
    song->phrases[0xFE].steps[15] = PhraseStep{};
    song->grooves[3].ticks[1] = 0;
    song->instruments[0x7F] = Instrument{};
    song->racks[7].slots[7] = RackSlot{};
    song->racks[2].strip.params[kStripSendA] = 0;
    song->project.tempo = kDefaultTempo;
    CHECK(*song == *fresh);
}

TEST_CASE("builders capture the current bytes, and invert restores them")
{
    auto song = std::make_unique<Song>();
    const EditOp op = setPhraseStep(*song, 1, 2, PhraseStep{60, 0, 0x80, kStepHasVolume, kEmpty, 0, 0, 0});
    CHECK(op.length == sizeof(PhraseStep));
    const PhraseStep empty{};
    CHECK(std::memcmp(op.before.data(), &empty, sizeof(PhraseStep)) == 0);

    REQUIRE(apply(*song, op));
    REQUIRE(apply(*song, invert(op)));
    CHECK(*song == Song{});
    CHECK(invert(invert(op)) == op);
}

TEST_CASE("out-of-range builders give invalid ops that change nothing")
{
    auto song = std::make_unique<Song>();
    const EditOp bad[] = {
        setSongCell(*song, 256, 0, 1),     setSongCell(*song, 0, 8, 1),
        setChainStep(*song, 255, 0, {}),  setPhraseStep(*song, 0, 16, {}),
        setTableStep(*song, 128, 0, {}),   setGrooveTicks(*song, 32, 0, 1),
        setInstrumentParam(*song, 0, 48, 1), setRackEffect(*song, 0, 0, EffectType::Filter),
        setRackParam(*song, 0, 9, 0, 1),   setRackParam(*song, 0, 1, 16, 1),
    };
    for (const EditOp& op : bad) {
        CHECK_FALSE(isValid(op));
        CHECK_FALSE(apply(*song, op));
    }
    EditOp tooFar;
    tooFar.offset = static_cast<std::uint32_t>(sizeof(Song)) - 2;
    tooFar.length = 4;
    CHECK_FALSE(isValid(tooFar));
    CHECK(*song == Song{});
}

TEST_CASE("long writes split into 8-byte ops and skip unchanged chunks")
{
    auto song = std::make_unique<Song>();
    const auto ops = setSampleFile(*song, 5, "KICK_808_LONG_TAIL.WAV"); // 22 chars
    CHECK(ops.size() == 3); // bytes 0-7, 8-15, 16-23; the rest of the 64 stay zero
    for (const EditOp& op : ops) {
        REQUIRE(apply(*song, op));
    }
    CHECK(std::string_view(song->samples[5].file.data()) == "KICK_808_LONG_TAIL.WAV");
    CHECK(setSampleFile(*song, 5, "KICK_808_LONG_TAIL.WAV").empty()); // already set: nothing to do

    const auto rename = setInstrumentName(*song, 2, "BASS");
    REQUIRE(rename.size() == 1);
    REQUIRE(apply(*song, rename[0]));
    CHECK(std::string_view(song->instruments[2].name.data(), 4) == "BASS");
}

TEST_CASE("classify names the pool and entry an op touches")
{
    auto song = std::make_unique<Song>();
    CHECK(classify(setTempo(*song, 99).offset).pool == Pool::Project);
    const EditTarget row = classify(setSongCell(*song, 0x20, 1, 1).offset);
    CHECK((row.pool == Pool::Rows && row.index == 0x20));
    const EditTarget chain = classify(setChainStep(*song, 0x33, 15, {}).offset);
    CHECK((chain.pool == Pool::Chains && chain.index == 0x33));
    const EditTarget phrase = classify(setPhraseStep(*song, 0xFE, 15, {}).offset);
    CHECK((phrase.pool == Pool::Phrases && phrase.index == 0xFE));
    const EditTarget inst = classify(setInstrumentParam(*song, 0x40, 0, 1).offset);
    CHECK((inst.pool == Pool::Instruments && inst.index == 0x40));
    const EditTarget table = classify(setTableStep(*song, 9, 0, {}).offset);
    CHECK((table.pool == Pool::Tables && table.index == 9));
    const EditTarget groove = classify(setGrooveTicks(*song, 31, 15, 1).offset);
    CHECK((groove.pool == Pool::Grooves && groove.index == 31));
    const EditTarget rack = classify(setRackParam(*song, 6, 3, 2, 1).offset);
    CHECK((rack.pool == Pool::Racks && rack.index == 6));
    const EditTarget sample = classify(setSampleFile(*song, 0x7F, "X.WAV")[0].offset);
    CHECK((sample.pool == Pool::Samples && sample.index == 0x7F));
    CHECK(classify(static_cast<std::uint32_t>(sizeof(Song))).pool == Pool::Invalid);
}

TEST_CASE("document rejects invalid and stale ops")
{
    Document doc;
    CHECK_FALSE(doc.edit(EditOp{}));
    const EditOp op = setSongCell(doc.song(), 0, 0, 0x01);
    CHECK(doc.edit(op));
    CHECK_FALSE(doc.edit(op)); // its `before` no longer matches the song
    CHECK(doc.song().rows[0].chain[0] == 0x01);
    CHECK(doc.editsMade() == 1);
}

TEST_CASE("5000 random edits undone in reverse order give back the original song")
{
    Document doc;
    Lcg r{2026};
    std::vector<EditOp> history;
    for (int i = 0; i < 5000; ++i) {
        const EditOp op = randomEdit(doc.song(), r);
        REQUIRE(doc.edit(op));
        history.push_back(op);
    }
    CHECK_FALSE(doc.song() == Song{});
    for (auto it = history.rbegin(); it != history.rend(); ++it) {
        REQUIRE(doc.edit(invert(*it)));
    }
    CHECK(doc.song() == Song{});
}

TEST_CASE("engine mirror matches the document, including through queue overflow")
{
    auto engine = std::make_unique<Engine>(48000);
    Document doc(engine.get());
    Lcg r{7};
    std::vector<float> buffer(256 * 2);

    // More edits than the queue holds, with no audio running: they must wait, not drop.
    const int burst = static_cast<int>(Engine::kEditQueueCapacity) + 1000;
    for (int i = 0; i < burst; ++i) {
        REQUIRE(doc.edit(randomEdit(doc.song(), r)));
    }
    CHECK(doc.pending() == 1000);

    // Interleave more edits with audio blocks, flushing once per "frame".
    for (int frame = 0; frame < 200; ++frame) {
        for (int i = 0; i < 25; ++i) {
            REQUIRE(doc.edit(randomEdit(doc.song(), r)));
        }
        doc.flush();
        engine->process(buffer.data(), 256);
    }
    while (doc.pending() > 0) {
        doc.flush();
        engine->process(buffer.data(), 256);
    }
    engine->process(buffer.data(), 0); // drain the last ops (an empty block still applies edits)

    CHECK(engine->editsApplied() == doc.editsMade());
    CHECK(sameBytes(engine->mirror(), doc.song()));
}

TEST_CASE("engine mirror matches the document with a real audio thread running")
{
    auto engine = std::make_unique<Engine>(48000);
    Document doc(engine.get());
    std::atomic<bool> stop{false};
    std::uint32_t rtAllocsBefore = rt::allocationsInRealtime();

    std::thread audio([&] {
        std::vector<float> buffer(128 * 2);
        rt::ScopedRealtime realtime; // the whole audio thread: process() must not allocate
        while (!stop.load(std::memory_order_acquire)) {
            engine->process(buffer.data(), 128);
        }
    });

    Lcg r{99};
    for (int i = 0; i < 20000; ++i) {
        REQUIRE(doc.edit(randomEdit(doc.song(), r)));
        if (i % 50 == 0) {
            doc.flush();
        }
    }
    while (doc.pending() > 0 || engine->editsApplied() < doc.editsMade()) {
        doc.flush();
        std::this_thread::yield();
    }
    stop.store(true, std::memory_order_release);
    audio.join();

    CHECK(engine->editsApplied() == doc.editsMade());
    CHECK(sameBytes(engine->mirror(), doc.song()));
    CHECK(rt::allocationsInRealtime() == rtAllocsBefore);
}
