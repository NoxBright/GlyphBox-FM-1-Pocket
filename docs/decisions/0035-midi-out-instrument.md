# 0035. The MIDI out instrument
Date: 2026-11-21 · Status: accepted

## Context
M4.3 asks for a MIDI out instrument: notes and controllers to external gear on a channel (DESIGN §6, after LGPT's `MidiInstrument`). `InstrumentType::MidiOut` has existed since M1 but played nothing.

M4.2 already gives a way to send MIDI on time: the engine queues events stamped with their output frame, and a sender thread sends each when that frame is heard (decision 0034). The questions were what the instrument's settings are, how the tracker's commands (arpeggio, slides, fades, retrigger) map onto MIDI, and how to avoid stuck notes.

## Options
- **Timing:** send notes straight from the audio thread (a buffer of jitter, and ahead of the audio by the output latency), or queue them with frames like the clock.
- **Pitch commands:** ignore them; always use pitch bend (needs the synth's bend range, and an arpeggio of +7 is out of most ranges); or new notes for whole semitones and bend for what fits in a range the user sets.
- **Level commands:** ignore them; scale velocity only; or a controller as well.
- **Controllers:** a fixed CC per command (two bytes do not fit one command value), or one CC number per instrument that a command sets.

## Decision
- **Settings**, in their own bytes (40–45) of the instrument block, so switching type keeps every type's settings: CHANNEL (0–F), VELOCITY (01–7F, default 64h = 100), PROGRAM (00 none, else program + 1), BEND range (00 none, up to 24 semitones), CC (the controller `0M` sets, default 01 mod wheel) and VOLUME CC (00 none). A type used for the first time starts from these defaults.
- **Timing:** messages go into the clock's queue with their frame (`MidiOutEvent::Kind::Message`). The sender orders new events by frame (a sub-block's clock ticks are queued before its notes), so notes leave on their clock ticks and with the audio. `--midi-out` now sends both; `--no-midi-clock` sends notes only.
- **Notes:** one per track, as with every voice: a new note ends the old one (off before on). Middle C is C‑4 = MIDI 60. A Volume value `vv` gives velocity `vv`/2 (at least 1); otherwise the instrument's VELOCITY. The level (0R, fades) scales the velocity.
- **Pitch:** with a bend range set and the offset within it, the bend carries all of it. Otherwise whole semitones move the note, legato (new note on, then the old one off), and the bend (if any) carries the rest. So with no range an arpeggio plays real notes and a small vibrato does nothing.
- **Level:** with VOLUME CC set, the volume × level goes out on that controller whenever it changes.
- **0M xx** (new command): sets the instrument's CC to xx (00–7F), on that step or table row.
- **No stuck notes:** Stop and every play send note offs for every sounding note. Quitting the app sends All Notes Off (CC 123) on all 16 channels.
- **Every play sends the same MIDI:** a play forgets the program, bend and controller values sent, so the first note sends them again (like M4.1's deterministic play).
- **Exports** contain no MIDI. The instrument is silent in the audio.

## Consequences
- **Tested (unit tests):**
  - program, note on, note off and CC go out at their steps' exact frames, and nothing sounds;
  - an arpeggio plays new notes, each before the old one ends;
  - a slide within the bend range bends without retriggering, and a fade lowers the volume CC;
  - a new play ends a hanging note and sends the program again;
  - with notes out off, nothing is queued;
  - a note's frame equals its step's clock tick.
- **Not tested:** a real synth or DAW on a MIDI port (needs the user's setup; on Windows the GS Wavetable Synth or loopMIDI), and the CoreMIDI build.
- **Limits:** a bend range is per instrument, so two tracks on one channel with different pitch offsets fight over the bend. Arpeggios and slides past the range move in semitone steps. Every note off has velocity 40h. There is no MIDI file export.
