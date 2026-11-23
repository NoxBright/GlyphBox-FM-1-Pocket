# 0046. Envelope repeat
Date: 2026-11-23 · Status: accepted (M5.D8; extends decision 0026)

## Context
The shared envelope (decision 0026) is a plain ADSR. OpenMPT's envelopes can loop a section while a note is held, which makes pulsing, gated and rhythmic sounds from one long note. GPT‑6.2 Sol proposed a sustain loop in the quality comparison (5), keeping plain ADSR the default; the owner chose to build it (M5 phase D).

## Options
- **Multi‑point envelopes with loop points**, as OpenMPT: flexible, but much more to edit with a controller, and more bytes than the instrument block has free.
- **One switch on the ADSR**: while held, attack and decay repeat.

## Decision
- A switch, RPT, in byte 38 of every instrument type (`00` off, `01` on); the block's free bytes were zero, so existing songs are unchanged.
- With RPT on, when the decay reaches the sustain level the level climbs back to full at the attack's rate, then decays again, for as long as the note is held. With ATT `00` the climb takes the 5 ms de‑click time, so each cycle starts without a click. Without a decay to a sustain below `FF` there is nothing to repeat, and nothing changes. Release works from whatever level the note is at (decision 0041).
- The Instrument screen shows RPT under REL for every sounding type.

## Consequences
A unit test checks repeated peaks, that the level never drops below the sustain level, that release ends it, the stored byte, and that a flat envelope is unaffected. The Instrument golden screens gained the RPT row. An older build ignores byte 38 and plays plain ADSR.
