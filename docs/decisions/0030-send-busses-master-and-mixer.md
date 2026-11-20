# 0030. Send busses, master and Mixer screen
Date: 2026-11-20 · Status: accepted

## Context
DESIGN §5.4 described two shared send busses (A = delay, B = reverb) and a master with EQ and a soft limiter, fed by each channel strip's SEND A / SEND B. The screen map put a Mixer below the Rack. The song had nowhere to store bus or master settings, and the FX column could address only a track's own rack (slots 0–8). M3.5 had to add the storage, the processing, a way to automate it, and the screen, without changing how existing songs sound.

## Options
- **Storage:** a new pool in the song with its own file chunk, or the reserved bytes of rack slots (hidden meaning, fragile).
- **Automation:** none, or extending the FX column's slot digit past 8 (`9`, `A`, `B` were unused).
- **Reverb:** a convolution reverb (impulse files, heavy), or an algorithmic one. Freeverb's public-domain comb/all-pass design is small and well understood.

## Decision
- **The song gains `Mixer`:** 3 rack-slot-shaped blocks (send A, send B, master; 96 bytes), so `Song` is now 78,552 bytes. It's edited with `setMixerParam` and classified as `Pool::Mixer`.
- **File format:** a new **optional** `MIXR` chunk after `SMPL`. Files without it, including every project saved before M3.5, load with the default mixer and no warning. The format version stays 1, as decision 0017 allows for growth.
- **Signal path per track:** voice → slots 1–8 → strip (WIDTH: side × width; VOLUME and PAN) → master, plus **post-fader sends** to busses A and B. Send levels use the volume curve and glide like the strip.
  - **Send A (delay):** TIME 20 ms–1 s, FEEDBACK, a TONE low-pass in the loop, RETURN. It outputs only the echoes.
  - **Send B (reverb):** Freeverb-style (8 combs and 4 all-passes per side, the right side spread by 23 samples), with SIZE, DAMP, PREDELAY and RETURN. It also outputs only the reverb.
- **Master:**
  - **EQ** (the EQ effect: LOW, MID, MID FREQ, HIGH).
  - **Limiter** with DRIVE into a peak limiter: instant attack, RELEASE back, never above CEILING.
  - **VOLUME**, then the existing safety clipper.
- **Every default is an exact no-op:**
  - The master EQ stays out of the path until a band leaves 0 dB.
  - The limiter's gain is exactly 1 while peaks stay under a 0 dB ceiling.
  - Full volume is exactly 1.0, and silent sends add exact zeros.
  - So all earlier golden-audio references still match bit for bit.
- **The FX column reaches the mixer:** slot digit `9` is send A, `A` is send B, `B` is the master. For example, `B700` silences the master, and `91xx` changes the delay feedback. As with racks, values live until play restarts.
- **Telemetry:** the engine publishes the live mixer values, each track's output peak, and the limiter's gain reduction.
- **Mixer screen** (SELECT+Down from the Rack screen; the mini-map shows `M` below `P`):
  - Each track's VOLUME, PAN, SEND A, SEND B and WIDTH, with a level meter (−48 to 0 dB).
  - Below them, the delay, reverb and master values.
  - The D-pad moves to the nearest value in that direction. A±1 / ±16 edits, and B+A resets to the default.
  - Live FX values show in the play colour, and a LIMITING line appears while the limiter works.
  - The decode line names the value and its FX address.

## Consequences
The M3 exit demo (chip and sample tracks, effects on every track, both sends, a touched master, FX automation) is pinned as the `mix_demo` golden-audio fixture. The master limiter changes how very loud songs sound: they are held at the ceiling rather than driven into the safety clipper. A test was updated for that. The mix demo is bit-exact on one platform, but its many processors amplify rounding differences between compilers' maths libraries: on macOS samples differ from the Windows reference by up to 8 LSB (16-bit). Its comparison therefore allows 16 LSB per sample, about −66 dB, while the RMS difference must stay under 4 LSB. That is the per-platform tolerance PLAN §5.3 anticipated. The other references keep the 2 LSB default.
