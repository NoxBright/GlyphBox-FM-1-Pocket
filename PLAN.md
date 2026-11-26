# GlyphBox — Development Plan (v0.1)

[DESIGN.md](DESIGN.md) says **what** we are building and the rules it must obey.
This document says **in what order**, **how we decide what gets in**, and **how we know a piece is done**.
[BACKLOG.md](BACKLOG.md) holds every good idea that is *not* in the current plan.

---

## 1. The documents and who may change them

| Document | Holds | Changes when |
|---|---|---|
| `DESIGN.md` | Pillars, constraints, decided architecture | Only through a decision record (§4). Rarely. |
| `PLAN.md` | v1 scope, milestones, tasks, exit criteria, process | At a milestone review (§3.4), or through a decision record |
| `BACKLOG.md` | Parked ideas, each with the reason it was parked | Any time. Adding an idea here costs nothing and commits to nothing |
| `docs/decisions/NNNN-title.md` | One decision each: context, options, choice, consequences | Written once, never edited. A reversal is a *new* record that supersedes the old one |
| `docs/MANUAL.md` (from M2) | How to use the tracker | Whenever behaviour the user sees changes |

If code and a document disagree, that is a bug in one of them. Fix it in the same change.

---

## 2. What v1.0 is — and is not

### 2.1 v1.0 in one sentence

> A controller‑driven, 8‑track hybrid tracker in which you can write, mix and export a complete song using samples and built‑in chip‑style instruments, with no keyboard or mouse, without a single audio glitch.

### 2.2 In scope for v1.0 (the complete list)

- 8 tracks; Song → Chain → Phrase → Table; grooves; tempo
- Phrase row `Note | Inst | Vol | FX | CMD`; the v1 command table (frozen at the end of M2)
- Instruments: Sample, Pulse, Wave, Noise, MIDI out
- Per‑track rack: channel strip + 8 slots; v1 effects: filter, drive, bit‑crush, EQ, compressor, chorus, short delay
- 2 send busses (delay, reverb); master EQ + limiter
- Screens: Project, Song, Chain, Phrase, Instrument, Sample, Table, Groove, Rack, Mixer, Settings, File browser
- Selection, copy/paste, undo/redo
- Save/load, autosave, backups
- WAV export: full mix and per‑track stems
- MIDI clock in/out; live mode (queue chains per track)
- Palettes/themes; controller and keyboard mapping
- Windows and macOS builds

### 2.3 Explicitly **not** in v1.0

Each of these is a reasonable idea, so each is written down to stop it sneaking in. They live in `BACKLOG.md`.

- VST/CLAP plugin hosting
- Authentic Game Boy APU mode
- Recording audio input / resampling inside the tracker
- Polyphony within a track (chords are made with arpeggio commands or extra tracks)
- FM or other new synthesis types
- A sample editor beyond trim, loop, slice, reverse, normalise
- Mouse‑driven UI
- Importing .mod/.xm/.it/Renoise songs
- Chasing FX/commands when starting playback mid‑song
- Handheld tuning or mobile builds (the architecture keeps them possible; we just don't do them). Linux builds, the Steam Deck's included, arrived with decision 0066.
- Online features of any kind

---

## 3. Rules against feature creep

1. **Trace or park.** Every task must name the v1 scope line (§2.2) it serves. If it serves none, it goes to `BACKLOG.md`. No exceptions for "small" things.
2. **One milestone at a time.** Work happens only on the current milestone's task list. A task from a later milestone may start early only if the current milestone is blocked on it.
3. **Frozen milestone scope.** A milestone's task list is fixed when it starts. To add a task mid‑milestone, you must remove or defer one of similar size (a *scope swap*) and note it in the milestone's log.
4. **Milestone review.** When a milestone's exit criteria pass: play the demo, write a short retro in §8, re‑read `BACKLOG.md`, and promote at most **three** items into later milestones. Only then does the next milestone start.
5. **Vertical slices.** Every milestone ends with something you can *play*, not just code that compiles. If an exit criterion can't be shown on screen or heard, rewrite it until it can.
6. **Constraints are expensive.** Changing anything in `DESIGN.md` needs a decision record (§4), even if the change feels obvious.
7. **No speculative generality.** Build for the next milestone's needs, not imagined future ones. Fixed‑size pools and plain data are the default; abstraction appears only when the second real use shows up.
8. **Fix before you add.** A known audio glitch, crash or data‑loss bug blocks new feature work until it is fixed (pillar 1).

---

## 4. Decision records

A decision record is needed when a choice changes `DESIGN.md`, changes the file format, adds a dependency, or reverses an earlier decision. Template (`docs/decisions/NNNN-short-title.md`):

```markdown
# NNNN. Title
Date: YYYY-MM-DD · Status: accepted | superseded by NNNN

## Context
What forces the decision. One paragraph.

## Options
1. … — pros / cons
2. … — pros / cons

## Decision
What we chose, in one sentence.

## Consequences
What becomes easier, what becomes harder, what must change (docs, code, file format).
```

**Seed records** (written in M0.1 so the history is complete): 0001 hybrid sound, 0002 C++20 + SDL3, 0003 8 tracks, 0004 Torrent font and the 39×25 layout, 0005 Renoise‑style CMD column, 0006 phrase row with FX column and per‑track rack, 0007 model mirroring with edit ops.

---

## 5. How work is done

### 5.1 Workflow

- **Git from day one.** `main` always builds and passes tests. Each task is a short‑lived branch `mN/short-name`, merged when its Definition of Done is met.
- **Small commits** with messages that say *why*. One task ≈ one merge.
- **CI** builds and runs the tests on Windows (MSVC) and macOS (Clang) for every merge. A red `main` is fixed before anything else.
- **Third‑party code** is pinned to an exact version. Code borrowed from the reference projects keeps its licence header and is listed in `THIRD_PARTY.md`.
- **Licence: MIT.** Every dependency and every piece of borrowed code must be MIT‑compatible: MIT, BSD, zlib, Boost, public domain/CC0 are fine (SDL3 is zlib; LGPT and OpenMPT are BSD‑3; Trackerboy is MIT; Torrent is CC0). **GPL/LGPL code is not allowed**, because it would force the whole project to change licence.

### 5.2 Definition of Done (every task)

A task is done only when **all** of these hold:

1. Builds with no warnings on MSVC and Clang (`/W4`, `-Wall -Wextra`).
2. Has tests at the right level (§5.3), and all tests pass.
3. Adds no allocation, lock or I/O on the audio thread (the debug allocation hook stays silent).
4. Respects the layer rule: `engine/` and `ui/` include no SDL headers.
5. Keeps the file format backwards‑compatible, or bumps the version with a loader for the old one.
6. Updates the docs it affects (DESIGN, MANUAL, command table).
7. Has been *used* with a real controller for at least a few minutes, if the user can see it.

### 5.3 Testing levels

| Level | What | Tool |
|---|---|---|
| Unit | Data model, edit ops, undo, sequencer timing, file round‑trips, DSP maths | doctest |
| Golden audio | Render a fixture song headless; compare against a stored reference WAV | `tracker-render` + compare script |
| Golden screen | Replay a recorded input script; compare the 320×180 framebuffer to a stored PNG | test runner + PNG dump |
| Soak | Play a heavy song for 30 min with live editing; count underruns (must be 0) | manual + counter in debug overlay |
| Benchmark | Engine CPU per block on the stress song; must stay under budget (DESIGN §5.4) | benchmark target |

**Determinism note:** floating‑point results can differ slightly between MSVC and Clang. Golden audio is compared **bit‑exact on the same platform** and **within a tiny tolerance across platforms**, with one reference per platform if needed.

---

## 6. Milestones

Sizes are relative effort: **S** ≈ an evening or two, **M** ≈ a week of evenings, **L** ≈ several weeks. No dates: a milestone ends when its exit criteria pass.

### M0 — Foundation
*Goal: the machine is assembled and every layer talks to the next. No music yet.*

| ID | Task | Size |
|---|---|---|
| M0.1 | Repo setup: `git init`, move the 3 reference projects into `reference/` (ignored by the build), `.gitignore`, `README.md`, seed decision records (incl. 0008 MIT licence), `THIRD_PARTY.md` | S |
| M0.2 | CMake + presets; SDL3 pinned via FetchContent; empty `engine`, `ui`, `platform`, `app` targets with the layer rule enforced | S |
| M0.3 | Window, 320×180 indexed framebuffer, palette, integer scaling with letterbox, fullscreen toggle | M |
| M0.4 | Text renderer from `torrent_6x7.h`; cursor highlight; first hand‑drawn extra glyphs (▶, arrows, block); PNG framebuffer dump | M |
| M0.5 | Virtual pad: gamepad + keyboard mapping, key repeat, chord detection, input record/replay | M |
| M0.6 | Audio device, SPSC queues, test tone, underrun counter, debug overlay (CPU %, buffer, underruns) | M |
| M0.7 | Golden‑screen tests (headless replay of input logs, pixel comparison with reference PNGs, update mode), CI on Windows + macOS (doctest itself landed early, in M0.3, because the Definition of Done needs unit tests) | S |

**Exit criteria**
- A static mock Phrase screen in the full layout (side panels, bezels, decode line) renders correctly at 4×, 6× and fullscreen.
- A real controller moves the cursor; SELECT+D‑pad switches between two placeholder screens.
- START toggles a test tone; **0 underruns in a 10‑minute run**.
- A golden‑screen test passes in CI on both platforms.

### M1 — First playable
*Goal: write and hear a real song with samples, using only the controller.*

| ID | Task | Size |
|---|---|---|
| M1.1 | Data model: POD pools at DESIGN §4 sizes, with `static_assert`s on size and layout | S |
| M1.2 | Edit ops: define, apply, invert; UI→engine queue; engine mirror | M |
| M1.3 | Sequencer: tick clock (24 PPQN), default groove, Song→Chain→Phrase walk, transpose, note on/off, OFF | L |
| M1.4 | Sample instrument v0: WAV load (dr_wav), cubic interpolation, start/end/loop, Volume column | M |
| M1.5 | Voices + release tails (de‑click), channel strip (vol, pan), master bus | M |
| M1.6a | Screen framework (shell, screen map, side panels on live telemetry) + **Phrase screen** with the full editing grammar and phrase preview; built‑in starter kit (5 generated samples, instruments 00–04 in every new project) so the first screen already makes sound — done | M |
| M1.6b | **Song** and **Chain** screens; context navigation (a chain opens its phrases); song playback from the cursor row — done | M |
| M1.6c | **Instrument** screen (sample basics) and **Project** screen (tempo, transpose); save/load land here with M1.7 — done | M |
| M1.7 | File format v1: chunked binary, atomic save, project folder with `samples/`; Save/Load/New on the Project screen (numbered slots until M2.7) — done | M |
| M1.8 | `tracker-render` headless CLI + first golden‑audio test — done | S |

**Exit criteria**
- A 1‑minute, 8‑track sample song made **entirely with a controller**, saved, closed, reopened, and played back identically.
- `tracker-render` output of that song matches its golden WAV.
- Live editing during playback causes no glitches (soak test passes).

### M2 — Expressive
*Goal: the tracker becomes a writing instrument, not just a sequencer.*

| ID | Task | Size |
|---|---|---|
| M2.1 | CMD column + v1 command table (pitch, volume, timing, flow): implement, document, **freeze** — done (ids and meanings fixed; additions allowed until the end of M2) | L |
| M2.2 | Tables (per‑tick, own Vol/Transpose/FX/CMD) + Table screen — done | M |
| M2.3 | Grooves + Groove screen — done | S |
| M2.4 | Selection, copy, paste, clone (LSDJ‑style deep/shallow) — done | M |
| M2.5 | Undo/redo built on edit ops — done (B+L / B+R; exit test: 100 random sequences) | M |
| M2.6 | Decode line for CMD cells; play modes (song / chain / phrase preview) — done | S |
| M2.7 | File browser + sample import — done (projects stay in numbered slots) | M |
| M2.8 | `docs/MANUAL.md` first draft: screens, grammar, command table — done (a test checks its command table) | S |

**Exit criteria**
- A demo song using arpeggios, slides, retriggers, a table and a swing groove.
- 100 random edit+undo sequences in a test leave the song byte‑identical to the start.
- The command table in MANUAL matches the code (checked by a test that reads both).

### M3 — Sound
*Goal: the hybrid sound identity is complete.*

| ID | Task | Size |
|---|---|---|
| M3.1 | Pulse, Wave, Noise instruments (band‑limited) + shared envelope — done (drawn waves with M3.7) | L |
| M3.2 | Rack framework: 8 slots, parameter metadata, smoothing, off‑thread effect swap — done (Drive as the first effect) | M |
| M3.3 | v1 effects: filter, drive, bit‑crush, EQ, compressor, chorus, short delay — done (zipper measured) | L |
| M3.4 | FX column + decode line for FX cells + Rack screen — done | M |
| M3.5 | Send busses (delay, reverb), master EQ + limiter, Mixer screen — done (M3 exit demo pinned as golden audio) | M |
| M3.6 | Better resampler (windowed sinc, adapted from OpenMPT) as a sample‑instrument option — done (aliasing measured) | S |
| M3.7 | Wave and Sample screens (draw/choose waveforms; trim, loop, slice, reverse, normalise) — done (non‑destructive, decision 0032) | M |

**Exit criteria**
- A demo song mixing chip and sample tracks, each with rack effects and sends, automated from the FX column.
- Benchmark: stress song (8 tracks, all 8 slots busy) stays under the CPU budget.
- No zipper noise on a full‑range filter sweep (listening test + measured).

### M4 — Production
*Goal: it fits into a real workflow.*

| ID | Task | Size |
|---|---|---|
| M4.1 | Offline export: full mix + per‑track stems, faster than real time — done (export = live capture, bit for bit; decision 0033) | M |
| M4.2 | MIDI clock in/out (24 PPQN), start/stop/continue — done (followed to 1 sample over 10 simulated minutes; real DAW test open; decision 0034) | M |
| M4.3 | MIDI out instrument — done (notes, program, bend, CC timed with the clock; real synth test open; decision 0035) | S |
| M4.4 | Live mode: per‑track chain queueing (adapted from LGPT) — done (Song screen L/R; changes at chain ends, idle tracks join on phrase starts; decision 0036) | M |
| M4.5 | Autosave + rotating backups; crash‑recovery prompt — done (10 s autosave beside the slots, 5 backups per slot, RECOVER on the Project screen; a forced crash loses only the last interval; decision 0037) | S |
| M4.6 | Settings screen: audio device and buffer, mapping, scale, palette — done (also MIDI ports and autosave; settings.txt; live device restart; decision 0038) | M |

**Exit criteria**
- Export of a demo song is bit‑identical to its real‑time playback capture.
- Tracker stays in sync with a DAW over MIDI clock for 10 minutes, as master and as slave.
- Killing the app mid‑edit loses at most the last autosave interval.

### M5 — v1.0
*Goal: finished, shippable, pleasant.*

**Quality comparison first.** Phases A–D come before M5.1, in order. They follow from the three independent AI reviews of November 2026: Gemini 4 Neon and MiMo‑V2.6‑Flash at `18f27aa`, GPT‑6.2 Sol at `aa3b461`. All three scored ours 8 or higher on every feature once the five bugs fixed in `471a18f` are counted, and nothing passed the comparison's pass rule. The owner put these tasks in the plan directly on 2026‑11‑23. Any task that changes behaviour, the file format or the frozen command table still needs a decision record. A phase ends when every one of its tasks is done or explicitly declined.

**Phase A: check the open findings** (no behaviour changes)

| ID | Task | Size |
|---|---|---|
| M5.A1 | Check each unverified review finding against the code and its tests, and record it as a confirmed bug, by design, or wrong: EQ smoothing stopping up to 7 samples short; no denormal flush in `BusDelay`; the filter recalculating coefficients every sample; busses running while silent; the Table screen not flagging `0G`/`0S` as "NOT IN TABLES"; `0C 00` turning a note‑on into a note‑off; the `ZT` limit against `kMaxTempo`; `0G 00` keeping no slide speed; table slides resetting at step boundaries; Delay unable to reach 100 % wet; no `fsync`/`FlushFileBuffers` before the atomic rename; Windows sleep granularity in the MIDI clock sender — done (results below) | S |
| M5.A2 | Limiter: check whether its caller smooths drive and ceiling before `Limiter::set` (the limiter itself applies them in one step) — done: nothing smooths them (`engine.cpp:610` passes the stored values straight in), so B2 goes ahead | S |

*Phase A results (2026‑11‑23), each checked in the code:*

- **Confirmed defects (for B3):**
  1. **EQ glide ends short.** The coefficients follow a glide every 8 frames, but nothing redesigns them when the glide ends between those frames. They then stay up to 7 frames behind the target until the next change: up to about 3 % of the move, about 0.35 dB on a 12 dB change (`effects.cpp:215`). Affects the rack EQ and the master EQ.
  2. **No denormal protection** except in the reverb's combs and allpasses. Filter, EQ, chorus, delay and bus‑delay states decay into denormal numbers after the sound stops, which can make the CPU spike on x86. Wider than reported: the review named only the bus delay.
  3. **Table screen decode.** `0G` does nothing in a table, but the decode line doesn't say so. `0S` acts only on a tick where a note starts or retriggers. The comment on `tickTable` also leaves `0G` out (`table_screen.cpp:364`, `sequencer.cpp:480`).
  4. **No flush to disk before the atomic rename** (`files.cpp:51–59`). A power cut right after a save could leave an empty project file; the five backups limit the damage.
- **Confirmed, performance only** (not defects; for M5.2 if the budget needs them):
  5. The filter recalculates `exp2` and `tan` every sample, even when nothing moves.
  6. The delay and reverb busses always run, even when silent. Skipping them needs tails that end cleanly (item 2), and export must still equal live playback.
- **By design:**
  7. The Delay's MIX adds the echo on top of the dry signal, as decision 0028 says for the Delay. But 0028's shared rule says every mix is `dry × (1 − mix) + wet × mix`, so the record contradicts itself: correct its wording in B3.
  8. `0C 00`: x = 0 releases the note at tick y, as the manual says, so at tick 0 the note never sounds. It acts as an OFF.
  9. `ZT` takes one byte, 14–FF, as the manual says. The Project screen's tempo reaches 999.
  10. `0G 00` plays an ordinary note. No command remembers an earlier value; this is consistent across the set.
  11. Slides and fades in a table have step scope, like phrase commands: they start on the next tick and stop at the next phrase step. This is surprising in a slow table, so it bears on D1 (table rate).
  12. `ZG` takes effect from the next step, as the manual says. MIDI Continue starts from the top (decision 0034).
- **Wrong:**
  13. Windows sleep granularity: the MIDI sender sleeps with `SDL_DelayPrecise`, which is built to wake at a precise time. The real DAW test (M4 exit criteria) remains the check.
- **For B4, both confirmed:** tapping B while a D‑pad direction is held, between repeat ticks, fires Back on release (`pad_grammar.cpp:59,98`). An envelope's release takes its full time only from full level (`envelope.hpp:34`).

**Phase B: fix the confirmed defects** (before any feature work; each fix gets a test that fails on the old code)

| ID | Task | Size |
|---|---|---|
| M5.B1 | Sinc resampler: blend the two neighbouring cutoff levels, so vibrato, slides and arpeggios on a bright sample no longer switch the filter in one step. A 6‑cent rise can now drop a tone near the cutoff from 1.0 to 0.12. Add a test of pitch changing during a note (found by Sol) — done (largest level change per 1/16 semitone 0.076 → 0.0018; alias test −73 → −64 dB, limit −50; decision 0039) | S |
| M5.B2 | Limiter drive and ceiling glide instead of jumping, if A2 confirms nothing upstream smooths them (Gemini) — done (5 ms glide; a play reset still snaps) | S |
| M5.B3 | Fix the defects A1 confirmed (items 1–4), smallest first, and correct decision 0028's mix rule (item 7) — done: the EQ lands exactly on a glide's end; `Engine::process` flushes denormals to zero (x86 FTZ/DAZ, ARM64 FZ); the Table screen marks `0G` as NOT IN TABLES and `0S` as ON NOTES ONLY; saves are flushed to disk before the rename. Decision records are never edited, so the Delay's MIX is explained in the MANUAL instead. Tests for the first two fail on the old code; the decode line and the disk flush have no automated test. Benchmark unchanged (6.2 %) | S–M |
| M5.B4 | Decide two behaviours and write them in decision records: whether tapping B while a D‑pad direction is held, between repeat ticks, counts as a chord (now it fires Back on release); and whether an envelope's release time is measured from full level (now) or from the sustain level — done: the owner chose both changes. B held with a direction or a shoulder is a chord (decision 0040); RELEASE is the fade's length from the level reached (decision 0041). The chip, rack and mix golden recordings were re‑recorded: peaks unchanged, 0.02–0.07 dB louder from the longer tails | S |

**Phase C: the proposals with the most support**

| ID | Task | Size |
|---|---|---|
| M5.C1 | Instrument table: an instrument names a table (or none) that starts with every note, so the phrase's single CMD slot stays free; `0Z` on the step still overrides it. The only proposal scored 8 (Gemini 8, MiMo 5; from LGPT; was the backlog's M5 idea, decision 0020) — done (byte 37 of every type; `0Z 80`–`FF` on a note skips it; TABLE on the Instrument screen's right column; decision 0042) | M |
| M5.C2 | Live mode: a playing track can change at its next phrase instead of at its chain's end. Pressing START a second time on a queued cell moves the change to the next phrase; a third press cancels. The mode is saved with the project (Gemini 6, Sol 6; from LGPT; decision 0036) — done, except the saved mode: with the choice made per press, a project setting was left out (decision 0043 says why); the owner confirmed on 2026‑11‑23 that press‑twice is enough | S |
| M5.C3 | Undo shows what it undid: the HUD names the edit ("UNDO PASTE", "REDO NOTE") instead of only "UNDO" (Gemini; first step towards D7) — done: a second line names what changed, by place rather than by action (`PHR 05`, `RACK 3`, `PROJ`), since undo steps don't record which action made them | S |

**Phase D: the owner decides, after making music with it.** Each was proposed by one reviewer only. The owner scores each one, as the human vote the pass rule needs, and builds or declines it. *On 2026‑11‑23 the owner chose to build all nine, and picked the export option for D5.*

| ID | Task | Size |
|---|---|---|
| M5.D1 | Table rate: a table property for how fast it steps (default: one row per tick, as now), so modulation can run slower without copying rows (Sol 6; from LGPT; replaces the backlog's "groove‑paced tables") — done: RATE 01–10 on the Table screen's title row, in row 0's spare byte (decision 0044) | S |
| M5.D2 | Command chooser: pick a CMD from a list with a one‑line description of each, reachable with the controller; direct entry stays (Sol 6; from Trackerboy) — done: while A is held on a CMD code (Phrase and Table screens), a list beside the grid and a description on the decode line | M |
| M5.D3 | Rebind keys on the Settings screen ("press the key for A"), ahead of the chord grammar (Sol 6; from LGPT; was the backlog's M5 idea, decision 0038) — done: A on KEYS asks for each button's key; duplicates refused; Escape cancels | S |
| M5.D4 | MIDI out: count held notes per channel and note, so one track's note‑off doesn't cut the same note still held by another track on that channel (Gemini 6; from OpenMPT) — done | S |
| M5.D5 | Export: decide which gap matters, since all three reviewers wanted a different one: a chosen set of stems (Sol 5), 16/24‑bit WAV with dither and a mix‑only option (Gemini 6), or recording a live take while playing (MiMo 6) — done: the owner chose 16/24‑bit WAV with TPDF dither and a mix‑only option, both app settings under EXPORT (decision 0045); stem selection and live takes were not built | S–M |
| M5.D6 | Groove normalise: an editor action that changes a groove's feel while keeping its cycle length, within whole ticks (Sol 5; from OpenMPT) — done: SELECT + A on the Groove screen scales the steps to average 6 ticks | S |
| M5.D7 | Undo history: a read‑only screen listing the grouped edits (Sol 5; from Trackerboy; builds on C3) — done: the History screen, below Song (mini‑map `H`) | M |
| M5.D8 | Envelope sustain loop: optional repeating stages; plain ADSR stays the default (Sol 5; from OpenMPT; needs bytes in the instrument block) — done as RPT: attack and decay cycle while held, byte 38 (decision 0046) | M |
| M5.D9 | MIDI program‑change command, so a MIDI instrument can change program mid‑phrase, with note‑off ordering tested (Sol 5; from LGPT; adds to the frozen command table) — done as `ZP` (`0P` is Renoise's panning), id 14, lasting until the next play (decision 0047) | S |

**Then the rest of M5**

| ID | Task | Size |
|---|---|---|
| M5.1 | Themes/palettes; complete custom glyph set — done: themes AMBER, MOSS and PAPER (light) beside DEFAULT and HIGH CONTRAST; all 74 glyphs of Torrent Glyphs in the UI (codes 0x90‑0xD9, generated by `tools/glyphs_to_header.py`), the play marker, arrows and pause drawn from it, folder/file icons on the File screen, metronome and play/stop on the tempo line, a MIDI mark while syncing. The glyph font is CC0, like the text font (THIRD_PARTY.md) | S |
| M5.2 | Performance and latency pass on both platforms — done on Windows: the filter keeps its coefficients while cutoff and resonance stand still (stress benchmark 6.2 % → 5.9 % of the block, budget 25 %; output bit‑identical). The busses still run when silent: skipping them safely needs proof that their delay lines are empty, and the budget doesn't call for it. Latency: one 256‑frame buffer is 5.3 ms at 48 kHz, plus up to one 60 Hz frame (16.7 ms) from a button to the engine. macOS was built and tested by CI but not measured on hardware; the owner's hands‑on check is part of M5.5 | M |
| M5.3 | MANUAL complete; 3 demo songs shipped with the app — done: KIT GROOVE, CHIP RACK and FULL MIX (the golden‑audio fixtures, so the tests check their sound) in `assets/demos`, opened from the Project screen's DEMO as new unsaved projects; a test keeps the files equal to the fixtures. MANUAL and README brought up to date. The demos are test songs, not composed pieces: the owner may want to replace them with real music | M |
| M5.4 | Packaging: Windows zip/installer, macOS app bundle (signed if possible) — done: CPack zips, `Tracker-<version>-Windows.zip` (with the VC++ runtime DLLs) and `Tracker-<version>-macOS.zip` (`Tracker.app`, not signed: no signing identity), built and checked in CI and kept as artifacts; the Windows zip was unpacked and run here. Renamed on 2026-11-23 (decision 0048): `Glyph-Box-<version>-<system>.zip` with `Glyph-Box.exe` / `Glyph-Box.app`. No installer. GlyphBox, without the hyphen, from 2026-11-26 (decision 0069). The version is 0.1.0 (the owner's choice, 2026-11-24); 0.5.0, ready for beta, from 2026-11-26 (the owner's choice: everything in scope is built, hands‑on testing and the rest of M5 remain) | M |
| M5.6 | Portable folders and the export location (owner's request, 2026‑11‑23) — done: settings, projects, autosave and exports live beside the app (the per-user folder only when the app's folder can't be written); Settings → EXPORT WHERE: APP FOLDER, MUSIC, DOCUMENTS, DESKTOP or CUSTOM (`export.folder`), with the full path shown (decision 0049) | S |
| M5.7 | Typing names with the pad (owner's question, 2026‑11‑24) — done: NAME is a field on the Project and Instrument screens; A opens a letter grid (A types, B deletes, R jumps to OK, B+A cancels), OK is one undo step; the SLOT line shows the name saved in each slot (decision 0050). Keyboard typing not built | S |
| M5.8 | CEPH, a multi-model macro synth instrument (the owner's addition, 2026‑11‑25; outside the v1 scope of §2.2, which had parked new synth types in BACKLOG.md) — done: 8 models in the block's free bytes, file format unchanged; a review found PLUCK out of tune and FOLD, SYNC and FM2 aliasing on high notes, both fixed with tests that measure them (decision 0052). A second report (2026‑11‑25): a track's two voices now swap roles instead of copying one into the other, so no note copies PLUCK's string (`Voice` cannot be copied at all); PLUCK's damping, decay and pluck brightness keep their sound at 96 and 192 kHz; its string holds 8192 frames (C‑1 at 192 kHz); a slide down right after a pluck reads the pluck, not silence | M |
| M5.9 | The owner's requests from using the app (2026‑11‑25) — done: the File screen sits above a Sample instrument instead of above Phrase (decision 0054); the Wave screen is the WAVE instrument's own page, its WAVE row choosing what the instrument plays from the basic shapes and the drawn waves (decision 0055); slices can start anywhere, moved one by one on the Sample screen (decision 0056, a new optional file chunk); TYPE runs MIDI, NONE, SAMPLE, WAVE, CEPH, PULSE, NOISE; the side panels swap sides, their text on one 53 × 25 screen grid (decision 0057); screenshots from SELECT+B+A, Share or F12 open a SAVE / COPY menu (decision 0058); TABLE reads TBL on the Instrument screen; the screen map gains a top row from Song (PROJECT, SETTINGS, HISTORY), MIXER moves below Song, and the mini-map shows the path back (decision 0059); Phrase Functions above Phrase: LENGTH, BEATS, a phrase-wide CMD and TRANSPOSE, and the designer's icon for the app (decision 0060); the Rack moves beside the Mixer, Song's top and bottom rows work as sub-menus that return straight to Song and are remembered, and the sends read DELAY and REVERB (decision 0061); Groove moves below Phrase (decision 0062); BOUNCE on Phrase Functions renders a phrase to a WAV with markers and loads it as a kit sliced at its notes, and importing a WAV with markers slices it (decision 0063); DUCK, a rack effect that ducks its track from another track (decision 0064); START auditions a WAV on the File screen (decision 0065); a Linux build with ALSA MIDI and Linux CI (decision 0066); TREM, GATE, RESO and PHASER in the rack, 0B beat repeat, and the command list running bottom to top (decision 0067); a FONT setting, with District Digital as a local-only second font (decision 0068) | M |
| M5.5 | Bug bash: everything in §2.2 exercised from a clean install, with a controller only — the checklist is `docs/BUG_BASH.md`; the run itself is the owner's, on both platforms | M |

**Exit criteria:** every line of §2.2 works on both platforms from a clean install, with a controller only, and no open bug is tagged *glitch*, *crash* or *data loss*.

---

## 7. Risks

| Risk | Impact | Mitigation |
|---|---|---|
| Controller grammar feels wrong in practice | High: it's the core of the product | Playtest from M0.5 on; keep all bindings in data; adjust before M1 screens multiply |
| Audio latency or underruns on Windows shared mode | High | Underrun counter from M0.6; audio backend behind an interface so WASAPI exclusive/miniaudio can replace it |
| Feature creep | High | §3 rules; BACKLOG; milestone reviews |
| Gamepad mappings differ across devices | Medium | SDL3 Gamepad API + controller DB; mapping in config; test with Xbox, PlayStation and Nintendo‑layout pads |
| Cross‑compiler float differences break golden audio | Medium | Per‑platform references + tolerance (§5.3) |
| Command table keeps growing | Medium | Freeze at end of M2; new commands after that need a decision record |
| Losing momentum on long L tasks | Medium | Split any L task into S/M pieces before starting it |

---

## 8. Milestone log

Write one entry per finished milestone: date, what shipped, scope swaps, what surprised us, items promoted from the backlog.

### M0 — Foundation · 2026-11-19 · **complete: all exit criteria met**

**Exit criteria, with evidence**

| Criterion | Status | Evidence |
|---|---|---|
| Mock Phrase screen in the full layout renders correctly at 4×, 6× and fullscreen | ✅ | Screen captures checked block by block: 0 of 57,600 logical pixels off at 4× windowed and 6× fullscreen (also 5× auto and a letterboxed 1500×820 window in M0.3) |
| A real controller moves the cursor; SELECT+D‑pad switches screens | ✅ | Checked by hand with a physical gamepad (all buttons in the pad diagnostic, cursor, SELECT+D‑pad, START, A/B chords). Keyboard path also driven by real key events (incl. a 5 ms tap) and replayed identically |
| START toggles a test tone; 0 underruns in a 10‑minute run | ✅ | 600.1 s soak on the real device (NVIDIA HDMI, 480‑frame buffer): 60,006 callbacks, 0 xruns, 0 real‑time allocations, CPU max 0.6 %. Tone run: 0 xruns |
| A golden‑screen test passes in CI on both platforms | ✅ | CI run 44450677219: Windows (MSVC) and macOS (Clang), Debug and Release, 10/10 tests each |

**Shipped:** M0.1–M0.7: repo and documents; CMake + pinned SDL3 with a twice‑enforced layer rule; 320×180 indexed framebuffer with whole‑number scaling; Torrent text renderer, widgets and mock Phrase/Song screens; virtual pad, controller grammar and input record/replay; audio engine with lock‑free queues, test tone and real‑time allocation guard; golden‑screen tests and CI. 52 → 63 unit tests, 6 golden screens, 7 app tests.

**Scope swaps and additions**
- doctest moved from M0.7 to M0.3 (Definition of Done needs unit tests from the first task).
- Added, not planned: decision 0009 (screen structure informed by the Dirtywave M8: value bars, colour‑role hierarchy, track monitor, letter mini‑map, Song mock); decision 0010 (`common` layer for the virtual pad). Both were small and served M0 exit criteria; noted here so the swap rule stays honest.

**What surprised us**
- Windows 11 rounds window corners and clipped corner pixels → the window now asks for square corners.
- Sampling the pad once per frame can lose taps shorter than ~16 ms → press events are latched between frames.
- Windows' SendKeys sends arrow keys as numpad keys; real keyboards do not (a test‑tool quirk, not a bug).
- SDL's offscreen video driver needs EGL on macOS → app tests use the dummy driver.
- GitHub blocked the first push because commits carried a private e‑mail → history rewritten to the no‑reply address before anything was published.
- macOS compiled warning‑free with Clang on the first attempt, and golden screens matched Windows pixel for pixel.

**Backlog review:** re‑read BACKLOG.md; nothing promoted. Every item still belongs after v1 or after M3.

**Open items:** none. Worth repeating later with a second pad of the other face layout (Nintendo vs Xbox) when one is at hand.

### M1 — Core loop · 2026-11-20 · **built; 2 of 3 exit criteria need a person to finish them**

All of M1.1–M1.8 is merged and CI is green on both platforms. Two exit criteria can only be met by a person with a controller and speakers. They are listed here honestly, not marked as done.

**Exit criteria, with evidence**

| Criterion | Status | Evidence |
|---|---|---|
| A 1‑minute, 8‑track sample song made **entirely with a controller**, saved, closed, reopened, and played back identically | ⏳ needs the user | **What is built and tested:** every screen and save/load works from the pad. `app_save` replays an input log in the real app (Phrase → Chain → Project, tempo +2, SAVE) and the saved file holds tempo 130. A load restores the song byte for byte, and the engine mirror follows through edit ops (unit tests). Rendering the same song before and after a save/load round trip is bit‑identical (`test_render`). **Not done:** no person has yet made a whole 1‑minute, 8‑track song by hand |
| `tracker-render` output of that song matches its golden WAV | ⏳ mechanism ✅, song pending | `tracker-render` plus the golden‑audio pipeline pass in CI on Windows and macOS (run 44531442908) on a 5‑track fixture song; the Windows result is bit‑exact. Once the user's song exists, its render becomes a second golden |
| Live editing during playback causes no glitches (soak test passes) | ✅ automated / ⏳ real device | 30‑minute scripted soak (input log, `--realtime`) of the Release build on SDL's dummy audio device, which keeps real‑time callback timing but plays nothing. The log loads the 5‑track demo song through the Project screen, plays it from the Song screen, then edits phrase 00 every ~2 s while it plays. Result: 1,847 s, 346,349 callbacks, 2,499 edits, 0 xruns, 0 real‑time allocations, CPU max 4.3 %, clean exit. **Not done:** the same soak on the real device with sound, which was not run unattended overnight |

**Shipped:**
- **M1.1–M1.2:** the POD song model (78,456 bytes) and byte‑patch edit ops that reach the engine mirror without loss.
- **M1.3:** a sample‑accurate sequencer.
- **M1.4–M1.5:** the sample instrument, with voices, tails, channel strip and safety clipper.
- **M1.6a–c:** the screen shell, with the Phrase, Song, Chain, Instrument and Project screens, plus the starter kit.
- **M1.7:** file format v1 and save/load/new in numbered slots.
- **M1.8:** `tracker-render` and golden audio.
- **Test counts:** 63 → 171 unit test cases, 6 → 11 golden screens, 1 golden audio test, 9 app tests.

**Scope swaps and additions**
- Added, not planned:
  - decisions 0011–0018 (each records a design choice M1 needed);
  - Y doubling as START and X as SELECT on gamepads (the user asked for it);
  - the starter kit (decision 0016), so a new project makes sound before sample import (M2.7).
- Moved later: sample file import (WAV loading exists in the engine, but there is no UI to choose a file) and autosave. Both arrive with M2.7. Until then, loading a project that names a non‑kit sample leaves that slot empty, with a warning.

**What surprised us**
- Tests caught real bugs before any listening did:
  - skipping silent tracks dropped the ends of notes that finished mid‑block;
  - a sample voice stayed active after its end;
  - the loop marker was hidden under the start marker;
  - a dangling `string_view` in the instrument cursor text.
- A whole‑song load is about 9,800 edit ops, more than twice the engine queue. The overflow buffer from M1.2 absorbed it with no special case.
- The golden‑audio reference matched on macOS/Clang within tolerance on the first CI run, despite `std::sin` in the starter kit.

**Backlog review:** re‑read BACKLOG.md; nothing promoted.

**Open items (for the user):**
1. Make a 1‑minute song on all 8 tracks with the controller only. Save it, quit, reopen, load it and play it. Report anything awkward.
2. Run a live‑editing soak on the real audio device, with sound, for 30 minutes.
3. Then add that song as a second golden‑audio reference.

### M2 — Expressive · 2026-11-20 · **complete: all exit criteria met by automated evidence; play‑testing by hand still to do**

**Exit criteria, with evidence**

| Criterion | Status | Evidence |
|---|---|---|
| A demo song using arpeggios, slides, retriggers, a table and a swing groove | ✅ (made in code) | `m2DemoSong()` (`tests/audio/demo_song.hpp`) uses `0A`, `0V`, `0D`, `0G`, `0R`, `0Y`, table 00 (`0Z`, rows with volume, transpose and `ZB`) and groove 00 = 08/04 (66 % swing). It is written as a `.trk`, rendered by `tracker-render` and compared with `tests/audio/m2_demo.wav`; bit‑exact on Windows. The reference was checked objectively (rhythmic envelope, no clipping) but **not listened to**, and the song was not made by hand with a controller |
| 100 random edit+undo sequences leave the song byte‑identical | ✅ | `test_undo.cpp`: 100 seeds × 300 shell actions (edits, selections, pastes, clones, screen changes, undo/redo mixed in); undoing everything returns the song byte for byte |
| The command table in MANUAL matches the code (checked by a test that reads both) | ✅ | `test_manual.cpp` parses the table between the `commands:begin/end` markers in `docs/MANUAL.md` and checks every code, name and value kind against `kCommands`, in order; a deliberately broken row makes it fail |

**Shipped:**
- **M2.1:** the CMD column and an 18‑command table, carried out tick by tick in the sequencer (decision 0019).
- **M2.2:** tables and the Table screen (0020).
- **M2.3:** the Groove screen (0021).
- **M2.4:** selection, copy, cut, paste, and deep/shallow clone (0022).
- **M2.5:** grouped undo/redo (0023).
- **M2.6:** play modes: chain loop, SELECT+START for the song, the mode in the panel (0024).
- **M2.7:** the File screen, WAV import, and samples saved with the project (0025).
- **M2.8:** `docs/MANUAL.md`.
- **Test counts:** 171 → 216 unit test cases, 11 → 17 golden screens, 1 → 3 golden‑audio and render pipelines.

**Scope swaps and additions**
- The CMD decode line (listed for M2.6) was built with the command table in M2.1.
- Projects stay in numbered slots; the File screen browses samples only (decision 0025).
- Moved to the backlog:
  - an instrument table started by every note;
  - groove‑paced tables;
  - auditioning a file before import;
  - FLAC;
  - text entry for names;
  - transposing a selection with A+D‑pad.
- Added, not planned:
  - `0Y` chance and `0S` sample start in the command table, because they cost little in the per‑tick design;
  - per‑track grooves through `ZG`.

**What surprised us**
- Undo needed one rule above everything else: sample audio must *follow the slot names*, not be loaded beside them. Once the session derived audio from names each frame, undoing an import "just worked".
- The golden‑screen harness kept the starter project's setup edits in the undo history, so its first golden of undo showed the wrong thing; it now starts with an empty history, like the app.
- A new engine reported note C‑0 on every track until its first audio block (seen with `--no-audio`); fixed.
- Because commands are resolved in the sequencer, songs without commands kept rendering bit‑identically through every change (the M1 golden audio never moved).

**Backlog review:** six items added (above); nothing promoted.

**Open items (for the user):**
1. Play with the M2 features on a controller: commands, a table, a swing groove, selection and clone, undo, and a WAV import. Report anything awkward; the controls are cheap to change now.
2. Listen to `tests/audio/demo.wav` and `tests/audio/m2_demo.wav`.
3. The M1 open items above still stand.

### M3 — Sound · 2026-11-20 · **complete: all exit criteria met (measured and listened to)**

**Exit criteria, with evidence**

| Criterion | Status | Evidence |
|---|---|---|
| A demo song mixing chip and sample tracks, each with rack effects and sends, automated from the FX column | ✅ (made in code) | `mixDemoSong()` (`tests/audio/demo_song.hpp`): five chip tracks and three starter-kit sample tracks, rack effects on every track, both sends fed, a touched master, and FX-column automation of a filter cutoff, a send level and the delay bus feedback. It is written as a `.trk`, rendered by `tracker-render` and compared with `tests/audio/mix_demo.wav` (bit-exact on Windows; 16 LSB tolerance plus an RMS guard across compilers, decision 0030). Listened to by the user on 2026-11-20: all good. Not made by hand with a controller |
| Benchmark: stress song (8 tracks, all 8 slots busy) stays under the CPU budget | ✅ | `tracker_bench` (`tests/bench/bench_main.cpp`, CTest `benchmark`): the mix demo with **all 64 rack slots** busy (chorus and delay twice per rack), every track feeding both sends, master EQ, drive and limiter on, samples on the sinc resampler. It times `Engine::process` per 256-frame block at 48 kHz. A 60 s Release run on the development PC: **mean 6.5 %** of the block (budget 25 %), p99 10.2 %, worst block 23.7 %, no audio-thread allocations. Debug only reports (28.7 % mean). Enforced in optimised builds. Not yet measured on a "mid laptop" or on macOS |
| No zipper noise on a full-range filter sweep (listening test + measured) | ✅ | Measured: `test_effects.cpp` sweeps the cutoff 00 → FF in 16 jumps; the largest second difference is 0.0017 smoothed against 0.0093 stepped. In a whole song, `filterSweepSong()` (`tests/audio/filter_sweep.wav`) holds a saw through a resonant low-pass while the FX column moves the cutoff up and back over 64 steps. At the steps the second difference is no larger than mid-step (median 0.0017 both), so there are no clicks at the changes. **Listened to by the user on 2026-11-20: clean** |

**Shipped:**
- **M3.1:** Pulse, Wave and Noise instruments, band-limited, and an ADSR envelope shared by every type (decision 0026).
- **M3.2:** the rack framework: 8 slots per track, parameter metadata, 5 ms smoothing, effects built off the audio thread (0027).
- **M3.3:** filter, drive, bit-crush, EQ, compressor, chorus and delay (0028).
- **M3.4:** the FX column acting on racks, FX decode, and the Rack screen (0029).
- **M3.5:** delay and reverb sends, master EQ, limiter and volume, and the Mixer screen (0030).
- **M3.6:** a windowed-sinc resampler option for samples (0031).
- **M3.7:** drawn waves with morphing and the Wave screen; reverse, normalise and slices with the Sample screen (0032).
- **Benchmark:** `tracker_bench` and the stress song.
- **Listening fixture:** the filter-sweep golden audio.
- **Counts:** 216 → 272 unit test cases, 17 → 22 golden screens, 3 → 7 golden-audio and render pipelines, 34 CTest tests.

**Scope swaps and additions**
- **Sample editing is non-destructive.** Trim is START/END; reverse, normalise and slices are instrument settings. No audio file is ever rewritten, so everything undoes and shared files stay safe. Destructive editing stays in the backlog (decision 0032).
- **Slices are equal divisions.** Free slice points need more bytes than an instrument has.
- **MORPH runs once,** from the first frame to the last.
- **Added, not planned:**
  - per-instrument choice of resampler (CUBIC stays the default, so old songs are unchanged);
  - track WIDTH on the channel strip;
  - live wave edits heard on held notes;
  - a CPU benchmark that also checks for audio-thread allocations.
- **CI changed in M3.7.** At the user's request, tasks are now verified locally (MSVC Debug and Release) and not pushed to GitHub one by one. The macOS/Clang build runs only when we push.

**What surprised us**
- **Defaults that do exactly nothing kept every earlier recording bit for bit**, through eight engine changes: envelopes at 1.0, effects off, mixer at unity, cubic resampling. The golden audio became a free regression net.
- **Two failures were found only on macOS:** a raw carriage-return byte that Clang rejects, and the mix demo differing by 8 LSB. Each needed one fix. Now that CI runs only on push, such problems will arrive later.
- **A latent bug since M1.4:** replacing a sample could leave a voice reading freed audio. It turned up while designing the wave swap, which has the same hazard, and both are now handled the same way.
- **The benchmark had lots of headroom:** 64 effects, two busses and the master use about a sixteenth of the block.
- **Twice a failing test was the test's own fault:** a vector growing inside a real-time scope, and a half-sample phase in a discrete square. Neither was the engine. The guard rails work, but their messages need reading carefully.

**Backlog review**
- **Kept parked:** more rack effects (v1's list is complete and cheap to run); the instrument table (still wanted, now *M4*).
- **Nothing promoted.**
- **Added:** looping and ping-pong morphs; a held-A pen for drawing waves; free slice points; destructive sample tools (crop, fade) under the advanced sample editor; a local Clang build to stand in for macOS CI.

**Open items (for the user)**
1. ~~Listen to `filter_sweep.wav`, `mix_demo.wav`, `chip_demo.wav` and `rack_demo.wav`~~ — done 2026-11-20: all good.
2. Play with the M3 screens on a controller: chip instruments, Rack, Mixer, Sample and Wave. Draw a wave, morph it, slice a loop.
3. If possible, run `tracker_bench --seconds 60` (Release) on a mid-range laptop. The budget is set for one, and so far it has only been measured on the development PC.
4. The M1 and M2 open items still stand: a song made by hand with the controller, and a soak on the real audio device.

### M4 — Production · 2026-11-21 · **built; 2 of 3 exit criteria met, the MIDI one needs a DAW test by the user**

**Exit criteria, with evidence**

| Criterion | Status | Evidence |
|---|---|---|
| Export of a demo song is bit‑identical to its real‑time playback capture | ✅ | CTest `export_capture_fixture` → `export_capture_app` → `export_capture`: the mix demo is written as a slot, the app plays it in real time on SDL's audio thread (the dummy driver, so it runs on any machine) and captures 1 s from the play start, and the export of the same slot is compared: **48,000 frames, 0 samples differ**. Rerun for this review on 2026‑11‑21 (Release). When M4.1 was written the same comparison also passed on the real audio device. Deterministic play (decision 0033) makes it hold for any device buffer size: unit tests export at several block sizes and compare |
| Tracker stays in sync with a DAW over MIDI clock for 10 minutes, as master and as slave | ⏳ simulated only | Unit tests with simulated masters (decision 0034), rerun for this review in Release: a steady master is followed with **0 samples** of error; with ±1 ms of arrival jitter, **10 minutes** at 133 BPM gives a mean error of 10.9 samples (0.23 ms), worst 46 (1 ms), over 31,817 ticks with no drift; our clock out driving a second engine's clock in for **10 minutes**: all **32,880** ticks within **1 sample** (mean 0.26). A sudden 125 → 150 BPM jump is caught within two beats. **Not done:** a real DAW, in either role, over a real MIDI port (on Windows, loopMIDI connects a DAW on the same PC). That test is the user's |
| Killing the app mid‑edit loses at most the last autosave interval | ✅ | Automated: CTest `autosave_crash` → `autosave_recover` ends the app abruptly (`_Exit`, no clean‑up) less than an interval after an edit, and the next run recovers everything up to the autosave before it (tempo 148 of 158). **Real kill, for this review (2026‑11‑21, Release):** the app replayed edits in real time (tempo 128 → 148 at the start, 158 at 25 s, 168 at 30 s) and was killed with `Stop-Process -Force` at 32 s. The next start offered RECOVER and restored tempo **158**: only the edit made 2 s before the kill was lost, inside the 10 s interval |

**Shipped:**
- **M4.1:** offline export of the mix and per‑track stems (plus the two send returns), faster than real time, in the background; play starts the same way every time, so an export equals live playback (decision 0033).
- **M4.2:** MIDI clock in and out at 24 PPQN through RtMidi, with Start, Stop and a follower that fits the master's tempo and steers onto its phase (0034).
- **M4.3:** the MIDI out instrument: notes, velocity, program, pitch bend, a volume controller and the `0M` CC command, timed with the clock (0035).
- **M4.4:** live mode: per‑track chain queueing on the Song screen, changing at chain ends, idle tracks joining on phrase starts (0036).
- **M4.5:** autosave every 10 s beside the slots, five rotating backups per slot, and a RECOVER prompt on the Project screen (0037).
- **M4.6:** the Settings screen and `settings.txt`: audio device and buffer, MIDI ports, pad layout, key bindings, scale, fullscreen, palette, autosave; changes apply while the app runs (0038).
- **Also:** the designer's glyph font restructured into named groups (Torrent Glyphs 1.1), ready for M5.1.
- **Counts:** 272 → 313 unit test cases, 22 → 26 golden screens, 34 → 43 CTest tests. Benchmark (60 s, Release): **mean 6.1 %** of the block (was 6.5 %), p99 8.7 %, worst 20.7 %, no audio‑thread allocations.

**Scope swaps and additions**
- **The Settings screen took over everything earlier tasks had left on the command line:** MIDI ports, clock out and offset (M4.2, M4.3) and the autosave interval (M4.5). Command‑line options now override the settings for one run and are never saved.
- **Key bindings live in the settings file;** rebinding on screen ("press the key for A") went to the backlog.
- **A high‑contrast palette** was added so the palette setting has a real choice; themes stay in M5.1.
- **Live mode is not saved** with the project, and exports always play song mode.
- **MIDI Continue starts from the top:** the sequencer cannot resume mid‑song yet.
- **Added, not planned:** a crash test that really kills the app; a `--capture` option that records live output to compare with exports; `--recover` and `--crash-at-frame` for tests; app tests now use projects and settings folders in the build tree, never the user's own.

**What surprised us**
- **Live playback and export were not identical at first,** for two reasons: play did not clear effect memory, and the device's buffer size changed when commands took effect. Rendering in whole 256‑frame sub‑blocks and resetting everything on play fixed both, at the cost of up to 5.3 ms more latency for commands.
- **The MIDI follower needed a real fit, not smoothing:** an averaged tempo lagged and overshot; a least‑squares line through the last 24 clocks followed tempo changes within a beat. An integral term made it worse and was taken out.
- **This PC lost its audio device during M4,** so the real‑device capture is from M4.1 and the later checks used SDL's dummy driver, which keeps real‑time callback timing but plays nothing. That was enough for everything except listening.
- **Committing with `git add -A` picked up a file the user had just added** (the glyph font). Nothing was lost, and it led to the glyph review, but commits now check the file list first.

**Backlog review**
- **Promoted:** none.
- **Moved to M5:** text entry for names (was "M4, with Settings"); the instrument table (tagged M4 since the M3 review, not built); on‑screen key rebinding and a backup browser added for M5.
- **Added, parked post‑v1:** resuming mid‑song on MIDI Continue (Song Position Pointer); "change now / at the next phrase" options for live mode; MIDI file export.

**Open items (for the user)**
1. **MIDI clock with a DAW, 10 minutes each way** (the open exit criterion). Install loopMIDI, choose its port as MIDI OUT on the Settings screen and set the DAW to follow; then choose it as MIDI IN with the DAW sending clock.
2. **A MIDI instrument on a real synth or the Windows GS synth:** notes, program, bend and `0M`.
3. **Settings with real devices:** switch sound cards and buffers, try the face layouts with your pads, and the window scales on your display.
4. **Play with live mode on the controller:** queue chains and rows while the song runs.
5. Earlier items still stand: open the exported stems in a DAW, a song made by hand with the controller, a soak on the real audio device, and a laptop benchmark.

---

## 9. Questions settled before M0

1. ~~Project name~~ — **Glyph-Box** (decision 0048, 2026-11-23): `Glyph-Box.exe`, `Glyph-Box.app`, `glyph-box-render`, `Glyph-Box-<version>-<system>.zip`. The working name Tracker stays in the repo, the code and the `.trk` extension.
   Renamed **GlyphBox** without the hyphen (decision 0069, 2026-11-26): `GlyphBox.exe`, `GlyphBox.app`, `glyphbox-render`, `GlyphBox-<version>-<system>.zip`.
2. ~~Project licence~~ — **decided: MIT** (see §5.1 for what it means for dependencies).
3. ~~Git hosting~~ — **decided: private GitHub repository**, with CI on GitHub Actions (Windows + macOS runners). Created in M0.1.
