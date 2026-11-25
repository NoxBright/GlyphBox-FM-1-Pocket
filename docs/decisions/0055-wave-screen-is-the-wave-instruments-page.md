# 0055 — The Wave screen is the WAVE instrument's own page

- **Status:** accepted (2026-11-25)
- **Changes:** decision 0032's "Wave screen below any non-Sample instrument"

## Context

Decision 0032 put the Wave screen, which draws the song's 16 drawn waves, below every instrument that is
not a Sample. Using the app, the owner could not tell how it related to the instrument: reached from a
PULSE it had nothing to do with it; its WAVE row chose which drawn wave to *edit* but did not change what
the instrument played; and START played the instrument you came from, which might not play the wave on
screen at all. Asked to choose, the owner wanted WAVE to be its own instrument, with the basic and the
custom waves rolled into it.

## Decision

- **Only a WAVE instrument has the Wave screen below it.** PULSE, NOISE, MIDI, CEPH and NONE have nothing
  below; the mini-map shows `W` only for a WAVE (and `S` for a Sample).
- **The screen is that instrument's page.** The title names the instrument. WAVE is what it plays, one list
  of the 8 basic shapes and DRAWN 0–F, and A+Left/Right there writes the instrument's shape byte, as the
  Instrument screen's WAVE does. START plays the instrument, so what is heard is what is shown.
- **A basic shape is shown but not stored.** Its first edit (a tool, a point, FRAMES) copies it into a free
  drawn wave — one no instrument plays and nothing is drawn in — and switches the instrument to that
  DRAWN number, in the same undo step. With none free, the edit is refused with a message.
- **Drawn waves stay a shared pool** (the owner chose this over one wave per instrument): every WAVE
  instrument on the same DRAWN number plays it and hears an edit; the title shows `+N MORE`.

## Consequences

- No file-format change: the shape byte and the wave pool are as before.
- The `wave_draw` recording first makes its instrument a WAVE; the PULSE, MIDI and CEPH instrument goldens
  lost the `W` under `I`.
- Tests: the copy on first edit and its single undo step, the WAVE row writing the instrument, nothing
  below other types, and a drawn wave in use or with a drawing never taken for a copy.
