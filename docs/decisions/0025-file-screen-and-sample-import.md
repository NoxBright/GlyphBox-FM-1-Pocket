# 0025. File screen and sample import
Date: 2026-11-20 · Status: accepted

## Context
Until now only the generated starter kit could make sound. The engine already decoded WAV files (M1.4); M2.7 had to let a controller user find a file, put it in a sample slot, keep it with the project, and keep undo working. The screen map puts File above Phrase. Decision 0018 left projects in numbered slots "until the file browser".

## Options
- **Where audio lives:** loaded straight into the library at import time, or derived from the song's sample slot names. Only the second survives undo/redo of an import.
- **Copy when:** at import (but a new project has no folder yet), or at save.
- **Scope of the browser:** samples only, or projects too (replacing the slots), plus text entry for names.

## Decision
- **Sample audio follows the slot names.** The session keeps a cache of decoded samples by name, each with the file it came from. `sync()` runs once per frame and gives every slot whose name changed the audio for its new name:
  - from the cache;
  - for `KIT:<NAME>`, by generating it;
  - otherwise from the open project's `samples/` folder;
  - and if none of those has it, nothing.
  An import is an ordinary rename of the slot through the document, so undo and redo bring the previous audio back.
- **Import** reads and decodes the WAV and names the slot after the file. Names are cut to 63 characters, and a different file whose name is already taken gets `~2`, `~3`. A file that doesn't decode changes nothing and says why. The target slot is the sample slot of the instrument under the Phrase cursor. An empty instrument instead uses the slot with its own number, becomes a Sample instrument, and is named after the file.
- **Save copies** every sample the song uses into `slot-NN/samples/` (kit sounds excepted). A sample that can't be found is reported ("SAVED, 1 SAMPLE MISSING"). **Load decodes** them from there, with a warning for each missing or unreadable file. Load and New start a fresh cache, as they start a fresh undo history (decision 0023).
- **File screen** (SELECT+Up from Phrase, SELECT+Down back):
  - It lists sub-folders, then WAV files, by name; hidden and system entries are left out.
  - Up/Down and B+Up/Down move. A opens a folder or `../`, or imports a WAV. B goes to the folder above, and L/R change the target instrument.
  - It opens at the home folder (SDL's user folder), or wherever `--samples DIR` says, and stays where it was left.
  - Folder access goes through the `ProjectStore` interface; the screen does no OS calls.
- `tracker-render` reads non-kit samples from the `samples/` folder next to the project file.
- **Not in M2.7** (backlog): auditioning a file before importing, FLAC, text entry for names, and browsing projects. Projects stay in numbered slots, which work fine with a controller.

## Consequences
Projects carry their sounds: a saved folder can be copied to another machine and loaded there. The engine and the file format are unchanged; a sample slot always held a file name. The UI layer gained only an interface and a screen.
