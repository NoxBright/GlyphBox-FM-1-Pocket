# 0018. Project slots, saving and loading
Date: 2026-11-20 · Status: accepted

## Context
M1.7 needed saving and loading from the controller before the file browser exists (M2.7), a place on disk for projects, and a rule for actions that can lose work. Loading must not bypass the edit-op path (DESIGN §5.3), or the engine's mirror would drift.

## Options
- **Choosing a project:** a text-entry file name; a minimal file browser now; numbered slots until M2.7.
- **Where projects live:** next to the executable or the working folder; the OS per-user data folder.
- **Protecting work:** an undo for load/new; a confirmation for every file action; a second press only when work would be lost.
- **Loading into the engine:** swap the engine's song pointer; send the whole new song as edit ops.

## Decision
- Projects live in **numbered slots 00–99**: `<projects>/slot-NN/project.trk` plus `samples/`. The Project screen gets SLOT, SAVE, LOAD and NEW. The file browser (M2.7) replaces slots without changing the folder layout.
- `<projects>` defaults to `projects/` in the OS per-user data folder (`SDL_GetPrefPath("NoxBright", "Tracker")`); `--projects DIR` overrides it.
- **A second press of A** is asked for only when work would be lost: SAVE over a slot holding *another* project, LOAD or NEW with unsaved changes. Any other action cancels the question. Saving again to the open project's slot is immediate. "Unsaved" means edits since the last save, load or new.
- **Loading is a `Document::replaceSong`**: every differing 8-byte block of the song becomes an ordinary edit op, so the mirror follows exactly like any edit (the overflow buffer absorbs a whole-song change). Load and New stop playback first; Save does not.
- Sample slots named `KIT:<NAME>` are regenerated on load; slots whose name does not change keep their audio. Other names are looked up in `samples/` and, until sample import (M2.7), load as empty slots with a warning.
- File writes are atomic (`<file>.tmp`, flush, rename) in the platform layer; the session (`app/session.*`, a library so tests can use it) is the only code that touches project folders. Screens see an abstract `ProjectStore`.

## Consequences
Songs can be saved, closed and reopened entirely with the controller. A failed or damaged load changes nothing and says why on the screen. Undo for load/new arrives with undo itself (M2). Projects are not in the working folder, so the app prints the projects path at start.
