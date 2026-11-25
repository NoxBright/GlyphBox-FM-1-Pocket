# 0066 — Linux and Steam Deck build

- **Status:** accepted (2026-11-25)
- **Amends:** PLAN.md's non-goals (Linux builds); BACKLOG (Platforms)

## Context

Glyph-Box's 320×180, gamepad-first screen suits the Steam Deck and Linux handhelds, and the architecture
was kept portable: everything that touches the OS goes through SDL3 except MIDI, which goes through
RtMidi. The owner asked to wire ALSA in and add Linux to CI.

## Decision

- **MIDI:** RtMidi is built with its ALSA sequencer backend on Linux (`__LINUX_ALSA__`, linked to
  ALSA::ALSA and Threads). Configure needs the ALSA headers (Debian/Ubuntu `libasound2-dev`).
- **SDL3** builds on Linux as it is; it picks up the audio (ALSA, PulseAudio, PipeWire), video (X11,
  Wayland, EGL) and gamepad (udev) back ends whose headers it finds. The README lists the packages.
- **CI:** an `ubuntu-latest` job alongside Windows and macOS: the same Ninja Multi-Config preset, built with
  Clang (as macOS is, so the warnings agree), Debug and Release, every test (the app tests run on SDL's
  dummy drivers, as they already did elsewhere), and a package check.
- **Packaging:** `Glyph-Box-<version>-Linux.zip` with the `Glyph-Box` executable (x86-64, which the Steam
  Deck runs), `glyph-box-render`, the demos and the documents. The data folder, when the app's own folder
  can't be written, is `~/.local/share/NoxBright/Glyph-Box` (SDL's preference path).

## Consequences

- Not yet proven: the Linux job runs on the next push, and no one has run the build on a Linux desktop or
  a Steam Deck yet. The first CI run may surface Linux-only compile errors (libstdc++ includes things
  differently from libc++ and MSVC's library) to fix then.
- Golden audio: the Linux job uses the same tolerances as macOS; a reference that differs beyond them would
  show up there first.
- Steam Deck specifics (Game Mode, the Steam Input layout, a Flatpak) are left for when it has been run.
