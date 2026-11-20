#include "tracker/engine/model/constants.hpp"
#include "tracker/engine/model/note.hpp"
#include "tracker/engine/model/song.hpp"

#include <doctest.h>

#include <cstring>
#include <memory>
#include <set>
#include <string>

using namespace tracker::engine::model;

TEST_CASE("a new song is an empty project")
{
    const auto song = std::make_unique<Song>();

    for (const SongRow& row : song->rows) {
        for (std::uint8_t c : row.chain) {
            REQUIRE(c == kEmpty);
        }
    }
    for (const Chain& chain : song->chains) {
        for (const ChainStep& s : chain.steps) {
            REQUIRE(s.phrase == kEmpty);
            REQUIRE(s.transpose == 0);
        }
    }
    for (const Phrase& phrase : song->phrases) {
        for (const PhraseStep& s : phrase.steps) {
            REQUIRE(s.note == kNoteEmpty);
            REQUIRE(s.instrument == kEmpty);
            REQUIRE((s.flags & kStepHasVolume) == 0);
            REQUIRE(s.fxAddress == kEmpty);
            REQUIRE(s.cmd == kCmdNone);
        }
    }
    for (const Instrument& inst : song->instruments) {
        REQUIRE(inst.type == InstrumentType::None);
    }
    for (const Table& table : song->tables) {
        for (const TableStep& s : table.steps) {
            REQUIRE(s.fxAddress == kEmpty);
            REQUIRE(s.cmd == kCmdNone);
        }
    }
    CHECK(song->grooves[0].ticks[0] == kDefaultTicksPerStep);
    CHECK(song->grooves[0].ticks[1] == 0);
    CHECK(song->grooves[1].ticks[0] == 0);
    for (const Rack& rack : song->racks) {
        CHECK(rack.strip.params[kStripVolume] == 0xC0);
        CHECK(rack.strip.params[kStripPan] == 0x80);
        CHECK(rack.strip.params[kStripSendA] == 0x00);
        for (const RackSlot& slot : rack.slots) {
            REQUIRE(slot.type == EffectType::None);
        }
    }
    CHECK(song->samples[0].file[0] == '\0');
    CHECK(song->project.tempo == kDefaultTempo);
}

TEST_CASE("songs copy as plain bytes and compare by value")
{
    auto a = std::make_unique<Song>();
    a->rows[3].chain[5] = 0x12;
    a->phrases[0x40].steps[7] = PhraseStep{36, 0x01, 0xA0, kStepHasVolume, fxAddress(1, 2), 0x5E, 0x0A, 0x37};
    a->project.tempo = 140;

    auto b = std::make_unique<Song>();
    CHECK_FALSE(*a == *b);
    std::memcpy(b.get(), a.get(), sizeof(Song)); // what the mirror and the file format rely on
    CHECK(*a == *b);

    b->phrases[0x40].steps[7].cmdValue = 0x38;
    CHECK_FALSE(*a == *b);
}

TEST_CASE("pool sizes match DESIGN.md §4")
{
    const auto song = std::make_unique<Song>();
    CHECK(song->rows.size() == 256);
    CHECK(song->chains.size() == 255);
    CHECK(song->phrases.size() == 255);
    CHECK(song->instruments.size() == 128);
    CHECK(song->tables.size() == 128);
    CHECK(song->grooves.size() == 32);
    CHECK(song->racks.size() == 8);
    CHECK(song->samples.size() == 128);
    CHECK(song->chains[0].steps.size() == 16);
    CHECK(song->phrases[0].steps.size() == 16);
    MESSAGE("sizeof(Song) = ", sizeof(Song), " bytes");
}

TEST_CASE("FX addresses pack slot and parameter into one byte")
{
    CHECK(fxAddress(1, 2) == 0x12);
    CHECK(fxAddress(0, 2) == 0x02); // channel strip, send A
    CHECK(fxSlot(0x8F) == 8);
    CHECK(fxParam(0x8F) == 0xF);
    CHECK(fxAddressValid(0x00));
    CHECK(fxAddressValid(0x8F));
    CHECK(fxAddressValid(0x90));  // send A (M3.5)
    CHECK(fxAddressValid(0xBF));  // master
    CHECK_FALSE(fxAddressValid(0xC0)); // there is no slot 9
    CHECK_FALSE(fxAddressValid(kEmpty));
}

TEST_CASE("note text covers C-0 to B-9 plus OFF and empty")
{
    CHECK(noteText(0).view() == "C-0");
    CHECK(noteText(1).view() == "C#0");
    CHECK(noteText(4).view() == "E-0");
    CHECK(noteText(5).view() == "F-0");
    CHECK(noteText(48).view() == "C-4");
    CHECK(noteText(51).view() == "D#4");
    CHECK(noteText(119).view() == "B-9");
    CHECK(noteText(kNoteOff).view() == "OFF");
    CHECK(noteText(kNoteEmpty).view() == "---");
    CHECK(noteText(120).view() == "???");
}

TEST_CASE("every note round-trips through its text, and all texts are distinct")
{
    std::set<std::string> seen;
    for (int n = 0; n < kNoteCount; ++n) {
        const auto text = noteText(static_cast<std::uint8_t>(n));
        const auto back = parseNote(text.view());
        REQUIRE(back.has_value());
        CHECK(*back == n);
        seen.insert(std::string(text.view()));
    }
    CHECK(seen.size() == kNoteCount);
    CHECK(parseNote("OFF") == kNoteOff);
    CHECK(parseNote("---") == kNoteEmpty);
}

TEST_CASE("parseNote rejects malformed text")
{
    CHECK_FALSE(parseNote("").has_value());
    CHECK_FALSE(parseNote("C4").has_value());
    CHECK_FALSE(parseNote("H-4").has_value());
    CHECK_FALSE(parseNote("E#4").has_value());
    CHECK_FALSE(parseNote("B#4").has_value());
    CHECK_FALSE(parseNote("C-A").has_value());
    CHECK_FALSE(parseNote(" -4").has_value());
    CHECK_FALSE(parseNote("C+4").has_value());
}

// Compile-time: the note table is usable in constant expressions.
static_assert(noteText(48).chars[0] == 'C' && noteText(49).chars[1] == '#');
static_assert(parseNote("A-4").value() == 57);
