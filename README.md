# GlyphBox FM-1 Pocket

GlyphBox Pocket turns the M-VAVE FM-1 into an eight-track music tracker. Arrange
reusable 16-step phrases, shape instruments on seven sound engines, and mix your
tracks with filter, drive and delay.

![GlyphBox Pocket Song screen](fm1/docs/screen.png)

## Make your first song

A release opens your last saved song or starts with a blank song and four
starter instruments. A development build opens a demo on first boot.

1. On **SONG**, press **SEL** on an empty cell to create and open a phrase.
2. Play the note keys to enter notes. Turn **PRESET** to move between steps.
3. Press **PLAY** to loop the phrase. Press **SEL** on a step to open its instrument.
4. Press **HOME** for the Song screen. From there **PLAY** starts the arrangement
   at the selected row.
5. Press **SAVE** to keep the song in the slot selected on **PROJECT**.

Press **ARP** for help on the current screen. The [Pocket manual](fm1/MANUAL.md)
has the full control and command reference.

## Install

Download the `.fwsc` from the [latest GlyphBox Pocket release](https://github.com/NoxBright/GlyphBox-FM-1-Pocket/releases/latest).

Back up any work you want to keep before switching firmware. Pocket stores up to
four songs in its own format. Projects and samples from other FM-1 firmware need
to stay with the firmware that created them.

Use **M-UPGRADE** over USB and select the versioned GlyphBox `.fwsc` package.
The package identifies itself as `FM-1_639`. To return to the original firmware,
use M-VAVE’s own FM-1 package. If you build from source, you can also run the
fm1-base installer with your package path.

```sh
python3 fm1/base/tools/fm1_install.py fm1/app/build/glyphbox-0.2.2.fwsc
```

## Build from source

Run from the repository root on Linux or WSL with Git and curl installed. Setup
fetches the pinned fm1-base checkout and build tools. Set `JIELI_TOOLCHAIN` to
use an existing JieLi toolchain.

```sh
sh fm1/setup.sh
sh fm1/base/tools/setup_toolchain.sh --only jieli,ac79-sdk,uv,python
sh fm1/build.sh --release 0.2.2
```

The release package is `fm1/app/build/glyphbox-0.2.2.fwsc`. Run
`sh fm1/build.sh` for a development package with the demo, then open it in
[fm1-emu](https://github.com/joakimeriksson/fm1-emu) or run:

```sh
fm1-live --fwsc fm1/app/build/glyphbox.fwsc
```

`sh fm1/build.sh --test` makes `fm1/app/build/glyphbox-test.fwsc`, a test firmware that tells which FM-1 it runs on:
its flash chip on the PROJECT page (`856014 P25Q80`, the first units; `B36014 UC25HQ80`, the newer ones) and in its
identity reply over USB. It is not for the hubs: The Firmware Hub's installer takes an identity reply carrying the
flash ID for no FM-1 at all, so releases leave it out.

## Test Pocket on a computer

The host tests exercise the firmware engine, song storage and screens. They need
CMake 3.25 or later and C11 and C++20 compilers.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

## Source layout

| Path | Purpose |
| --- | --- |
| [fm1/](fm1/) | Pocket firmware and screens |
| [tests/fm1/](tests/fm1/) | Pocket host tests |
| [fmhub.json](fmhub.json) | The Firmware Hub card metadata |

The [hardware notes](fm1/HARDWARE.md) document the FM-1 board.

GlyphBox source is [MIT-licensed](LICENSE). The built FM-1 firmware is distributed
under GPL-3.0-only. [Third-party notices](THIRD_PARTY.md)
