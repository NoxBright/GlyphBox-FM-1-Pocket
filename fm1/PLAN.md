# GlyphBox Pocket for the M-VAVE FM-1: port plan

Decided with the owner (2026-12-02):

- **Pocket edition.** A deliberately small GlyphBox written in C for the FM-1. It is not a recompile of the
  desktop engine: the FM-1's compiler is JieLi's Clang 4.0.1 (2017, pi32v2), which cannot build C++20.
  Desktop GlyphBox is unchanged.
- **GlyphBox's code is MIT; the FM-1 firmware is GPL-3.0-only.** (Changed by the owner, 2026-12-02: before, no GPL.)
  GlyphBox's own files, desktop and Pocket, stay MIT. For compatibility with the other FM-1 firmwares, the FM-1 build
  may use GPL-3.0-only code from Felucca, DUB-1, SLOOP, Skiff, x0x or fm1-dock: such a file keeps its own licence
  and header, lives under `fm1/` only (never in the desktop app), and is listed in THIRD_PARTY.md. The firmware as
  a whole is therefore distributed under GPL-3.0-only, with its source (fm1.toml `licence`). MPL-2.0 (fm1-base,
  felucca-bsp) and MIT combine with it. Two limits follow: no JieLi binary libraries (`ble = true` or `wifi = true` on
  JieLi's stacks) without a GPL section 7 permission from every holder of the GPL code, and still no code from
  M-VAVE's FM1 Open APP sources (their own licence).
- **On fm1-base (MPL-2.0).** The platform under the app (screen, panel, LEDs, audio, MIDI, storage, USB, the update
  path and its installer) is fm1-base on felucca-bsp, both MPL-2.0 file by file: an app on it may use any licence, so
  GlyphBox's own files stay MIT and fm1-base's stay MPL-2.0 in their own repository. Chosen over our own board layer
  because the FM-1 is updated by the running firmware and has no recovery button: fm1-base's update path is in use
  on real units, while ours could only have been proven on the owner's FM-1 (README: build, try, install).

## The hardware (facts, from public sources)

| | |
|---|---|
| SoC | JieLi AC791N, pi32v2, two cores, up to 240 MHz, hardware float |
| Flash | 1 MiB, executed in place at `0x02000000`; code, saves and samples share it |
| RAM | about 430 KiB in all: a 96 KiB data region, a 272 KiB pool for big buffers, 64 KiB for hot code |
| Screen | 240×240 colour |
| Controls | 27 note keys, 14 buttons with LEDs, 7 encoders, MASTER volume |
| Audio | 44.1 kHz stereo, 24-bit, to speaker and headphones (one line) |
| I/O | USB-C, MIDI in (TRS), BLE |
| Recovery | no button and no test pads: the running firmware's USB update path, or a USB-key dongle |

HARDWARE.md has the details and where each comes from.

## What is used, and under what licence

| Source | Licence | Use |
|---|---|---|
| fm1-base (Charles Vestal and others), with felucca-bsp | MPL-2.0 | The platform, fetched by `setup.sh` at a pinned commit; its build tools make the package and its own update loader. |
| JieLi AC79 SDK: `uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin` | Apache-2.0 | In every package (fm1-base's build takes them, hash-checked). |
| JieLi Clang 4.0.1 toolchain | vendor | The compiler. |
| GlyphBox's Torrent font | CC0 | The app's text. |
| fm1-emu (Joakim Eriksson) | MIT | The test bench: packages run in it unchanged. |
| AC79 SDK headers, FM1 Open's V15 image (Apache-2.0), AL-255/FM-1-RE (WTFPL) | as named | Research for HARDWARE.md only. |
| Felucca, DUB-1, SLOOP, Skiff, x0x, fm1-dock | GPL-3.0-only | May be used in the FM-1 firmware, file by file, each listed in THIRD_PARTY.md. None yet. |
| FM1 Open APP (M-VAVE) | its own | Not used. |

## Milestones

**P0: the board.** *Done 2026-12-02, then retired.* Our own MIT board layer (startup, screen, matrix, audio,
timers, flash) ran in fm1-emu (commit 2ce1897). It taught the hardware (HARDWARE.md); fm1-base replaces it.

**P0b: the way back.** *Done 2026-12-02 in fm1-emu.* GlyphBox as an fm1-base app (`app/`): `sh fm1/build.sh` makes
`glyphbox.fwsc` (identity `FM-1_6400`) with fm1-base's update loader. In fm1-emu: the screen in Torrent (also with
the LCD timed as on the device), keys, buttons, encoders and their LEDs, a tone on the lowest note key (C4 measured
at 262.5 Hz); on USB it enumerates as "GlyphBox FM-1" and answers the updater's handshake. Not tried: the whole
install over USB (on Windows the emulator's USB device is not a MIDI port), and anything on a real FM-1.

**P1: the Pocket core, in C.** *Done 2026-12-02.* `core/` (MIT, C11, no heap, no doubles): the song as the
desktop's, with less of it (64 song rows of a chain per track, 64 chains of 16 phrase + transpose steps, 128 phrases
of 16 note / instrument / volume steps, 32 instruments); the sequencer, the desktop's rules for these (each track's
song walk and block loop, chain transpose, the instrument and volume columns, OFF, the exact tick clock); PULSE, WAVE
(the desktop's band-limited tables, built at boot) and all seven NOISE modes, with the envelope and CRUSH; the engine
(a sounding note and a fading tail a track, events at their exact frame). Checked by `tests/fm1/test_pocket.cpp`
(ctest `fm1_pocket`) against the desktop engine itself: identical events from both sequencers for random songs in
song, chain and phrase play and at stop; every voice type's difference from the desktop's under 0.1 % of its energy
(under 0.01 % for PULSE, WAVE, WHITE, PINK and BROWN); the
same output in any block size. On the FM-1 (fm1-emu) the app plays a demo song with it from PLAY, 8.6 % of the CPU
in the audio interrupt. Not yet: tables, grooves, commands, phrase length, MIDI.

**P2: the screens, 240×240.** *Done 2026-12-02.* `ui/` (MIT, C11): SONG, CHAIN, PHRASE, INSTRUMENT and PROJECT in
GlyphBox's default colours and conventions, Torrent at 2x (20 characters a line, 16 lines of 14 px under a 16 px
header). The controls (pk_ui.h has the map, and PROJECT shows it): SELECT knob rows, ALGO knob columns, PRESET knob a
step, K1 a big step; SEL into (an empty cell or step makes a new chain or phrase), HOME back out, GLO PROJECT; PLAY
plays what is on screen or stops; REC clears, EDIT writes OFF; ARP copies the row, SEQ pastes it; OCT- / OCT+ the
keyboard; the note keys write notes on PHRASE (and the instrument on an empty step) or play them elsewhere. The FM-1
app draws every line each frame and sends only the lines whose pixels changed. Checked by
`tests/fm1/test_pocket_ui.cpp`: what the controls do to the song, and seven golden images (`tests/golden/fm1/`); and in
fm1-emu, a phrase entered, a note written with a key, the phrase played, back out to SONG. Not yet: naming
instruments, selections, undo, the beat-row highlight settings.

**P2b: the owner's redesign (2026-12-02).** Simpler to use on the FM-1. Stage 1 *done*: three tabs (SONG, PHRASE,
INSTRUMENT) on the SELECT knob; the PRESET knob moves up and down, ALGO across; K1-K4 by screen (PHRASE: note, volume,
command, value; INSTRUMENT: the field, or on the envelope attack, decay, sustain, release); the waveform and a solid
envelope on INSTRUMENT; SEL opens what is under the cursor; HOME is SONG; pages on their buttons: GLO PROJECT (name,
tempo, transpose, theme, slot, save, load, new song), ARP HELP, SEQ MIXER (volume, pan, mute per track, master,
meters), ENV (the envelope full size), EDIT (clone, clear, transpose, copy, paste the phrase), FX and LFO (stage 2);
SAVE a quick save. Song cells hold phrases (no chains: each plays as a desktop chain of that phrase would). The
desktop's core commands: 0A 0U 0D 0G 0V 0I 0O 0T 0C 0Q 0R 0X 0Y, with its codes and meanings, checked event for event
against the desktop's sequencer (pitch, level, legato, retrigger) and a sounding note's pitch and gain against its
voice. The five desktop themes. 15 golden images. Stage 2 *done*: FX, each track's filter (the desktop rack's
FILTER: LOW, HIGH, BAND, cutoff, resonance) and drive (its DRIVE: amount and tone, the mix full, the output C0) before
the strip, and a post-fader send to one delay (the desktop's send A: time, feedback, tone, return; at most 500 ms, the
line 16-bit in the RAM pool), ALGO choosing the track; LFO, each instrument's (the desktop's VoiceSettings LFO: pitch,
volume, pan, and for a pulse its duty; sine, triangle, square, saw, random; 0.05-30 Hz, or SYNC to a note value),
with a picture of it. Each checked against the desktop's own code (Filter, Drive, BusDelay, ChipVoice with
VoiceSettings); 18 golden images. On the FM-1 (fm1-emu, 9 s, the demo playing from 1.5 s): 15.5 % of the CPU in the audio interrupt with no FX (stage 1: 14.4 %; the delay skips itself while silent), 33 % with filter, drive and send on all eight tracks; the RAM pool 321 of 344 KB. Stage 3: SAVE, save and load (P3).

**P3: keeping songs.** Saving *done 2026-12-02* (P2b's stage 3): SAVE a quick save to the song's slot, PROJECT's
SLOT (each slot's song named beside it), SAVE and LOAD; the FM-1 opens the song saved last. A song is 13 698 bytes in a
format of its own (`core/pk_file.h`: versioned, little-endian, an instrument's and the mix's lengths in its head, so a
later version may add fields; values out of range read as empty or defaults). Four slots in the flash's data area,
0x97000..0xB6FFF, each two 16 KiB copies with a head (CRC-32 of head and data): a save goes to the older copy, its
head written last after the data is read back, so a save cut short leaves the song before; a damaged copy is passed
over for the other. Tested on the desktop with a flash that programs as NOR does, a save cut at every point. In
fm1-emu: saved, the tempo changed, loaded back. Not yet: import of a desktop project's chip parts (its chains
flattened into song rows).

**Fixes from a code review (2026-12-02).** The screens reach the engine through a queue (`core/pk_queue.h`: one
writer, one reader, whole requests published by an index; a full queue holds STOP and a key's release, merged, and
sends them before anything newer, dropping and counting the rest) instead of one mailbox a second request could
overwrite. Panic, New Song and LOAD empty the delay in constant time (what the line held reads as silence until
written again); STOP still lets the echoes ring. The sounding key's release is found among every key let go in a
poll. PLAY on a song row with no phrase stays stopped. Each has a desktop test; in fm1-emu: two keys let go together
end the note, PLAY on an empty row leaves the transport off.

**FX in detail, and the pixel grid (2026-12-02, the owner's design).** On FX, SELECT chooses the track, PRESET the
field, K1 changes it; ALGO right opens the field's effect on a screen of its own (ALGO left back): FILTER (mode,
cutoff, resonance; its response curve), DRIVE (amount, tone, mix, output; its curve against the straight line), DELAY
(time, feedback, tone, return; its echoes over two seconds), on K1-K4, a step a click, in real units. The drive's mix
and output are settings now (the song's mix 86 bytes; songs saved with 70 read them at their defaults). Everything
below the header is on the large font's 2 px grid: frames, curves, the cursor's margin, the play mark, the meters.

**HELP by screen, and the manual (2026-12-02).** HELP is in parts, one a screen (SONG, PHRASE, the commands,
INSTRUMENT, ENV, LFO, FX, MIXER, EDIT, PROJECT, the buttons); ARP opens it at the part about the screen it was pressed
on, and ARP again goes back to that screen as it was. The manual for users: [MANUAL.md](MANUAL.md).

**Review fixes and the song walk (2026-12-02).** A release build (`--release X.Y`) has its install link and
screenshot (`fm1/docs/screen.png`). A save while playing no longer drops out: fm1-base's sliced erase
(`FM1B_ERASE_SLICED`), checked in fm1-emu on both flash parts. The screens edit the song with the audio interrupt kept
out (`plat_lock` around `pk_ui_input`), so each edit is seen whole. LOAD and NEW SONG move the request queue's
generation on, so a play or note sent for the old song is dropped, and nothing of the same poll plays on the new one.
SELECT resolves its tab before opening the song cursor's phrase. PLAY plays what the tab under a page or HELP plays.
K1 or K2 below `00` empties a song cell. The song walk is now the owner's: every track moves down a row at a time
together, an empty cell a rest, the block of used rows looping; the desktop comparison gives the desktop an empty
phrase in those cells. It found a real bug: the arpeggio's tick was a byte and slipped a note every 256 ticks.

**Installing and updating, checked (2026-12-02).** On the owner's FM-1: installed over SLOOP with fm1-base's web
installer, and it runs. M-UPGRADE 3.11 refused GlyphBox's package ("Invalid OTA firmware"): it takes an identity of
`FM-1_` and one to three digits, and fm1-base's releases are longer. GlyphBox's identity is now `FM-1_639`, in the
package and in the firmware's answer (`build_identity.py` sets it; fm1-base unchanged), for M-UPGRADE as well as
fm1-base's installers. The safety pass: songs only in 0x97000..0xB6FFF (the update stages its loader at 0xE0000,
outside every app window; a package is a fixed 616,816 bytes; the app 118 KB of 581 KB); the watchdog fed on every
pass and every erase; 40 s of random input in fm1-emu without a fault; the saved song read in app_boot, after the
power-on checks (REC: update mode), and HOME at power-on skips it; safe mode, the chip's update mode and m-bootloader
are fm1-base's, under any app.

**The instrument's EDIT page (2026-12-02, the owner's design).** One page from EDIT on INSTRUMENT (EDIT again: back),
four rows of four values on K1-K4: FLT (the desktop's voice filter: mode, cutoff, resonance; and key tracking), MOD
(ENV 2 or LFO 2, SEL switching, both kept), MOD> (two routes: PITCH, CUTOFF, VOLUME, PAN, TIMBRE, LFO 1's RATE, a
signed amount), PITCH (the desktop's pitch envelope, glide by default, pan), with the filter's response and the
modulator's shape. LFO 1 gains the desktop's CUTOFF target. Checked against the desktop's ChipVoice with its
VoiceSettings (the filter's three modes, pan, LFO 1 on the cutoff sample for sample; the pitch envelope window by
window: single precision and double drift apart in phase under a sweep); the routes and glide by their own tests.
An instrument is 46 bytes in a song now; songs saved before read with the defaults.

**P4: on the device.** The owner installs it; nothing is flashed to hardware without them.

Later, if the processor allows: CEPH and SHARK, samples, MIDI in, Bluetooth.
