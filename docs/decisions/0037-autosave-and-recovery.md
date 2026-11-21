# 0037. Autosave, backups and crash recovery
Date: 2026-11-21 · Status: accepted

## Context
M4.5 asks for autosave, rotating backups and a crash-recovery prompt. The M4 exit criterion: killing the app mid-edit loses at most the last autosave interval.

Saves are already atomic (write to a temporary file, then rename; decision 0017). What was missing: anything at all between saves, and any way back from a save the user regrets.

## Options
- **Where autosave writes:**
  - Over the slot's own `project.trk`: the user never asked for that save, and a project never saved has no slot.
  - Beside the slot.
  - In a folder of its own per run. This also keeps two running copies of the app, or a run that ignores an earlier run's work, from overwriting each other.
- **When:** after every edit (hundreds of writes a minute while editing); on a timer whatever happens; or at most every interval, and only when there are new unsaved edits.
- **What a clean exit does with unsaved work:** throw it away (the app does not ask before quitting yet), or keep it for the next run.
- **The prompt:** a modal dialog (the UI has none), or a line on the Project screen, which already asks for confirmations, with the app starting there.

## Decision
- **Autosave folder:** `<projects>/autosave/run-<start time>-<clock bits>/`, holding:
  - `project.trk`, the song in format v1;
  - `info.txt`, with the slot the work belongs to, the local time, and the source path of every imported sample not yet copied into a project.
  - Both files are written atomically.
- **When:** at most every **10 s** (`--autosave-seconds`; the Settings screen, M4.6, can expose it), and only when there are edits since the last autosave and the project is unsaved.
  - It runs on the UI thread between frames: about 4 ms for a 95 KB song, at most once per 10 s. The audio thread is never involved.
  - Fast replays count 60 frames as a second, so tests do not depend on the machine.
- **Lifetime:**
  - Save, load and new remove the run's autosave.
  - A clean exit removes it if nothing is unsaved, and otherwise writes it one last time and keeps it.
  - A crash leaves whatever was last written.
- **Recovery:**
  - At start, the newest other run's folder holding a song is offered.
  - The Project screen shows "UNSAVED WORK FROM <time>" and a **RECOVER** line with the slot it came from. The app starts there with the cursor on it.
  - A opens it: still unsaved, with its slot, and its imported samples taken from their source paths or the slot's `samples/`. A is asked twice if the open project has unsaved changes.
  - Recovering adopts that folder as this run's autosave, so nothing is lost if the app crashes again before saving.
  - B+A twice deletes it.
  - A run never writes into another run's folder: ignoring the prompt and working on is safe.
- **Backups:** before a save replaces `slot-NN/project.trk`, the old file goes to `slot-NN/backups/project-1.trk` and older ones shift down, five kept. A save that would write identical bytes keeps no backup, so repeated saves do not push out real history. Backups are restored by hand for now.

## Consequences
- **Tested (unit tests):**
  - Autosave writes only new unsaved edits, at most once per interval, and not when it is off.
  - After a run ends without clean-up, the next run recovers the exact song, still unsaved.
  - Quitting again keeps it, and saving clears it.
  - A clean exit, save and new leave nothing.
  - The slot and an imported sample that was never saved come back, and saving then copies the sample into the project.
  - Discarding deletes only the earlier run's folder, while this run's work stays.
  - Backups rotate five deep and skip unchanged saves.
  - The prompt: RECOVER is reachable only when there is work, A asks first with unsaved changes, B+A twice discards, and anything else cancels.
- **Tested (the app, CTest `autosave_crash` → `autosave_recover`):**
  - A replay sets the tempo to 148, which is autosaved. It then sets 158 less than an interval before the app ends abruptly (`--crash-at-frame`: `_Exit`, no clean-up, as a kill would).
  - The next run recovers **148**: only the last interval's edit is lost. This is the exit criterion, with a forced exit standing in for a kill.
- **Not tested:** a real kill from the task manager or a power cut (the `_Exit` path leaves the same files), and a full disk.
- **Limits:**
  - Only the newest earlier run is offered at a time; older ones are offered on later starts.
  - There is no in-app backup browser.
  - Quitting does not ask about unsaved work; it relies on recovery instead.
  - Tests that replay input now use projects folders in the build tree, so unsaved work they leave never reaches the user's own folder.
