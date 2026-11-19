# Tracker

An LSDJ‑inspired music tracker for desktop, played with a game controller.
8 tracks · samples and chip‑style instruments · per‑track effect racks · 320×180 pixel display.

**Status:** pre‑alpha. Milestone M0 (Foundation) complete; M1 (first playable) next. A new project opens on the **Phrase screen** with a built‑in starter kit (kick, snare, hat, bass, lead as instruments 00–04). Write phrases, put them in chains, arrange chains on the **Song** screen's 8 tracks, shape each sound on the **Instrument** screen (with a waveform view), set the tempo on the **Project** screen, and play the whole song — all with a gamepad or the keyboard. Save/load arrive in M1.7.

![Phrase screen](docs/images/m1.6a-phrase.png)

## Documents

| Read this | For |
|---|---|
| [docs/MANUAL.md](docs/MANUAL.md) | How to use Tracker: controls, screens, commands |
| [DESIGN.md](DESIGN.md) | What we're building, and the rules it must follow |
| [PLAN.md](PLAN.md) | v1 scope, milestones, Definition of Done, how decisions are made |
| [BACKLOG.md](BACKLOG.md) | Ideas parked for later |
| [docs/decisions/](docs/decisions/) | One record per decision |
| [THIRD_PARTY.md](THIRD_PARTY.md) | Borrowed code, assets and dependencies, with licences |

## Layout

```
engine/  ui/  platform/  app/   source: one CMake target per layer
cmake/                          warning flags, pinned dependencies
tests/                          CTest tests
assets/                         fonts, palettes, default kit
tools/                          build-time asset scripts
docs/                           decision records, manual
reference/                      reference trackers (local only, not committed)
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

The executable is `build/<preset>/app/<Config>/tracker` (`.exe` on Windows).

**Controls** (gamepad: SELECT is also the X button and START also the Y button; keyboard: A = X, B = Z, L = A key, R = S, SELECT = Shift, START = Return):

| Everywhere | |
|---|---|
| D‑pad | move the cursor |
| A | insert the last value used in that column |
| A + Left/Right, A + Up/Down | change by 1, by 16 (notes: semitone, octave; transpose: semitone, octave) |
| B + A | clear the field |
| B + D‑pad | jump (4 steps, or 16 song rows; left/right: first/last column) |
| L / R | previous / next phrase or chain |
| SELECT + Right | open what the cursor is on (song cell → chain → phrase → instrument) |
| SELECT + Left | back |
| SELECT + Up / Down | Project screen (from Chain) / back |
| START | play / stop: the song from the cursor row (Song), from the chain's row (Chain), the phrase alone (Phrase), or audition the instrument (Instrument) |

The left panel shows which pad buttons are held and the last action.

Options: `--screen phrase|song|layout`, `--scale N` (start at N×), `--fullscreen`, `--no-vsync`, `--frames N` (quit after N frames), `--screenshot FILE` / `--final-shot FILE` with `--shot-scale N` (save the first / last frame as PNG), `--record FILE` / `--replay FILE` (input logs; `--realtime` paces a replay at 60 fps), `--tone` (M0 test tone), `--no-audio`, `--projects DIR` (where project slots are saved; default: the per-user data folder, printed at start), `--samples DIR` (where the File screen opens; default: the home folder).

Headless render: `tracker-render PROJECT.trk OUT.wav [--seconds S] [--row R] [--rate HZ]` plays a saved project through the engine and writes a 16-bit WAV (project slots are `slot-NN/project.trk` in the projects folder). Keys: **F11** or **Alt+Enter** toggles fullscreen, **F12** saves `screenshot-NNN.png` at 4×.

## Tests

`ctest --preset <preset>-debug` runs everything: unit tests, the layer check, app smoke tests (real window and audio on SDL's offscreen/dummy drivers), and **golden screens**.

Golden screens replay input logs from `tests/golden/*.log` headless and compare the final frame, pixel for pixel, with `tests/golden/*.png`. A failure writes `<name>.actual.png` into `build/<preset>/tests/golden_out/` (and CI uploads it). When a screen changes on purpose, regenerate the references and review the PNG diffs before committing:

```powershell
$env:TRACKER_UPDATE_GOLDENS = "1"; ctest --preset msvc-debug -R golden; Remove-Item Env:TRACKER_UPDATE_GOLDENS
```

CI (`.github/workflows/ci.yml`) builds and tests Debug and Release on Windows (MSVC) and macOS (Clang) for every push.

## Licence

MIT. See [LICENSE](LICENSE). The UI font *Torrent* is CC0.
