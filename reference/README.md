# Reference projects

Read‑only source used as reference and as a parts bin (see DESIGN.md §7).
These folders are **not committed** and **not built**. To recreate them, download each project into this folder:

| Folder | Project | Upstream | Licence |
|---|---|---|---|
| `LittleGPTracker-master/` | LittleGPTracker | *URL not recorded in the download; add it here* (copyright: Discodirt) | BSD‑3‑Clause |
| `openmpt-master/` | OpenMPT | https://openmpt.org/ | BSD‑3‑Clause |
| `trackerboy-develop/` | Trackerboy (Qt UI only; the engine is the separate libtrackerboy) | https://github.com/stoneface86/trackerboy | MIT |

Rules:
- Never edit files here. To use code from a reference project, copy it into the main source tree, keep its licence header, and add it to `THIRD_PARTY.md`.
- Nothing in the build may include a path under `reference/`.
