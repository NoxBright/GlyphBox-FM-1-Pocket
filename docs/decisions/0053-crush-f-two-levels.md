# 0053 — CRUSH F is two levels, for chip and CEPH instruments

- **Status:** accepted (2026-11-25)
- **Extends:** decision 0051 (the rack's 1-bit crush) to the instruments' own CRUSH; changes the CRUSH of
  decision 0026 (chip instruments) and 0052 (CEPH)

## Context

PULSE, WAVE, NOISE and CEPH have a CRUSH setting, `1`–`F`, that rounds the oscillator to fewer levels:
`2^(16 − CRUSH)` levels, so `F` is 2. Rounding `round(x × levels / 2) / (levels / 2)` at 2 levels gives
−1, 0 and +1, three values, and anything under half level becomes 0. A sweep of every CEPH setting
(2026-11-25) found CRUSH F silencing SYNC on every note and some notes of SUPER, CHORD, PLUCK and
FORMANT; on the chip instruments, whose oscillators are full scale, it left a silent step at every zero
crossing. This is what decision 0051 changed for the rack's CRUSH at 1 bit. The owner chose the same here.

## Decision

At CRUSH F the oscillator keeps only its sign: `+0.5` at or above 0, `−0.5` below, for the chip instruments
and CEPH alike. CRUSH 1–E round as before.

Half scale, as in 0051: the two levels sit in the middle of the two halves of the range, and a quiet wave
does not jump to full level.

## Consequences

- A song using CRUSH F sounds different: a square wave at half level instead of three levels; loud parts
  are about 6 dB quieter and nothing goes silent.
- No golden song uses CRUSH F; the chip song's CRUSH C is unchanged.
- CRUSH E can still silence a very quiet wave (its step is a quarter of full level), as any quantiser drops
  what is smaller than half its step.
