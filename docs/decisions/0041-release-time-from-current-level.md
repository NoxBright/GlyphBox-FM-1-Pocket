# 0041. Envelope release is timed from the level reached
Date: 2026-11-23 · Status: accepted (M5.B4; amends decision 0026's release)

## Context
The shared instrument envelope (decision 0026) faded out at a fixed rate: RELEASE was the time the fade would take from full level. A note released from a lower level, a low sustain or partway through the attack, finished sooner than the RELEASE time shown on the decode line. The quality comparison (Gemini 4 Neon, 2026‑11‑22) pointed this out; phase A of M5 confirmed it in `envelope.hpp`.

## Options
- **Keep a fixed rate:** quieter notes finish sooner, and existing songs sound the same.
- **Time it from the level reached:** RELEASE is always the length of the fade, as the decode line says, whatever level the note is at.

## Decision
The owner chose to time it from the level reached. At release the envelope works out its step from its current level and the RELEASE time, so it reaches silence in exactly that time. A note released at level 0 ends at once. RELEASE 00 still leaves the fade to the voice's own 5 ms de‑click.

## Consequences
Notes with a sustain below FF, or released during their attack, now fade out more slowly than before, over the full RELEASE time. Songs made before this change sound different in their release tails. The golden audio of the demo songs changed accordingly and was re‑recorded. A unit test checks the length of a release from sustain and from partway through the attack.
