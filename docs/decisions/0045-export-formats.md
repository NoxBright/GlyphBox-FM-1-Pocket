# 0045. Export formats: 24- and 16-bit WAV, and the mix alone
Date: 2026-11-23 · Status: accepted (M5.D5; extends decision 0033)

## Context
Export (decision 0033) writes 32‑bit float WAVs: the mix and, always, the stems. Float files are exact, but some players, phones and older tools don't open them, and a quick bounce doesn't need ten files. In the quality comparison each reviewer wanted a different export addition; the owner chose Gemini 4 Neon's: 16/24‑bit output with dither, and a mix‑only option (M5 phase D).

## Options
- **Where the choice lives:** in the project (a file format change), or in the app settings, as the export folder and autosave are.
- **Dither:** none (plain rounding), rectangular, or triangular (TPDF) at ±1 LSB; noise shaping.

## Decision
- Two app settings, on the Settings screen under EXPORT and in `settings.txt`: FORMAT (32‑bit float, the default; 24‑bit; 16‑bit) and STEMS (on, the default; off = `mix.wav` only). They are app settings, so the song file does not change.
- 24‑ and 16‑bit samples get TPDF dither of ±1 LSB before rounding, from a fixed‑seed generator per file, so the same export always gives the same bytes. No noise shaping.
- The engine still renders in float; conversion happens only in the file writer. `tracker-render --export` takes `--bits 32|24|16` beside `--mix-only`.

## Consequences
A unit test decodes 24‑ and 16‑bit mixes and checks every sample against the float mix within 1.5 LSB, that a second export is byte‑identical, and that mix‑only writes one file. The `settings_edit` golden screen gained the EXPORT rows. Defaults keep exports exactly as before.
