# 0026. Chip instruments and the shared envelope
Date: 2026-11-20 · Status: accepted

## Context
DESIGN §6 set the M3 sound sources: a band-limited Pulse with duty and sweep, a Wave oscillator, and LFSR Noise plus a filtered white option. It also required every type to share one envelope, table, command and FX path, a deliberate "lo-fi" control instead of accidental aliasing, and fixed-size parameter blocks. M3.1 had to settle the parameter layout, the band-limiting methods, how envelopes reach samples without changing existing songs, and how far the Wave instrument goes before the Wave screen (M3.7).

## Options
- **Parameter layout:** reinterpret the same bytes per type (switching type scrambles settings), or give each type its own region of the 48-byte block.
- **Band-limiting:** PolyBLEP, minBLEP, or band-limited tables. PolyBLEP is cheap and good for pulse edges and noise steps; tables suit arbitrary waves.
- **Wave data:** user-drawn waves now (a new song pool and file chunk), or built-in shapes now and drawn waves with their screen in M3.7.
- **Envelope defaults:** stored literally (zeroed blocks of old instruments would read sustain 0 and go silent), or stored so that all zeros means "no envelope".

## Decision
- **Regions in the instrument block:**
  - Sample: bytes 0–10.
  - Pulse: 12–15 (volume, duty, sweep, fine).
  - Wave: 16–18 (volume, shape, fine).
  - Noise: 20–22 (volume, mode, fine).
  - Every type: 32–36 (attack, decay, *sustain drop* = FF − sustain, release, crush).
  - Switching type keeps every type's settings. A type used for the first time gets its defaults (volume C0; duty 80).
- **Envelope:** linear ADSR in gain. A time byte v means (v/FF)² × 10 s. Decay runs from full down to the sustain level in its time; release runs from full to silence (shorter from lower levels). Release 00 keeps the voice's 5 ms de-click. The all-zero default returns exactly 1.0, so samples render bit-identically to before (golden audio unchanged).
- **Pulse:** PolyBLEP at both edges, duty 1/256–255/256, DC removed. Sweep glides the pitch by sweep/4 semitones per second.
- **Wave:** 8 built-in shapes (sine, triangle, saw, square, pulse 25 %, pulse 12.5 %, organ, hollow), each defined by its harmonics. One table per octave band (1 … 512 harmonics, 1024 samples) keeps the top harmonic under 0.45 × the sample rate. The tables are built once per process from the Engine constructor, never on the audio thread. User-drawn waves and morphing frames arrive with the Wave screen (M3.7).
- **Noise:** a 15-bit (long) or 7-bit (short, tonal) LFSR clocked at 8 × the note frequency, its steps band-limited with PolyBLEP; or white noise through a one-pole low-pass at 8 × the note frequency.
- **Crush** (1–F) quantises the oscillator to fewer levels, e.g. C = 16 levels, the classic 4-bit sound. Its aliasing is on purpose.
- **Pitch:** A-4 = 440 Hz. A sample plays relative to its root note; a chip plays the note's frequency.
- **Engine:** a `Voice` wrapper holds a sample voice and a chip voice behind one interface. Tracks, tails, commands, tables and grooves treat every type alike.
- **Instrument screen:** TYPE cycles NONE → SAMPLE → PULSE → WAVE → NOISE. Each type shows its own settings, and the envelope sits in a right-hand column. Chip types draw two cycles of their waveform.

## Consequences
The file format is unchanged: instrument parameters were always opaque bytes. Tests measure the band-limiting: a 3520 Hz PolyBLEP pulse keeps over 99.5 % of its energy on harmonics, at least 9 dB cleaner than a naive pulse, and the band-limited saw keeps over 99.9 %. A chip golden-audio fixture pins the sound on both platforms. Instrument tables (decision 0020) can now give chips their LSDJ-style per-note shapes once added.
