# 0039. Sinc cutoff blended between tables
Date: 2026-11-23 · Status: accepted (M5.B1; amends decision 0031)

## Context
The SINC resampler (decision 0031) lowers its cutoff as a sample plays faster, using 21 tables a quarter octave apart. It switched tables in one step, so a pitch change during a note (a slide, vibrato, an arpeggio) changed the cutoff in jumps. Decision 0031 noted this had not been listened to. The quality comparison (GPT‑6.2 Sol, 2026‑11‑23) measured the effect: a tone near the cutoff dropped from 1.0 to 0.12 for a 6‑cent rise. A bright sample with vibrato would flicker in brightness, or click.

## Options
- **More tables** (an eighth or a sixteenth of an octave apart): smaller steps, but still steps, and two to four times the memory.
- **Blend the two tables around the speed:** the cutoff moves continuously, at the cost of a second set of coefficients when the speed lies between tables.
- **Blend, but only from the table at or below the speed's cutoff**, so nothing above 1 / speed passes. That cannot be continuous at speed 1, where the full band stops being enough: the step the review measured is at exactly that point.

## Decision
- The speed's position in tables is `4 × log2(speed)`. Table `floor(position)` is blended towards the next one by the fraction, and the coefficients are mixed in the same way as the two phase rows already are.
- At speed 1 or slower, and exactly on a quarter octave, the fraction is 0 and one table is used, so the root note stays bit‑exact and songs that don't change pitch are unchanged.
- This drops 0031's rule that the cutoff never exceeds 1 / speed. Between two tables, the upper‑cutoff table now contributes in proportion to how close the speed is to it. The Kaiser kernel's transition band (about a quarter of the band) is wider than that difference, so little more folds back: the alias test still passes with a wide margin.

## Consequences
Measured in tests at 48 kHz, Release build:
- A 16 kHz tone played at offsets 1/16 semitone apart over six semitones now changes level by at most 0.0018 per step (RMS 0.354); with the old stepping it changed by up to 0.076.
- A 20 kHz sine played up a fifth (which would alias to 18 kHz) comes out at −64 dB, against −73 dB before; the test requires below −50 dB. Images when pitching down are unchanged (−78 dB).
- Eight sinc voices render one second of audio in about 16 ms, against about 12 ms before, because coefficients are mixed twice between tables.
- Golden audio made with sinc instruments at pitches between tables changes slightly.
