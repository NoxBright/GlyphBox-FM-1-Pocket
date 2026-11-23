# 0043. Live mode: change at the next phrase
Date: 2026-11-23 · Status: accepted (M5.C2; extends decision 0036)

## Context
In live mode (decision 0036) a playing track changes at the end of its chain. Inside a chain of four or eight phrases, that can be a long wait. LittleGPTracker can also change at the next phrase. Two reviewers in the quality comparison proposed it (Gemini 4 Neon 6, GPT‑6.2 Sol 6); Gemini suggested pressing START twice. The owner put it in M5 phase C, as an option saved with the project.

## Options
- **A project setting** for when a single press takes effect (chain end or phrase end), saved in the file.
- **A second press** moves the queued change to the next phrase, so each cue chooses for itself; a third press cancels.
- Both.

## Decision
- START on a cell queues it as before, for the end of the chain. On a playing track, START again on what is queued moves the change to the end of the current phrase; a third press cancels. On an idle track the second press still cancels, since an idle track already starts on the lead track's phrase start.
- It works for a queued chain and a queued stop alike. NEXT under the Song grid shows `AT PHRASE`.
- **No project setting for now.** With the choice made per cue, a saved default would only change what one press means, and it would need a new field in the file format. This departs from the M5 plan's wording ("saved with the project"). The owner can still ask for it; it would be a separate change.

## Consequences
A unit test checks a change and a stop taking effect a phrase before the chain's end; the controls test checks the queue, phrase and cancel presses. Songs and files are unchanged.
