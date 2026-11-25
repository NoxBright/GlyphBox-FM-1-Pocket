# 0059 — A top row from Song, Mixer below Song, and a mini-map of the path back

- **Status:** accepted (2026-11-25)
- **Changes:** where Project (decision 0018), Settings (0038), History (M5.D7) and the Mixer (0047) sit on
  the screen map, and how the mini-map draws it

## Context

Project sat above Chain, Settings above Song, History below Song and the Mixer two levels below Phrase,
under Rack. The owner wanted the empty space above the main row used as one row of the app's own screens,
reached from Song, and the Mixer, which mixes the whole song, directly below Song. Asked whether Down
from Settings or History should drop straight to the screen below, they chose not to: a short cut makes
you remember where you are; walking back the way you came, with the path shown, does not.

## Decision

- **The top row:** SELECT+Up from Song opens PROJECT; SELECT+Right goes on to SETTINGS, then HISTORY. It is
  reached only from Song: nothing is above Chain or Phrase any more.
- **Back the way you came:** SELECT+Left along the top row, SELECT+Down from PROJECT to Song. Down from
  SETTINGS or HISTORY does nothing; Right from HISTORY and Left from PROJECT do nothing.
- **Below:** MIXER below Song (SELECT+Up back to Song); GROOVE below Chain, RACK below Phrase and the
  Sample or Wave screen below Instrument as before; nothing below Rack. FILE stays above a Sample instrument.
- **The mini-map** becomes a 5 × 3 grid of cells, each a glyph in a colour the shell chooses:
  - On the main row: `SCPIT` reachable (Label), the current letter lit (Title), and the screens SELECT+Up /
    SELECT+Down open from it (Song: `P` above, `M` below).
  - Off it, the path back: the main-row letter it started from in Text grey, each screen passed through in
    Title colour, the current one in Value white, the rest of the top row ahead in Label grey, and
    everything out of reach (the rest of the main row) in Empty.

## Consequences

- Muscle memory: Chain+Up for Project, Song+Up for Settings, Song+Down for History and Rack+Down for the
  Mixer all change. The manual's screen map and every screen heading follow.
- Goldens: every mini-map changed (18 PNGs), nothing else on any screen; the input scripts that reached
  Project, Settings or the Mixer the old way (four goldens and the app's save, export and crash replays)
  take the new routes and give the same screens.
- Tests: the moves, both ways, and the dead ends; the map's colours on the main row, along the top row and
  below; the widget draws each cell in its own colour.
