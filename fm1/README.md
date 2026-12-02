# GlyphBox for the M-VAVE FM-1

GlyphBox Pocket: a small GlyphBox in C for the FM-1, on [fm1-base](https://github.com/charlesvestal/fm1-base)
(MPL-2.0). GlyphBox's own files here are MIT; fm1-base and its felucca-bsp stay in their own repository, under
MPL-2.0, fetched by `setup.sh` at a pinned commit. The firmware built here is distributed under **GPL-3.0-only** as a
whole: for compatibility with the other FM-1 firmwares it may use GPL-3.0-only code (each such file keeps its own
header and is listed in [THIRD_PARTY.md](../THIRD_PARTY.md)). GlyphBox itself stays MIT. The plan is [PLAN.md](PLAN.md); what we learned about the hardware
is [HARDWARE.md](HARDWARE.md).

**Using it: [MANUAL.md](MANUAL.md)** — the panel, every screen and page, the commands, FX and LFO, saving,
installing. On the FM-1, ARP opens HELP at the part about the screen you are on.

| Path | What |
| --- | --- |
| `core/` | The Pocket engine in C11: song, sequencer, chip voices, FX (`pocket.h`), songs kept in the flash (`pk_file.h`); also built on the desktop, where `tests/fm1/test_pocket.cpp` checks it against GlyphBox's engine |
| `MANUAL.md` | The manual: how to use GlyphBox FM-1 Pocket |
| `ui/` | The screens (the SONG, PHRASE and INSTRUMENT tabs; the PROJECT, HELP, MIXER, ENV, EDIT, FX and LFO pages) and their controls (`pk_ui.h` has the map; HELP on the FM-1 too); desktop golden images in `tests/golden/fm1/` |
| `app/app.c`, `app/app.h` | The app: fm1-base calls `app_init`, `app_render` (audio), `app_frame` (input and screen) |
| `app/fm1.toml` | Build settings: name, package identity `FM-1_64…`, USB names, generators |
| `app/tools/gen_torrent.py` | The Torrent font (CC0) as C, from `assets/fonts/torrent_6x7.h` |
| `setup.sh` | Fetches fm1-base into `base/` at the pinned commit |
| `build.sh` | Builds the package: `app/build/glyphbox.fwsc` |
| `firmware.json` | What firmware hubs read; written by the build |

## Build (Linux or WSL)

Once:

    sh fm1/setup.sh                                   # fm1-base into fm1/base
    sh fm1/base/tools/setup_toolchain.sh --only jieli,ac79-sdk,uv,python

The second step fetches JieLi's toolchain, the three AC79 SDK files a package carries (Apache-2.0) and a Python
with Pillow, each checked against fm1-base's `tools/toolchain.lock`. It needs `git` and `curl`. A JieLi toolchain
already in `~/.jieli/toolchain` works too: set `JIELI_TOOLCHAIN`.

Then:

    sh fm1/build.sh                                   # fm1/app/build/glyphbox.fwsc

fm1-base's own screens use its Terminus bitmap fonts (`X0X_FONTSET=terminus`), which need no FriBiDi; GlyphBox draws
in Torrent. Bluetooth is left out (`--no-ble`): its JieLi libraries need the whole SDK.

## Try it without an FM-1

With [fm1-emu](https://github.com/joakimeriksson/fm1-emu) (MIT):

    fm1-emu --fwsc fm1/app/build/glyphbox.fwsc --ms 3000 --keys '1500-2200:n7,1600:enc0:+3' --snap 2000 --wav out.wav
    fm1-live --fwsc fm1/app/build/glyphbox.fwsc --usb     # a window, and the FM-1 on USB (macOS, Linux)

## Install

Over USB from a computer, with fm1-base's installer (it checks the package and the FM-1's identity, and resumes a
cut-off install):

    python3 fm1/base/tools/fm1_install.py fm1/app/build/glyphbox.fwsc

Or with M-VAVE's own updater, **M-UPGRADE** (3.11), like a stock firmware: GlyphBox's package identity is
`FM-1_639`, `FM-1_` and three digits, which is all M-UPGRADE takes (fm1-base's release identities are longer, and
M-UPGRADE refuses them: "Invalid OTA firmware"). `build.sh` sets it through `app/tools/build_identity.py`, which runs
fm1-base's `build.py` unchanged; `GLYPHBOX_IDENTITY` names another.

The FM-1 goes back to M-VAVE's firmware either way, with M-VAVE's own package: an FM-1 running GlyphBox answers
M-UPGRADE's identity query with `FM-1_639`.
