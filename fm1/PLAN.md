# GlyphBox Pocket for the M-VAVE FM-1: port plan

Decided with the owner (2026-12-02):

- **Pocket edition.** A deliberately small GlyphBox written in C for the FM-1. It is not a recompile of the
  desktop engine: the FM-1's compiler is JieLi's Clang 4.0.1 (2017, pi32v2), which cannot build C++20.
  Desktop GlyphBox is unchanged.
- **All MIT.** No code from Felucca, DUB-1, SLOOP, Skiff or x0x (all GPL-3.0), nor from M-VAVE's FM1 Open
  APP sources (GPL-3.0 with a linking exception), is copied, included or linked.

## The hardware (facts, from public sources)

| | |
|---|---|
| SoC | JieLi AC791N, pi32v2, two cores, up to 240 MHz, hardware float |
| Flash | 1 MiB, executed in place at `0x02000000`; code, saves and samples share it |
| RAM | about 430 KiB in all: a 96 KiB data region, a 272 KiB pool for big buffers, 64 KiB for hot code |
| Screen | 240×240 colour |
| Controls | 27 note keys, 14 buttons with LEDs, 7 encoders, MASTER volume |
| Audio | DAC to speaker and headphones (one line) |
| I/O | USB-C, MIDI in (TRS), BLE |
| Recovery | no button and no test pads; the bootloader's update mode and USB are the way back |

## What may be used, and under what licence

| Source | Licence | Use |
|---|---|---|
| fm1-emu (Joakim Eriksson) | MIT | The hardware reference: its peripheral models and notes describe registers, boot and the package format. Also the test bench: firmware packages run in it unchanged. |
| FM1 Open's `uboot.boot`, `ota.bin`, `cfg_tool.bin`, `boot-config.bin`, and its V15 recovery image `FM-1_015.fwsc` | Apache-2.0 | The bootloader and update resources a package carries, and the package our builder starts from. Shipped with their notices. V15's register writes, recorded in fm1-emu, are one source for HARDWARE.md. (FM1 Open's own APP sources are GPL-3.0 and not used.) |
| JieLi AC79 SDK headers (`WL82.h`, `hwi.h`, `irq.h`) | Apache-2.0 | Register names and interrupt numbers. |
| AL-255/FM-1-RE | WTFPL | The update protocol and boot chain notes (P0b). |
| JieLi Clang 4.0.1 toolchain | vendor | The compiler (installed in WSL `archlinux` at `/root/.jieli/toolchain`). Its runtime libraries are not linked; we bring our own `memcpy` and friends. |
| GlyphBox's Torrent font | CC0 | The glyphs. |
| Felucca, DUB-1, SLOOP, Skiff, x0x, FM1 Open APP | GPL-3.0 | Not used. Hardware *facts* (addresses, pin numbers, timings) are not copyrightable, but the code is written fresh, not adapted from theirs. |

The `fm1/` prototype found here on 2026-12-02 builds by including DUB-1's startup, HAL, display, USB, updater,
flash driver, linker script and loader, and packages with DUB-1's tools. Those parts are replaced (P0). Its
song model and editor (`tracker.c`, `tracker.h`, `editor.h`) are a starting point for P1.

## Milestones

**P0: the board, MIT.** Startup, the linker map, the display, the key/encoder matrix and LEDs, audio and its
interrupt, the timers, the flash (read, erase, program).
*Status 2026-12-02: done in fm1-emu.* `sh fm1/build.sh` builds `p0test` (colour bars and Torrent text, live keys,
encoders and LEDs, a tone on each note key: C4 measured at 260 Hz) and `p0flash` (JEDEC id, erase, a program
across pages, read back directly and through execute-in-place: no failures). Nothing GPL is in the build.

**P0b: the way back, MIT.** An FM-1 is updated over USB-MIDI SysEx answered by the *running* firmware, and has no
recovery button: a firmware without that path can only be recovered with a USB-key dongle. So before anything is
installed: a USB device stack (USB-MIDI), the update SysEx and the hand-over to the update loader; a hold-to-update
key chord as a second way in; and a package builder that puts our app into a copy of M-VAVE's Apache-2.0 V15
package in place of its app. References: fm1-emu's USB model (MIT) and AL-255/FM-1-RE's protocol notes (WTFPL).
Done when the emulator, with `--usb`, takes our package and an update over USB from it.
(fm1-dock would provide all this, but it and its modules are GPL-3.0 with no module exception.)

**P1: the Pocket core, in C.** Song (rows of phrase numbers for 8 tracks), phrases (16 steps: note, instrument,
one command), instruments (PULSE, WAVE, NOISE with envelope), the sequencer. A desktop test (`fm1_playback`) builds
the same C and checks note timing and sound against the desktop engine for the same song.

**P2: the screens, 240×240.** SONG, PHRASE, INSTRUMENT, PROJECT, in the desktop's colours and Torrent glyphs, laid
out for a square screen. Controls: encoders move and change, note keys enter notes, buttons for PLAY, pages and
copy/paste. Screens checked as golden images from the emulator.

**P3: keeping songs.** Save and load in flash (with a check that survives a power cut mid-write), and import of
a desktop project's chip parts.

**P4: on the device.** The owner installs it; nothing is flashed to hardware without them.

Later, if the processor allows: CEPH and SHARK, samples, MIDI in.
