# 0038. Settings: the file, the screen, and applying changes live
Date: 2026-11-21 · Status: accepted

## Context
M4.6 asks for a Settings screen: audio device and buffer, mapping, scale and palette. Earlier tasks left more for it:
- the MIDI ports, clock out and offset (M4.2, M4.3: command line only);
- the keyboard bindings file (DESIGN §3.1);
- the autosave interval (M4.5).

Settings belong to the machine, not the project, so they cannot go in the project file. Some of them reopen a device: audio, MIDI ports, input.

## Options
- **Storage:** in the project (wrong: another computer has other devices); in a binary file; or a text file of `key = value` lines that a person can read and edit.
- **Command-line options:** replace the settings and save them; or override them for one run without saving.
- **When a change applies:** at once, on leaving the screen, or on A. Stepping through audio devices or MIDI ports with A+Left/Right would reopen a device on every step.
- **Keyboard bindings:** an on-screen "press a key" flow (needs raw key capture in the input layer), or the text file.
- **Where the screen goes:** above Song is free on the screen map, and is where a player looks for something global.

## Decision
- **The file:** `settings.txt` in the user data folder, as `key = value` lines with comments explaining each group.
  - It holds the audio device and buffer, the MIDI out and in ports, clock out, MIDI offset, face layout, left stick, keyboard bindings per button (`key.a = X`, several per button), window scale, fullscreen, palette and autosave interval.
  - A missing file means the defaults.
  - Unknown keys and bad values are skipped with a warning each, and the rest still counts.
  - It is written atomically.
  - `--settings FILE` or `$TRACKER_SETTINGS` points elsewhere.
- **Command-line options override for one run only.** A change on the screen writes only the fields it changed, so an option such as `--midi-offset 40` never reaches the file unless the user changes that same setting.
- **The Settings screen** sits above Song (SELECT+Up; `*` on the mini-map) and has groups AUDIO, MIDI, PAD, VIEW and SAVE.
  - Most settings apply at once.
  - OUTPUT, BUFFER and the two MIDI ports wait for **A** (shown in amber, with the decode line saying what A will do). Moving away forgets the change.
  - B+A restores a default; on KEYS it restores every binding.
  - Device lists are refreshed when the cursor reaches a device setting, since asking the system is slow.
  - A line under BUFFER shows what the device really uses, because the system may not grant the buffer asked for.
- **Applying:** `ui::SettingsHost` is what the screen sees; the app's `AppSettings` implements it with hooks the app lends it.
  - Audio is reopened: the old device stops before the new one starts. The engine and the song carry on.
  - MIDI ports are closed and reopened; closing MIDI out sends All Notes Off first. The MIDI latency follows the new buffer and offset.
  - Input is recreated.
  - The window is resized to the chosen scale and centred, or set fullscreen.
  - The palette is switched (DEFAULT or a new HIGH CONTRAST; full themes are M5.1).
  - The autosave interval is passed to the session.
- **Keyboard bindings are edited in the file** for now; rebinding on the screen is in the backlog.
- **Tests never touch the user's settings:** every app test in CTest gets `TRACKER_SETTINGS` pointing into the build tree.

## Consequences
- **Tested (unit tests):**
  - The file round-trips every setting.
  - Bad lines warn and keep the default while good lines count; a missing file gives the defaults.
  - Key bindings replace only their button's defaults, and the face layout and stick option carry over.
  - Command-line overrides stay out of the file until the user changes that setting.
  - Without an audio device, MIDI or input the app still takes the settings.
  - The screen applies immediate settings at once, makes devices wait for A, forgets a waiting change when the cursor moves away, refreshes device lists, clamps the scale to what fits, and restores defaults with B+A.
  - SELECT+Up from Song opens it, and SELECT+Down goes back.
- **Tested (the app, by hand, on SDL's dummy audio driver):**
  - Changing BUFFER to 512 and pressing A reopened the device at 512 frames while the app ran, with no dropouts and no real-time allocations, and wrote `audio.buffer = 512`.
  - The next start opened the device at 512.
- **Reference screens:** `settings_edit`. The Song screens' references changed by the `*` on the mini-map.
- **Not tested:**
  - Switching between real sound cards (this PC has none at the moment).
  - Real MIDI ports.
  - Resizing the window on a real display.
  - Gamepad face layouts with real pads.
- **Limits:**
  - Device names are matched exactly, so a renamed device falls back to the system default, or its port shows as MISSING.
  - The sample rate stays 48 kHz.
  - There is no on-screen key rebinding.
