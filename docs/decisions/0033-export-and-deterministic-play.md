# 0033. Export, and play that starts the same way every time
Date: 2026-11-20 · Status: accepted

## Context
M4.1 asks for an offline export: the full mix plus per-track stems, faster than real time. The M4 exit criterion asks that an export be **bit-identical** to a capture of real-time playback.

Building it raised four open questions:
- where a song "ends", when every track loops its block for ever;
- what a stem is, when sends and a non-linear master (limiter) sit between the tracks and the output;
- how to hold minutes of audio for ten files;
- what the identity criterion demands of the live engine.

On the last point, two things broke identity:
1. **Play did not clear effect memories.** Reverb and delay tails, chorus LFO phases and limiter gain carried over from whatever played before, and voices from a preview could still ring.
2. **Device buffer sizes changed the result.** The engine split its 256-frame sub-blocks at device-buffer boundaries. Some per-call decisions then happened at different moments: a strip noticing an FX change, a silent track snapping its gains, send glides re-aiming. DESIGN §5.4 claimed buffer-size independence, but its test used a song without those cases. The new identity test found the gap at 0.11 s into the M3 demo.

## Options
- **Song end:** a fixed length (the user types it), the first time any track loops, or the moment the *longest* track finishes its first pass.
- **Stems:** each track soloed through the whole chain (8 extra renders; summed they do not give the mix, because the limiter and reverb are non-linear); or taps of the master's input (one render).
- **Storage:** render into memory and write at the end (a 5-minute song with stems is over a gigabyte), or stream to files block by block.
- **Buffer-size independence:** patch every per-call decision to fire only on sub-block boundaries (fragile: every future feature must remember it), or always render whole sub-blocks and hand the device what it asks for from the last one (at most 255 frames, 5.3 ms at 48 kHz, of extra command latency).

## Decision
- **Play once.** A new command, `PlaySongOnce`, plays the song from a row until every track that started has finished its block once. At the tick where the last one would loop, every note is released and the sequencer stops. Tracks with shorter blocks loop meanwhile, as in normal play. The engine reports the exact end frame.
- **The tail** keeps rendering until mix and stems stay below -100 dB for 0.25 s, at most 20 s. A song is capped at an hour.
- **Stems** are taps of the master's input:
  - each of the 8 tracks after its channel strip (volume, pan, width; before its sends);
  - the send A and send B returns.
  - Summed, the stems are exactly the master's input. With a neutral master the mix is exactly their sum, and a test checks this bit for bit. The master's EQ, limiter and volume are only in `mix.wav`.
  - Stems that stay silent are not kept.
- **Files.** Export writes 32-bit float WAVs: `mix.wav`, `track-1.wav` … `track-8.wav`, `send-a.wav` and `send-b.wav`.
  - Each streams to `NAME.part`, gets its final header, and is renamed when complete. An earlier export's files in the folder are removed first.
  - The engine side (`exportSong`, an `ExportSink` interface) does no file access; `app/export_files.*` writes the files.
- **Where it runs:**
  - **Project screen → EXPORT.** It runs on a worker thread from copies of the song and its samples, so editing continues. The screen shows `EXPORTING m:ss`; A again stops it. Files go to `<projects>/exports/slot-NN/` (or `exports/new/` for an unsaved project), and the app waits for a running export before it quits.
  - **`tracker-render PROJECT.trk --export DIR [--mix-only]`** exports the same way.
- **Every play starts the same way.** Play (song, chain, phrase or table) silences every voice; resets the strip, send, return and master glides; clears every rack effect and the busses, master EQ and limiter (`Effect::reset`); and recomputes the master EQ bypass. Delay lines clear only the length the sample rate needs, so the reset stays cheap.
- **Whole sub-blocks, always.** `Engine::process` renders whole 256-frame sub-blocks and hands out frames from the last one, keeping the rest for the next call.
  - Every sub-block sees the same commands, edits and events whatever the buffer size, and a play always begins on a sub-block boundary.
  - Commands and edits act from the next sub-block rendered: at most 255 frames (5.3 ms) after the frames already rendered.
  - `Engine::playStartedAt()` tells a capture which frame of a device buffer the play began on.
- **Capture.** `tracker --capture FILE SECONDS` records the live output from the first play start (a pre-allocated buffer; the callback only copies). `tracker --open-slot N` loads a slot at start.

## Consequences
- **Measured identity:**
  - A unit test plays the M3 demo live, after previews, another play, a stop and odd block sizes, with 480-frame device buffers. It equals the export bit for bit up to the song's end.
  - Another test renders 1 s with buffers of 37, 441, 480, 1000 and 4096 frames, and all equal the 256-frame render.
  - The CTest pipeline `export_capture_*` runs the real app: it opens the demo from a slot, plays it through the audio device while capturing, and exports it from the Project screen. The 48,000 captured frames equal the start of `mix.wav` exactly.
- **No regressions:** every golden-audio reference stayed bit-exact through all of this.
- **Speed:** the M3 demo (1.71 s of song, 6.93 s with its tail, 11 files) exports at about 46x real time in Release. The benchmark is unchanged (6.3 % mean).
- **Costs:**
  - Up to 5.3 ms more latency for commands. A tone-fade test now allows one sub-block before the fade.
  - Pressing play cuts a delay or reverb tail still ringing from before.
- **Not done:**
  - Exports are 32-bit float only (no 16/24-bit with dither yet) and always start from row 00 on the Project screen.
  - Progress is shown as time written, not a percentage: the song's length is only known when it ends.
  - The capture criterion runs on whatever audio device the machine has. CI's dummy driver should behave the same, but this has not been run there yet.
