# 0049 — Portable folders and the export location

- **Status:** accepted (2026-11-24)
- **Replaces:** the per-user data folder as the default home of settings and projects (decisions 0018, 0038 and 0048)

## Context

The owner used the app for half an hour, exported, and couldn't find the files: they were in
`%APPDATA%\NoxBright\Tracker\projects\exports\new`, a hidden folder. The owner's intent: "wherever
the executable is run from, that is where all of the project stuff lives", with a setting to send
exports somewhere else, defaulting to the app's own folder.

## Decision

**Data beside the app.** The app's data folder is the folder it runs from
(`platform::appFolder()`): the executable's folder on Windows, the folder holding `Glyph-Box.app`
on macOS. In it:

- `settings.txt`
- `projects/`: the slots (`slot-NN/`) and unsaved work (`autosave/`)
- `exports/`: the default export location

**Fallback.** If a probe file can't be written there (Program Files without rights, a read-only
volume, macOS App Translocation of an unmoved download), the per-user folder is used as before
(`NoxBright/Glyph-Box`). The app prints which, with the paths, at start.

**Export location.** Settings → EXPORT → WHERE: APP FOLDER (the default: `<data>/exports`), MUSIC,
DOCUMENTS, DESKTOP (a `Glyph-Box` folder inside each), or CUSTOM: the folder named by
`export.folder` in `settings.txt`. CUSTOM is offered only once that is set, because the screen has
no text entry. The bottom line shows the full resolved path. A user folder the OS doesn't know, or
CUSTOM without a folder, falls back to the app folder. Exports keep their `slot-NN/` and `new/`
sub-folders. The Project screen names the folder by its last part (`EXPORTS/NEW`,
`GLYPH-BOX/SLOT-03`).

**Only exports move.** Projects, autosave and settings always stay in the data folder, so a copy of
the app always has its own work with it.

**Options still win.** `--projects DIR` keeps projects (and APP FOLDER exports, in `DIR/exports`)
in DIR. `--settings FILE` and `TRACKER_SETTINGS` keep their meaning. The tests use them, so test
runs don't write beside the built app.

**No automatic move.** Data in the old per-user folder is not moved beside the app. Every copy of
the app (a build folder, an unpacked zip) would take the data the first time it ran, and a build
folder can be deleted. The owner moves old work by hand, or asks for it to be moved once the app's
place is settled.

## Consequences

- Unzip and run: settings, projects and exports appear next to the app, visible and easy to back up.
- Two copies of the app have two sets of data. That is the point of a portable app; the manual says so.
- On macOS, keep `Glyph-Box.app` in its own folder (the zip unpacks into one), or its files land
  beside other apps.
- A real one-time import from the per-user folder, with a prompt on screen, can come later if
  people need it.
