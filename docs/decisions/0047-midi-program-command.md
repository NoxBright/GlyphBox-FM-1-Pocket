# 0047. ZP: MIDI program change
Date: 2026-11-23 · Status: accepted (M5.D9; adds to the command table of decision 0019)

## Context
A MIDI out instrument (decision 0035) sends its PROGRAM before a note when the channel's program differs. Changing sound mid‑phrase meant switching to another instrument. LittleGPTracker has a program‑change command. GPT‑6.2 Sol proposed it in the quality comparison (5), with note‑off ordering tested; the owner chose to build it (M5 phase D). The command table's ids were frozen at the end of M2 (decision 0019); `0M` (decision 0035) already showed that a new id can be added without changing any existing one.

## Options
- **Code:** `0P` is Renoise's panning, so it would break the rule that codes keep Renoise's meaning. A `Z` code is this tracker's own, like `ZB`, `ZG` and `ZT`.
- **Lifetime:** a one‑off message (the instrument's PROGRAM would send its own program again at the next note), or the track's program until the next play.

## Decision
- New command **ZP xx**, id `0x14`: MIDI instruments only; xx is the program, 00–7F (higher values read as 7F).
- It sets the program for the track's notes from that step on, in place of the instrument's PROGRAM, until the next play (track lifetime). With a note on the same step the order is: the old note's release, the program change, the new note. Without a note it is sent at once. It works in tables too.
- The program is sent only when it differs from what the channel last received, as with the instrument's PROGRAM.

## Consequences
The manual's command table and the command chooser list ZP. A unit test checks the message order on a step with a note, that a later note sends nothing, and that ZP alone is sent at once. Existing songs are unchanged; an older build shows ZP as `??` and ignores it.
