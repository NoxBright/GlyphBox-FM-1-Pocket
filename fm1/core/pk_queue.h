/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: the requests from the screens (the main loop) to the engine (the audio interrupt). A ring of whole
 * requests, one writer and one reader: the main loop writes a request, then publishes it by moving `head`; the
 * interrupt reads only what is published, then frees it by moving `tail`. Neither waits, nothing is allocated.
 *
 * A full ring (the interrupt has not run for a while): STOP and RELEASE are never lost. Each is held on the main
 * loop's side, a second of the same kind merged into it, and sent before any newer request as soon as there is room
 * (pk_queue_flush, every frame). Anything else (play, a note to hear) is dropped and counted: while a STOP or RELEASE
 * waits, newer requests are dropped too, so none overtakes it.
 *
 * A request carries the queue's generation when it was sent. Replacing the song (LOAD, NEW SONG) moves the generation
 * on (pk_queue_new_song): a play or a note sent before is stale then, and the interrupt drops it (pk_queue_stale), so
 * the new song stays quiet until a request made for it. */
#ifndef GLYPHBOX_POCKET_QUEUE_H
#define GLYPHBOX_POCKET_QUEUE_H

#include <stdint.h>

#if defined(_MSC_VER) && !defined(__clang__)
#include <intrin.h>
#define PK_BARRIER() _ReadWriteBarrier()
#else
#define PK_BARRIER() __asm__ __volatile__("" ::: "memory")   /* one core: the compiler must keep the order */
#endif

enum { PK_REQ_STOP = 1, PK_REQ_SONG, PK_REQ_PHRASE, PK_REQ_NOTE, PK_REQ_RELEASE };
enum { PK_QUEUE_SIZE = 16 };              /* a power of two */

typedef struct {
    uint8_t kind;                         /* PK_REQ_* */
    uint8_t track;                        /* PHRASE, NOTE: the track */
    uint8_t id;                           /* SONG: the row; PHRASE: the phrase */
    uint8_t instrument;                   /* NOTE: the instrument */
    int16_t note;                         /* NOTE: the note */
    uint8_t gen;                          /* the queue's generation when sent (pk_queue_send fills it) */
} PkRequest;

typedef struct {
    PkRequest slot[PK_QUEUE_SIZE];
    volatile uint32_t head;               /* written by the main loop only */
    volatile uint32_t tail;               /* written by the interrupt only */
    volatile uint8_t gen;                 /* the song's generation: moved on by the main loop when the song is replaced */
    uint8_t held_stop, held_release;      /* the main loop's: waiting for room */
    uint32_t dropped;                     /* the main loop's: requests dropped for want of room */
} PkQueue;

static inline int pk_queue_push_(PkQueue *q, const PkRequest *r)
{
    const uint32_t h = q->head;
    if (h - q->tail >= PK_QUEUE_SIZE)
        return -1;
    q->slot[h & (PK_QUEUE_SIZE - 1)] = *r;
    PK_BARRIER();                         /* the request whole before it is published */
    q->head = h + 1u;
    return 0;
}

/* Main loop: sends a STOP or RELEASE held for want of room. 0 when nothing is held any more. */
static inline int pk_queue_flush(PkQueue *q)
{
    PkRequest r = {0, 0, 0, 0, 0, 0};
    r.gen = q->gen;
    if (q->held_stop) {
        r.kind = PK_REQ_STOP;
        if (pk_queue_push_(q, &r))
            return -1;
        q->held_stop = 0;
    }
    if (q->held_release) {
        r.kind = PK_REQ_RELEASE;
        if (pk_queue_push_(q, &r))
            return -1;
        q->held_release = 0;
    }
    return 0;
}

/* Main loop: one request. 0 sent; 1 held (STOP, RELEASE: sent later, in order); -1 dropped. */
static inline int pk_queue_send(PkQueue *q, const PkRequest *req)
{
    PkRequest stamped = *req;
    const PkRequest *r = &stamped;
    stamped.gen = q->gen;
    const int critical = r->kind == PK_REQ_STOP || r->kind == PK_REQ_RELEASE;
    if (pk_queue_flush(q) == 0 && pk_queue_push_(q, r) == 0)
        return 0;
    if (critical) {
        if (r->kind == PK_REQ_STOP)
            q->held_stop = 1;
        else
            q->held_release = 1;
        return 1;
    }
    q->dropped++;
    return -1;
}

/* Main loop, with the interrupt kept out (plat_lock), as the song is replaced: what was sent before goes stale. */
static inline void pk_queue_new_song(PkQueue *q) { q->gen = (uint8_t)(q->gen + 1u); }

/* Interrupt: a request for a song since replaced (a play or a note: STOP and RELEASE are never stale). */
static inline int pk_queue_stale(const PkQueue *q, const PkRequest *r)
{
    return r->gen != q->gen && r->kind != PK_REQ_STOP && r->kind != PK_REQ_RELEASE;
}

/* Interrupt: the oldest request, if any: 1 and *r, else 0. */
static inline int pk_queue_take(PkQueue *q, PkRequest *r)
{
    const uint32_t t = q->tail;
    if (q->head == t)
        return 0;
    PK_BARRIER();                         /* head read before the slot */
    *r = q->slot[t & (PK_QUEUE_SIZE - 1)];
    PK_BARRIER();                         /* the slot read before it is freed */
    q->tail = t + 1u;
    return 1;
}

#endif
