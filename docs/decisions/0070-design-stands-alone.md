# 0070 — DESIGN.md stands on its own: no open decisions, no other applications

- **Status:** accepted (2026-11-26)
- **Replaces:** DESIGN §7 (reference projects) and §11 (open decisions)

## Context

DESIGN.md began as a plan written next to other trackers' source code, kept as reading
material in `reference/`. It named them throughout: as the model for the controls, the command
codes, the timing, the instrument types and the architecture to avoid, plus a section on what
to take from each. GlyphBox uses none of their code. Its §11 listed the first decisions to be
made; all of them were made long ago, and new ones are decision records.

## Decision

- DESIGN.md names no other application. The goal, pillar 3, the grammar heading, the command
  column, the timing model and the architecture notes say what GlyphBox does on their own terms;
  the instrument table loses its "Primary reference" column; the tech stack gives its own reasons.
- §7 (reference projects) and §11 (open decisions) are removed. The tech stack, the directory
  layout and the milestones are now §7, §8 and §9; decision 0002's pointer follows.
- The introduction no longer speaks of OPEN items: there are none.

## Consequences

- Earlier decision records keep their wording, references to other applications included
  (for example decision 0031 on DESIGN's old §7): they record what was true when they were written.
- `reference/` stays in the workspace, ignored by git, as reading material only.
