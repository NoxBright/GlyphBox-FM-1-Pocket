# 0028. The v1 rack effects
Date: 2026-11-20 · Status: accepted

## Context
DESIGN §5.4 fixed the v1 effect list (filter, drive, bit-crush, EQ, compressor, chorus, short delay), and decision 0027 their parameters and the framework. M3.3 had to choose an algorithm for each one, meeting three demands: no zipper noise when the FX column moves a parameter, nothing allocated on the audio thread, and output that stays finite whatever the settings.

## Options
- **Filter:** a direct-form biquad recomputed per change (unstable and clicky under fast modulation), or a topology-preserving state-variable filter (Zavalishin / Cytomic). The second stays stable and smooth while its cutoff moves, and gives low-, high- and band-pass from one structure.
- **How a cutoff glides:** in Hz (a sweep crawls through the lows and rushes the highs), or in octaves (even to the ear).
- **Delay memory:** allocated when the rate is known (that would happen on the audio thread), or sized for the highest supported rate at construction.

## Decision
- **Filter:**
  - A TPT state-variable filter with coefficients per sample.
  - **MODE** (low / high / band, with band normalised to unity at the centre), **CUTOFF** 20 Hz–20 kHz gliding in octaves, **RESONANCE** (damping 2 → 0.1, up to about +20 dB at the cutoff).
- **Drive** (M3.2): unchanged.
- **Bit crush:** quantises to 2^(BITS−1) steps per polarity; **BITS** steps on purpose, without a glide. Sample-and-hold at **RATE**, and MIX.
- **EQ:** Bristow-Johnson cookbook biquads. A low shelf at 200 Hz, a peak (Q 0.9) at **MID FREQ**, and a high shelf at 5 kHz, each ±15 dB with 80 = exactly 0 dB. The coefficients follow a glide every 8 frames.
- **Compressor:** a stereo-linked peak detector, with attack and release in the dB domain, a 6 dB soft knee, THRESHOLD, RATIO and MAKEUP.
- **Chorus:** a 15 ms delay swept by ±7 ms × DEPTH. The left and right LFOs are 90° apart; it has feedback and MIX.
- **Delay:** 10–500 ms, feedback through a one-pole TONE low-pass, and MIX added on top of the dry signal.
- **Shared rules:**
  - Delay lines are sized for 192 kHz in the constructor (UI thread); `reset()` only clears them.
  - Every mix is `dry × (1 − mix) + wet × mix`, which is exact at 0 % and 100 %.
  - All parameters glide over 5 ms.

## Consequences
The exit criterion "no zipper on a full-range filter sweep" is measured. A cutoff stepped from 00 to FF in 16 jumps over a 440 Hz tone gives a largest second difference of 0.0017 smoothed, against 0.0093 unsmoothed, so smoothing cuts the worst step by about 5.5×. Each effect has a measured test: filter slopes and resonance, crush levels and hold rate, EQ gains, compressor steady state, chorus bounds, and echo timing. A random-input stress test covers all of them. A golden-audio fixture puts every effect on the chip song, with the bass filter swept from the FX column. The Rack screen to choose and set effects arrives with M3.4.
