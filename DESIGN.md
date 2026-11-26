# GlyphBox — Design & Architecture Constraints (v0.1)

Name: **GlyphBox** (decisions 0048 and 0069; the working name was Tracker, which the repo, the code namespaces and the `.trk` files keep).
Goal: an LSDJ‑inspired music tracker for desktop, played with a game controller, built as a serious music‑production toy.

This document fixes the **constraints** — the rules later code must obey. Anything marked **OPEN** still needs your call. Anything marked **DEFAULT** is my recommendation and can be overridden cheaply now, expensively later.

---

## 1. Product pillars (the tie‑breakers)

When two goals conflict, the higher pillar wins.

1. **Never glitch the audio.** A dropout or a click caused by editing is a bug, always.
2. **Controller‑complete.** Every feature works with D‑pad + A/B + Select/Start (+ L/R). Keyboard and mouse are optional extras, never required.
3. **Fast, not discoverable.** Like LSDJ: dense hex screens, muscle‑memory chords, no menus deeper than one level.
4. **Deterministic.** The same project renders bit‑identical audio every time. This is what makes testing, export and undo trustworthy.
5. **Small, fixed, hex‑indexed data.** Pools of 256 things addressed `00–FF`, not unbounded lists.

---

## 2. Display

### 2.1 Framebuffer

| Constraint | Value |
|---|---|
| Logical resolution | **320 × 180** (16:9) |
| Pixel format | 8‑bit palette index; palette resolved at present time |
| Scaling | Integer only, nearest neighbour, letterboxed (bars use palette index 0). 4× = 1280×720, 6× = 1080p, 8× = 1440p, 12× = 4K. The window opens at the largest scale that fits the display; resizing keeps the largest whole‑number scale that fits. On Windows 11 the window asks for square corners so corner pixels are not clipped |
| Frame rate | Fixed 60 Hz UI, full redraw every frame (320×180 is ~57 KB — redraw is free). Vsync on to avoid tearing; the loop paces itself to 60 Hz even on faster displays |
| Rendering | **CPU‑drawn** into the framebuffer, uploaded as one streaming texture. No GPU UI. |

CPU rendering is deliberate: it makes the UI trivially portable and lets tests compare screenshots byte‑for‑byte.

### 2.2 Font and character grid — DECIDED: Torrent

| Property | Value |
|---|---|
| Font | **Torrent**, **CC0**, designed specifically for this project. Source: `assets/fonts/Torrent.ttf` |
| Cell | **6 × 7 px**. One glyph = one cell, monospaced |
| Glyph body | Most characters are 5 × 5, in rows 1–5 and columns 0–4. Column 5 is spacing; rows 0 and 6 are used only by tall marks (`( ) [ ] { } / \ | $ ;`) |
| Character set | ASCII 0x20–0x7E. **Uppercase only**: the text renderer maps a–z to A–Z, so all UI text is caps (the font's own `q` matches `9`, so it must never appear) |
| Hex readability | Built for hex. `0` is slashed so it never reads as `O`. `B` carries a deliberate one‑pixel notch on its right edge that separates it from `8`. The full‑width `-` makes `C-4` and `---` read as clean, continuous lines |

Rules:
- **No TTF at runtime.** `tools/ttf_to_glyphs.py` rasterises the font into `assets/fonts/torrent_6x7.h` (a 1‑bit table, MSB = left pixel), which the UI compiles in. `assets/fonts/torrent_preview.txt` shows every glyph for checking. Re‑run the tool if the font changes; never edit the header by hand.
- **Extra glyphs** the tracker needs go in code points 0x80–0xFF of our own table (`ui/src/font.cpp`), drawn in the same 5×5 style. Present since M0.4: ▶ play, → ← ↑ ↓ arrows, ■ block, full cell, · dot, ‖ pause. These are first drafts, open to redesign by the font's author; a test checks that every glyph keeps column 5 clear.
- **Cursor highlight** is a 7 × 7 box starting 1 px left of the cell, so the inverted glyph has a 1 px margin on every side. It uses the previous cell's spacing column.
- No proportional text anywhere in the centre panel.

### 2.3 Layout — DECIDED: 4:3 centre panel

The 6 × 7 cell changes the arithmetic from the earlier 8 × 8 plan. The closest 4:3 fit within 180 px of height:

| | Pixels | Cells | Ratio |
|---|---|---|---|
| **Centre panel (CHOSEN)** | **234 × 175** at x = 43, y = 2 | **39 × 25** | 1.337 (4:3 is 1.333) |
| Side panels | 43 × 175 each | 7 cells + 1 px | — |
| Bezels | 2 px top, 3 px bottom | — | — |

What fits: phrase row 22 of 39 columns, 8‑track song row 26 of 39. 25 rows = title + column header + 16 steps + decode line, with 6 rows to spare for screen‑specific info.

```
 0     43                                277    320
 ┌─────┬──────────────────────────────────┬─────┐  0
 │     │          top bezel (2px)         │     │
 │LEFT ├──────────────────────────────────┤RIGHT│  2
 │43px │                                  │43px │
 │scope│      CENTRE PANEL 234×175        │ pad │
 │meter│         39 × 25 cells            │last │
 │ trk │    (the only place you edit)     │     │
 │ cpu │                                  │ map │
 │     ├──────────────────────────────────┤     │ 177
 │     │        bottom bezel (3px)        │     │
 └─────┴──────────────────────────────────┴─────┘ 180
```

**The screen grid** (decision 0057): the centre panel's 6 × 7 cells continue into both side panels: 53 columns from x = 1 (1 px spare at each edge) by 25 rows from y = 2. The left panel is columns 0–6, the centre 7–45, the right panel 46–52 (`layout::gridX`, `gridY`). In an image editor: 53 columns of 6 px with 1 px left and right margins, 25 rows of 7 px with a 2 px top and 3 px bottom margin.

**Side panel contents** (decisions 0009, 0057), by grid row

| Left panel | Right panel |
|---|---|
| 0–3: oscilloscope of the master output; 4: stereo output meter (low / mid / peak colours) | 0–3: pad diagnostic, the buttons held |
| 6: tempo and play state | 5–6: LAST and the last action; 7: what an undo or redo changed |
| 8–15: **track note monitor**: `1 C-4` … `8 ---`, what every track is playing, current track in Title colour | |
| 17–20: audio diagnostics (CPU, BUF, XRN, ALC) | |
| 23: MIDI clock mark; 24: play mode (SONG, LIVE, CHAIN, PHRASE, TABLE) | 22–24: mini‑map (§3.3) |

**Rules for the side panels**
- The centre panel is **self‑sufficient**: nothing needed to edit lives only in a side panel. Side panels are a HUD and may be hidden.
- Side-panel text sits on the screen grid; only free pixel graphics (scopes, meters, LFO shapes) leave it. The centre panel stays on the cell grid.
- Layout values (cell size, panel origin and size) are constants in one header, so a later font or layout change is a one‑line edit.

### 2.4 Visual language (decision 0009)

**Colour roles.** Views draw with roles (`ui/include/tracker/ui/palette.hpp`), never RGB, so a theme is just a palette. Text follows a strict brightness hierarchy so the eye lands on data first:

| Role | Used for |
|---|---|
| **Empty** | empty cells `---`, `--`: nearly invisible |
| **Label** | labels, column headers, row numbers |
| **Text** | ordinary text, every 4th row number |
| **Value** | values the user entered: the brightest text |
| **Name** | named values (`OFF`, `TRI`, `SAMPLE`) |
| **Title** | screen titles, current track, current mini‑map letter |
| Cursor / CursorText | the cursor block and the glyphs inside it |
| **Selection** | copy/paste block, drawn behind its cells |
| Accent / Accent2 | FX address half / FX value half |
| Play | play markers |
| Meter / MeterMid / MeterPeak | level meters by range |
| Scope | oscilloscope trace and value bars |

**Value bars.** On parameter screens every `00`–`FF` value is drawn as hex followed by a horizontal bar (3 px tall, level with the middle of the glyphs) whose length is proportional to the value: `CUT 5E ▬▬▬`. A value too small for one pixel shows a 1‑px tick, so zero is still visible. Widgets: `drawParam` / `drawValueBar` in `ui/widgets.hpp`.

**Play markers.** Every track plays independently, so the Song screen shows a ▶ in front of *each* track's current chain, not one marker per row. The Phrase and Chain screens show one ▶ in the marker column after the step number.

**Spacing.** A blank row separates the title from the column labels, and parameter screens group settings into blocks separated by blank rows. Dense, never crammed.

---

## 3. Input

### 3.1 The virtual pad

Everything reads a single **virtual pad**, never a device directly:

`UP DOWN LEFT RIGHT  A  B  SELECT  START  L  R`

Physical sources (gamepad via SDL3 Gamepad API, keyboard, later MIDI controller) are mapped onto it; the type lives in `common/` (`tracker/common/pad.hpp`) as a 10‑bit `PadBits` set, because `platform` produces it and `ui` consumes it. Every connected gamepad and the keyboard are read together and ORed.

| Pad | Gamepad | Keyboard (default, by physical key position) |
|---|---|---|
| D‑pad | D‑pad, left stick (with hysteresis) | Arrow keys |
| A / B | Face buttons, see below | X / Z |
| SELECT / START | Back (View) / Start (Menu), **and also the face buttons labelled X / Y** | Left or Right Shift / Return or Space |
| L / R | Shoulder buttons | A / S |

- **Face layout** is a mapping option, not code: `ByLabel` (default: whichever button the pad's own label says is A), `Xbox` (south = A), `Nintendo` (east = A). The same rule finds **Y** (START) and **X** (SELECT): on Xbox‑style pads Y is on top and X on the left, on Nintendo‑style pads the other way round.
- **Two ways to SELECT and START:** the face buttons X and Y are right under the thumb that presses A and B, while Back/Start are often small and far away. Both work everywhere; nothing is lost on a pad without one pair.
- Keyboard bindings are SDL scancode names, i.e. positions, so AZERTY and other layouts get the same physical arrangement. They live in the settings file (`key.a = X`, several per button), M4.6.
- **No lost taps:** the held state is sampled once per frame, and key/button *press events* between two frames are latched and added to the next sample, so a tap shorter than a frame still reaches the grammar.

### 3.2 Grammar (LSDJ‑derived)

| Chord | Meaning |
|---|---|
| D‑pad | Move cursor |
| A | Insert / confirm (tap); A+D‑pad = change value (L/R ±1, U/D ±big step) |
| B | Back / cancel; B+A = cut/delete; B+D‑pad = page jump |
| SELECT + D‑pad | Move between screens (the screen map) |
| SELECT + B | Start selection (again: everything); the D‑pad stretches it; then B = copy, B+A = cut |
| SELECT + A | Paste the copied block at the cursor row |
| SELECT + L / R | Clone shallow / deep (Song: a chain, deep also its phrases; Chain: a phrase) |
| B + L / R | Undo / redo (one user action per step; a held A + D‑pad run is one step) |
| START | Play / stop what this screen shows: song from the cursor row, loop this chain, preview this phrase, audition instrument/table |
| SELECT + START | Play the whole song, from any screen |
| SELECT + B + A | Screenshot, then SAVE or COPY (decision 0058); also a pad's Share button and F12 |
| L / R | Reserved modifiers (DEFAULT: L = previous item in pool, R = next item in pool). Must never be *required* for a core action, so an SNES/GB‑style pad still works fully |

Exact rules (implemented in `ui/input/pad_grammar.*`, one test per rule):

- **Modifier priority** for the D‑pad: SELECT > A > B > none. So SELECT+A+Right is screen navigation, A+B+Down is a value change.
- **Repeat** for Move, ValueChange, PageJump and L/R: on the press, then after **15 frames** (250 ms), then every **3 frames** (50 ms). Screen navigation never repeats.
- **A** sends Confirm on press (not while SELECT or B is held). **B** sends Back on *release*, and only if it was not part of a chord (B+A, B+D‑pad, SELECT+B) since it was pressed. **B+A and A+B** both mean Cut, except with SELECT held: then they are the screenshot chord (decision 0058).
- **SELECT alone** does nothing; **START** sends PlayStop on press.

Constraints:
- Key repeat, chord detection and hold timers live in the input layer, not in views.
- Input is sampled once per UI frame; views receive *actions* (`Move(Down)`, `Cut`, `NavScreen(Right)`), not raw buttons.
- All timing is counted in **frames**, never in seconds, so a recorded session replays identically.

**Input logs.** `--record FILE` saves the virtual pad frame by frame (a short text file storing only changes); `--replay FILE` drives the app from such a log instead of devices and runs as fast as possible. Golden‑screen tests (M0.7) are built on this. Format: `ui/input/input_log.hpp`.

### 3.3 Screen map

Screens are arranged on a 2D grid; SELECT+D‑pad moves between neighbours.

**The map** (decisions 0059, 0061): the main row; a top row (PROJECT, SETTINGS, HISTORY) and a bottom row (MIXER, RACK) that hang off Song like sub‑menus; and one screen above or below some main screens. Along Song's rows SELECT+Left/Right; out of them toward Song (SELECT+Down from the top row, SELECT+Up from the bottom) straight back to Song from any of their screens. Song's SELECT+Up and SELECT+Down return to the screen of each row you left (PROJECT and MIXER at first); the Rack opens on the track under the Mixer's cursor. Every other screen off the main row goes back to the screen it hangs from.

```
 PROJECT → SETTINGS → HISTORY          FILE (Sample)
                     FUNCTIONS
   SONG  →  CHAIN  →  PHRASE  →  INSTRUMENT  →  TABLE
  MIXER  →  RACK      GROOVE      SAMPLE / WAVE
```

**Mini‑map** (bottom of the right panel, 5 × 3 cells): on the main row, `SCPIT` with the current letter in Title colour and, above and below it, the screens SELECT+Up / SELECT+Down open (on Song: the top‑row and bottom‑row screens it returns to, each in its own cell; on a Sample instrument: `F` above, `S` below). Off the main row: the main‑row letter it came from in Text grey, the current one in Value white, the rest of its row in Label grey, and everything out of reach in Empty. RACK sits under Chain and GROOVE under Phrase (decision 0062); HISTORY shares FUNCTIONS' cell above Phrase; the map shows only one path, so never both.

**Screen framework — as built (M1.6a).** `ui/shell/`: the **AppShell** owns the screens, moves along the map with SELECT+Left/Right, turns START into play/stop (START while playing stops; while stopped, the current screen decides what to play), and draws the frame (`drawFrame`: bezels and both side panels). Screens implement one small interface (`handle` an action, `draw` the centre panel, `play`). They see the world only through a **ScreenContext**: the `Document` (every change is an edit op), a **Transport** (play/stop requests; the app maps them to engine commands, tests record them) and a **Telemetry** snapshot taken once per frame (per‑track play position, phrase and sounding note; audio levels and diagnostics). The UI never reads audio‑thread state directly.

**Phrase screen — as built (M1.6a).** Fields: note, instrument, volume, FX address, FX value, CMD id, CMD value (the 4‑character FX and CMD columns are edited as two 2‑digit halves).
- **A** on an empty field inserts the last value used in that column (a new note also gets the last instrument if it has none); on a filled field it does nothing, ready for A+D‑pad.
- **A+Left/Right** ±1 (note: a semitone); **A+Up/Down** ±16 (note: an octave). Below C‑0 is `OFF`; up from `OFF` is C‑0. FX addresses stop at `8F`.
- **B+A** clears the field; on the note it clears the note and its instrument.
- **B+Up/Down** jumps 4 steps; **B+Left/Right** goes to the first/last field. **L/R** previous/next phrase.
- **START** previews the phrase on track 1 (the sequencer's phrase‑preview mode: one track, looping one phrase, no chain transpose).
- Rows 20–22 show the step's instrument (its own, or the nearest set above it); the decode line explains the field under the cursor. The FX column is stored and decoded but the engine acts on it from M3.4.

**Song and Chain screens — as built (M1.6b).**
- **Song:** 256 rows × 8 tracks of chain ids, 16 rows visible, scrolling with the cursor; one ▶ per track at its own row. A inserts the last chain used; A+Left/Right ±1, A+Up/Down ±16 (`00`–`FE`); B+A clears; B+Up/Down jumps 16 rows, B+Left/Right to the first/last track. **START plays the song from the cursor row.** The decode line gives the chain's phrase count, and warns `SILENT` for a chain with none.
- **Chain:** 16 steps of phrase + transpose (`S▶PH TSP`). A inserts the last phrase used; A+Left/Right ±1, A+Up/Down: phrase ±16, transpose ±12 (an octave). Transpose is signed, shown as hex (`0C` = +12, `FF` = −1) and as semitones on the decode line. B+A clears the step. L/R previous/next chain. **START loops this chain on its track** (M2.6); SELECT+START plays the song from the row the chain was opened from.
- **Context navigation:** SELECT+Right **follows the cursor**: a song cell opens its chain, keeping its track and row; a chain step opens its phrase, and that phrase's preview then plays on the chain's track (and its FX decode reads that track's rack). From an empty cell the next screen keeps what it showed. SELECT+Left goes back without changing anything.

**Instrument and Project screens — as built (M1.6c).**
- **Instrument:** TYPE, NAME, SAMPLE slot, VOLUME, ROOT, FINE, START, END, LOOP, LOOP ST, with value bars and a **waveform of the sample** marking start (green), end (red) and loop start (amber, dotted so it stays visible where it meets the start). Up/Down chooses a setting; A+Left/Right ±1 (sample points: 1/256 of the length), A+Up/Down ±16 (root: an octave; points: 1/16). A on `TYPE NONE` makes a Sample instrument; switching back and forth keeps its settings (only NONE and SAMPLE for now). B+A resets a setting to its default. L/R previous/next instrument. **START auditions the instrument at its root note** on its track (engine `PreviewNote`, held until stopped). NAME is a field: A opens the letter grid, B+A clears it (decision 0050); an import still names an empty instrument after its file. SELECT+Right from the Phrase screen opens the instrument of the cursor's step.
- **Project** (SELECT+Up from Song, SELECT+Down back; the first of the top row, decision 0059): TEMPO 20–999 BPM (±1 / ±10), TRANSPOSE in semitones for every track (±1 / ±12); B+A resets. The decode line gives the step length at the current tempo. NAME: A opens the letter grid, B+A clears it (decision 0050). SLOT 00–99, with the name saved in that slot beside it, and SAVE / LOAD / NEW (A); an action that would lose work (SAVE over another project, LOAD or NEW with unsaved changes) asks for a second press, and `UNSAVED` shows in the title row (M1.7, decision 0018).
- **START everywhere** now stops when anything is sounding (playback *or* a ringing preview), and otherwise asks the current screen what to play. Stop releases every voice, previews included.
- **Play modes — as built (M2.6, decision 0024):** SONG, CHAIN, PHRASE, TABLE. The engine publishes the mode and each track's chain; the right panel shows the mode word while playing; the Song screen marks rows only in SONG mode.

- **Phrase Functions** (SELECT+Up from Phrase, decision 0060): LENGTH, BEATS, a phrase CMD, TRANSPOSE, and **BOUNCE** (decision 0063): the phrase played once on its track by the offline engine (`bouncePhrase`, the engine's `PlayPhraseOnce`), its tail until silent, written as a 32-bit float WAV with a `cue ` marker at each step's note to `bounces/` beside `exports/`, then imported into the first free instrument and sample slot as a Sample instrument sliced at the markers. The importer reads cue points (`SampleData::cues`), so any WAV with markers arrives sliced.
- **Groove** (SELECT+Down from Phrase, SELECT+Up back, decision 0062; the mini‑map lights `G`): the 16 step lengths of a groove in ticks, 1–32, with a bar per step (one pixel per tick). 00 ends the groove, which loops and restarts with each phrase. A on 00 inserts the last length; A±1 / ±4; B+A sets 00; L/R change groove. The panel shows swing (2‑step grooves) and the phrase length in ticks and ms (M2.3, decision 0021).

**Selection, copy, paste, clone — as built (M2.4, decision 0022).** On Song, Chain, Phrase and Table screens a selection is rows × column groups (Phrase: note, instrument, volume, FX, CMD; Song: tracks), drawn in the Selection colour. A paste starts at the cursor row and keeps its columns (Song: starts at the cursor track); each screen has its own clipboard. Clone uses the first chain/phrase that nothing references and that is empty; if none is left, nothing changes and the decode line says so.

- **File** (SELECT+Up from a Sample instrument, SELECT+Down back to it; the mini‑map lights `F` above `I`; decision 0054, it was above Phrase): browses sub‑folders and WAV files (A opens a folder or `../`, imports a WAV; B goes up; L/R change the target instrument). An import goes into that instrument's sample slot; an empty instrument takes the slot with its own number, becomes a Sample instrument and is named after the file. Opens at the home folder or `--samples DIR` (M2.7, decision 0025).

- **Rack** (SELECT+Right from the Mixer, for the track under its cursor; SELECT+Left back, SELECT+Up to Song; mini‑map `R`, decision 0061) — **as built (M3.4, decision 0029):** strip + slots 1–8 on the left; the selected slot's parameters on the right with stored hex, meaning (from the metadata) and ▶ live value when the FX column changed it. On a slot: A adds the last effect, A+Left/Right changes type (defaults, one undo step), B+A empties. On a parameter: A±1/±16, B+A default. L/R track; START plays the song (it previewed the phrase it came from until decision 0061). FX cells decode as `S1 FILTER CUTOFF 8.4KHZ` on Phrase and Table screens.

**Starter kit (M1.6a, decision 0016).** Every new project gets five sounds generated in code (`engine/sample/starter_kit.*`): KICK, SNARE, HAT, BASS (loops, root C‑3) and LEAD (loops, root C‑4) in sample slots 00–04, with Sample instruments 00–04 playing them. The looping tones are whole numbers of waveform cycles long, so their loops are seamless. Slots are named `KIT:<NAME>`; save/load (M1.7) regenerates them from the name instead of storing audio.

**Sample and Wave screens — as built (M3.7, decision 0032; decision 0055).** SELECT+Down from Instrument opens the page of a Sample or a WAVE instrument; other types have nothing below. The mini‑map shows `S` or `W` under `I`.
- **Sample:** a waveform zooming 1x–256x around the point being edited (region, loop start and slice lines marked; a bar shows where the view sits), with START, END, LOOP, LOOP ST, REVERSE, NORMALISE, SLICES (0 or 2–64 slices; the root plays slice 0, each semitone up the next) and ZOOM; with SLICES on, SLICE and SL ST move one slice's start (decision 0056: a slice-start table per instrument, 0 = even). A+Left/Right moves a point one pixel at the current zoom. Nothing writes the sample file: every setting is an undoable instrument byte. L/R instrument.
- **Wave:** the WAVE instrument's page. WAVE is what it plays, one list of the 8 basic shapes and DRAWN 0–F (writing the instrument); the first edit of a basic shape copies it into a free drawn wave and switches the instrument to it (one undo step). Drawn waves stay shared by every instrument on the same number. FRAME, FRAMES (1–16); TOOL (A applies a built‑in shape, FLAT, NOISE, INVERT, MIRROR, SMOOTH, DOUBLE or COPY PREV to the frame) and TWEEN (A blends the frames between first and last); a 64‑point graph (A±1/±16, B+A zero) and a strip of the frames. L/R frame. Edits reach held notes at once.

**RACK screen:** shows the rack of the track the cursor was on. Top: the channel strip (slot 0) and slots 1–8 with their effect type. Selecting a slot opens its 16 parameters by name with stored values; live values (as changed by FX columns during playback) are shown beside them. L/R steps to the previous/next track's rack.

---

## 4. Musical data model

Fixed‑capacity pools, hex‑indexed, plain data (no pointers, no heap inside the song). Implemented in `engine/include/tracker/engine/model/` (M1.1); sizes and layout are pinned by `static_assert`s, and the whole `Song` is **112,596 bytes** (111,576 before the phrase settings of decision 0060; 95,192 before the slice starts of decision 0056; 78,552 before the drawn waves of M3.7; 78,456 before the mixer of M3.5), trivially copyable and comparable with `==`.

| Entity | Count | Ids | Shape (bytes) |
|---|---|---|---|
| Tracks | **8** | 1–8 | Monophonic, one instrument voice each |
| Song | 256 rows × 8 tracks | rows `00`–`FF` | Each cell = chain id or `FF` (empty) |
| Chain | **255** | `00`–`FE` | 16 steps × (phrase id, transpose) = 32 |
| Phrase | **255** | `00`–`FE` | 16 steps × 8 bytes = 128 |
| Instrument | 128 | `00`–`7F` | type + name + 48 parameter bytes = 64 (§6) |
| Table | 128 | `00`–`7F` | 16 steps × 8 bytes, runs per tick = 128 |
| Rack | 8 (one per track) | — | channel strip + 8 effect slots, 32 bytes each = 288 (§5.4) |
| Groove | 32 | `00`–`1F` | 16 tick counts; `0` ends the groove; all‑zero = unused (plays 6) |
| Sample slots | 128 | `00`–`7F` | file name in the project's `samples/` folder (64 chars) |
| Mixer | 1 | — | send A, send B, master: 3 × 32 = 96 (decision 0030) |
| Drawn waves | 16 | `0`–`F` | frame count + 15 reserved + 16 frames × 64 signed points = 1,040 (decision 0032) |

**Byte encodings** (decision 0011):
- **`FF` = empty** for every id‑like byte: song cells, chain steps, the Instrument column and the FX address. That is why chains and phrases are `00`–`FE`.
- **Notes:** `00`–`77` = C‑0 … B‑9, `FE` = `OFF`, `FF` = `---`.
- **Volume** keeps the full `00`–`FF` range; a per‑step flags byte marks whether it is set (`--` when not).
- **FX address:** high nibble = slot (`0` channel strip, `1`–`8` effects), low nibble = parameter. **CMD:** id `00` = none.
- **Phrase step**, 8 bytes: note, instrument, volume, flags, FX address, FX value, CMD id, CMD value.

### 4.1 Phrase row — DECIDED

Four kinds of column, each with one job: **what plays** (note, instrument), **how loud** (volume), **how it's processed** (FX → the track's rack), **how it moves** (CMD → pitch/time behaviour).

```
S▶NOT IN VL FX   CMD
0 C-4 01 60 125E 0A37       ← 21 of 39 cells
1 --- -- -- 0280 ----
2▶E-4 01 40 ---- 0U04       ← ▶ = this step is playing
```

- **Step number:** one hex digit `0`–`F` (a phrase has 16 steps), followed directly by the play marker column (decision 0009).
- **Screen rows:** 0 title · 1 blank · 2 column labels · 3–18 steps · 19 blank · 20–22 context (instrument, key parameters with value bars) · 23 blank · 24 decode line.

| Column | Chars | Stored as | Meaning |
|---|---|---|---|
| Note | 3 | u8 | `C-4`, `OFF`, `---` (empty) |
| Instrument | 2 | u8 | `00`–`7F`, blank = keep current |
| Volume | 2 | u8 | `00`–`FF`, blank = no change |
| FX | 4 | u8 address + u8 value | Sets one parameter in this track's rack (§4.2) |
| CMD | 4 | u8 id + u8 value | Renoise‑style command (§4.3) |

The 18 spare cells leave room for a second CMD column later if needed, or a mini view of a neighbouring track.

### 4.2 FX column — slot · parameter · value

`125E` = **slot 1, parameter 2, value 5E**.

| Digit | Meaning | Range |
|---|---|---|
| 1st | Rack slot | `0` = channel strip (volume, pan, delay send, reverb send, width…), `1`–`8` = effect slots |
| 2nd | Parameter of that slot | `0`–`F` |
| 3rd–4th | Value | `00`–`FF`, mapped by the effect onto its own range (Hz, dB, ms…) |

So `0280` = channel strip, parameter 2 (the delay send, labelled DELAY), value 80. The two halves are drawn in different palette colours instead of with a space, so the address/value split reads at a glance without costing a cell.

**Revealing the parameters (keeps the phrase screen dense):**
- The phrase screen shows only the raw 4 characters.
- With the cursor on an FX cell, the bottom line of the centre panel decodes it: `S1 FILTER  CUTOFF = 2.1kHz`. While editing (A held), the line updates live. CMD cells get the same treatment (`0A ARPEGGIO +3 +7`).
- The full detail lives on the **RACK screen** (§3.3): every slot, every parameter by name, its stored value and its live value.

### 4.3 CMD column — DECIDED: Renoise style

Each command is 4 characters: a 2‑character code then 2 hex digits, e.g. `0A37` (arpeggio +3/+7), `0U04` (slide up), `0V48` (vibrato). Some commands split the value into two digits (x, y); others use the whole byte.

- Codes follow Renoise's meanings where one exists, so Renoise users can read phrases straight away. Volume, pan and sends are *not* commands here — they belong to the Volume and FX columns.
- Tracker‑specific commands (table, hop, groove, kill, retrigger, tempo…) use codes Renoise leaves free, listed in one command table.
- One CMD column per phrase row. When a step needs more, use a table (which has its own FX and CMD columns per tick).
- Editing: A+L/R steps through codes alphabetically; A+U/D changes the value.

**Storage rule:** both FX and CMD are stored as two bytes. How they are *displayed* is a UI concern and can change without breaking files.

**Command table v1 — as built (M2.1, decision 0019).** Lifetime: *step* = this step only; *note* = until the next note or the same command with 00; *track* = until changed or play restarts. Level is 00–FF (FF = full); pitch steps are 1/16 semitone per tick.

| Code | Name | Value | Does | Lasts |
|---|---|---|---|---|
| 0A | ARPEGGIO | xy | note, +x, +y semitones, one per tick | note |
| 0C | CUT | xy | level to x/F at tick y (x = 0: release) | step |
| 0D | SLIDE DOWN | xx | pitch down xx/16 semitone per tick | step (pitch stays) |
| 0G | GLIDE | xx | glide to this note without retriggering, xx/16 per tick | until reached |
| 0I | FADE IN | xx | level up xx per tick | step (level stays) |
| 0O | FADE OUT | xx | level down xx per tick | step (level stays) |
| 0Q | DELAY | xx | the whole step plays xx ticks late (never, if past its end) | step |
| 0R | RETRIGGER | xy | replay the note every y ticks, level down x/16 each time | step |
| 0S | SAMPLE START | xx | start xx/256 into the sample region | note |
| 0T | TREMOLO | xy | level wobble, speed x, depth y | note |
| 0U | SLIDE UP | xx | pitch up xx/16 semitone per tick | step (pitch stays) |
| 0V | VIBRATO | xy | pitch wobble, speed x, depth y (y/8 semitone) | note |
| 0X | KILL | xx | release the note and stop its effects at tick xx | step |
| 0Y | CHANCE | xx | the note plays with chance xx/FF (FF always, 00 never) | step |
| 0Z | TABLE | xx | run table xx on this track, one row per tick | note |
| ZB | HOP | xx | after this step, the next phrase starts at step x | step |
| ZG | GROOVE | xx | this track uses groove xx from the next step | track |
| ZT | TEMPO | xx | playback tempo xx BPM (14–FF); the song's tempo is unchanged | track |

**Tables — as built (M2.2, decision 0020).** `0Zxx` starts table xx on its track. It plays one row per tick (VL volume, TSP transpose in semitones from the playing note, non‑accumulating; FX; CMD), loops after row F (`ZB x` in a row jumps to row x), and stops at the next note that does not start it again (or `0X`). In a table, `0C`/`0X` act on that tick and `0Q`/`0Y` do nothing. The **Table screen** (Instrument → SELECT+Right) shows `R▶VL TSP FX CMD` with the Phrase screen's grammar. It opens the table of the phrase step under the cursor, marks the playing row, and START auditions one note of the current instrument at its root with the table running.

The CMD column shows the code; A + Left/Right steps through the codes in this order (A + Up/Down: 4 at a time); the decode line names the command and spells out its value (`CMD 0A37 ARPEGGIO +3 +7`). The sequencer resolves every command and hands voices only note on/off plus a pitch offset and a level, so every instrument type supports them all.

**Timing model (matches LSDJ and MIDI clock):**
- 24 ticks per beat (= MIDI 24 PPQN). Tick length = `60 / (BPM × 24)` s.
- A phrase step lasts *N* ticks, *N* from the active groove (default 6 → 4 steps/beat → 1 phrase = 1 bar).
- Ticks are scheduled with **sample accuracy** using a fractional accumulator; the engine splits render blocks at tick boundaries. Tempo never depends on the audio buffer size.

**Sequencing rules — DECIDED (M1.3, decision 0013).** Implemented in `engine/sequencer.*` and `engine/tick_clock.hpp`:
- **Exact clock:** tick *k* starts at ⌊k · sampleRate · 60 / (BPM · 24)⌋ samples, kept as an integer fraction (no drift, same on every platform). At 48 kHz / 128 BPM ticks alternate 937 and 938 samples. A tempo change applies from the next tick.
- **Steps** last *N* ticks from the track's groove (00 unless a ZG command chose another): its non‑zero entries in order, restarting at each phrase; an all‑zero groove plays 6.
- **Chains** end at the first empty step or after step F. After a chain a track moves to the next song row; an **empty cell, or running past row FF, loops back to the first row of that track's block of filled rows** (as in LSDJ). Every track walks independently.
- **Notes** are transposed by the chain step plus the project transpose and clamped to C‑0…B‑9. The Instrument column sets the track's instrument until changed. `OFF` releases. Stop, and restarting play, release every sounding note first.
- **Events:** the sequencer makes no sound. It emits one event per step that asks for anything (note on/off, volume, FX, CMD, instrument), each at an exact sample, for the voices (M1.5).
- The engine renders in **256‑frame sub‑blocks** regardless of the device buffer, so the sequencer's fixed event buffer (64) can never overflow — even at 999 BPM with a step on every tick on all 8 tracks (tested). Each track's position (row, chain step, phrase step) is published for the play markers.

---

## 5. Architecture

### 5.1 Layers and dependency rule

```
  app/        entry point, main loop, config, wiring (talks to SDL only through platform)
   │
   ├── platform/  audio device, gamepad/keyboard, filesystem, clock   (only layer that includes SDL)
   ├── ui/        framebuffer, font, views, input‑action mapping      (no SDL, no audio code)
   └── engine/    model, sequencer, voices, DSP, export               (no SDL, no UI, no OS calls)

  common/     plain shared types (e.g. the virtual pad), header-only: every layer may use it, it uses only std
  third_party/  borrowed code, each with its LICENSE
```

- Arrows point one way: `ui` and `engine` never include `platform` or `app`.
- **Enforced twice:** SDL is linked `PRIVATE` to `tracker_platform`, so other targets have no SDL include path and a stray `#include <SDL3/…>` fails to compile; and the `layer_rule` test (`tools/check_layers.py`) rejects forbidden includes between layers.
- `engine` builds as a standalone static library with a command‑line renderer (`glyphbox-render song.trk out.wav`). If it can't run headless, the layering is broken.
- **As built (M1.8):** `engine/render/offline.hpp` drives the same `Engine` without a device (song sent as edit ops, then `Play`, rendered in 1024‑frame blocks); `engine/io/wav_writer.hpp` writes 16‑bit PCM. `glyphbox-render PROJECT.trk OUT.wav [--seconds S] [--row R] [--rate HZ]` links only the engine and the platform file helpers. Golden audio: a fixture song (`tests/audio/demo_song.hpp`) is written as a `.trk`, rendered by the real CLI and compared with `tests/audio/demo.wav` — bit‑exact expected on one platform, at most 2 LSB (16‑bit) allowed across compilers.
- **No singletons, no global mutable state.** (LGPT's biggest structural problem.) Dependencies are passed in.

### 5.2 Threads

| Thread | Owns | May | May never |
|---|---|---|---|
| **Audio** (device callback) | Engine's copy of the song, voices, DSP state | Read its own data, process queued edits | Allocate, free, lock a mutex, do I/O, log, wait |
| **Main / UI** | Editable song, undo history, views, file I/O | Anything | Touch engine state directly |
| **Worker** (later) | Sample decoding, export, autosave | Allocate, I/O | Touch engine state directly |

Communication is only via **lock‑free single‑producer/single‑consumer queues**:
- UI → Audio: *edit ops* (`SetPhraseCell{phrase, step, field, value}`, `Transport{Play, from}`, `LoadSample{slot, SampleRef}`).
- Audio → UI: *telemetry* (play positions per track, current notes, meter peaks, scope frames, clip flags).
- Audio → UI: *garbage* (retired sample buffers, freed on the UI thread).

**As built (M0.6):**
- The queue is `engine::SpscQueue<T, N>` (`engine/spsc_queue.hpp`): fixed power‑of‑two capacity, plain‑data items only, never allocates, never blocks; producer and consumer indices on separate cache lines.
- **Latest‑value telemetry** (meter peaks) uses atomics instead of a queue: the audio thread raises a peak, the UI thread takes and resets it once per frame. Event‑like telemetry (scope frames, later play positions) uses queues; if the UI falls behind, frames are dropped, never waited for.
- The audio callback is SDL's audio‑stream callback (`platform/audio.cpp`), opened as float32 stereo at 48 kHz with a requested 256‑frame device buffer (the OS may choose more; Windows shared mode typically uses 480 = 10 ms).
- **Real‑time guard:** the callback runs under `engine::rt::ScopedRealtime`. Both executables replace the global `operator new` (`cmake/realtime_alloc_guard.cpp`) and count allocations made while a thread is marked real‑time. The app exits non‑zero if the count is not 0, and a unit test proves the guard really counts.
- **Dropout (xrun) estimate:** SDL does not report device underruns, so a callback counts as a likely xrun when rendering took longer than the audio it produced, or when the device thread arrived more than twice the previous request's duration (+2 ms) late. It over‑counts rather than under‑counts.
- **On screen** (right panel, M0 diagnostic): `CPU` (render time ÷ audio time, smoothed), `BUF` (device buffer frames), `XRN` (xruns), `ALC` (real‑time allocations). Non‑zero XRN/ALC, or CPU ≥ 50 %, shows in the Warn colour.

### 5.3 Model mirroring (the key decision)

The song is small POD (< 1 MB without audio). So:
- UI keeps the **authoritative** copy; the engine keeps a **mirror**.
- Every edit is a small op applied to the UI copy, recorded for undo, and pushed to the engine, which applies the identical op at the start of its next block.
- **Undo — as built (M2.5, decision 0023):** the Document records every op in steps (the shell groups each user action; a held A + D‑pad run merges into one step). Undo applies a step's inverse ops newest first through the same path, so the mirror follows; redo re‑applies. At most 200,000 ops are kept. Load and New clear the history.
- Large immutable data (sample PCM, wavetables) is shared by reference‑counted pointer; the engine never frees it, it hands it back.

This avoids the data races LGPT and many trackers live with, gives undo/redo for free (ops are invertible), and makes "record a session, replay it" testing possible.

**As built (M1.2, decision 0012):**
- An **edit op** is a byte patch: up to 8 bytes at an offset inside `Song`, carrying the bytes *before* and *after* (24 bytes, plain data). `invert()` swaps them. Ops are only built with typed helpers (`setPhraseStep`, `setSongCell`, `setRackParam`, …) that compute offsets and capture the current bytes; longer writes (names, file names) split into several ops. `classify(offset)` tells the engine which pool and entry an op touched.
- **`engine::Document`** (UI thread) owns the authoritative song. `edit(op)` rejects invalid ops and *stale* ones (whose `before` no longer matches), applies the op, and queues it for the engine. If the engine's 4096‑op queue is full, ops wait in an overflow buffer and `flush()` (once per UI frame) sends them in order. Nothing is ever dropped.
- **The engine** owns the mirror and drains its edit queue at the start of every `process()` call, even an empty one, so edits always land on a block boundary and never wait for audio.
- **Proven by tests:** 5,000 random edits undone in reverse give back an empty song; with a real audio thread running, 20,000 random edits leave the mirror byte‑identical to the document, with no audio‑thread allocations; a burst larger than the queue still arrives complete.

### 5.4 Audio engine

- Internal format: **float32 stereo**, DEFAULT 48 kHz (44.1/96 selectable). Block size independent of device buffer: `Engine::process` accepts any frame count, and the result is bit‑identical whatever the block size (tested).
- **M0 test tone:** 440 Hz sine at −14 dBFS, switched by START, with a 5 ms gain ramp on and off so it never clicks (tested: largest sample‑to‑sample step < 0.02).
- Signal path per track: `Voice → rack slots 1–8 (in order) → channel strip (vol, pan, width) → sends A/B`.
- Busses: 2 shared send busses (DEFAULT: A = delay, B = reverb) → master (EQ + soft limiter). Send levels are channel‑strip parameters, so they're automatable from the FX column (`02xx`, `03xx`).
- **Rack rules:**
  - 8 effect slots per track, fixed and preallocated. Effect types for v1: filter, drive, bit‑crush, EQ, compressor, chorus, short delay. Changing a slot's effect type is an edit op handled off the audio thread (the new effect object is built on the UI thread, swapped in, the old one handed back).
  - Every effect exposes at most 16 parameters, each mapping `00`–`FF` onto its own range. The parameter list (name, unit, curve) is static data so the UI can label it without asking the engine.
  - FX values are **smoothed** over ~5 ms to avoid zipper noise and clicks (pillar 1).
  - FX changes are live: they last until changed again. Pressing play **resets every rack to its stored values and clears every effect's memory** (and the busses, master and voices, M4.1), so playback is deterministic from any start point: an export equals live playback bit for bit. Chasing earlier FX writes when starting mid‑song is a post‑v1 option.
- **Rack framework — as built (M3.2, decision 0027):** effects are objects built on the UI thread by `RackHost` and swapped into the engine (old ones handed back), like samples; a slot whose effect does not match its type passes sound through. Static metadata (`engine/rack/effect_info.hpp`) names every parameter with unit, range, curve and default for all seven effects and the strip. The engine keeps **live racks** in the song's byte layout: rack edits copy into them, the FX column writes them (slot 0 = strip), play resets them. Parameters glide over 5 ms. Effects run on each stretch between events, after the voices, also on silent tracks. All seven v1 effects are built (M3.3, decision 0028): TPT state‑variable filter (cutoff glides in octaves), drive, bit crush, cookbook EQ (shelves at 200 Hz / 5 kHz, swept peak), soft‑knee compressor, chorus and delay (10–500 ms, tone in the loop).
- **Busses, master, mixer — as built (M3.5, decision 0030):** the song's `Mixer` block (send A delay, send B Freeverb‑style reverb, master EQ → limiter → volume) is saved as an optional `MIXR` chunk. Strips apply WIDTH and feed post‑fader sends; returns join the master. The FX column reaches the mixer as slots `9` (send A), `A` (send B), `B` (master). Every default is an exact no‑op, so earlier renders are bit‑identical. The Mixer screen sat below the Rack; it is below Song since decision 0059, with the Rack to its right since 0061. The screens call the busses by what they are, DELAY and REVERB, and so do the strip's send levels (decision 0061).
- Voice budget: 8 tracks × (1 active + 1 release tail for de‑click on retrigger) = 16 voices max. Fixed, preallocated.
- **As built (M1.5, decision 0015):**
  - Render path: sequencer events → per‑track voices → channel strip (volume, pan) → master bus → safety clipper → device. Events are applied **sample‑accurately**: voices render up to each event's frame, the event is applied, rendering continues.
  - **Retrigger:** the playing note becomes the track's tail and fades out over 5 ms under the new note. **OFF** and Stop fade over 5 ms. A **volume‑only step** glides the playing note to its new level over 5 ms. Nothing ever jumps, so nothing clicks (tested: largest sample‑to‑sample step stays below level ÷ 240).
  - **Levels:** note gain = instrument volume × Volume column; strip gain = strip volume; all use the (v/FF)² curve. **Pan** is a balance: `80` = both sides at unity, `00` silences the right, `FF` the left. Strip changes glide over 256 frames.
  - **Safety clipper** on the master: unity below 0.9 of full scale, a smooth curve above that never exceeds 1.0. A safety net only; the master EQ and limiter arrive in M3.5.
  - **Whole sub‑blocks, always** (M4.1, decision 0033): the engine renders whole 256‑frame sub‑blocks and hands the device frames from the last one, so every sub‑block sees the same commands, edits and events whatever the buffer size. The output is bit‑identical for any device buffer size (tested with the M3 demo at 37, 441, 480, 1000 and 4096 frames). Commands act from the next sub‑block: at most 5.3 ms later. (Before M4.1 sub‑blocks could be split at buffer boundaries, and a few per‑call decisions then moved.)
  - The scope and meters show the real output level of the mix.
- Performance budget: engine uses < 25 % of block time at 48 kHz / 256 frames on a mid laptop. Measured in a benchmark test. **As built (M3):** `tracker_bench` (CTest `benchmark`) plays the stress song (64 busy rack slots, both sends, master on, sinc resampling) and fails an optimised build whose mean is over budget or whose audio thread allocates; on the development PC it averages 6.5 % (worst block 23.7 %).
- Randomness (noise, random commands) uses a seeded PRNG stored in the project — required by pillar 4.
- **Live mode — as built (M4.4, decision 0036):** a sequencer play mode in which every track loops its chain. Each track holds one queued entry (a song row, a stop, or none), changed by `LiveQueue` / `LiveQueueRow` commands. A playing track takes its entry when its chain ends; idle tracks start together on the next phrase start of the lowest‑numbered playing track, or at once. Queues are published with the play positions for the Song screen's markers. The UI toggles SONG/LIVE with L/R on the Song screen (not saved); START queues, B+START queues a row, SELECT+START stops.
- **MIDI clock — as built (M4.2, decision 0034):** the engine numbers its output frames; each audio callback publishes which frame it starts at and when, so frames and wall time convert both ways. Clock out: while the song plays, Start / Tick (24 per beat) / Stop events carry their frame, and a sender thread sends FA / F8 / FC as that frame is heard. Clock in: incoming FA / FB / F8 / FC are stamped with the frame heard at arrival; the engine follows with a tempo fitted through the last 24 clocks and a phase correction of a quarter of the gap per tick (a fractional tick length), Start playing the song so its first tick meets the master's first clock. Ports via RtMidi in `platform/midi.hpp` only.
- Offline render (WAV export, per‑track stems) runs the *same* engine faster than real time. **As built (M4.1, decision 0033):** `PlaySongOnce` plays the song until its longest track has finished one pass, then the tail renders until silent (≤ 20 s). Export streams 32‑bit float WAVs: `mix.wav`, `track‑1..8.wav` (after the strip) and `send‑a/b.wav` (the returns); the stems sum to the master's input; silent stems are dropped. From the Project screen (worker thread, `<exports>/slot‑NN/`, where `<exports>` follows the EXPORT WHERE setting, decision 0049) or `glyphbox-render --export DIR`.

### 5.5 Instrument interface

Every instrument type implements one internal interface:
`noteOn(note, vel) · noteOff() · applyCommand(id, param) · tick() · render(float* L, float* R, n)`
Instruments are internal types, not external plugins. **No VST/CLAP in v1** (scope creep and real‑time risk); revisit after v1.

### 5.6 Persistence

- A project is a **folder**: `project.trk` + `samples/` (WAV/FLAC as imported).
- `project.trk` is a **chunked binary** (RIFF‑style: 4‑char id + length + payload) with a format version. Unknown chunks are skipped, so newer files degrade gracefully in older builds.
- Saves are atomic (write temp → rename). Autosave every N minutes to a rotating backup.
- A debug JSON dump exists for diffing and tests, not as the main format.
- **Saving and loading — as built (M1.7, decision 0018):** numbered slots `<projects>/slot-NN/` until the file browser (M2.7), in the OS per-user data folder (`--projects DIR` overrides). Loading goes through `Document::replaceSong`, i.e. edit ops, so the engine mirror never drifts. `KIT:` samples are regenerated; other sample files load with sample import (M2.7). Autosave is not built yet.
- **Samples — as built (M2.7, decision 0025):** sample audio follows the slot names: the session caches decoded samples by name and gives each renamed slot its audio once per frame, so undo/redo of an import stays consistent. Save copies every used sample into `samples/`; load decodes them from there; `glyphbox-render` does the same.
- **Folders — as built (decision 0049):** the app is portable. Its data folder is the folder it runs from (`platform::appFolder()`: the executable's folder, or the folder holding `GlyphBox.app`): `settings.txt`, `projects/` (slots and `autosave/`) and `exports/` sit there. Only if a probe file can't be written there does it use the per-user folder (`SDL_GetPrefPath`). Nothing is moved between them automatically. Exports go to `<data>/exports` or, by the EXPORT WHERE setting, to a `GlyphBox` folder in the user's Music, Documents or Desktop folder, or to `export.folder`; an unknown user folder falls back to `<data>/exports`.
- **Settings — as built (M4.6, decision 0038):** app settings (audio device and buffer, MIDI ports, clock out and offset, face layout, stick, keyboard bindings, window scale and fullscreen, palette, autosave interval) are a plain `ui::Settings` value, stored as `key = value` lines in `settings.txt` in the user data folder. Command-line options override them for one run and are never written back: a change on the screen writes only the fields it changed. The Settings screen (the top row, after Project) edits them through `ui::SettingsHost`; the app's `AppSettings` applies a change at once, reopening the audio device, MIDI ports or input only when theirs changed. Device choices wait for A, since reopening a device on every step would stutter. Tests point the app at a settings file in the build tree (`TRACKER_SETTINGS`).
- **Autosave and backups — as built (M4.5, decision 0037):** each run autosaves unsaved work (song + an `info.txt` with its slot, time and imported samples' source paths) into its own `autosave/run-*` folder at most every 10 s, on the UI thread (~4 ms for a 95 KB song). Save, load and new remove it; a clean exit removes it unless work is unsaved; a crash leaves it. A later run offers the newest other run's folder as `Recovery`; recovering adopts that folder, discarding deletes it, and a run never writes into another run's folder. Saving a slot first moves its old file into `backups/project-1.trk`, shifting older ones down (five kept; unchanged saves skipped).
- **Format v1 — as built (M1.7, decision 0017):** `TRKP` + u16 version + reserved, then chunks `PROJ ROWS CHNS PHRS INST TABL GROV RACK SMPL` (and the optional `MIXR`, M3.5, and `WAVE`, M3.7: missing ones keep their defaults without a warning), then `CRC ` (CRC‑32 of everything before it); little‑endian. Pools are stored as their bytes (no padding by construction); project settings field by field. Reading is forgiving where old files must keep working (unknown, missing, short or long chunks; no CRC — each with a warning) and strict where data would be wrong (bad magic, newer version, truncation, CRC mismatch — nothing is loaded). A save → load → save round trip is byte‑identical. Pure functions in `engine/io/project_format.hpp`; no file access in the engine.

---

## 6. Sound identity — **DECIDED: Hybrid**

Any of the 8 tracks can use any instrument type. Instrument types, in build order:

| Type | Milestone | Description | Primary reference |
|---|---|---|---|
| **Sample** | M1 | Load WAV/FLAC; start/end/loop points, slices, reverse, pitch, filter, bit‑crush | LGPT `SampleInstrument`, OpenMPT resampler & filter |
| **Pulse** | M3 | Band‑limited pulse with duty (incl. 12.5/25/50/75 %), sweep, envelope | Own code; GB APU behaviour as reference |
| **Wave** | M3 | Wavetable oscillator (DEFAULT 64 samples × 8‑bit per frame, up to 16 frames to morph through) | Own code |
| **Noise** | M3 | LFSR noise (long/short modes) plus a filtered white‑noise option | Own code |
| **MIDI out** | M4 | Sends notes/CC to external gear on a channel | LGPT `MidiInstrument` |
| **CEPH** | M5 (decision 0052) | One instrument, 8 synthesis models (chord, fold, sync, supersaw, 2‑op FM, pluck, formant, ring) shaped by TIMBRE, COLOR and a MOD envelope | Own code; the macro‑synth idea from hardware synth modules |
| *GB mode* | post‑v1 | Optional project setting restricting tracks 1–4 to an authentic emulated APU | libtrackerboy (fetch separately) |

**Sample instrument — as built (M1.4, decision 0014):**
- **Settings** live in the instrument's 48‑byte block: sample slot, volume, root note (plays the sample at its own speed; default C‑4), fine tune (1/128 semitone), start / end / loop start as **16‑bit fractions of the sample's length** (`0000`–`FFFF`), and loop mode (off / forward). Typed view: `engine/sample/sample_params.hpp`.
- **Pitch** = 2^((note − root + fine/128) / 12) × sample rate ÷ output rate. **Interpolation** is 4‑point cubic (Catmull‑Rom) by default, or per instrument a 32‑tap windowed sinc whose cutoff follows the playback speed (M3.6, decision 0031; INTERP, byte 11). Either way, at the root note and equal rates the source frames pass through unchanged.
- **Reverse, normalise, slices** (M3.7, decision 0032): bytes 24–26, applied as a note starts; the sample file is never changed.
- **Volume** byte → gain = (v/FF)², so `FF` = 0 dB, `C0` ≈ −5 dB, `80` ≈ −12 dB. The same curve is used for the Volume column and the instrument's own volume.
- **Decoding** (dr_wav) happens in memory: the engine turns bytes into samples and never opens files; any bit depth or float; more than two channels keep the first two.
- **Lifetime:** samples are immutable and shared. The UI's `SampleLibrary` owns them; the engine's bank holds plain pointers, applies slot changes at block start and hands each replaced sample back; the UI frees it in `collect()`. The audio thread never frees, and a playing sample cannot disappear (DESIGN §5.3).

**MIDI out instrument — as built (M4.3, decision 0035):** bytes 40–45 hold CHANNEL, VELOCITY, PROGRAM (0 = none), BEND range (0 = none), CC (for the `0M` command) and VOLUME CC (0 = none). It makes no sound: each track keeps one MIDI note, sent through the same frame‑stamped queue and sender as the clock, so notes land on their clock ticks and are heard with the audio. Pitch offsets bend within the range and move whole semitones beyond it (no range: an arpeggio plays new notes, legato); level changes set the volume CC and scale the velocity. Stop and every play end sounding notes; a play forgets the program, bend and volume sent, so each play sends the same MIDI. Exports ignore it.

**CEPH — as built (M5, decision 0052):** bytes 27–31 and 46–47 hold VOLUME, MODEL, TIMBRE, COLOR, MOD (signed), MOD DECAY and FINE; it shares the envelope, CRUSH, TABLE and RPT bytes. Eight models behind one voice (`engine/synth/ceph_voice.hpp`), PolyBLEP oscillators; FOLD and FM2 hold their fold amount and index down on high notes so their harmonics stay under Nyquist, SYNC polyBLEPs every jump (wrap, edge, restart), and PLUCK's delay line is shortened by its damping filter's delay so it plays in tune. MOD adds a decaying amount to TIMBRE at each note.

**Chip instruments and envelope — as built (M3.1, decision 0026):** Pulse (PolyBLEP, duty, sweep), Wave (8 built‑in shapes, one band‑limited table per octave; or one of 16 drawn waves, band‑limited the same way and morphing through up to 16 frames, M3.7 decision 0032) and Noise (15/7‑bit LFSR with PolyBLEP steps, or filtered white). Each type has its own bytes in the instrument block, so switching type keeps settings. Every type, Sample included, has a linear ADSR (time byte v → (v/FF)² × 10 s) stored so that all zeros means "no envelope" — existing songs render bit‑identically. CRUSH 1–F quantises chip oscillators on purpose; F keeps only the sign, two levels at half scale (decision 0053). The engine plays every type through one `Voice` wrapper.

Constraints that follow from this choice:
- All chip‑style oscillators are **band‑limited** (PolyBLEP or minBLEP) so they sound clean at 48–96 kHz. A per‑instrument "lo‑fi" control adds aliasing/crush deliberately, never by accident.
- Every type shares the same envelope, table, command and FX path. Only the sound source differs, so commands like volume, pitch, arpeggio and retrigger mean the same thing everywhere.
- Instrument parameters are stored as fixed‑size POD blocks, the same size for every type, so changing an instrument's type never reallocates.

---

## 7. Reference projects — what to take

All three are permissively licensed (LGPT BSD‑3, OpenMPT BSD‑3, Trackerboy MIT). Borrowed code keeps its copyright header, lives under `third_party/` or is noted in `THIRD_PARTY.md`.

**Recommendation: new codebase. Use these as references and parts bins, not as a fork.**

### LittleGPTracker (~19k lines app code) — the *design* reference
Closest to the goal: song → chain → phrase → table, grooves, 8 channels, 4‑letter commands, sample + MIDI instruments, live mode.
- **Take (port/adapt):** sequencing logic in `Player/Player.cpp` & `TablePlayback.cpp`, groove handling, command semantics (`Instruments/CommandList.h`), `SampleInstrument.cpp` rendering ideas, live‑mode queueing.
- **Don't take:** the architecture — singletons everywhere, the audio thread reading the live model, TinyXML persistence, fixed‑point maths for 2005 handhelds, 17 platform adapters, the Observable UI framework.

### OpenMPT (~111k lines in soundlib/sounddsp/common) — the *DSP* parts bin
- **Take:** high‑quality resampling (`soundlib/Resampler.h`, windowed‑FIR/sinc tables), the resonant filter, DMO‑style effects (`soundlib/plugins/dmo/`: Echo, Chorus, Compressor, Distortion, ParamEq, reverbs), `sounddsp/` (EQ, Reverb, AGC). Later: libopenmpt or its loaders to import samples from .mod/.xm/.it.
- **Don't take:** its playback engine or pattern model — different paradigm, heavy compatibility baggage.

### Trackerboy (~24k lines, Qt6 UI) — the *app‑plumbing* reference
Important: the actual Game Boy engine/APU is **libtrackerboy**, which its CMake fetches from GitHub. **It is not in this workspace.** What is here is the Qt editor.
- **Take (as patterns):** audio render thread + ring buffer & underrun stats (`src/audio/Renderer.*`, `AudioStream`), undo command structure (`src/model/commands/`), clipboard/selection (`src/core/PatternSelection.hpp`, `src/clipboard/`), WAV export flow.
- **If option 2/3 "GB mode" is chosen:** fetch libtrackerboy (MIT) separately.

---

## 8. Tech stack — DECIDED

| Concern | Choice | Why |
|---|---|---|
| Language | **C++20** | All three references are C++; direct porting |
| Platform | **SDL3** | Window, gamepad (with controller DB), audio, filesystem in one dependency; Win/Mac/Linux/Steam Deck |
| Build | **CMake** + presets, MSVC & Clang | Matches references |
| Audio out | SDL3 audio stream behind `platform/AudioDevice` interface | Swappable for miniaudio/WASAPI‑exclusive later if latency demands it |
| Tests | doctest or Catch2; golden‑WAV hashes; golden‑screenshot tests from scripted pad input | Enabled by pillars 2 & 4 |
| Dependencies | Vendored or fetched by pinned version only | Reproducible builds |

Code rules: no allocation or locks on the audio thread (enforced by an allocation hook in debug builds); no exceptions crossing the engine API; every file in `engine/` compiles without SDL headers.

---

## 9. Suggested directory layout

```
Tracker/
  DESIGN.md
  CMakeLists.txt
  app/          main.cpp, config
  platform/     sdl_audio, sdl_input, sdl_video, fs
  ui/           framebuffer, font, palette, views/, input_actions
  engine/       model/, sequencer/, instruments/, dsp/, io/, render_cli/
  third_party/  (borrowed code + licenses)
  assets/       fonts/ (Torrent TTF + generated glyph header), palettes, default kit
  tools/        build-time asset scripts (ttf_to_glyphs.py)
  tests/
  reference/    LittleGPTracker-master, openmpt-master, trackerboy-develop  (read-only, not built)
```

---

## 10. Milestones

Milestones, tasks, exit criteria, v1 scope and the rules for changing this document live in **[PLAN.md](PLAN.md)**. Parked ideas live in **[BACKLOG.md](BACKLOG.md)**.

Any change to this document needs a decision record in `docs/decisions/` (PLAN §4).

---

## 11. Open decisions (need your call)

1. ~~Sound identity~~ — **decided: hybrid** (§6).
2. ~~Centre panel size~~ — **decided: 234×175, ≈4:3, 39×25 cells of 6×7 px** (§2.3). ~~Font~~ — **decided: Torrent, CC0** (§2.2).
3. ~~Track count~~ — **decided: 8 tracks** (§4).
4. ~~Command display~~ — **decided: Renoise style, `0A37`** (§4).
5. ~~Language/platform~~ — **decided: C++20 + SDL3** (§8).

6. ~~Phrase row~~ — **decided: Note | Inst | Vol | FX | CMD**, FX = slot·param·value, full parameter detail on the RACK screen and the decode line (§4.1–4.2).

7. ~~Screen structure~~ — **decided: single‑digit steps with inline ▶, per‑track ▶ in Song, colour‑role hierarchy, value bars, side‑panel contents and letter mini‑map** (decision 0009, §2.3–2.4, §3.3, §4.1).

All v0.1 decisions are settled. From now on, new decisions are written as decision records (PLAN §4); this list is kept only as a summary.
