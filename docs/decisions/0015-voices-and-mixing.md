# 0015. Voices, channel strip and master bus (M1.5)
Date: 2026-11-19 · Status: accepted

## Context
M1.5 connects the sequencer to sound. DESIGN fixed the voice budget (one playing voice and one release tail per track) and pillar 1 (no clicks, no glitches), but not the pan law, how volume changes are smoothed, what protects the output from clipping before the real limiter exists, or how to keep output independent of the device buffer.

## Options
- **Pan law:** constant power (centre at -3 dB) vs. balance (centre at unity, the far side fades out). Constant power suits panning a mono source around a mix; balance keeps stereo samples intact and makes centre equal to "no pan".
- **Clipping before M3.5:** none (the device hard-clips harshly), a fixed master gain reduction (quieter for everyone), or a soft safety clipper above a threshold.
- **Block-size independence:** internal sub-blocks counted from each process() call (boundaries move with the device buffer) vs. aligned to absolute time.

## Decision
- Balance pan: centre `80` = unity on both sides.
- 5 ms linear fades for retrigger tails, OFF and Stop; 5 ms glides for Volume-column changes; channel-strip changes glide over 256 frames.
- A safety clipper on the master: unity below 0.9 of full scale, tanh-shaped above, never exceeding 1.0.
- Internal 256-frame sub-blocks aligned to absolute sample time.
- Mixing skips tracks that made no sound in a sub-block, decided before rendering (not after, which lost the tail of notes that ended mid-block: caught by the tests).

## Consequences
Output is bit-identical for any device buffer size, which golden-audio tests (M1.8) rely on. Normal mixes never touch the clipper; only very loud ones are shaped. Constant-power panning can be added later as an option without changing files. The meters and scope now show the real mix level, so the M0 test tone appears at its true -14 dBFS.
