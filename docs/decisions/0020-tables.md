# 0020. Tables
Date: 2026-11-20 · Status: accepted

## Context
DESIGN §4 sized the table pool (128 tables × 16 rows of volume, transpose, FX and CMD, "runs per tick"). M2.2 had to decide how a table starts and stops, what each column does, how commands behave inside a table, and how to audition one.

## Options
- **Start:** a CMD (`0Z`), an instrument setting (as in LSDJ, where every note restarts the instrument's table), or both.
- **Stop:** at the end of the step, at the next note, or never until replaced.
- **Speed:** one row per tick, or one row per groove step.
- **Audition:** play the song or phrase, or play one note with the table.

## Decision
- **`0Zxx` starts table xx on its track, from row 0, on the tick the step plays** (or, under `0Q`, when its delay ends). The table runs one row per tick and **lasts until the next note** that does not start it again, which is the same "note" lifetime as arpeggio and vibrato (decision 0019). `0X` stops it too. After row F it loops to row 0.
- **Columns:**
  - **VL** sets the volume, like the phrase Volume column.
  - **TSP** transposes the playing note by its semitones for that tick. It does not accumulate, so a table of 0 / +4 / +7 with a hop back is an arpeggio.
  - **FX** is sent like a phrase FX cell.
  - **CMD** acts as on a phrase step, with these exceptions:
    - `ZB x` jumps to row x of the same table on the next tick;
    - `0Z` switches to another table (its row 0 plays on the next tick);
    - `0C` and `0X` act on this tick;
    - `0Q` and `0Y` do nothing, because there is no note to hold back.
- **Speed:** one row per tick. Groove-paced tables are not in v1 (backlog if wanted).
- **No instrument table yet.** Starting a table from the instrument is the LSDJ way to give every note an envelope. It can be added later as an instrument parameter without changing the file format (instrument params have room). Until then, `0Z` does the job explicitly.
- **Audition:** START on the Table screen plays one note of the current instrument, at its root, with the table running on the current track (engine `PlayTable`, sequencer `playTable`), until START again.
- The sequencer publishes each track's running table and row, so the Table screen shows a ▶ play marker.
- **Navigation:** the Table screen is the end of the main row (Instrument → Table). Coming from the Instrument screen, it opens the table started by the phrase step under the Phrase cursor; otherwise it shows the table it showed last. L/R step through the tables.

## Consequences
Everything is resolved in the sequencer, so tables work for every instrument type and still send at most one event per track per tick. A note without `0Z` ends a running table, so a table that should last across notes has to be restarted on each note, until the instrument table exists.
