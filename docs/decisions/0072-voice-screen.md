# 0072 — A VOICE screen above each synth: filter, LFO, pitch envelope, pan; four more NOISE types

- **Status:** accepted (2026-11-28)

## Context

The owner wanted better access to sound settings for the synths, with SELECT+Up from the
Instrument screen. Every setting PULSE, WAVE, NOISE and CEPH had was already on the Instrument
screen, and SELECT+Up did nothing for them (only SAMPLE has its File screen there). What they
lacked were controls of their own: a filter (only the rack has one, shared by everything on the
track), movement that comes with every note without spending the phrase's one CMD slot, a pitch
drop for drums, and a place in the stereo field. NOISE had three types; the owner asked for more.

## Decision

- **VOICE screen** (`ui/screens/voice_screen`), SELECT+Up from a PULSE, WAVE, NOISE or CEPH
  instrument, SELECT+Down back (to the instrument L/R chose there). Mini-map `V` above `I`.
  START plays the instrument at C-4. SAMPLE keeps its File screen above; MIDI and NONE have nothing.
- **Settings**, 16 bytes per instrument in a new pool after the phrase settings
  (`Song::voices`, `model::VoiceSettings`), edited one byte at a time (`setVoiceByte`), each
  edit counted as the instrument's for undo:
  - FILTER (OFF, LOW, HIGH, BAND), CUTOFF (stored as FF - cutoff, so 00 is wide open), RESO,
    ENV (-127..127: the volume envelope's level moves the cutoff up to 6 octaves).
  - LFO TO (OFF, PITCH, LEVEL, CUTOFF, PAN, TIMBRE: CEPH only), RATE (0.05-30 Hz, or with SYNC
    one of TREMOLO's 12 note values at the playing tempo), DEPTH, SHAPE (SINE, TRI, SQUARE, SAW,
    RANDOM). It starts with every note.
  - PITCH (-48..+48 semitones at the note's start) falling back over TIME (5 ms-2 s).
  - PAN (-127..127), before the track's own pan.
  - Four reserved bytes, kept 0.
- All zero is "nothing": a voice skips the shaper entirely, so every song made before this, and
  every instrument that never had these settings, sounds bit for bit as before.
- **Engine:** one `VoiceShaper` per CHIP and CEPH voice: a state-variable filter per channel
  (coefficients every 16 frames), the LFO and pitch envelope advanced per sample (the pitch
  worked into the oscillator's increment every 16 frames). No allocation; the CEPH voice adds the
  LFO's TIMBRE to its own.
- **File:** an optional chunk `VOIC`; older files without it load with every instrument at zero.
  The demo songs were written again with the (empty) chunk.
- **NOISE** gains PINK (an economy three-pole filter on white noise), BROWN (integrated white
  noise with a leak), METAL (six square waves at a cymbal circuit's inharmonic ratios, above the
  note) and CRACKLE (sparse clicks of random size, more the higher the note), after LONG, SHORT
  and WHITE. The pitch filter that follows the note applies to WHITE, PINK and BROWN.

## Consequences

- Each project file is 2,056 bytes longer. `sizeof(Song)` grows by 2,048 bytes.
- The Instrument and goldens of PULSE and CEPH show `V` above `I` in the mini-map.
- A test that said "a chip instrument has nothing above it" now expects the VOICE screen.
- Tests: zero settings change nothing (CHIP and CEPH); the filter dulls, ENV opens it, HIGH and
  BAND differ; PITCH starts high and falls back; the LFO moves level, pan, pitch and cutoff, and
  synced it follows the tempo; TIMBRE moves only CEPH; PAN places; the new noises are each their
  own colour; the settings save, load, and are zero in an older file; the screen's navigation,
  edits, resets and its CEPH-only TIMBRE.
