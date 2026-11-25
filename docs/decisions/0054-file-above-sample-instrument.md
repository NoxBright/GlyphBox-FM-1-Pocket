# 0054 — The File screen sits above a Sample instrument

- **Status:** accepted (2026-11-25)
- **Changes:** where the File screen is reached (decision 0025 put it above Phrase)

## Context

The File screen imports a WAV into an instrument's sample slot. It sat above Phrase and loaded into the
instrument under the Phrase cursor. The owner, using the app: when you are on a Sample instrument and want
to load a sample into it, you had to go left to Phrase and then up; it should be one step up from the
instrument itself, and only where loading a sample makes sense.

## Decision

- **SELECT+Up from the Instrument screen opens the File screen when the instrument is a Sample**, loading
  into that instrument. Other types (NONE, PULSE, WAVE, NOISE, MIDI, CEPH) have nothing above them; A on
  TYPE `NONE` makes a Sample instrument in one press.
- **SELECT+Down from the File screen goes back to the Instrument screen**, on the instrument L/R left it on.
- **Nothing is above Phrase.** The mini-map shows `F` above `I` only for a Sample instrument (and while on
  the File screen), as it shows `S` or `W` below.
- L/R on the File screen still choose another instrument to load into; importing into a non-Sample one
  works as before (it becomes a Sample, decision 0025 and the batch fix of 2026-11-25).

## Consequences

- Every Phrase-column golden screen lost the `F` above `P`, and every Sample-instrument screen gained one
  above `I`; the `file_browse` recording reaches the screen through the instrument.
- A tester used to SELECT+Up on Phrase finds nothing there; the manual's screen map shows the new place.
