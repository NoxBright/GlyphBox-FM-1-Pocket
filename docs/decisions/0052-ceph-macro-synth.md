# 0052 — CEPH, a multi-model macro synth instrument

- **Status:** accepted (2026-11-25)
- **Changes:** the v1 instrument list (DESIGN.md §6), which BACKLOG.md had closed ("v1 instrument list is
  fixed"); extends decision 0026 (one `Voice` for every type)

## Context

The owner added a seventh instrument type, CEPH: one sound source with eight synthesis models, each
shaped by two tonal controls and a short modulation envelope, so a track can play chords, folded
waves, sync leads, supersaws, 2-operator FM, plucked strings, vowels or ring modulation without
samples or external gear. `docs/FUTURE_INSTRUMENTS.md` describes it with four other candidates. A
review on 2026-11-25 found PLUCK out of tune and FOLD, SYNC and FM2 aliasing on high notes; both
were fixed before it was committed.

## Options

1. **Several small instrument types** (FM, DRUM, SPEAK, PLUCK as in the design note): each is focused,
   but each needs its own bytes, screen layout and tests, and the block has only 8 free bytes.
2. **One type with a MODEL switch:** the controls stay the same (TIMBRE, COLOR, MOD) and mean the
   most useful thing for each model. It fits in the free bytes.

## Decision

Option 2: `InstrumentType::Ceph` (value 6).

- **Settings** (`engine/synth/ceph_params.hpp`) in the block's free bytes, so switching type keeps every
  other type's settings: VOLUME 27, MODEL 28, TIMBRE 29, COLOR 30, MOD 31 (signed), MOD DECAY 46,
  FINE 47 (signed, 1/128 semitone). It shares the envelope, CRUSH, TABLE and RPT bytes (32–38) with
  the other types. A type change to CEPH fills in its defaults when its bytes are all zero.
- **Models:** CHORD (4 band-limited oscillators, 12 voicings), FOLD (sine into a wavefolder),
  SYNC (hard sync), SUPER (5 detuned saws), FM2 (2 operators, harmonic ratios), PLUCK
  (Karplus-Strong string), FORMANT (3 vowel bands) and RING (ring modulation). MOD adds a decaying
  amount to TIMBRE at each note; MOD DECAY sets how fast it falls (5 ms to 4 s).
- **Band-limited, as DESIGN.md §6 asks:** oscillators use PolyBLEP. FOLD and FM2 hold their fold
  amount and FM index down on high notes so their harmonics stay under Nyquist (as WAVE drops
  harmonics); low notes keep the full amount. SYNC applies a 2-sample polyBLEP to every jump inside
  a sample: the slave's own wrap, its square's edge, and the restart. Measured on C-7 against the same
  note rendered at 384 kHz, FOLD and FM2 now sit at the measurement's floor and SYNC matches PULSE's
  PolyBLEP at the slave's frequency.
- **PLUCK is tuned for its damping filter:** the filter delays the note's frequency, so the delay line is
  shortened by that much; it plays within 5 cents where the string rings.
- **One voice per track,** through the shared `Voice` wrapper, so slides, vibrato, arpeggio, volume,
  release, tables and the rack treat CEPH like any other type. Real-time safe: no allocation, no
  locks; deterministic, so exports match playback.

## Consequences

- **File format unchanged:** the type and its bytes were already stored, so CEPH instruments save and
  load. An older build shows a CEPH instrument as NONE and plays nothing for it.
- **Cost:** at most 0.45 % of real time per voice (CHORD) in a Release build, under 4 % for 8 tracks.
  Every `Voice` now carries PLUCK's 2048-frame string (8 KB), copied when a note moves to the tail.
- **Known limits:** a very dark PLUCK TIMBRE on C-6 and up dies within a few periods (a thud, no
  pitch), and after its pitch dies the string's loop drifts slowly at 0 Hz for a while; PLUCK's
  2048-frame string cannot hold notes below about F#1 at 96 kHz or F#2 at 192 kHz
  (`glyph-box-render --rate`), which then play sharp; on CHORD, MOD sweeps TIMBRE and so steps
  through chord types while a note plays.
- **Tests:** settings round-trip without touching other types' bytes; every model renders finite,
  repeatable sound at 48 and 96 kHz without allocating; the engine plays and releases it; the
  Instrument screen edits it; PLUCK's pitch and the aliasing of FOLD, FM2 and SYNC are measured.
