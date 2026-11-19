#pragma once

// The golden-audio fixture (M1.8): a short song on the starter kit, built from
// edit ops. Five tracks: kick, snare, hats with accents, a transposed bass
// line with note-offs, and a lead melody. Changing it changes the reference
// WAV (tests/audio/demo.wav): regenerate and listen before accepting.

#include "tracker/engine/model/edit.hpp"
#include "tracker/engine/model/song.hpp"
#include "tracker/engine/sample/starter_kit.hpp"

#include <memory>

namespace tracker::test {

inline std::unique_ptr<engine::model::Song> demoSong()
{
    using namespace engine::model;
    auto s = std::make_unique<Song>();
    auto put = [&](const EditOp& op) { apply(*s, op); };
    for (const EditOp& op : engine::starterProjectEdits(*s)) {
        put(op);
    }
    auto note = [](int n, int inst, int vol = -1) {
        PhraseStep p;
        p.note = static_cast<std::uint8_t>(n);
        p.instrument = static_cast<std::uint8_t>(inst);
        if (vol >= 0) {
            p.volume = static_cast<std::uint8_t>(vol);
            p.flags = kStepHasVolume;
        }
        return p;
    };
    PhraseStep off;
    off.note = kNoteOff;

    // Phrase 00 kick, 01 snare, 02 hats, 03 bass, 04 lead.
    for (int step = 0; step < 16; step += 4) {
        put(setPhraseStep(*s, 0, step, note(48, 0)));
    }
    put(setPhraseStep(*s, 0, 14, note(48, 0, 0x80)));
    put(setPhraseStep(*s, 1, 4, note(48, 1)));
    put(setPhraseStep(*s, 1, 12, note(48, 1)));
    for (int step = 0; step < 16; step += 2) {
        put(setPhraseStep(*s, 2, step, note(48, 2, step % 4 == 0 ? 0xC0 : 0x50)));
    }
    // -1 = empty step, -2 = OFF.
    const int bass[16] = {36, -1, 36, -2, -1, -1, 39, -1, 43, -2, 36, -1, 34, -1, 36, -2};
    const int lead[16] = {60, -1, -1, 63, -1, 67, -1, -1, 65, -1, 63, -1, 62, -2, -1, -1};
    for (int step = 0; step < 16; ++step) {
        if (bass[step] >= 0) {
            put(setPhraseStep(*s, 3, step, note(bass[step], 3)));
        } else if (bass[step] == -2) {
            put(setPhraseStep(*s, 3, step, off));
        }
        if (lead[step] >= 0) {
            put(setPhraseStep(*s, 4, step, note(lead[step], 4, 0x90)));
        } else if (lead[step] == -2) {
            put(setPhraseStep(*s, 4, step, off));
        }
    }

    // Chains: one phrase each, except the bass, which repeats a fourth up.
    for (int c = 0; c < 5; ++c) {
        put(setChainStep(*s, c, 0, ChainStep{static_cast<std::uint8_t>(c), 0}));
    }
    put(setChainStep(*s, 3, 1, ChainStep{3, 5}));
    for (int t = 0; t < 5; ++t) {
        put(setSongCell(*s, 0, t, static_cast<std::uint8_t>(t)));
    }
    put(setTempo(*s, 132));
    return s;
}

} // namespace tracker::test
