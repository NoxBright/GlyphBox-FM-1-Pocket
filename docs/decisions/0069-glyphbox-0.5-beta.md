# 0069 — GlyphBox, without the hyphen; version 0.5, ready for beta

- **Status:** accepted (2026-11-26)
- **Replaces:** the spelling in decision 0048 (the name itself stays); the version 0.1.0 in PLAN.md M5.4

## Context

The owner wants the name written as one word, and the version to say where the app really
stands. Everything in v1.0's scope is built and passes its tests, but several exit criteria still
need a person (controller-only song writing, MIDI clock against a DAW, MIDI out against a real
synth, play-testing), Linux has not been run by hand, and M5 is not finished. The owner judged
that 0.5, ready for beta.

## Decision

- The app is **GlyphBox**: capital G, capital B, no hyphen. Everywhere decision 0048 said
  Glyph-Box it now says GlyphBox: `GlyphBox.exe`, `GlyphBox.app` (binary `GlyphBox`, bundle id
  `io.github.noxbright.glyphbox`), `glyphbox-render`, `GlyphBox-<version>-<system>.zip`, CI
  artifacts `glyphbox-<OS>`, the window title, the start-up line, the MIDI port name, SDL's
  app metadata, the project-file errors, the export sub-folder in the user's folders, and the
  icon files (`assets/icons/glyphbox-*`).
- The per-user data folder is `NoxBright/GlyphBox`. Whatever is in `NoxBright/Glyph-Box` (and,
  as before, `NoxBright/Tracker`) is merged into it with `platform::adoptDataFolder`, never over
  a file already there.
- The version is **0.5.0**, described as "ready for beta". The README title reads
  "GlyphBox version 0.5 (ready for beta)". 1.0 stays the goal of M5.
- Earlier decision records keep the spelling they were written with.

## Consequences

- Windows keeps each app's volume and output device by executable path, so a renamed
  `GlyphBox.exe` starts with the system defaults once.
- On macOS the new bundle id is a new app to the system: permissions given to the old one
  (MIDI, folders) are asked for again.
- An export folder set to USER moves from `Documents/Glyph-Box` to `Documents/GlyphBox`;
  earlier exports stay where they were. Exports beside the app and custom folders are unchanged.
- Projects are unaffected: the `.trk` format and the working name Tracker in the code stay.
