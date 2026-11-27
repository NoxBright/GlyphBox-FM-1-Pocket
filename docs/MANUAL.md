# GlyphBox — Manual

*For version 0.5 (beta), on the way to 1.0 (M5). It describes what is built today; what is planned but not built is listed at the end.*

GlyphBox is a music tracker played with a game controller. Everything works with the D‑pad, A, B, SELECT, START and the L/R shoulders. A keyboard works too, as a stand‑in for the controller.

---

## 1. Getting started

Start `GlyphBox`. A new project opens on the **Phrase** screen with a starter kit loaded: instruments 00–04 are KICK, SNARE, HAT, BASS and LEAD, so you can make sound straight away.

1. Press **A** on step 0: a `C-4` with instrument `00` appears.
2. Hold **A** and press **Left/Right** to change the note by a semitone, or **Up/Down** to change it by an octave.
3. Press **START** to hear the phrase loop. Press **START** again to stop.

To hear what it can do first, open a demo song: from the Song screen press **SELECT+Up** for the Project screen, move down to **DEMO**, choose one with **A+Left/Right** and press **A**. Then **SELECT+START** plays it.

### Controls

| Pad | Keyboard | Notes |
|---|---|---|
| D‑pad | Arrow keys | |
| A | X | |
| B | Z | |
| L / R | A / S | shoulders |
| SELECT | Left or Right Shift | also the **X** face button |
| START | Return or Space | also the **Y** face button |

On a gamepad, A and B are found by the labels printed on the buttons, so Xbox and Nintendo layouts both feel right. **F11** or **Alt+Enter** toggles fullscreen. **SELECT + B + A**, a gamepad's **Share** button or **F12** takes a screenshot; see *Screenshots* below.

**Quitting:** close the window, or hold **L + R + SELECT + START** for a second. The second way works everywhere, and is the only one on a handheld.

### On an R36S (and other RK3326 handhelds)

GlyphBox runs on the R36S as a *Port*, from the firmware on its SD card (ArkOS, dArkOS or ROCKNIX).

1. Unpack `GlyphBox-<version>-R36S.zip` into the card's **ports** folder (on ArkOS and dArkOS, `EASYROMS/ports`). You get `GlyphBox.sh` and a `GlyphBox` folder beside it.
2. On the handheld, open **Ports** and choose **GlyphBox**.
3. Quit with **L + R + SELECT + START** held for a second.

The built‑in buttons are the controls above: the D‑pad, A, B, L1/R1, SELECT and START (X and Y also work as SELECT and START). The screen shows GlyphBox at twice its size, with a band above and below. Projects, settings, exports and screenshots are kept in the `GlyphBox` folder; the File screen opens at the top of the card, so WAVs are easiest to find there. The audio buffer starts at 1024 frames (about 21 ms), as the handheld's processor is much slower than a computer's; **Settings → BUFFER** changes it. Sound goes through whatever the firmware uses (PipeWire, PulseAudio or ALSA). What GlyphBox printed while it ran is in `GlyphBox/log.txt`, up to the moment it stopped. On the handheld GlyphBox always fills the screen, so Settings → SCREEN changes nothing there.

If the buttons do nothing, the firmware has no controller list for its own pad: put a `gamecontrollerdb.txt` with a line for it (from PortMaster, for example) in the `GlyphBox` folder.

---

## 2. The button grammar

Every screen uses the same combinations.

| Press | Does |
|---|---|
| D‑pad | Move the cursor (repeats while held) |
| A on an empty field | Insert the last value used in that column |
| A + Left / Right | Change the value by 1 (a note: a semitone) |
| A + Up / Down | Change the value by a big step (16; a note or transpose: an octave) |
| B + A | Clear the field |
| B + D‑pad | Jump: 4 rows up or down (Song: 16); first or last column |
| B (tap) | While selecting: copy. On the File screen: the folder above |
| L / R | Previous / next item (phrase, chain, instrument, table, groove) |
| SELECT + D‑pad | Move to another screen |
| START | Play / stop what this screen shows |
| SELECT + START | Play the whole song, from any screen (in live play: stop everything) |
| B + START | Song screen in LIVE mode: queue the whole row (elsewhere: as START) |
| SELECT + B | Start a selection (press again: select everything) |
| SELECT + A | Paste |
| SELECT + L / R | Clone (shallow / deep) |
| B + L / B + R | Undo / redo |
| SELECT + B + A | Screenshot: SAVE or COPY |

A held **A + D‑pad** run counts as one change for undo.

### Screenshots

Hold **SELECT**, then press **B** and **A** (B first: SELECT + A on its own pastes). A gamepad's **Share** button and **F12** on the keyboard do the same. The screen is captured as it is, and a menu asks what to do with it:

- **SAVE** writes it at 4×, `screenshot-001.png` and on, into a `screenshots` folder beside the app. LAST shows `SAVED` and its number.
- **COPY** puts it on the clipboard, at 4×, ready to paste into a chat, an image editor or a document. LAST shows `COPIED`.

Up/Down choose, **A** picks, **B** closes the menu without a shot. Nothing else reacts while it is open, and a screenshot never changes the song.

Some pads have no Share button that Windows can see: one that presents itself as an Xbox 360 controller (as many third‑party and adapter pads do) never sends it. Use the SELECT + B + A chord there.

---

## 3. Screens

```
 PROJECT → SETTINGS → HISTORY          FILE (Sample)
                     FUNCTIONS
   SONG  →  CHAIN  →  PHRASE  →  INSTRUMENT  →  TABLE
  MIXER  →  RACK      GROOVE      SAMPLE / WAVE
```

**SELECT + Left/Right** moves along the middle row. Moving right *follows the cursor*: a song cell opens its chain, a chain step opens its phrase, and a phrase step opens its instrument. From the Instrument screen you reach the table the phrase step starts. **SELECT + Up/Down** reaches the screens above and below.

Song has a row of its own above and below it, like sub‑menus:
- **Top row:** **SELECT + Up** from Song opens PROJECT; **SELECT + Right** goes on to SETTINGS and HISTORY, **SELECT + Left** back.
- **Bottom row:** **SELECT + Down** from Song opens the MIXER; **SELECT + Right** opens the RACK of the track under the Mixer's cursor, **SELECT + Left** goes back to the Mixer.
- **Out of either row**, toward Song (SELECT + Down from the top row, SELECT + Up from the bottom), you go straight back to Song from any of its screens.
- **Song remembers** where you were: SELECT + Up returns to the top‑row screen you left, SELECT + Down to the Mixer or the Rack (on the same track). At first they are PROJECT and MIXER.

The other screens off the middle row (FUNCTIONS, GROOVE, FILE, SAMPLE, WAVE) go back the way you came, to the screen they hang from.

The mini‑map at the bottom of the right panel shows where you are. On the middle row it shows every main screen, the current one lit, with the screens above and below it; on Song those are where SELECT + Up and SELECT + Down will take you. Off it, the middle‑row screen you came from is grey, the screen you are on white, the rest of its row reachable, and what you cannot reach from there dimmed. RACK sits under CHAIN on the map.

Every screen has a **decode line** at the bottom that explains the field under the cursor in words.

### Song
256 rows × 8 tracks of chain numbers.
- A inserts the last chain used. A±1 / ±16 changes it, and B+A clears it.
- **START** plays the song from the cursor row. A ▶ on each track marks the row it is playing.
- An empty cell, or the end of the song, sends a track back to the top of its block of filled rows.
- **L / R** switches the screen between **SONG** and **LIVE** (the title shows which).

**Live mode** is for performing. Every track loops the chain it plays until you tell it otherwise:
- **START** on a cell queues that chain on its track. START on the chain the track is already playing, or on an empty cell, queues a stop. On a playing track, **START again** on what is queued moves the change forward to the end of the current phrase (NEXT shows `AT PHRASE`); a third press cancels it. On an idle track the second press cancels.
- **B + START** queues the whole row: each track gets its cell's chain, and tracks with an empty cell stop.
- **SELECT + START** stops everything at once.
- A playing track changes at the **end of its chain**, or at the end of its phrase if you pressed START twice. An idle track starts at the next phrase start of the lowest‑numbered track that is playing, so it lands in time; if nothing plays, it starts at once.
- The ▶ marks what each track plays. A ▶ in the FX‑value colour marks the row queued next. A ▶ in the warning colour means the track stops at the end of its chain. **NEXT** under the grid says what the cursor's track does next: ROW `xx`, STOP, LOOP or `--` (idle).
- Live play starts like any play (racks, effects and voices reset) and sends MIDI clock like the song. The mode is not saved with the project.

### Settings (top row, after Project)
App settings, not the project's: they are kept in `settings.txt` in the app's folder (see *Where your files live*) and take effect at once. On the mini‑map it is the three‑bar menu mark in the top row.
- **AUDIO:** OUTPUT is the sound device (SYSTEM DEFAULT, or one by name); BUFFER is 64–2048 frames (smaller reacts faster, larger is safer against dropouts). The line below says what the device really uses. Changing either restarts the audio, so it waits for **A**.
- **MIDI:** OUT is the port the MIDI instruments' notes go to (and the clock, if CLOCK is ON); IN is the port whose clock the tracker follows; OFFSET sends MIDI up to 100 ms earlier or later than the audio, if other gear sounds ahead of or behind the tracker. Choosing a port waits for **A**.
- **PAD:** FACE says which face button is A (BY LABEL, XBOX: bottom, NINTENDO: right). A new FACE shows in amber and waits for **A**, like OUTPUT, so the buttons never swap while you're holding one; STICK makes the left stick move like the D‑pad. KEYS shows whether the keyboard keeps its default keys. **A** on KEYS asks for the key of each button in turn (UP, DOWN, LEFT, RIGHT, A, B, SELECT, START, L, R): press one key for each; a key already given is refused; **Escape** or any pad button cancels and keeps the old keys. While it asks, nothing else reacts. `settings.txt` can also give a button several keys, separated by commas (`key.start = Return, Space`; the Comma key itself is written `,`). B+A puts every key back.
- **VIEW:** SCALE is the window's whole‑number size (AUTO: the largest that fits); SCREEN is WINDOW or FULL (F11 and Alt+Enter still switch it, and SCREEN shows the change, but only SCREEN's own choice is saved); COLOURS chooses the theme: DEFAULT, HIGH CONTRAST, AMBER, MOSS (greens) or PAPER (light, for daylight); FONT chooses the letters and digits: TORRENT, or DISTRICT (District Digital by DamienG, <https://damieng.com/zx-origins>) in a build that has it. District Digital's licence does not allow passing the font on, so it is built in only where its files sit beside the source (see README); other builds show TORRENT alone. Icons and arrows are the same in both.
- **SAVE:** AUTOSAVE is OFF or every 5–120 seconds.
- **EXPORT:** FORMAT is 32‑BIT FLOAT (exact, the default), 24‑BIT or 16‑BIT (both dithered, for players that don't take float files); STEMS ON writes a file per track and send beside the mix, OFF only `mix.wav`. WHERE says where exports go: APP FOLDER (the `exports` folder beside the app, the default), MUSIC, DOCUMENTS or DESKTOP (a `GlyphBox` folder in yours), or CUSTOM, which appears once `settings.txt` names a folder in `export.folder = ...`. The bottom line shows the whole path. A name in `settings.txt` that starts or ends with a space is written in quotes (`audio.device = "Speakers "`); one pair of quotes round a value is taken off when it is read.
- A+Left/Right changes a setting, A+Up/Down jumps to the first or last choice (OFFSET: 10 ms), B+A restores the default. A setting waiting for A shows in amber; moving away forgets it.

### Chain
16 steps, each a phrase number and a transpose.
- The transpose is in semitones, shown in hex (`0C` = +12, `FF` = −1). A+Up/Down changes it by an octave.
- A chain ends at its first empty step.
- **START** loops this chain on its track.

### Phrase
16 steps: `NOT IN VL FX CMD`. Bright step numbers start a beat (every 4th, unless the phrase's BEATS says otherwise). A phrase shorter than 16 steps shows its LENGTH under a line, with the steps after it dimmed, and its settings in the title row (`LEN 12 BY 3`).
- **NOT:** the note, `OFF` (release), or `---`.
- **IN:** the instrument. `--` keeps the one already playing.
- **VL:** volume `00`–`FF`. `--` leaves the volume alone.
- **FX:** sets one parameter of this track's rack (see §4b). The first digit is the slot (`0` = channel strip, `1`–`8` = effects, `9` = the shared delay, `A` = the shared reverb, `B` = the master), the second the parameter, the last two the value. For example, `1180` sets slot 1's parameter 1 to `80`. The value lasts until changed; every play starts from the rack's saved values. The decode line says what it means, for example `S1 FILTER CUTOFF 640HZ`.
- **CMD:** a command (see §4).
- **START** previews this phrase on its track.

### Instrument
**TYPE** (A+Left/Right) is MIDI, NONE, SAMPLE, WAVE, CEPH, SHARK, PULSE or NOISE. A on `NONE` makes a Sample instrument. Each type keeps its own settings, so switching back and forth loses nothing.
**NAME** (every type, up to 12 characters): A opens the letter grid (see *Typing a name* below); B+A clears it.
- **Sample:** SAMPLE slot, VOLUME, ROOT, FINE, START, END, LOOP, LOOP ST, INTERP, with a waveform of the sample (reverse, normalise and slices are on the Sample screen). INTERP picks how the sample is pitched: CUBIC (the default, light, a little grit on high notes) or SINC (the cleanest: no aliasing when played high, fewer artefacts when played low). The waveform marks start (green), end (red) and loop start (amber).
- **Pulse:** VOLUME, DUTY (`40` = 25 %, `80` = 50 %, `C0` = 75 %), SWEEP (a pitch glide from the start of each note), FINE and CRUSH.
- **Wave:** VOLUME, WAVE (sine, triangle, saw, square, pulse 25, pulse 12, organ or hollow, or DRAWN 0–F from the Wave screen), MORPH, FINE and CRUSH. MORPH (drawn waves only) blends from the wave's first frame to its last over a time: `00` stays on the first frame, `FF` takes 10 s.
- **Noise:** VOLUME, MODE (LONG = hiss, SHORT = metallic buzz, WHITE = soft noise filtered by the note, PINK = softer, more natural hiss, BROWN = a deep rumble, METAL = ringing, cymbal‑like, CRACKLE = sparse clicks, more of them the higher the note), FINE and CRUSH.
- **MIDI:** plays nothing itself; its notes go to the MIDI out port (choose it on the Settings screen) for a synth or DAW to play. CHANNEL (1–16), VEL (the velocity of notes without a Volume value; a Volume value `vv` plays at velocity `vv`/2), PROGRAM (`--` none; otherwise sent before the next note whenever it differs), BEND (`--`: pitch commands move in whole semitones, so an arpeggio plays new notes; otherwise set it to your synth's pitch‑bend range and slides, vibrato and glides bend within it), CC (the controller `0M` sets, `01` the mod wheel) and VOL CC (`--`, or a controller such as `07` volume or `0B` expression that follows fades, tremolo and Volume changes). Each track plays one MIDI note at a time, like every instrument; Stop and a new play end any note still on. When two tracks play the same note on the same channel, it is released only when both have let go of it. Middle C is C‑4 (MIDI note 60). Exports contain no MIDI.
- **CEPH:** one instrument with seven synthesis models. VOLUME, MODEL (A+Left/Right), TIMBRE and COLOR (two tone controls whose meaning depends on the model; the decode line names it), MOD (`00` off; `01`–`7F`: TIMBRE starts higher at each note and falls back to its setting; `80`–`FF`: it starts lower; the decode line shows the amount in %), MOD DEC (how fast MOD falls, 5 ms to 4 s), FINE and CRUSH. The models:
  - **CHORD:** four oscillators in a chord on one track. TIMBRE picks the chord (5TH, SUS2, MIN, MAJ, SUS4, MIN7, DOM7, MAJ7, DIM, MIN9, MAJ9, OCT); COLOR goes from triangle through saw to pulse. With MOD, the chord changes as TIMBRE falls.
  - **FOLD:** a sine wave folded back on itself: TIMBRE is how hard, COLOR tilts it (more even harmonics away from the middle).
  - **SYNC:** a hard‑synced oscillator, the tearing lead sound: TIMBRE sets the second oscillator's pitch (up to 8×), COLOR blends saw to square.
  - **FM2:** two‑operator FM: TIMBRE is how much, COLOR the operators' ratio (0.5× to 16×, shown on the decode line).
  - **PLUCK:** a plucked string: TIMBRE is how bright and long it rings (low values give a short thud, especially on high notes), COLOR how bright the pluck is.
  - **FORMANT:** a voice: TIMBRE moves through the vowels AH, EH, EE, OH, OO; COLOR makes the throat smaller or bigger.
  - **RING:** two oscillators multiplied, a metallic or bell sound: TIMBRE sets the second one's pitch, COLOR blends sine to saw.
  - On very high notes, FOLD and FM2 soften by themselves rather than turn into harsh noise.
  - CEPH's supersaw model became the SHARK instrument (below). A song made with it loads with that instrument as a SHARK, set to sound as close as it can.
- **SHARK:** the supersaw: a stack of detuned saws, the big trance and synthwave sound. VOLUME; VOICES, how many saws (1, 3, 5, 7 or 9: A+Left/Right two at a time); DETUNE, how far the outer saws are from the note (up to 100 cents each way, shown in cents); MIX, how loud the saws around the centre one are (`00` the centre alone); SPREAD, how wide they sit in stereo (`00` mono); FINE and CRUSH. On its VOICE screen an LFO on TIMBRE moves DETUNE.
- **CRUSH** `1`–`F` makes a chip, CEPH or SHARK sound rougher on purpose; `C` is the classic 4‑bit sound. `F` keeps only the sign: any wave becomes a square at half level.
- **Envelope (every type, right column):** ATT (attack), DEC (decay), SUS (sustain level) and REL (release). Times go from `00` (instant) to `FF` (10 s); the decode line shows each one in seconds. REL is the time the fade takes from whatever level the note has reached, so a note at a low sustain fades out over the same time as a loud one. **RPT** (repeat, under REL) makes the attack and decay cycle while the note is held: after decaying to SUS the level climbs back to full at the attack's speed (5 ms if ATT is `00`) and decays again, a pulsing note; it needs a DEC and a SUS below `FF`. Release ends it as usual.
- **TBL (every type, right column):** a table that every note of this instrument starts, so a sound-designed drum or lead doesn't need a `0Z` on each note. `--` is none. A `0Z` on the note starts its own table instead, and `0Z` with a number that is not a table (`80`–`FF`) plays that note without one. **SELECT+Right** opens the table.
- **START** plays the instrument: a sample at its root note, a chip, CEPH or SHARK at C‑4.
- Chip types draw two cycles of their wave; CEPH draws a sketch of its model's wave; SHARK its saws, beating.
- **SELECT+Down** opens the instrument's own page: the Sample screen for a Sample, the Wave screen for a WAVE. Other types have nothing below. The mini‑map shows `S` or `W` under `I`, and `F` above a Sample (its File screen).

### Sample (below Instrument, for Sample instruments)
A close‑up of the instrument's sample. The waveform zooms in around the point you are editing; green marks the start, red the end, amber dots the loop start, and dotted lines the slices. The bar under it shows which part of the sample is in view.
- **START, END, LOOP, LOOP ST:** as on the Instrument screen, but A+Left/Right moves a point by one pixel of the current zoom and A+Up/Down by 16 pixels. At high zoom you can place a point on a single frame.
- **REVERSE:** plays the region backwards.
- **NORMALISE:** makes the sample as loud as it can be without clipping. The decode line shows the gain.
- **SLICES:** `OFF`, or 2–64 slices of START..END, equal to begin with. The root note plays the first slice, the next semitone the second, and so on, wrapping round. Every slice plays at its own speed: good for chopping a drum loop across the keys.
- **SLICE** and **SL ST** (under LOOP ST, while SLICES is on) move where a slice starts, for loops whose hits are not evenly spaced. SLICE picks which (01 to the last; slice 00 always starts at START), SL ST moves its start: A+Left/Right by one pixel at the current zoom, A+Up/Down by 16, never past the slices on either side. Each slice ends where the next begins. The waveform zooms to it and draws its line solid; `MOVED` or `EVEN` says whether it was moved, and B+A puts it back where equal slices would put it.
- **ZOOM:** 1X to 256X.
- Nothing here changes the sample file; every setting can be undone. B+A resets a setting, L/R steps to another instrument, and START plays the instrument at its root note.

### Wave (below a WAVE instrument)
The WAVE instrument's own page: what it plays, and drawing your own. The title names the instrument.
- **WAVE** is what the instrument plays, from one list: the 8 basic shapes (SINE … HOLLOW), then **DRAWN 0–F**, the song's 16 drawn waves. A+Left/Right here changes the instrument, exactly like WAVE on the Instrument screen.
- **A basic shape** shows on the graph. The first time you change it (a tool, a point, FRAMES), it is copied into a free drawn wave (one no instrument plays and nothing is drawn in) and the instrument switches to that DRAWN number, all as one undo step. The basic shapes themselves never change.
- **Drawn waves are shared:** every WAVE instrument on the same DRAWN number plays it, so an edit changes all of them; the title shows `+N MORE` when others play it.
- A drawn wave has up to 16 frames of 64 points; MORPH on the instrument blends through them. **FRAME** is the frame being edited, **FRAMES** how many there are (1–16).
- **TOOL** chooses a tool; A applies it to the frame: SINE, TRIANGLE, SAW, SQUARE, PULSE 25, PULSE 12, ORGAN, HOLLOW, FLAT, NOISE, INVERT, MIRROR (back to front), SMOOTH, DOUBLE (two cycles: an octave up) or COPY PREV (the previous frame).
- **TWEEN:** A fills every frame between the first and the last with a smooth blend from one to the other.
- **The graph:** Left/Right move along the 64 points (B+Left/Right jump 8); A+Left/Right changes a point by 1, A+Up/Down by 16; B+A sets it to 0.
- **L/R** go to the previous or next frame. START plays the instrument, so you hear what is on screen. Changes are heard at once, even on a note that is already playing.

### Table
16 rows, played **one per tick** while a table runs: `VL TSP FX CMD`.
- **TSP** shifts the playing note by semitones for that tick; it does not add up over rows. So rows 0 / +4 / +7 with `ZB00` on the last one make an arpeggio.
- A table starts with `0Zxx` on a phrase step (or with every note of an instrument whose TBL names it) and stops at the next note that doesn't start it again.
- After row F it loops to row 0, and `ZB x` jumps to row x.
- **RATE** (Up from row 0, on the title row) slows the table down: each row lasts `01`–`10` ticks. `01`, the default, is one row per tick. A row's volume, FX and command act once when the row starts; its transpose holds until the next row.
- **START** plays one note of the current instrument with the table running.

### Project (above Song)
- **TEMPO:** 20–999 BPM. **TRANSPOSE:** semitones, for every track.
- **NAME:** the project's name, up to 16 characters. A opens the letter grid (see *Typing a name* below); B+A clears it. The name is saved with the project.
- **SLOT 00–99** with **SAVE**, **LOAD** and **NEW**. Beside the slot number: `OPEN` (the slot you are working in), `SAVED` or `EMPTY`, then the name of the project saved there, so you can tell your slots apart without loading them. A second press of A is asked for when work would be lost: saving over another project, or loading or starting new with unsaved changes. `UNSAVED` shows in the title row.
- **SYNC** shows the MIDI clock: INTERNAL, CLOCK OUT (the tracker is the master: other gear follows it while the song plays), or CLOCK IN with the tempo it hears (the tracker follows: the master's Start plays the song from the top, its Stop stops it, and its tempo replaces the song's). The MIDI ports are chosen on the Settings screen.
- **EXPORT:** A renders the song once from row 00, plus the echoes and reverb that ring on after it, faster than real time, in the background; you can keep working. The line shows `EXPORTING` and the time written so far; A again stops it. The files go where the Settings screen's EXPORT WHERE says, by default the `exports` folder beside the app: `exports/slot-NN`, or `exports/new` for a project not saved yet. The line names the folder (`EXPORTS/NEW`):
  - `mix.wav`: the song as you hear it.
  - `track-1.wav` … `track-8.wav`: each track after its channel strip (volume, pan, width), and `send-a.wav`, `send-b.wav`: the delay and reverb returns. Together these stems are the mix before the master section; tracks that never sound are left out.
  - All are WAVs at 48 kHz: 32‑bit float unless the Settings screen's EXPORT FORMAT says 24‑ or 16‑bit (with dither). A float export sounds exactly like playing the song from the top. With STEMS OFF only `mix.wav` is written.
- **DEMO** opens one of the demo songs shipped with the app: A+Left/Right chooses (KIT GROOVE, CHIP RACK, FULL MIX), A opens it as a new, unsaved project, so you can take it apart and save your own version in a slot; the demo itself never changes. A is asked for twice if you have unsaved changes.
- **RECOVER** appears only when an earlier run ended with unsaved work (a crash, or quitting without saving). The line above it says when that work was last autosaved, and from which slot. A opens it as the current project, still unsaved, so save it to keep it. If the open project has unsaved changes, A is asked for twice. B+A twice throws the work away. When there is such work, the app starts on this screen with the cursor on RECOVER.

### Groove (below Phrase)
Up to 16 step lengths in ticks (24 ticks = one beat; 6 = a sixteenth note).
- `00` ends the groove, which then loops and restarts with every phrase.
- Groove 00 is every track's groove unless `ZG` picks another.
- **Swing:** set step 0 to `08` and step 1 to `04` (66 %). The screen shows the swing percentage and the length of a phrase.
- **SELECT + A** normalises the groove: its steps are scaled so they average 6 ticks, so a phrase lasts as long as plain sixteenths at the tempo, keeping the feel as near as whole ticks allow (`09 04` becomes `08 04`). One undo step.

### File (above a Sample instrument)
Browse folders and WAV files. **SELECT+Up** from a Sample instrument opens it, loading into that instrument; **SELECT+Down** goes back to it. PULSE, WAVE, NOISE, CEPH and SHARK have their **VOICE** screen above them instead (mini‑map `V`); MIDI and NONE have nothing (A on TYPE `NONE` makes a Sample instrument).
- A opens a folder or `../`, or **imports** the WAV under the cursor. B goes up one folder.
- **START** on a WAV **plays it** as it is (its own pitch, start to end) on the instrument's track, so you can hear it before importing; the bottom line shows its name and length. START again stops it. Nothing is imported or changed. On a folder, START plays the song as elsewhere.
- The import goes into the instrument's sample slot; L/R picks another instrument (and SELECT+Down then opens that one).
- A WAV can be up to **1 GB** (about 93 minutes of 16‑bit stereo at 48 kHz). A larger one, or one there is not the memory to decode, is refused with a message; nothing changes.
- A WAV with **markers** (cue points, as BOUNCE writes and many audio editors do) is sliced at them: START at the first, a slice at each, SLICES their count (up to 64). With one marker, START moves to it and there are no slices. An instrument that is already sliced keeps its slices.
- An empty instrument becomes a Sample instrument named after the file. A PULSE, WAVE, NOISE or MIDI instrument becomes a Sample one as a TYPE change would: its own settings wait for a switch back, and it keeps its name.

### Voice (above a PULSE, WAVE, NOISE, CEPH or SHARK instrument)
The instrument's own filter, LFO, pitch envelope and pan, applied to every note it plays. **SELECT+Up** from the Instrument screen opens it, **SELECT+Down** goes back; L/R picks another instrument and START plays it at C‑4. Every setting at `00` means "nothing", so an instrument sounds as before until you change one. A+Left/Right changes by 1, A+Up/Down by 16 (or to the next choice); B+A sets `00` again.
- **FILTER:** OFF, LOW, HIGH or BAND. **CUTOFF** 20 Hz–20 kHz (shown in Hz), **RESO** the peak at the cutoff, **ENV** how far the volume envelope moves the cutoff: + opens it as the note sounds and closes it as it fades, − the other way, up to 6 octaves.
- **LFO TO:** OFF, PITCH (vibrato), LEVEL (tremolo), CUTOFF (a filter sweep), PAN, and on CEPH also TIMBRE (on SHARK it reads DETUNE and moves the saws' spread). **RATE** 0.05–30 Hz, or with **SYNC** on TEMPO a note value from 1/1 to 1/64 at the playing tempo. **DEPTH** how far; **SHAPE** SINE, TRI, SQUARE, SAW or RANDOM (a new value every cycle). The LFO starts again with every note.
- **PITCH:** semitones the note starts above (+) or below (−) itself, −48 to +48 (A+Up/Down: an octave), falling back to the note over **TIME** (5 ms–2 s). Short and deep for kicks and toms, long for risers and zaps.
- **PAN:** where the instrument sits, L to R, before the track's own PAN in the rack.
- The bottom line says what the setting under the cursor does. On a Sample or MIDI instrument (reached with L/R) the values are shown grey: those types do not use them.

### Phrase Functions (above Phrase)
Settings and actions for the whole phrase. **SELECT+Up** from the Phrase screen opens it for that phrase, **SELECT+Down** goes back; L/R step to another phrase, START plays it. The mini‑map shows `X` above `P`.
- **LENGTH:** how many steps the phrase plays, 1–16 (A±1 / ±4, B+A back to 16). The chain moves on after the last one; the steps after it are kept, just not played. A `ZB` hop into a shorter phrase past its end starts on its last step.
- **BEATS:** how many rows make a beat, 1–16 (B+A back to 4). Only the look changes: the Phrase screen brightens the first row of each beat. With LENGTH it gives the time signature you see, for example 12 steps in 3s or 6 in 3s; timing stays the groove's job.
- **CMD:** a command every note of the phrase plays with when its own step has none, for example `0V 24` for vibrato throughout. A inserts one, A±1 / ±4 picks another, Right moves to its value (A±1 / ±16), B+A clears it. A step's own command always wins, and steps without a note are not affected.
- **TRANSPOSE:** moves every note of the phrase, A+Left/Right by a semitone, A+Up/Down by an octave; it shows the lowest and highest note. If a note would go below C‑0 or above B‑9 nothing moves and the bottom line says so. Each press is one undo step.
- **BOUNCE:** **A** turns the phrase into a kit. It plays the phrase once on its track, alone, as you would hear it (the instruments and their commands, the track's rack, the shared delay and reverb, the master), lets the last sound ring out, and saves that as a WAV in the `bounces` folder beside `exports` (named after the project and phrase: `MYSONG-P05.wav`). The WAV is then loaded into the first empty instrument as a Sample instrument called `P05 KIT`, **sliced at each note**: the root note plays the first, the next semitone the second, and so on. The bottom line says how many, for example `8 HITS TO INSTRUMENT 0A`.
  - A slice starts exactly where its step's note starts, whatever the groove or a `0Q` delay does. A `0R` retrigger or a `0G` glide inside a step is part of that note, not a new slice. Notes from other tracks are not in it: the phrase plays alone.
  - Each slice runs until the next note starts, the last one to the end of its tail. Leave space after a long sound, or it rings into the next slice; turn the delay and reverb sends down first if you don't want them in the kit.
  - The WAV has a marker at each note, so it arrives sliced in any project you import it into (see File). One undo takes the instrument back; the file stays.
- The **STEPS** strip shows the phrase as it plays: beat starts lit, the steps past LENGTH dim.

All of it is saved with the phrase, copied when the phrase is cloned, and undone like any edit.

### Rack (right of the Mixer)
One track's rack: the **channel strip** (slot 0: volume, pan, delay and reverb sends, width) and **effect slots 1–8**, which process the sound in order before the strip. It belongs to the track, not to a phrase: **SELECT + Right** from the Mixer opens the rack of the track under the cursor (on the delay, reverb or master, the track it showed last). **SELECT + Left** goes back to the Mixer, **SELECT + Up** straight to Song.
- **Left column (slots):** A on an empty slot adds the last effect used. A+Left/Right changes the effect, with every parameter back at its default. B+A empties the slot.
- **Right column (parameters):** each parameter's value, what it means, and ▶ the live value when the FX column has changed it during playback. A±1 / ±16 edits it; B+A resets it to its default.
- Left/Right moves between the columns, and L/R changes track. **START** plays the song, like the Mixer.

### Mixer (below Song)
Every track's **VOLUME, PAN, DELAY, REVERB** and **WIDTH**, with a level meter, and below them the shared **delay**, **reverb** and **master**. **SELECT + Right** opens the Rack of the track under the cursor.
- The D‑pad moves to the nearest value in that direction. A±1 / ±16 edits it; B+A resets it to its default.
- A track's **DELAY** and **REVERB** are its sends: how much of its sound, after its volume, goes into the shared delay and reverb. **RET** on each sets how loud it comes back. All eight tracks feed the same delay and the same reverb.
- **Master:** a 3‑band EQ, DRIVE into a limiter that never goes over CEILING, then VOLUME. `LIMITING` shows while it works.
- A value changed live by the FX column shows in the play colour. The decode line gives each value's FX address.

---

## 4. Commands

A CMD cell is a 2‑character code followed by two hex digits. With **xy**, the value is split into two digits; with **xx**, it is one number.

How long an effect lasts:
- *step*: only the step it is on;
- *note*: until the next note, or the same command with `00`;
- *track*: until changed or until playback restarts.

A new note resets the pitch and level left by slides and fades. Level `FF` is full volume; pitch steps are 1/16 of a semitone per tick.

<!-- commands:begin (checked against the code by a test: keep one row per command, in this order) -->
| Code | Name | Value | Does | Lasts |
|---|---|---|---|---|
| 0A | ARPEGGIO | xy | note, +x, +y semitones, one per tick | note |
| 0B | BEAT REPEAT | xy | loop the track's sound from here: a slice x long (0 or 3 = 1/16, 1 = 1/4, 2 = 1/8, 4 = 1/32, 5 = 1/64, 6–9 = 1/4 to 1/32 triplets), heard y times (0 or 1: twice) | slices |
| 0C | CUT | xy | level to x/F at tick y (x = 0: release the note) | step |
| 0D | SLIDE DOWN | xx | pitch down xx/16 semitone per tick | step |
| 0G | GLIDE | xx | glide to this step's note without restarting it, xx/16 semitone per tick | until reached |
| 0I | FADE IN | xx | level up xx per tick | step |
| 0M | MIDI CC | xx | MIDI instruments: set the instrument's CC to xx (00–7F) | once |
| 0O | FADE OUT | xx | level down xx per tick | step |
| 0Q | DELAY | xx | play the whole step xx ticks late | step |
| 0R | RETRIGGER | xy | replay the note every y ticks, level down x/16 each time | step |
| 0S | SAMPLE START | xx | start xx/256 of the way into the sample (80 = halfway) | note |
| 0T | TREMOLO | xy | level wobble, speed x, depth y | note |
| 0U | SLIDE UP | xx | pitch up xx/16 semitone per tick | step |
| 0V | VIBRATO | xy | pitch wobble, speed x, depth y | note |
| 0X | KILL | xx | release the note and stop its effects at tick xx | step |
| 0Y | CHANCE | xx | the note plays with chance xx/FF (FF always, 00 never) | step |
| 0Z | TABLE | xx | run table xx on this track | note |
| ZB | HOP | xx | after this step, the next phrase starts at step x | step |
| ZG | GROOVE | xx | this track uses groove xx from the next step | track |
| ZP | MIDI PROGRAM | xx | MIDI instruments: this track's notes use program xx (00–7F) from here, instead of the instrument's PROGRAM; sent with the step's note, or at once | track |
| ZT | TEMPO | xx | playback tempo xx BPM (14–FF); the song's tempo is unchanged | track |
<!-- commands:end -->

Editing a CMD cell: A+Left/Right on the code steps through the codes in the order above (A+Up/Down: 4 at a time). While A is held on the code, a list of the commands appears beside the grid with the current one highlighted, running bottom to top so it moves the way you press (Up and Right go up the list), and the decode line says what it does, so you can browse without the manual. Letting go of A keeps the command you landed on. The decode line names the command and spells out its value, for example `CMD 0A37 ARPEGGIO +3 +7`.

**Beat repeat (`0B`)** records the track's sound for one slice from the step it is on (after the track's rack, so its effects and echoes are in it), then plays that slice again in place of the track, as many times as asked, and lets the track carry on. `0B 33` on a snare: the snare, then the same 1/16 twice more. The slice follows the tempo; it is at most a second long. It differs from `0R`, which restarts the note itself: `0B` loops what came out, effects and all.

Inside a **table**, `ZB x` jumps to row x of the table, `0C` and `0X` act on that tick, `0S` acts only on a tick where a note starts or retriggers, and `0Q`, `0Y` and `0G` do nothing (the decode line says so).

The chance command repeats the same way every time a project plays: it uses the project's random seed.

---

## 4b. Effects

Every parameter maps `00`–`FF` onto its own range and glides over 5 ms when it changes, so FX‑column moves never click. A parameter's number is its FX‑column address within the slot.

<!-- effects:begin (checked against the code by a test: one row per effect, parameters in order) -->
| Effect | Parameters |
|---|---|
| STRIP | 0 VOLUME · 1 PAN · 2 DELAY · 3 REVERB · 4 WIDTH |
| FILTER | 0 MODE · 1 CUTOFF · 2 RESONANCE |
| DRIVE | 0 GAIN · 1 TONE · 2 MIX · 3 OUTPUT |
| CRUSH | 0 BITS · 1 RATE · 2 MIX |
| EQ | 0 LOW · 1 MID · 2 MID FREQ · 3 HIGH |
| COMP | 0 THRESHOLD · 1 RATIO · 2 ATTACK · 3 RELEASE · 4 MAKEUP |
| CHORUS | 0 RATE · 1 DEPTH · 2 MIX · 3 FEEDBACK |
| DELAY | 0 TIME · 1 FEEDBACK · 2 MIX · 3 TONE |
| DUCK | 0 SOURCE · 1 AMOUNT · 2 THRESHOLD · 3 ATTACK · 4 RELEASE |
| TREM | 0 MODE · 1 RATE · 2 DEPTH · 3 SHAPE |
| GATE | 0 THRESHOLD · 1 ATTACK · 2 SUSTAIN · 3 RELEASE |
| RESO | 0 NOTE · 1 FOLLOW · 2 DECAY · 3 TONE · 4 MIX |
| PHASER | 0 MODE · 1 RATE · 2 DEPTH · 3 FEEDBACK · 4 MIX |
| DELAY | 0 TIME · 1 FEEDBACK · 2 TONE · 3 RETURN |
| REVERB | 0 SIZE · 1 DAMP · 2 PREDELAY · 3 RETURN |
| MASTER | 0 LOW · 1 MID · 2 MID FREQ · 3 HIGH · 4 DRIVE · 5 CEILING · 6 RELEASE · 7 VOLUME |
<!-- effects:end -->

- **FILTER:** low‑, high‑ or band‑pass, 20 Hz–20 kHz, resonance up to about +20 dB. Sweeping CUTOFF from the FX column is smooth.
- **DRIVE:** soft distortion with a tone control. **CRUSH:** fewer bits and a lower sample rate. At 1 bit only the sign is left: any sound, however quiet, becomes a square wave at half level. Silence (below −100 dB) stays silent.
- **EQ:** a bass shelf at 200 Hz, a movable mid band and a treble shelf at 5 kHz, each ±15 dB (`80` = flat).
- **DUCK:** turns this track down while another track sounds: sidechain ducking, for a bass or pad that dips with every kick. **SOURCE** is that track (1–8); A+Left/Right steps one track. It listens to the source's instruments themselves (before that track's own rack and volume), so a source with its volume down still ducks. The track goes down in step with the source's level up to **THRESHOLD**, and from there by **AMOUNT** (`FF`: silent). **ATTACK** is how fast it dips, **RELEASE** how fast it comes back. Any slot works, but put it last so it ducks what the other effects made.
- **TREM:** tremolo or autopan in time with the song. **MODE** LEVEL moves the volume, PAN moves it between the speakers. **RATE** is a note value at the playing tempo (1/1 to 1/64, dotted `.` and triplet `T`), so it stays in time when the tempo or a `ZT` changes; every play starts it from the top. **DEPTH** is how far it moves, **SHAPE** SINE, TRI, SQUARE or SAW (the square and saw are softened over 2 ms so they never click). It differs from the `0T` command, which wobbles one note at a speed of its own.
- **GATE:** a gate and a transient shaper. **ATTACK** lifts (above `80`) or softens (below) the start of every sound, **SUSTAIN** its body, each up to 12 dB: punchier or roomier drums. **THRESHOLD** above `00` closes the gate when the sound falls under it, over **RELEASE**. At its defaults it changes nothing.
- **RESO:** a resonator. The sound rings at **NOTE** (A+Left/Right a semitone), or with **FOLLOW** ON at the note the track is playing. **DECAY** is how long the ring lasts, **TONE** how bright it stays, **MIX** dry to ringing. Drums and noise through it become pitched metal and plucks.
- **PHASER:** **MODE** PHASER sweeps notches through the sound (six stages, 200 Hz–4 kHz), FLANGER a short delay (0.5–8 ms) for the jet sweep. **RATE**, **DEPTH**, **FEEDBACK** (stronger, more resonant) and **MIX**.
- **COMP:** evens out levels. **CHORUS:** width and movement. **DELAY:** echoes from 10 to 500 ms, darker with each repeat. Its MIX sets how loud the echoes are, added on top of the dry sound; at `FF` the dry sound stays at full level (the other MIX controls cross‑fade from dry to wet).
- Strip **PAN** `80` is centre; **WIDTH** `00` folds the track to mono. The strip's **DELAY** and **REVERB** send the track to the shared delay and reverb. The second DELAY and REVERB rows are those two effects themselves, shared by every track (FX slots `9` and `A`), not to be confused with the DELAY effect for a rack slot; **MASTER** is FX slot `B`.

---

## 5. Selecting, copying and cloning

On the Song, Chain, Phrase and Table screens:

1. **SELECT + B** starts a selection at the cursor. Move to stretch it. Press **SELECT + B** again to select everything.
2. **B** copies it, or **B + A** cuts it (copies, then clears).
3. Move somewhere else and press **SELECT + A** to paste at the cursor row.

A paste keeps its columns: copied commands land in the CMD column. On the Song screen a paste starts at the cursor's track. Each screen keeps its own clipboard.

**Clone** gives something a copy of its own, so you can change it without changing the original:
- On the **Song** screen, **SELECT + R** (deep) replaces the chain under the cursor with a new copy, and copies its phrases too. **SELECT + L** (shallow) copies the chain only; its steps still play the same phrases.
- On the **Chain** screen, **SELECT + L/R** gives the step its own copy of its phrase.

Clones use the first chain or phrase that is empty and not used anywhere.

---

## 6. Undo

**B + L** undoes and **B + R** redoes. One button action is one step, so a paste or a clone undoes in one press. The right panel shows `UNDO` (or `REDO`) and, below it, what changed: `PHR 05` (a phrase), `CHN`, `ROW` (a song row), `INS`, `TBL`, `GRV`, `SMP`, `WAVE`, `RACK` and its track, `MIXER` or `PROJ`. It shows `NO UNDO` when there is nothing left to undo. Loading a project or starting a new one clears the history.

The **History** screen (the end of the top row: from Song SELECT+Up, then SELECT+Right twice; the mini‑map shows `H`) lists the steps: above the `NOW` line the ones B+R would redo, below it the ones B+L would undo, the next one marked `U`. Each line says what the step changed and how many changes it holds. It only shows; B+L and B+R work there as everywhere.

---

## 7. Playing

| Where | START plays |
|---|---|
| Song | the song from the cursor row (LIVE mode: queues the cell's chain; B + START the row) |
| Chain | this chain, looping, on its track |
| Phrase | this phrase, looping, on its track |
| Instrument | one note at the instrument's root |
| Table | one note with the table running |
| anywhere | **SELECT + START**: the whole song |

The left panel, under the scope and meter, shows the tempo, the note each track is sounding, and the play mode (SONG, LIVE, CHAIN, PHRASE or TABLE).

---

## 8. Projects and samples

A project is a folder: `slot-NN/project.trk` plus `samples/`.

**Where your files live.** GlyphBox keeps everything in the folder it runs from, so a copy on a USB stick or in any folder takes its work with it:

| Beside the app | What |
|---|---|
| `settings.txt` | the Settings screen's choices |
| `projects/` | the slots (`slot-NN/`) and unsaved work (`autosave/`) |
| `exports/` | exports, unless EXPORT WHERE says otherwise |
| `demos/` | the demo songs (on macOS inside `GlyphBox.app`) |

On macOS "beside the app" means next to `GlyphBox.app`; keep it in its own folder (the zip unpacks into one). If that folder can't be written (the app is in Program Files, on a read-only drive, or macOS runs it from a quarantine copy until you move it), the files go to your user data folder instead: `%APPDATA%\NoxBright\GlyphBox` on Windows, `~/Library/Application Support/NoxBright/GlyphBox` on macOS, `~/.local/share/NoxBright/GlyphBox` on Linux and the Steam Deck. The app prints where it keeps them when it starts (`data:`, `projects:`, `exports:`).
- **Saving** copies every sample the song uses into `samples/`, so the folder can be moved to another computer.
- The starter kit's sounds (`KIT:` names) are made by the program and never stored.
- If a sample is missing when you load, its slot stays silent and a warning tells you which file is missing.
- **Autosave:** while you have unsaved changes, the song is written every 10 seconds (change it on the Settings screen) to an `autosave` folder next to your slots, never over your own saves. If the app crashes or is closed without saving, the next start offers the work back (RECOVER on the Project screen). At most the last 10 seconds of edits are lost. Saving, loading or starting a new project clears it.
- **Backups:** each save keeps the file it replaces in `slot-NN/backups/`: `project-1.trk` is the previous save, up to `project-5.trk`. Saving the same song again adds none. To go back, copy a backup over `project.trk` (in‑app browsing of backups comes later).

---

## 9. Command line

Options override the Settings screen for that run only; they are never saved.

| Option | |
|---|---|
| `--settings FILE` | read and write settings in FILE instead of the `settings.txt` beside the app |
| `--projects DIR` | where project slots are saved |
| `--samples DIR` | where the File screen opens |
| `--open-slot N` | open project slot N at start |
| `--autosave-seconds S` | autosave every S seconds (`0`: off) |
| `--list-midi` | show the MIDI ports and quit |
| `--midi-out PORT` | send MIDI clock and the MIDI instruments' notes to PORT (its number, or part of its name) |
| `--no-midi-clock` | with `--midi-out`: send only the notes |
| `--midi-in PORT` | follow MIDI clock from PORT |
| `--midi-offset MS` | send clock MS milliseconds later (negative: earlier), if another device sounds ahead of or behind the tracker |
| `--capture FILE S` | record S seconds of what you hear, from the first time you press play, to a WAV |
| `--scale N`, `--fullscreen`, `--no-vsync` | window |
| `--no-audio` | run without sound |
| `--record FILE` / `--replay FILE` | record or replay the controller (`--realtime` replays at normal speed) |
| `--screenshot FILE` / `--final-shot FILE` | save the first / last frame |

**Headless rendering:** `glyphbox-render PROJECT.trk OUT.wav [--seconds S] [--row R] [--rate HZ]` plays a saved project and writes a WAV, without a window. `glyphbox-render PROJECT.trk --export DIR [--mix-only] [--bits 32|24|16]` exports it like the Project screen does.

---

## Typing a name

A on a **NAME** field (Project and Instrument screens) opens a grid of letters over the screen. The name shows in its place with a caret `_` where the next letter goes.

```
A B C D E F G H I J
K L M N O P Q R S T
U V W X Y Z - . ! ?
0 1 2 3 4 5 6 7 8 9
SPACE   DEL   OK
```

- **D-pad** moves over the grid (it wraps round at the edges).
- **A** types the letter under the cursor, or presses SPACE, DEL or OK. When the name is full, the bottom line says `FULL`.
- **B** deletes the last letter.
- **R** jumps to OK, **L** back to the letters.
- **OK** keeps the name (spaces at the end are dropped). One undo (B+L) brings the old name back.
- **B+A** cancels and leaves the name as it was. Leaving the screen also cancels.

Projects are still saved to numbered slots: the name is a label shown beside the slot, not the folder's name.

## Not yet

These are planned but not built yet:
- resuming from the middle of the song when a master sends Continue (it starts from the top);
- auditioning a file before importing it;
- typing names on the keyboard (the letter grid works with the keyboard's pad keys);
- opening a backup from inside the app (copy it over `project.trk` for now).
