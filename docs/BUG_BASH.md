# v1.0 bug bash (M5.5)

The last M5 task, and it needs a person: every line of PLAN.md §2.2 tried on **both Windows and macOS**, **from a clean install**, with **a controller only** (no keyboard, no mouse). M5 is done when every box is ticked on both platforms and no open bug is tagged *glitch*, *crash* or *data loss*.

**Setup, each platform:**
1. Download the CI artifact for the commit under test (`glyph-box-Windows` or `glyph-box-macOS`) and unzip it somewhere new.
2. Start from nothing: delete or rename the user data folder (the app prints its path at start, under `projects:`; `settings.txt` lives there too).
3. macOS: the app is not signed, so the first start needs right‑click → Open (or System Settings → Privacy & Security → Open Anyway).
4. Plug in the controller before starting. Keep the keyboard out of reach.

**For each bug:** write what you did, what happened, what you expected, and tag it *glitch* (an audible click or dropout), *crash*, *data loss*, or *minor*. A save of the project (or the autosave folder) helps.

| Win | Mac | §2.2 line | Try this |
|---|---|---|---|
| ☐ | ☐ | Windows and macOS builds | The unzipped app starts; the window scales; F11 isn't needed (Settings → SCREEN switches fullscreen). |
| ☐ | ☐ | 8 tracks; Song → Chain → Phrase → Table | From a new project: notes in a phrase, the phrase in a chain, chains on several Song tracks; SELECT+Right from a song cell down to its table; START plays each level. |
| ☐ | ☐ | Grooves; tempo | Make a swing groove; use it with ZG; change TEMPO on the Project screen while playing; SELECT+A normalises the groove. |
| ☐ | ☐ | Phrase row and the command table | Enter every column; hold A on a CMD code and browse the chooser; try each command once (the manual's table). |
| ☐ | ☐ | Instruments: Sample, Pulse, Wave, Noise, MIDI out | Make one of each; envelope, RPT, TABLE; import a WAV from the File screen into a Sample instrument; MIDI out to a synth or DAW, including ZP. |
| ☐ | ☐ | Per‑track rack and the v1 effects | Put each of the seven effects in a rack; sweep the filter from the FX column; listen for zipper noise or clicks. |
| ☐ | ☐ | Send busses; master EQ + limiter | Send a track to the delay and the reverb; drive the limiter; automate the master from the FX column. |
| ☐ | ☐ | Screens | Visit every screen: Project, Song, Chain, Phrase, Instrument, Sample, Wave, Table, Groove, Rack, Mixer, Settings, File, History. Nothing is unreachable with the controller. |
| ☐ | ☐ | Selection, copy/paste, undo/redo | Select, copy and paste blocks on Song, Chain, Phrase and Table; undo and redo them; check the History screen. |
| ☐ | ☐ | Save/load, autosave, backups | Name the project (NAME, A, type with the grid, R, A), save to a slot and see the name beside it; quit, start again, load it; save twice and find `backups/`; force‑quit with unsaved edits and RECOVER them. |
| ☐ | ☐ | WAV export: mix and stems | Export at 32, 24 and 16 bits, with and without stems; open the files in an audio editor; the mix sounds like playback. |
| ☐ | ☐ | MIDI clock in/out | 10 minutes as master and 10 minutes as slave with a DAW, without drifting (also the open M4 exit criterion). |
| ☐ | ☐ | Live mode | Queue chains per track; press START twice for the next phrase; B+START queues a row; SELECT+START stops all. |
| ☐ | ☐ | Palettes/themes | Each of the five themes on the Settings screen; every screen stays readable, PAPER included. |
| ☐ | ☐ | Controller and keyboard mapping | FACE layouts and STICK with your pad; KEYS rebinding with a keyboard once (the only keyboard use). |
| ☐ | ☐ | Demo songs | Each of the three demos opens from the Project screen and plays through without a glitch. |
| ☐ | ☐ | No glitches | A whole session (30 minutes or more) of writing and playing, with the CPU line in the right panel watched: no dropouts (XRN stays 0). |

**Bugs found:**

| # | Platform | What happened | Tag | Fixed in |
|---|---|---|---|---|
| | | | | |
