# 0048 — The app is named Glyph-Box

- **Status:** accepted (2026-11-23)
- **Replaces:** the working name *Tracker* (PLAN.md open question 1); the data folder in decision 0018

## Context

The app was built under the working name Tracker: `tracker.exe`, `Tracker.app`, a window titled
"Tracker", data in `%APPDATA%\NoxBright\Tracker`. Before the portable folder layout and the export
location setting, the app needs its real name, because both decide where files live and what
they are called. The owner also makes Glyph-Box, a text-mode suite of music plugins; the tracker
shares its look (character grids, the Torrent font and glyphs) and its audience.

## Decision

The app is **Glyph-Box**, written with a capital G, a capital B and a hyphen.

- Windows: `Glyph-Box.exe`. macOS: `Glyph-Box.app` (binary `Glyph-Box`, bundle id
  `io.github.noxbright.glyph-box`). The headless renderer is `glyph-box-render`.
- Packages: `Glyph-Box-<version>-<system>.zip`; CI artifacts `glyph-box-<OS>`.
- The window title, the start-up line, the MIDI port name, SDL's app metadata and the
  project-file error messages say Glyph-Box.
- The per-user data folder is `NoxBright/Glyph-Box` (`SDL_GetPrefPath("NoxBright", "Glyph-Box")`).
  Each time it is asked for, whatever is still in the old `NoxBright/Tracker` folder is moved into
  it (`platform::adoptDataFolder`): item by item, merging folders, never over a file the new
  folder already has. A folder Windows refuses to rename (one shown in Explorer) is made on
  the new side and emptied into it; a locked file stays and is moved on a later start; the old
  folder is removed once empty. The first version moved only whole items into an empty folder:
  on the owner's PC it moved `settings.txt`, was refused `projects/` ("access denied") and could
  then never finish. With merging, the owner's autosave and exports moved on the next start.

**Kept as they were:** the repository and folder name, the CMake target names (`tracker`,
`tracker_render`), the `tracker::` namespaces and `tracker/` include paths, the `TRACKER_`
CMake and environment variables, and the `.trk` project extension and file format. They are
internal or already on users' disks, and renaming them would churn the whole codebase for no
change anyone sees.

## Consequences

- Old projects, settings, autosaves and exports follow the user to the new folder on first start.
- Decisions before this one say Tracker and `tracker-render`; they are history and stay as written.
- The portable layout (projects and exports beside the app) is the next change and builds on this name.
