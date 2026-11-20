# 0034. MIDI clock in and out
Date: 2026-11-20 · Status: accepted

## Context
M4.2 asks for MIDI clock in and out at 24 PPQN, with start, stop and continue. The M4 exit criterion: the tracker stays in sync with a DAW over MIDI clock for 10 minutes, as master and as slave.

The engine already counts time in 24 ticks per beat (decision 0013), so clock out is a matter of when to send, and clock in a matter of how to follow.

Three things had to be settled:
- SDL3 has no MIDI, so the app needs a way to reach MIDI ports.
- The engine renders ahead of what is heard (device buffer plus up to one sub-block), while MIDI happens in wall-clock time.
- An incoming clock arrives *when the master's beat is heard*, after the audio for that moment was already rendered. A follower must predict, not react.

## Options
- **MIDI ports:** RtMidi (one small C++ file; WinMM on Windows, CoreMIDI on macOS; MIT-style licence), libremidi (larger, newer), or our own WinMM and CoreMIDI code. The macOS half of our own code could not be built or tested on the development PC. The user chose RtMidi.
- **Sending clock:** from the audio callback after each block (simple, but all ticks of a block go out in a burst: up to 10 ms of jitter), or from a thread that sends each tick when its frame is heard.
- **Following:** react to each incoming clock (always late by the output latency), or run our own ticks at a predicted tempo and steer them onto the master's (a phase-locked loop).

## Decision
- **RtMidi 6.0.0**, fetched pinned by SHA-256. Only `RtMidi.cpp` is built (`tracker_rtmidi`): WinMM on Windows, CoreMIDI on macOS, a dummy elsewhere. It is linked PRIVATE into `tracker_platform`, behind `platform/midi.hpp` (port names, `MidiOut`, `MidiIn`; no RtMidi types). The layer check forbids RtMidi anywhere else.
- **One frame count for everything.** The engine numbers its output frames from creation (`framesOut`). Each audio callback publishes "this callback starts at frame *a*, now" (`AudioClock`, a seqlock). A frame is heard about one device buffer after its callback, plus `--midi-offset`.
- **Clock out.** While the *song* plays and clock out is on, the engine queues `Start` before its first tick, a `Tick` at each tick's frame, and `Stop` (on Stop, on a new play, or at the end of a play-once pass). Previews of phrases, chains and tables send nothing. A sender thread (`app/midi_sync.*`) turns each event's frame into wall time and sends FA, F8 or FC when it is due, sleeping precisely in between (wakes at least every 1 ms). With nobody taking the events, the engine drops them rather than blocking.
- **Clock in.** Each FA, FB, F8 or FC that arrives is stamped with the frame being heard at that moment and queued to the engine. With clock follow on:
  - **Start (and Continue)** plays the song from row 00, holding back its first tick to the frame where the master's first clock is due: one master tick after its Start, per the MIDI spec.
  - **Tempo** is the slope of a line fitted through the master's last 24 clocks (least squares). This averages out arrival jitter and follows a tempo change within about a beat. A gap of more than 4 ticks starts the fit afresh.
  - **Phase:** after each tick, the newest tick both have played is compared. Our next ticks are made shorter or longer by a quarter of the gap (at most ±10 % of a tick), through a new fractional tick length in the tick clock (`setLength256`).
  - **Stop** stops.
  - The song's tempo and `ZT` are ignored while following. The externally heard BPM is shown.
- **Continue = Start (from the top).** The sequencer cannot resume mid-song yet. Song Position Pointer (F2) is not read.
- **Settings.** For now ports are chosen on the command line: `--list-midi`, `--midi-out PORT`, `--midi-in PORT` (a number or part of a name) and `--midi-offset MS`. The Project screen shows SYNC: INTERNAL, CLOCK OUT, or CLOCK IN with the heard tempo. The Settings screen (M4.6) will choose ports in the app.

## Consequences
- **Measured with simulated masters (unit tests, 48 kHz, followed audio 512 frames behind the clock):**
  - A steady master is followed with **0 samples** of error.
  - With ±1 ms of arrival jitter the error averages **0.23 ms** (11 samples), worst 1 ms.
  - Over **10 minutes** at 133 BPM with that jitter: no drift, every master tick has one of ours, mean 0.23 ms, worst 1 ms.
  - A sudden jump from 125 to 150 BPM puts our ticks up to 15 ms behind for a moment; they are back within 1 ms two beats later.
  - Our own clock out driving another engine's clock in for **10 minutes**: all 32,880 ticks line up within **1 sample**, with no allocation on the follower's audio thread.
  - In Debug builds the long runs last one minute (rendering is about 20x slower). Optimised builds run the full ten minutes.
- **Not measured:**
  - Real MIDI timing, the sender thread's sleep precision, and a real DAW in either role need the user's setup. On Windows a loopback driver (for example loopMIDI) connects the tracker to a DAW on the same PC.
  - The CoreMIDI build has not been compiled: the macOS CI build runs only when we push.
- **What a DAW sees:**
  - Clock only runs while the song plays, so a DAW following us sees its tempo only from our Start.
  - Following a master that already plays (Continue) starts our song from the top.
- **Dependency:** RtMidi prints its own warnings (for example "no MIDI input devices") to stderr when ports are listed or opened.
