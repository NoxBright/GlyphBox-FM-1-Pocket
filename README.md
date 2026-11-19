# Tracker

An LSDJ‑inspired music tracker for desktop, played with a game controller.
8 tracks · samples and chip‑style instruments · per‑track effect racks · 320×180 pixel display.

**Status:** pre‑alpha. Milestone M0 (Foundation) complete apart from a physical‑gamepad check; M1 (first playable) next. The app opens its 320×180 window with mock Phrase and Song screens in the Torrent font. They respond to a gamepad or the keyboard through the virtual pad: move the cursor, switch screens, and START plays a 440 Hz test tone through the audio engine, with a live scope and meters in the left panel and audio diagnostics (CPU, buffer, dropouts, real‑time allocations) in the right. No music yet.

![Mock Phrase screen](docs/images/m0.4-phrase-mock.png)
![Mock Song screen](docs/images/m0.4-song-mock.png)

## Documents

| Read this | For |
|---|---|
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

**Controls** (gamepad, or keyboard): D‑pad / arrows move; SELECT (Shift) + Left/Right switches screens; START (Return) plays/stops the test tone; A = X, B = Z, L = A, R = S. The left panel shows which pad buttons are held and the last action.

Options: `--screen phrase|song|layout`, `--scale N` (start at N×), `--fullscreen`, `--no-vsync`, `--frames N` (quit after N frames), `--screenshot FILE` / `--final-shot FILE` with `--shot-scale N` (save the first / last frame as PNG), `--record FILE` / `--replay FILE` (input logs), `--tone` (start with the tone on), `--no-audio`. Keys: **F11** or **Alt+Enter** toggles fullscreen, **F12** saves `screenshot-NNN.png` at 4×.

## Tests

`ctest --preset <preset>-debug` runs everything: unit tests, the layer check, app smoke tests (real window and audio on SDL's offscreen/dummy drivers), and **golden screens**.

Golden screens replay input logs from `tests/golden/*.log` headless and compare the final frame, pixel for pixel, with `tests/golden/*.png`. A failure writes `<name>.actual.png` into `build/<preset>/tests/golden_out/` (and CI uploads it). When a screen changes on purpose, regenerate the references and review the PNG diffs before committing:

```powershell
$env:TRACKER_UPDATE_GOLDENS = "1"; ctest --preset msvc-debug -R golden; Remove-Item Env:TRACKER_UPDATE_GOLDENS
```

CI (`.github/workflows/ci.yml`) builds and tests Debug and Release on Windows (MSVC) and macOS (Clang) for every push.

## Licence

MIT. See [LICENSE](LICENSE). The UI font *Torrent* is CC0.
