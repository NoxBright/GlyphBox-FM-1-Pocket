# 0031. Windowed-sinc resampler option
Date: 2026-11-20 · Status: accepted

## Context
Sample instruments interpolate with 4-point cubic (decision 0014), which kept windowed sinc for M3.6. Cubic is cheap but leaves images when a sample is played lower and aliases badly when it is played higher: a 20 kHz partial played up a fifth folds back to 18 kHz at almost full level. DESIGN §7 points at OpenMPT's resampler as the model. M3.6 had to settle the kernel, how it follows pitch, where the choice is stored, and what it costs, without changing how existing songs sound.

## Options
- **Where the choice lives:** a project-wide quality setting, or a per-instrument setting. Per instrument lets a lo-fi sample keep cubic's grit beside clean ones.
- **Kernel:** OpenMPT's 8-tap windowed FIR (4096 phases, integer coefficients, extra tables for 1.33x and 2x downsampling), or a longer kernel in float.
- **Pitching up:** one fixed cutoff (aliases above 1x speed) or a cutoff that follows the speed.

## Decision
- **Byte 11 of the sample instrument** chooses the resampler: `0` cubic (the default, so every existing song is unchanged), `1` windowed sinc. The byte was reserved and zero, so the file format does not change.
- **Kernel:** 32 taps, Kaiser window (beta 6.5, about −60 dB stop band), coefficients in float. 256 phases per table; a position between two phases blends their rows linearly. The approach is OpenMPT's (precomputed windowed-sinc tables, cutoff lowered for downsampling); the code is our own and uses a wider kernel and finer cutoff steps, since float maths on desktop makes 32 taps cheap.
- **Cutoff follows the speed:** 21 tables, one per quarter octave of speed-up. Table k cuts off at 2^(−k/4) of the source's Nyquist frequency and is used up to 2^(k/4) speed, so a speed-up never folds the band back down. At normal speed or slower the full band is kept.
- **Bit-exact at the root note:** row 0 of the full-band table is a pure impulse, so at the root note and equal rates the source frames come out unchanged, as with cubic. Every row sums to 1.
- **Edges and loops:** taps that fall outside the region read the same way cubic's neighbours do (the loop wraps, the ends hold), so loops stay seamless.
- **Tables** (about 0.7 MB) are built once per process from the Engine constructor, never on the audio thread.
- **Instrument screen:** a new INTERP row under LOOP ST switches CUBIC / SINC; B+A resets it to CUBIC.

## Consequences
Measured in tests at 48 kHz: a 10 kHz sine played 4 semitones down has residual images at −29 dB with cubic and −78 dB with sinc. A 20 kHz sine played up a fifth (which would alias to 18 kHz) comes out at −2.5 dB with cubic and −73 dB with sinc. Material in the band is untouched: 2 kHz up a fifth keeps its level within 1 % and stays pure to −55 dB. Eight sinc voices render one second of audio in about 70 ms in an unoptimised Debug build. Sinc follows pitch changes (slides, vibrato) by switching tables at quarter-octave steps; the cutoff steps are small enough not to be heard as clicks, but have not yet been listened to. Cubic stays the default because it is the sound existing songs were made with. No golden audio changed; the two Sample instrument screens gained the INTERP row.
