# 0060 — Phrase Functions above Phrase; the app icon

- **Status:** accepted (2026-11-25)
- **Extends:** the screen map of decision 0059; the phrase pool (DESIGN.md §4)

## Context

The owner wanted a screen above Phrase for sweeping changes to a whole phrase: transpose it up or down,
give every note an effect, and set its length and how it is divided (16, 8, 6; in 3s or 4s), in effect
its time signature. Asked, they chose: the phrase-wide effect as a live default rather than a one-off
fill; a length of 1–16 steps, since phrases are 16 steps in the song; division as beat lines only, timing
staying the groove's; and `X` for the mini-map. They also supplied the app's icon, 16×16 and 32×32.

## Decision

- **Phrase settings** (`Song::phraseSettings`, 4 bytes per phrase): LENGTH (1–16, 0 = 16), BEATS (rows
  per beat line, 1–16, 0 = 4), and a command with its value. All zeros is 16 steps in 4s with no command, so
  every existing song plays as before. Edit ops `setPhraseLength`, `setPhraseBeat`, `setPhraseCommand` and
  `setPhraseSettings` (a clone copies them with the steps); the history counts them as the phrase's.
  Saved in a new optional chunk `PSET`; a file without it loads with the defaults and no warning.
- **The sequencer** ends a phrase after its LENGTH (song, chain and phrase preview alike). A note whose step
  has no command plays with the phrase's command; a step's own command wins; steps without a note are
  untouched. A `ZB` hop past a shorter phrase's end lands on its last step.
- **The screen** (above Phrase, SELECT+Up and SELECT+Down back; L/R change phrase, START plays it): LENGTH,
  BEATS, CMD (code and value, with the command chooser while A is held), and TRANSPOSE, an action: every
  note ±1 / ±12, refused whole if a note would leave C‑0..B‑9, one undo step per press. A strip shows the
  steps as they play. The Phrase screen draws beat starts every BEATS rows, dims the steps after LENGTH
  under a line, and shows the settings in its title row.
- **The map:** `X` above `P`. The top row's HISTORY also sits over the Phrase column, but the mini-map only
  ever shows the path in use, so the two never appear together.
- **The icon:** the designer's PNGs live in `assets/icons/`. `tools/icon_to_header.py` turns them into RGBA
  pixels the app gives the window (title bar, taskbar, dock, on every platform) and a two-size `.ico` built
  into `Glyph-Box.exe` for Explorer and shortcuts.

## Consequences

- The song grows by 1,020 bytes to 112,596; saved files gain the chunk; the three demo songs were rewritten
  with it empty and otherwise unchanged.
- Goldens: `phrase_functions` (the screen) and `phrase_length` (a 12-step phrase in 3s); the phrase screens'
  mini-maps gained the `X`.
- Tests: LENGTH ends the phrase in a chain and loops a preview; the phrase's command and a step's own; the
  hop; the edit ops, their range and classification, and the chunk round trip; the screen's fields, undo,
  the refused transpose, L/R and the way back; the map. The icon: the header matches both PNGs pixel for
  pixel, the exe carries it, and the running window reports both sizes.
