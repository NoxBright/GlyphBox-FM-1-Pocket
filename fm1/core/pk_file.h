/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: songs kept. A song as bytes (a format of its own, the same from any compiler), and the slots that
 * keep them in a flash: each slot two copies, a save going to the older one and made current last, so a save cut short
 * (the power gone) leaves the song saved before. Portable C11: the FM-1 app gives it fm1-base's data area; the desktop
 * tests a flash in memory that programs as NOR does.
 *
 * The song, version 2 (all multi-byte numbers little-endian):
 *   0   "GBPK", version 2, the bytes of an instrument (85), of the mix (87), 0
 *   8   tempo (2), transpose, theme, name (12), seed (4)
 *   28  rows: 64 x 8 phrase ids
 *   540 phrases: 128 x 16 steps of note, instrument, volume, flags, command, value
 *       instruments: 32 x (type, volume, shape, sweep, fine, crush, attack, decay, sustain, release, repeat,
 *       lfo shape, rate, sync, name (8), 0; filter mode, cutoff, resonance, key tracking, pitch amount, pitch
 *       time, glide, pan; the engine's 12 bytes; env 2 a d s r, lfo 2 shape rate sync; the matrix, 5 sources x
 *       7 destinations, source by source)
 *       the mix: volume, pan, filter, cutoff, resonance, drive, tone, send (8 each), mute, master, delay time,
 *       feedback, tone, return; then the drive's mix and output (8 each: songs saved before them have a 70-byte
 *       mix, read with those at their defaults); then delay sync (an 86-byte mix: off)
 * A later version 2 may make an instrument or the mix longer; a reader takes the fields it knows and gives the rest
 * their defaults.
 *
 * Version 1 (read, not written): the same but for the instrument: type .. repeat as above, then lfo target, shape,
 * rate, depth, sync, name (8), 0 (25 bytes); then filter mode, cutoff, resonance, key tracking, mod type, env 2
 * a d s r, lfo 2 shape rate depth sync, route dests (2), amounts (2), pitch amount, pitch time, glide, pan (46).
 * Its LFO target and depth, and its routes from ENV 2 or LFO 2, become cells of the matrix. */
#ifndef GLYPHBOX_POCKET_FILE_H
#define GLYPHBOX_POCKET_FILE_H

#include "pocket.h"

#ifdef __cplusplus
extern "C" {
#endif

/* the mix as written now (87: the drive's mix and output, then delay sync, added), and the shortest a reader takes (70) */
/* an instrument as written now (85), and the shortest of version 2 a reader takes; version 1's (46, and 25) */
enum { PK_FILE_VERSION = 2, PK_FILE_INSTRUMENT = 85, PK_FILE_INSTRUMENT_FIRST = 85, PK_FILE_MIX = 87,
       PK_FILE_MIX_FIRST = 70, PK_FILE_V1_INSTRUMENT = 46, PK_FILE_V1_INSTRUMENT_FIRST = 25 };
/* the bytes of a song as written now */
#define PK_FILE_BYTES (28u + (uint32_t)PK_ROWS * PK_TRACKS + (uint32_t)PK_PHRASES * PK_STEPS * 6u + \
                       (uint32_t)PK_INSTRUMENTS * PK_FILE_INSTRUMENT + PK_FILE_MIX)

/* The song as bytes, handed to put in pieces of at most 256 (no big buffer needed). Returns the bytes. */
typedef void (*PkPut)(void *ctx, const uint8_t *bytes, uint32_t n);
uint32_t pk_song_write(const PkSong *s, PkPut put, void *ctx);

/* A song from bytes: 0, or -1 when they are no song (s untouched). Values out of range become empty or their
 * defaults: a song read is always one the Pocket plays. */
int pk_song_read(PkSong *s, const uint8_t *in, uint32_t n);
/* Its name only (13 bytes, ended): 0, or -1 when no song. */
int pk_song_read_name(const uint8_t *in, uint32_t n, char *name);

uint32_t pk_crc32(uint32_t crc, const uint8_t *p, uint32_t n);   /* zlib's crc32(crc, p, n) */

/* ---- the slots ---- */

/* A flash: read in place, erase a 4 KiB sector, program (bits from 1 to 0 only). 0 = done. */
typedef struct {
    const uint8_t *(*data)(uint32_t off);
    int (*erase)(uint32_t off);
    int (*write)(uint32_t off, const void *src, uint32_t n);
} PkFlash;

/* PK_STORE_SLOTS slots from `base` (4 KiB aligned), each two copies of PK_STORE_COPY bytes. */
enum { PK_STORE_SLOTS = 4, PK_STORE_COPY = 0x4000, PK_STORE_HEAD = 32 };
#define PK_STORE_BYTES ((uint32_t)PK_STORE_SLOTS * 2u * PK_STORE_COPY)

/* The slot's song saved last, in place (its bytes: *n), or 0 if none. */
const uint8_t *pk_store_song(const PkFlash *f, uint32_t base, int slot, uint32_t *n);
/* Saves the song to the slot: 0, or -1 (the song saved before is kept). */
int pk_store_save(const PkFlash *f, uint32_t base, int slot, const PkSong *s);
/* The slot saved to last of all, or -1 if none has a song. */
int pk_store_latest(const PkFlash *f, uint32_t base);

#ifdef __cplusplus
}
#endif

#endif
