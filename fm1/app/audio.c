/* SPDX-License-Identifier: MIT */
/* GlyphBox for the FM-1: the sequencer, the voices and the engine, built for speed (fm1.toml o2; the rest is built for
 * size). They run from the flash: from RAM (plat.h PLAT_RAM_CODE) they were no faster (measured 2026-12-03, fm1-live
 * FM1_STRICT=1). */
#define PK_WAVES_READY                   /* the WAVE tables are made: tools/gen_waves.py */
#include "../core/pk_seq.c"
#include "../core/pk_voice.c"
#include "../core/pk_engine.c"
