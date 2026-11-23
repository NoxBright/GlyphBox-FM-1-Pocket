# 0042. The instrument table
Date: 2026-11-23 · Status: accepted (M5.C1; extends decision 0020)

## Context
Tables (decision 0020) start only with `0Z` on a phrase step. A sound built from a table, such as a drum with a pitch drop or a lead with an arpeggio, needs `0Z` on every one of its notes, and that uses the step's only CMD slot, so the note can't also slide, delay or retrigger. LittleGPTracker lets an instrument name a table that runs automatically. In the quality comparison it was the only proposal any reviewer scored 8 (Gemini 4 Neon 8, MiMo‑V2.6‑Flash 5), and the owner put it in M5 phase C.

## Options
- **Keep `0Z` only.**
- **An instrument byte names a table** that each of its notes starts, with `0Z` on the note taking priority.
- **Also an "auto" flag** that restarts the table on retriggers, as LGPT has. More to explain, and `0R` already repeats the note within its table.

## Decision
- Byte 37 of every instrument type is its table: `00` none, `01`–`80` table `00`–`7F`. The block's free bytes were zero, so every existing song is unchanged and the file format does not change.
- A new note (not a `0G` glide, not an `0R` retrigger) starts the instrument's table from row 0, as `0Z` would.
- `0Z xx` on the note starts table `xx` instead. `0Z` with a number that is not a table (`80`–`FF`) on a note plays that note without one. On a step without a note, and inside a table, an invalid `0Z` still changes nothing.
- The Instrument screen shows TABLE in its right‑hand column for every type, MIDI included; A±1 / ±16 chooses it, B+A clears it. SELECT+Right opens the step's `0Z` table, else the instrument's, else the last one shown.

## Consequences
The CMD slot is free on notes of table instruments. A unit test checks a plain note, a `0Z` override, a `0Z FF` skip and the restart on the next note. The four Instrument golden screens gained the TABLE row. An older build opening a song that uses it ignores byte 37 and plays those notes without the table.
