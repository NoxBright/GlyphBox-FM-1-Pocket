# 0073 — SHARK, the supersaw, spun out of CEPH; CEPH's SUPER loads as a SHARK

- **Status:** accepted (2026-11-28)
- **Replaces:** CEPH's model 03, SUPER (decision 0052)

## Context

The owner asked for CEPH's supersaw to become an instrument of its own, called SHARK, and chose
to take SUPER out of CEPH rather than keep both. Inside CEPH the supersaw had two controls,
TIMBRE (spread) and COLOR (side level), and five saws at fixed stereo places; a supersaw is
usually shaped by how many saws, how far apart, how loud the sides, and how wide.

## Decision

- **SHARK** is instrument type 7, after CEPH in TYPE (MIDI, NONE, SAMPLE, WAVE, CEPH, SHARK,
  PULSE, NOISE). Its page: VOLUME; VOICES (1, 3, 5, 7 or 9 saws, odd so one sits on the note);
  DETUNE (the outer saws (v/FF)^2 semitones each way, up to 100 cents; the rest evenly between);
  MIX (the side saws' level, 00 the centre alone); SPREAD (stereo width, 00 mono); FINE; and the
  shared CRUSH, envelope, RPT and TBL. Its VOICE screen works as for the other synths; an LFO on
  TIMBRE moves DETUNE (and reads DETUNE there).
- **Storage:** the instrument block has no free bytes, and every type keeps its own settings, so
  SHARK's six live in a pool of their own (`Song::sharks`, 8 bytes per instrument, file chunk
  `SHRK`, older files without it load it as zero). VOICES 00 means "never set": the Instrument
  screen writes the defaults (7 saws, DETUNE 70, MIX B0, SPREAD C0, VOLUME C0) the first time an
  instrument becomes a SHARK.
- **Engine:** `SharkVoice`, a fourth kind of `Voice`: polyBLEP saws, fixed uneven starting phases
  (the first five are SUPER's), the same envelope, gain glide, release, CRUSH and `VoiceShaper`
  as CEPH. Real-time safe.
- **CEPH** keeps seven models. Byte 03 is retired, not reused, so every other model keeps its
  number: CEPH reads 03 as CHORD and its MODEL list steps over it.
- **Loading:** a CEPH instrument set to 03 becomes a SHARK with the nearest settings: five
  saws, DETUNE giving SUPER's spread (0.65 TIMBRE^2 semitones), MIX SUPER's side level
  (0.15 + 0.85 COLOR), SPREAD 99 (SUPER's saws at 80 / 20 %), VOLUME and FINE as they were. Its
  CEPH model byte becomes CHORD. MOD (the TIMBRE envelope) has no counterpart and is dropped.

## Consequences

- Converted songs sound nearly as before: SUPER spaced its inner saws at 0.45 of the spread and
  SHARK spaces them evenly, so the beating differs a little. The CEPH golden-audio song, whose
  SUPER track now loads as a SHARK, keeps its level (RMS within 0.5 % in every stretch); its
  reference was rendered again.
- Project files are 8 + 1,024 bytes longer; the demo files were written again with the (empty)
  chunk.
- Golden scripts that step through TYPE or MODEL take one step more (PULSE is past SHARK) or one
  fewer (FM2 is now 3 steps from CHORD); their screens are unchanged.
- Tests: SHARK's spread, odd VOICES, MIX 00 and SPREAD 00, DETUNE and the LFO on it, a song that
  plays and saves it, the conversion of CEPH's SUPER, CEPH stepping over 03, and the screen.
