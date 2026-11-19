# 0019. Command table, version 1
Date: 2026-11-20 · Status: accepted

## Context
Decision 0005 chose Renoise-style CMD cells (a 2-character code and a value) and left the list of commands to M2.1. Three questions needed answers: which commands v1 has, how long each one lasts, and where they are carried out.

## Options
- **How long an effect lasts:** Renoise acts on its line only, which on a 16-step phrase means repeating an arpeggio on every step. LSDJ keeps most effects going until something replaces them. A mix is possible: one-shot effects last for their step, and continuous ones until the next note.
- **Where commands run:** in the voices (each instrument type would have to implement every command), or in the sequencer, which turns them into note events plus a per-track pitch offset and level.
- **Ids:** the code's characters as the stored byte, or arbitrary stable ids with the code only for display.

## Decision
- **18 commands.** Codes keep Renoise's meanings wherever Renoise has one: 0A arpeggio, 0U/0D slide, 0G glide, 0V vibrato, 0I/0O fade, 0T tremolo, 0C cut, 0Q delay, 0R retrigger, 0Y chance, 0X kill, 0S sample start, ZB hop, ZT tempo. Three are tracker-specific: ZG groove, which takes over Renoise's code for switching groove on and off; 0Z table, by analogy with Renoise's "trigger phrase", working from M2.2; and 0C, which uses Renoise's x = level, y = tick.
- **Lifetimes:**
  - *Step:* slides, fades, delay, retrigger, cut, kill, chance, sample start.
  - *Note:* arpeggio, vibrato and tremolo run until the next note, or until the same command with 00.
  - *Track:* groove and tempo last until changed or until playback restarts. ZT changes the playback tempo, not the song's.
  - A new note clears the pitch offset left by slides and the level left by fades.
- **The sequencer carries out every command, tick by tick.** Voices see only note on/off (with legato for glide, and a start offset for 0S) plus the track's pitch offset (1/16 semitone) and level (00–FF). It still sends at most one event per track per tick, so the 64-event sub-block budget holds.
  - Vibrato and tremolo use a 64-step integer sine table, and chance uses a xorshift generator seeded from the project. Renders therefore repeat exactly, on every platform.
- **Stored ids are arbitrary and stable** (01–12). The code is a UI matter (`engine/model/commands.hpp`, `kCommands`, sorted by code, which is the order A + Left/Right steps through). An unknown id shows as `??` and does nothing.
- **Freezing:** ids and meanings are fixed from now on. New commands may still be added with new ids until the table freezes at the end of M2 (decision 0005).

## Consequences
Every future instrument type gets every command for free, because it only needs to follow the pitch offset and level. Songs without commands render bit-identically to before: a pitch offset of 0 and level FF are exact no-ops (checked by the golden-audio test). Per-tick pitch changes step at tick rate (~20 ms at 128 BPM), as in classic trackers. Smoother motion would need per-sample interpolation, which is not planned.
