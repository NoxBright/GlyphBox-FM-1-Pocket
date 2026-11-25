# 0061 — Song's rows as sub-menus; the Rack beside the Mixer; DELAY and REVERB

- **Status:** accepted (2026-11-25)
- **Amends:** the screen map and mini-map of decision 0059; the Rack's place (decision 0029); the send names (decision 0030)

## Context

The Rack sat below Phrase, but it belongs to a track, not to a phrase: a phrase can play on several
tracks, so which rack opened depended on the track you came in on, which nothing on screen showed. The
owner asked for it beside the Mixer, the other per-track sound screen. They also asked that Song's two
rows work like sub-menus: out of the top row straight back to Song rather than to the screen below, and
Song's SELECT+Up returning to the top-row screen you were last on, with the bottom row the mirror of it.
Separately, the screens called the busses DELAY and REVERB in one place and SEND A and SEND B in another,
for one thing with two names; the busses are fixed, so the letters said nothing the names didn't.

## Decision

- **Bottom row:** Song SELECT+Down opens the MIXER; SELECT+Right there opens the RACK of the track under
  the cursor (on the delay, reverb or master, the track it showed last); SELECT+Left back to the Mixer.
  Phrase has nothing below it. The Rack's START plays the song, like the Mixer's, since it no longer comes
  from a phrase.
- **Out of a row:** SELECT+Down from PROJECT, SETTINGS or HISTORY, and SELECT+Up from MIXER or RACK, go
  straight to Song.
- **Song remembers:** SELECT+Up returns to the top-row screen last visited, SELECT+Down to the Mixer or the
  Rack (on its track). PROJECT and MIXER at first; not saved.
- **The mini-map:** on Song it shows those two remembered screens in their own cells, so you see where
  SELECT+Up and SELECT+Down go before pressing. In a row: Song in grey, where you are in white, the rest
  of the row reachable. The colour for "passed through" is gone, since the way back no longer passes
  through anything. RACK shares GROOVE's cell under Chain; the map shows one path, so never both. (Decision 0062 moved
  GROOVE below Phrase, so the cell is the Rack's alone.)
- **Names:** the strip's send levels read DELAY and REVERB (Mixer rows, Rack, decode lines), and the
  busses read DELAY, REVERB and MASTER everywhere. The FX digits (`02`, `03`, `9`, `A`, `B`), the sound, the
  file format and the stem file names (`send-a.wav`, `send-b.wav`) are unchanged.

## Consequences

- Goldens: `rack_filter` now starts from Song and goes through the Mixer; the mixer and rack screens show
  the new names; the Song and row screens' mini-maps change.
- Tests: the rows' moves, both memories, the Rack's track from the Mixer, nothing below Phrase, and the map.
