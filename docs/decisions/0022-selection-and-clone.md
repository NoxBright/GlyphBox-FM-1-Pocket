# 0022. Selection, copy, paste and clone
Date: 2026-11-20 · Status: accepted

## Context
DESIGN §3.2 reserved SELECT+B for "start selection; then B = copy, A = paste", but the grammar had no paste or clone action. Plain A already means "insert the last value" on an empty field, so it can't also paste. M2.4 needed exact gestures, block shapes, paste rules and clone semantics, all controller-only.

## Options
- **Paste:** plain A while a clipboard exists (clashes with insert), or SELECT+A (as in LSDJ).
- **Clone:** a menu, a double press, or a dedicated chord. SELECT+L/R is free, since L/R alone step items.
- **Block shape:** whole rows only, or rows × column groups.
- **Where a paste lands:** at the cursor row in the copied columns, or at the cursor cell, shifting columns.

## Decision
- **Gestures:**
  - SELECT+B starts a selection at the cursor. Moving the cursor (D-pad, B+D-pad) stretches it, and SELECT+B again selects every row and column.
  - B copies, and B+A cuts (copy, then clear); both end the selection. Any other action just ends it without editing, and so does leaving the screen.
  - **SELECT+A pastes** at the cursor row (new grammar action `Paste`).
  - **SELECT+R clones deep, SELECT+L clones shallow** (new grammar action `Clone`, once per press, no repeat).
- **Blocks are rows × column groups:**
  - Phrase: note, instrument, volume, FX, CMD.
  - Chain: phrase, transpose.
  - Table: volume, transpose, FX, CMD.
  - Song: one group per track.
  - The two cells of an FX or CMD always go together.
- **A paste starts at the cursor row and keeps its columns**, so a copied CMD block lands in the CMD column; rows past the end are dropped. On the Song screen every column is a track, so there a paste starts at the cursor's track. Each screen keeps its own clipboard, so a phrase block can be pasted into any phrase, a table block into any table.
- **Clone:**
  - On the Song screen, a cell's chain is replaced by a copy in the first free chain. *Deep* also copies each phrase the chain plays into free phrases, and one source phrase used twice gets one copy. *Shallow* keeps the same phrases.
  - On the Chain screen, the step's phrase is replaced by a copy in the first free phrase.
  - "Free" means referenced by nothing and holding nothing (`engine/model/queries.hpp`).
  - If ids run out, nothing changes and the decode line says so; the free ids are all found before anything is written.
- **Feedback:** the selection is drawn in the Selection colour behind its cells. The decode line shows the number of rows selected plus a gesture hint, then the result ("COPIED 4 ROWS", "CHAIN 03 AND 2 PHRASES CLONED TO 07") until the next action.

## Consequences
Block edits are ordinary edit ops, many per action. Undo (M2.5) has to group the ops of one action so a paste undoes in one step. Transposing a selection with A+D-pad, as LSDJ does, is not included; a selection currently ignores value changes, and it can be added later without changing the gestures.
