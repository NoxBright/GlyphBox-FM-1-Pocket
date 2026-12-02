# Third‑party code, assets and dependencies

GlyphBox’s own source is MIT-licensed. The desktop app uses MIT-compatible
dependencies. The FM-1 firmware is distributed under GPL-3.0-only as a whole.
See the firmware notes below and PLAN.md §5.1.

Add a row in the same change that brings anything in. Code copied from a reference project keeps its original licence header.

## In the repository

| What | Where | Author | Licence |
|---|---|---|---|
| Torrent pixel font | `assets/fonts/Torrent.ttf`, generated `assets/fonts/torrent_6x7.h` | NoxBright | CC0 |
| Torrent Glyphs | `assets/fonts/Torrent Glyphs.ttf`, generated `assets/fonts/torrent_glyphs.h` (M5.1) | NoxBright | CC0 |

## Local only: never in the repository or a release

| What | Where | Author | Licence |
|---|---|---|---|
| District Digital (ZX Origins), the FONT setting's second font (decision 0068) | `District Digital/` beside the source, git-ignored; converted by `tools/zx_font_to_header.py` into the build tree at configure time | Damien Guard (DamienG), <https://damieng.com/zx-origins> | Free to use in an app; **not to be redistributed as a font**, so it is not MIT-compatible and stays out of the repository, CI and released packages. Credit: "District Digital font by DamienG https://damieng.com/zx-origins" |

## Dependencies (fetched at build time, pinned versions)

| What | Version | How | Used by | Licence |
|---|---|---|---|---|
| SDL3 | 3.4.20 (SHA‑256 `f3bb06f5…8581f`) | CMake FetchContent, static | `tracker_platform` only | zlib |
| doctest | 2.5.3 (SHA‑256 `cfd518a3…21421`) | CMake FetchContent, single header | `tracker_unit_tests` only | MIT |
| stb_image_write | v1.16, commit `cd941c53` (SHA‑256 `158a962a…ebc38a`) | CMake FetchContent, single header | `tracker_ui` (PNG encoding) | Public domain / MIT |
| dr_wav | v0.14.6, commit `35b5c392` (SHA‑256 `fad60f1e…08cd`) | CMake FetchContent, single header, no stdio | `tracker_engine` (WAV decoding from memory) | Public domain / MIT‑0 |
| stb_image | v2.30, commit `cd941c53` (SHA‑256 `e8f08200…51a14e`) | CMake FetchContent, single header, PNG only | `tracker_golden_tests` only | Public domain / MIT |
| RtMidi | 6.0.0 (SHA‑256 `ef7bcda2…7617f0`) | CMake FetchContent; only `RtMidi.cpp` built, WinMM / CoreMIDI | `tracker_platform` only (MIDI ports, M4.2) | MIT (with a non‑binding request to send changes upstream) |
| GitHub Actions: `actions/checkout@v7`, `actions/upload-artifact@v7`, `ilammy/msvc-dev-cmd@v1` | major‑version tags | CI only, never shipped | `.github/workflows/ci.yml` | MIT |

Planned, each to be added when its task lands:

| What | Task | Licence |
|---|---|---|

## Code adapted from other projects

*(none)* GlyphBox contains no code from other music software. If any is ever adapted, it is listed here as: our file → source file, project, licence.

### The FM-1 firmware (`fm1/`): GPL-3.0-only code allowed

The desktop app takes no GPL code. The FM-1 firmware may, for compatibility with the other FM-1 firmwares
(Felucca, DUB-1, SLOOP, Skiff, x0x, fm1-dock, all GPL-3.0-only): each such file keeps its own licence and header and is
listed below, and the firmware is then distributed under GPL-3.0-only as a whole, with its source. GlyphBox's own
files stay MIT; fm1-base and felucca-bsp stay MPL-2.0 (which combines with GPL-3.0: none of their files carries the
"Incompatible With Secondary Licenses" notice).

| Our file | Source | Project | Licence |
|---|---|---|---|
| *(none yet)* | | | |
