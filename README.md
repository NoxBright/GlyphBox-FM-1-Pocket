# GlyphBox version 0.5 (ready for beta)

A music tracker for desktop, played with a game controller. Part of the GlyphBox family of text-mode music tools by NoxBright.
8 tracks · samples and chip‑style instruments · per‑track effect racks · 320×180 pixel display.

**Status:** version 0.5, ready for beta. Everything in v1.0's scope is built and tested by machine; hands‑on testing and the final milestone (M5) remain before 1.0. Sample, pulse, wave, noise and MIDI‑out instruments with envelopes and tables; commands, grooves and live mode; an effect rack per track, two send busses and a master; MIDI clock in and out; export to WAV (mix and stems, into a folder of your choice); everything kept beside the app, so it is portable; undo, autosave and crash recovery; three demo songs (Project screen → DEMO). Everything is played with a gamepad or the keyboard. The [manual](docs/MANUAL.md) covers it all.

![Phrase screen](docs/images/m1.6a-phrase.png)

## Documents

| Read this | For |
|---|---|
| [docs/MANUAL.md](docs/MANUAL.md) | How to use GlyphBox: controls, screens, commands |
| [DESIGN.md](DESIGN.md) | What we're building, and the rules it must follow |
| [PLAN.md](PLAN.md) | v1 scope, milestones, Definition of Done, how decisions are made |
| [BACKLOG.md](BACKLOG.md) | Ideas parked for later |
| [docs/decisions/](docs/decisions/) | One record per decision |
| [THIRD_PARTY.md](THIRD_PARTY.md) | Borrowed code, assets and dependencies, with licences |
| [AI_TRANSPARENCY.md](AI_TRANSPARENCY.md) | How AI is used to build GlyphBox, and who decides |

## Layout

```
engine/  ui/  platform/  app/   source: one CMake target per layer
cmake/                          warning flags, pinned dependencies
tests/                          CTest tests
assets/                         fonts, palettes, default kit
tools/                          build-time asset scripts
docs/                           decision records, manual
```

## Building

Needs CMake ≥ 3.25 and a C++20 compiler. SDL3 is downloaded automatically on first configure.

**Windows** (Visual Studio 2026 or its Build Tools). Run these in *Developer PowerShell for VS 2026*, which puts the bundled CMake on the PATH:

```powershell
cmake --preset msvc
cmake --build --preset msvc-debug
ctest --preset msvc-debug
```

**macOS** (Xcode command-line tools + Ninja):

```sh
cmake --preset ninja
cmake --build --preset ninja-debug
ctest --preset ninja-debug
```

**Linux and the Steam Deck** (Clang or GCC + Ninja; on Debian/Ubuntu the headers SDL3 and MIDI need):

```sh
sudo apt-get install ninja-build clang libasound2-dev libpulse-dev libpipewire-0.3-dev libx11-dev libxext-dev \
  libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev \
  libdecor-0-dev libdrm-dev libgbm-dev libgl1-mesa-dev libegl1-mesa-dev libdbus-1-dev libudev-dev
CC=clang CXX=clang++ cmake --preset ninja
cmake --build --preset ninja-debug
ctest --preset ninja-debug
```

**R36S and other RK3326 handhelds** (decision 0071), cross-built on Windows, macOS or Linux with [Zig](https://ziglang.org/) on the PATH (Ninja and Python too):

```sh
python tools/r36s_sysroot.py            # once: the display and sound headers, from Debian arm64 packages
cmake --preset r36s
cmake --build --preset r36s
cpack --config build/r36s/CPackConfig.cmake   # GlyphBox-<version>-R36S.zip, for the card's ports folder
```

It makes a 64-bit ARM Linux `GlyphBox` that needs nothing newer than glibc 2.28 and only ALSA beside it, so one build runs on ArkOS, dArkOS and ROCKNIX. The tests are not built for it (they run here, not on the handheld).

The executable is `build/<preset>/app/<Config>/GlyphBox` (`.exe` on Windows; on macOS the app bundle `GlyphBox.app`).

**Packaging:** after a Release build, `cpack --config build/<preset>/CPackConfig.cmake -C Release` makes `GlyphBox-<version>-<system>.zip`: on Windows `GlyphBox.exe` with its runtime DLLs, on macOS `GlyphBox.app` (not signed), on Linux the `GlyphBox` executable (x86-64, which the Steam Deck runs), for the R36S `GlyphBox.sh` and a `GlyphBox` folder (64-bit ARM), each with `glyphbox-render`, the demo songs and the documents. CI builds all three and keeps them as artifacts.

**Controls** (gamepad: SELECT is also the X button and START also the Y button; keyboard: A = X, B = Z, L = A key, R = S, SELECT = Shift, START = Return):

| Everywhere | |
|---|---|
| D‑pad | move the cursor |
| A | insert the last value used in that column |
| A + Left/Right, A + Up/Down | change by 1, by 16 (notes: semitone, octave; transpose: semitone, octave) |
| B + A | clear the field |
| B + D‑pad | jump (4 steps, or 16 song rows; left/right: first/last column) |
| L / R | previous / next phrase, chain, instrument or table |
| SELECT + Right | open what the cursor is on (song cell → chain → phrase → instrument → table) |
| SELECT + Left | back |
| SELECT + Up / Down | the screens above and below (Settings, History, Project, Groove, File, Rack, Mixer, Sample, Wave) |
| START | play / stop what the screen shows; SELECT + START plays the song from any screen |
| B + L / B + R | undo / redo |

The right panel shows which pad buttons are held and the last action. Keys can be rebound on the Settings screen. The [manual](docs/MANUAL.md) has every screen and command.

Options: `--screen phrase|song|layout`, `--scale N` (start at N×), `--fullscreen`, `--no-vsync`, `--frames N` (quit after N frames), `--screenshot FILE` / `--final-shot FILE` with `--shot-scale N` (save the first / last frame as PNG), `--record FILE` / `--replay FILE` (input logs; `--realtime` paces a replay at 60 fps), `--tone` (M0 test tone), `--no-audio`, `--projects DIR` (where project slots are saved; default: `projects/` beside the app, printed at start), `--samples DIR` (where the File screen opens; default: the home folder).

Headless render: `glyphbox-render PROJECT.trk OUT.wav [--seconds S] [--row R] [--rate HZ]` plays a saved project through the engine and writes a 16-bit WAV; `glyphbox-render PROJECT.trk --export DIR [--mix-only] [--bits 32|24|16]` exports it as the app does (project slots are `slot-NN/project.trk` in the projects folder). Keys: **F11** or **Alt+Enter** toggles fullscreen, **F12** takes a screenshot (as do SELECT+B+A and a pad's Share button), then SAVE writes `screenshot-NNN.png` at 4× or COPY puts it on the clipboard.

## Tests

`ctest --preset <preset>-debug` runs everything: unit tests, the layer check, app smoke tests (real window and audio on SDL's offscreen/dummy drivers), and **golden screens**.

Golden screens replay input logs from `tests/golden/*.log` headless and compare the final frame, pixel for pixel, with `tests/golden/*.png`. A failure writes `<name>.actual.png` into `build/<preset>/tests/golden_out/` (and CI uploads it). When a screen changes on purpose, regenerate the references and review the PNG diffs before committing:

```powershell
$env:TRACKER_UPDATE_GOLDENS = "1"; ctest --preset msvc-debug -R golden; Remove-Item Env:TRACKER_UPDATE_GOLDENS
```

CI (`.github/workflows/ci.yml`) builds and tests Debug and Release on Windows (MSVC), macOS (Clang) and Linux (Clang) for every push.

## Licence

MIT. See [LICENSE](LICENSE). The UI font *Torrent* is CC0.
