# 0044. Table rate
Date: 2026-11-23 · Status: accepted (M5.D1; extends decision 0020)

## Context
A table plays one row per tick (decision 0020). Slow modulation, such as a vibrato‑like pitch wobble or a volume swell over half a second, needs the same row copied many times, and 16 rows run out quickly. LittleGPTracker advances its tables with a groove of their own. GPT‑6.2 Sol proposed a rate per table in the quality comparison (6); the owner chose to build it (M5 phase D).

## Options
- **A groove per table**, as LGPT: flexible, but another number to manage, and grooves already mean the step length.
- **Ticks per row**, one number per table: 1 (as now) to 16.
- Where to store it: a new song chunk (a file format change), or a byte the table already has.

## Decision
- Each table has a RATE: each row lasts 1–16 ticks. It is stored in the spare eighth byte of the table's row 0 (`TableStep::rate`, ticks − 1). That byte was always zero, so every table plays exactly as before and the file format does not change. The byte is unused in rows 1–F.
- A row's volume, FX and command act once, when the row starts; its transpose holds until the next row. `ZB` and a `0Z` switch inside the table take effect at the next row; after a switch, the new table's row 0 plays on the next tick.
- The Table screen shows RATE on its title row, reached with Up from row 0: A±1 / ±4 changes it, B+A puts it back to `01`.

## Consequences
A unit test checks three ticks per row, and that volume goes out once per row. The `table_edit` golden screen gained `RATE 01`. An older build ignores the byte and plays the table at one row per tick.
