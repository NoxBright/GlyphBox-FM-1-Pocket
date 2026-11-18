# Tracker

An LSDJ‑inspired music tracker for desktop, played with a game controller.
8 tracks · samples and chip‑style instruments · per‑track effect racks · 320×180 pixel display.

**Status:** pre‑alpha. Milestone M0 (Foundation) in progress. Nothing to run yet.

## Documents

| Read this | For |
|---|---|
| [DESIGN.md](DESIGN.md) | What we're building, and the rules it must follow |
| [PLAN.md](PLAN.md) | v1 scope, milestones, Definition of Done, how decisions are made |
| [BACKLOG.md](BACKLOG.md) | Ideas parked for later |
| [docs/decisions/](docs/decisions/) | One record per decision |
| [THIRD_PARTY.md](THIRD_PARTY.md) | Borrowed code, assets and dependencies, with licences |

## Layout

```
app/  platform/  ui/  engine/   source (from M0.2)
assets/                         fonts, palettes, default kit
tools/                          build-time asset scripts
docs/                           decision records, manual
reference/                      reference trackers (local only, not committed)
```

## Licence

MIT. See [LICENSE](LICENSE). The UI font *Torrent* is CC0.
