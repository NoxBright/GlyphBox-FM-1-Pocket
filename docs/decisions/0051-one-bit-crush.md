# 0051 — 1-bit crush is two levels

- **Status:** accepted (2026-11-25)
- **Replaces:** the three levels at 1 bit that the M3.3 rack effects test specified

## Context

The CRUSH rack effect rounds each sample to its BITS: `round(x × 2^(bits−1)) / 2^(bits−1)`. At
1 bit that is `round(x)`, which gives −1, 0 and +1. Anything under half scale (−6 dB) rounds to 0,
so a quiet sound through 1-bit CRUSH is silence, and a loud one is a square wave with silent gaps
around each zero crossing. A bug report called this a defect; the M3.3 test had written the three
levels down on purpose. The owner chose (2026-11-25): two levels.

## Decision

At 1 bit, CRUSH keeps only the sign: `+0.5` for a sample at or above 0, `−0.5` below. Every
signal, however quiet, becomes a square wave at half scale. BITS 2 to 16 round as before.

Half scale, not full: the two levels sit in the middle of the two halves of the range (as a
2-level converter's would), and a full-scale square from a quiet input would be a sudden jump in
level.

## Consequences

- A song using 1-bit CRUSH sounds different: quiet passages are a square wave instead of silence,
  and loud ones are 6 dB quieter with no gaps. No song shipped with the app uses 1 bit.
- MIX still blends dry and crushed sound, so a lower MIX softens the change.
- The chip instruments' own CRUSH parameter is a different thing and is unchanged.

## Amendment (2026-11-26)

Silence stays silent. The sign of exact silence was taken as positive, so a rack CRUSH at 1 bit
put out a constant +0.5 whenever its track was quiet, and racks run on quiet tracks and while
stopped: a DC offset in the mix, the sends, the limiter and every export. Below -100 dB the rack
CRUSH now gives 0. The instruments' CRUSH F (decision 0053) is unchanged: it works inside a
sounding voice, before its envelope and gain, so a silent voice already gives 0.
