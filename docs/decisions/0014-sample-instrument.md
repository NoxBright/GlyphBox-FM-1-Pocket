# 0014. Sample instrument: settings, pitch, volume curve, sample lifetime
Date: 2026-11-19 · Status: accepted

## Context
M1.4 is the first sound source. It needed answers DESIGN did not give: how sample points are stored, how pitch and volume map from bytes, which interpolation to use, and how decoded audio reaches the audio thread without the audio thread ever freeing memory.

## Options
- **Points:** absolute frame numbers (32-bit, tied to one file) vs. fractions of the length (independent of the file). 8-bit fractions are too coarse for long samples; 16-bit are fine to 1/65536.
- **Volume:** linear amplitude (most of the knob is loud) vs. a squared curve (roughly even steps to the ear) vs. true dB (needs a table, and 00 is not silence without a special case).
- **Interpolation:** linear (cheap, dull highs, audible aliasing on pitch-up) vs. 4-point cubic (smooth, cheap enough) vs. windowed sinc (best, kept as the upgrade planned in M3.6).
- **Lifetime:** shared_ptr on the audio thread (its last release would free there) vs. raw pointers with a hand-back queue.

## Decision
- Points are 16-bit fractions of the sample's length; FFFF means the very end.
- Gain = (v / FF)^2 for both the Volume column and the instrument volume.
- Root note (default C-4) plays the sample at its own speed; fine tune is 1/128 semitone per step; 4-point Catmull-Rom interpolation.
- Decoding happens in memory in the engine (dr_wav, no stdio); the app reads files.
- The UI's SampleLibrary owns samples; the engine's bank holds plain pointers, swaps at block start and hands each replaced sample back through a queue; the UI frees it in collect(). At most 128 replacements may be in flight, so the hand-back queue (256) can never fill.

## Consequences
Instruments keep their settings when a sample is replaced by a longer or shorter one. The audio thread never frees memory, proven by a test that watches a sample stay alive until the UI collects it. Windowed-sinc resampling (M3.6) can replace cubic without changing settings or files. A voice reports itself finished as soon as it passes its end point. Longer release envelopes come with M1.5.
