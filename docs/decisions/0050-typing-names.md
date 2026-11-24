# 0050 — Typing names with the pad

- **Status:** accepted (2026-11-24)
- **Replaces:** "text entry for names" in the backlog (decision 0025; PLAN.md M2 and M4 reviews)

## Context

The owner asked how to name a saved file. Projects are saved to numbered slots (decision 0025), and
the project and instrument names were shown but could not be changed: an imported sample named an
empty instrument, and a demo kept its own name. The SLOT line showed only `SAVED` or `EMPTY`, so
telling slots apart meant loading them. Everything in the app must work with a controller alone
(PLAN.md §2.2), and a physical keyboard is mapped onto the pad, so its letter keys are not free.

## Options

1. **Letters stepped with A + Up/Down** at a character cursor moved by Left/Right. Needs no new
   screen, but A + Left/Right already changes values everywhere else, and a long name takes many
   presses per letter.
2. **A letter grid** that opens over the screen: the D-pad moves over A–Z, 0–9 and a few signs,
   A types. Every letter is a few presses away, and the grammar keeps its meaning: A acts, B goes
   back (here: deletes), B + A cancels or clears.
3. **Typing on the keyboard.** Fastest at a desk, but letter keys are pad buttons (the KEYS
   setting can bind any of them), and a pad user would still need option 2.

## Decision

Option 2, as a shared widget (`ui::NameEditor`) used by the Project and Instrument screens.

- **NAME is a field** under TRANSPOSE (Project) and under TYPE (Instrument, every type). A opens
  the grid with the current name; B + A on the field clears the name.
- **The grid:** four rows (`A`–`J`, `K`–`T`, `U`–`Z - . ! ?`, `0`–`9`) and a key row SPACE, DEL,
  OK. The D-pad wraps in both directions. A types (nothing when the name is full: the decode line
  says FULL); B deletes the last letter; R jumps to OK, L back to the letters; B + A cancels.
- **OK keeps the name** as one edit, so one undo step brings the old name back. Trailing spaces
  are dropped. Leaving the screen, or an undo, cancels a name being typed.
- **Lengths** are the model's: 16 characters for a project, 12 for an instrument. Only capitals
  are offered, like the rest of the UI.
- **The SLOT line shows the name saved in that slot**, read from the slot's file and read again
  only when the file changes (`ProjectStore::savedName`), so browsing slots tells them apart.
- On the Project screen the grid covers SLOT to NEW; on the Instrument screen it covers the
  waveform. The name being typed shows in place, with a caret where the next letter goes.

## Consequences

- No file format change: the names were already stored.
- Moving down the Project and Instrument screens passes NAME, one more stop than before. Five golden
  recordings gained one press each, so they still show the same thing.
- Keyboard typing is not built. If the owner wants it, it can be added to the grid later (as
  keys that only type while the grid is open), without changing how the pad works.
- Slots stay numbered: the name is a label, not the folder's name, so renaming never moves files.
