# 0064 — DUCK: sidechain ducking in the rack

- **Status:** accepted (2026-11-25)
- **Extends:** the rack (decisions 0027-0029)

## Context

The owner asked for track ducking: a track turned down by another track's sound (a bass or pad dipping
with each kick), as a rack effect unless a better place existed. The rack is the right place: ducking is
something done to one track's sound, it wants to sit after that track's other effects, and the FX column
can already reach every rack parameter. The question was what it listens to.

## Decision

- **DUCK**, the ninth effect type: SOURCE (track 1-8), AMOUNT (0-100 %), THRESHOLD (-48-0 dB), ATTACK
  (0.1-50 ms), RELEASE (10-1000 ms). The source's level, followed by ATTACK and RELEASE, turns the track
  down in proportion up to THRESHOLD, by AMOUNT from there (100 %: silence). With no sound from the source it
  is exactly unity, so a DUCK nobody triggers changes nothing.
- **The key** is the source track's voices before its rack and strip, for the same samples. The engine now
  renders every track's voices first and runs the racks after, so any track can duck any other, earlier or
  later in the order, with no latency. Each rack still processes only its own track, so the change leaves
  every existing song bit for bit as it was (every golden-audio reference still matches). Keying after the
  source's rack would make the order matter or cost a block of delay; the dry key is the usual choice, and a
  source whose volume is down still ducks, which suits a ghost kick.
- **Editing:** on the Rack screen A+Left/Right moves a stepped parameter (DUCK's SOURCE, FILTER's MODE,
  CRUSH's BITS) one whole step; A+Up/Down still moves by 16.

## Consequences

- The song format is unchanged: DUCK is a new value of the slot's type byte. An older Glyph-Box shows the
  slot as empty and passes the sound through.
- The engine keeps a 256-frame level per track for the keys (8 KB).
- Tests: unity with no key, the depth with one, the recovery; SOURCE's steps; in the engine, a pad ducked by
  a later track's hit and a hit ducked by an earlier track's pad, the sound before the hit unchanged bit for
  bit; the Rack screen stepping SOURCE one track a press.
