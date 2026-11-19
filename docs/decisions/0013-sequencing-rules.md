# 0013. Sequencing rules
Date: 2026-11-19 · Status: accepted

## Context
DESIGN §4 fixed the timing model (24 ticks per beat, sample accuracy, grooves) but not how tracks move through the song, what happens at the end of a chain or a block of rows, or how notes are transposed. M1.3 needed exact, testable answers.

## Options
For each question, follow LSDJ (the reference this tracker is built on) unless it conflicts with determinism or our model; otherwise choose the simplest rule that can be stated in one sentence.

## Decision
- **Clock:** tick k starts at floor(k * sampleRate * 60 / (bpm * 24)) samples, computed as an integer fraction; tempo changes apply from the next tick.
- **Steps:** N ticks from groove 00, its non-zero entries in order, restarting with each phrase; an all-zero groove plays 6.
- **Chains** end at their first empty step or after step F.
- **Song:** after a chain, the next row; an empty cell or the end of the song loops back to the first row of the track's block of filled rows (LSDJ). Tracks walk independently.
- **Notes:** transposed by chain step + project transpose, clamped to C-0..B-9. The Instrument column persists until changed. OFF releases. Stop and restart release every sounding note first.
- **Output:** one event per step that asks for anything, at an exact sample; the engine renders in 256-frame sub-blocks so a fixed 64-event buffer always suffices.

## Consequences
Behaviour is identical for any audio block size (tested with blocks of 1, 64, 997 and 4096 frames) and on every platform (integer timing). Clamping transposed notes can make a melody "flatten" at the extremes rather than wrap; this is deliberate and visible. Restarting the groove per phrase keeps phrases self-contained; a groove whose length does not divide 16 restarts early. Per-track grooves and play modes (chain/phrase preview) are added later without changing these rules.
