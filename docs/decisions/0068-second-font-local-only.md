# 0068 — A FONT setting, with a second font kept local

- **Status:** accepted (2026-11-26)
- **Extends:** the font (DESIGN.md §3.1), the Settings screen (decision 0038)

## Context

The owner added District Digital, a ZX Origins font by Damien Guard, to compare its readability with
Torrent, and asked to check its licence. The licence is informal: using the font in a game or app,
commercial or not, is fine (a credit is welcome); the only prohibited use is redistributing it as a
font, re-hosting the files or bundling them with other assets. Glyph-Box is MIT and its repository is
public, and THIRD_PARTY.md requires everything in it to be MIT-compatible: the font's files, or its glyphs
converted into a source table, in the repository would hand them on under MIT to anyone. So the font can be
built in but not committed.

## Decision

- **FONT** on the Settings screen (VIEW, after COLOURS) and `display.font` in settings.txt: 0 Torrent, 1 the
  second font. It changes the letters, digits and punctuation (0x20-0x7E) only; the UI's own glyphs
  (arrows, icons, the glyph set) stay Torrent's. A build without the second font offers Torrent alone and
  reads a saved 1 as Torrent.
- **Local only:** `District Digital/` is git-ignored. When it sits in the source tree (or the CMake cache
  variable `TRACKER_LOCAL_FONT` names a ZX Origins `.h`), configure runs `tools/zx_font_to_header.py`, which
  writes the table into the build tree and defines `TRACKER_LOCAL_FONT`. Nothing of the font is in the
  repository, CI or the packages CI makes; only the converter is.
- **The conversion:** ZX Origins glyphs are 8x8 with a 5x5 body in columns 1-6 and rows 0-6, as Torrent's
  is in its 6x7 cell, so they are cropped, not scaled; every printable ASCII glyph fits (only the © at 7F
  would not, and it is not used). Two codes are Sinclair characters in the font (an up arrow at `^`, a pound
  sign at `` ` ``): those keep Torrent's.

## Consequences

- Goldens and CI use Torrent, unchanged; `settings_edit` shows the new FONT row.
- A release with District Digital in it would need the author's agreement, or a build made locally and
  shared as a program only (which the licence's "use it in your game" allows); the repository stays clean
  either way.
- Tests: switching faces and back, Torrent's `^` and `` ` `` and the UI glyphs kept, every glyph inside six
  columns, a build without the font staying on Torrent; the setting's file round trip.
