# 0058 — Screenshots: SELECT+B+A, Share or F12, then SAVE or COPY

- **Status:** accepted (2026-11-25)
- **Changes:** F12 saving a screenshot straight away (M4)

## Context

F12 saved a 4× PNG into `screenshots/`. The owner liked it and wanted the controller's Share button to take
one, then ask whether to save it or copy it to the clipboard. Their pad turned out to present itself to
Windows as a wired Xbox 360 controller (USB 045E:028E): that protocol has no Share button, so no driver can
report it (SDL's GameInput driver would, for a genuine Series pad, but needs GameInput 1.1, which this PC
lacks). Asked for a pad combination as well, the owner chose SELECT + B + A.

## Decision

- **Three ways in:** the chord SELECT + B + A (SELECT held, B and A pressed together or B then A); a
  gamepad's Share / Capture button, SDL's MISC1, whenever the pad sends it; and F12.
- **The chord replaces Cut only while SELECT is held.** B + A and A + B without SELECT still cut. Pressing B
  first starts a selection (SELECT + B); the shot drops it again, so the picture shows the screen as it was.
  Pressing A first pastes (SELECT + A), as before, so the manual says B first.
- **Capture, then ask:** the app copies the frame just shown, then the shell opens a small menu on the
  centre grid, SCREENSHOT with SAVE and COPY. While it is open it takes every action: Up/Down choose, A picks,
  B closes it with no shot. Nothing reaches the screen underneath, and a screenshot never edits the song.
- **SAVE** writes the captured frame at 4× as before (`screenshot-NNN.png`); LAST shows `SAVED` and `#NNN`.
- **COPY** puts it on the clipboard at 4× as a 24-bit BMP, which SDL hands to Windows as a DIB, the image
  format every Windows program pastes (a PNG clipboard format is read by fewer). LAST shows `COPIED`.
- The ui layer still does no I/O: it encodes (`encodeBmp` beside `encodePng`) and the shell reports the choice;
  the app writes the file or calls the platform's `Window::copyImageToClipboard`.

## Consequences

- A golden (`screenshot_menu`) shows the menu over a phrase, with no selection left behind; the golden
  harness opens the menu on request as the app does.
- Tests: the chord and its orders, Cut unchanged without SELECT; the shell's request, the dropped selection,
  the menu's choices and cancel, nothing passing through to the screen; the BMP's header and pixels.
- Not testable here: whether a given pad sends Share. The owner's does not; the chord covers it.
