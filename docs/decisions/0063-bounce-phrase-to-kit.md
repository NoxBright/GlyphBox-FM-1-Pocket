# 0063 — BOUNCE: a phrase to a sliced kit

- **Status:** accepted (2026-11-25)
- **Extends:** Phrase Functions (decision 0060), slices (decision 0056), export (decision 0033)

## Context

The owner noticed that rendering a song of samples and importing the result to slice it makes a kit:
sounds with their effects baked in, chip sounds turned into samples, several sounds in one instrument
slot. By hand that is export, import, setting END past the tail, and moving slices onto the hits. Asked
for a built-in way, they put it on Phrase Functions: bounce a phrase to a kit.

## Decision

- **BOUNCE** (the last row of Phrase Functions; A): the phrase plays once on its track, alone, from a
  stop, through the offline engine (the same as live play and export: instruments, commands, the track's
  rack, the shared delay and reverb, the master), and rings until silent (at most 10 s). The engine gains
  `PlayPhraseOnce`, the sequencer a play-once phrase that ends like a play-once song.
- **Hits** are the frames where a step's note starts, read from the engine's events: exact whatever the
  groove or a `0Q` delay. A `0R` retrigger (now flagged on its event) and a `0G` glide are not hits.
- **The file:** a 32-bit float WAV with a `cue ` chunk (a marker per hit), written to `bounces/` beside
  `exports/` in the data folder, named `<PROJECT>-P<phrase>.wav` (`BOUNCE-` without a name; `-2`, `-3` if
  taken). It is never deleted by the app.
- **The kit:** the WAV is imported into the first empty sample slot and the first unused instrument, which
  becomes a Sample instrument `P<phrase> KIT` with START at the first hit, END at the end, SLICES the hit
  count and each slice moved onto its hit (at or one point before it, never after). One undo step.
- **Markers on import:** the importer reads cue points. Importing a WAV with two or more into an
  instrument that is not already sliced slices it at them (up to 64), so a bounced kit (or a file marked
  in another editor) arrives sliced in any project. With one marker, START moves to it and SLICES stays
  off, so a one-note bounce whose note starts late loses its leading silence.
- **On the UI thread:** the bounce renders synchronously. Measured in Release (2026-11-25): a usual
  phrase, about 2 s of audio, in 13 ms; the longest a phrase can last (16 steps of 32 ticks at 20 BPM,
  64 s with its tail) in about 260 ms, a visible pause but a rare one. A heavy rack or long reverb tail
  adds to both; if it ever matters, the render can move to a worker like the export's.

## Consequences

- No change to saved songs or the file format: the slices are the ones decision 0056 stores.
- Golden: `phrase_functions` gains the BOUNCE row.
- Tests: the hit frames (notes, a glide and a retrigger, LENGTH, an empty phrase), the cue chunk round
  trip, the frame-to-point rounding, the screen end to end (file, instrument, slices, one undo, a second
  file), and slicing an imported WAV at its markers.
