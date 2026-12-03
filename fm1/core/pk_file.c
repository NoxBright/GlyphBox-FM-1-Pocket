/* SPDX-License-Identifier: MIT */
/* GlyphBox Pocket: songs as bytes, and the slots in a flash (pk_file.h). */
#include "pk_file.h"

uint32_t pk_crc32(uint32_t crc, const uint8_t *p, uint32_t n)
{
    crc = ~crc;
    while (n--) {
        crc ^= *p++;
        for (int k = 0; k < 8; k++)
            crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
    }
    return ~crc;
}

/* ---- writing: bytes gathered 256 at a time ---- */

typedef struct {
    PkPut put;
    void *ctx;
    uint8_t buf[256];
    uint32_t n, total;
} PkfOut;

static void pkf_out_byte(PkfOut *o, uint8_t b)
{
    o->buf[o->n++] = b;
    o->total++;
    if (o->n == sizeof o->buf) {
        o->put(o->ctx, o->buf, o->n);
        o->n = 0;
    }
}

static void pkf_out_bytes(PkfOut *o, const void *p, uint32_t n)
{
    const uint8_t *b = (const uint8_t *)p;
    while (n--)
        pkf_out_byte(o, *b++);
}

uint32_t pk_song_write(const PkSong *s, PkPut put, void *ctx)
{
    PkfOut o;
    o.put = put;
    o.ctx = ctx;
    o.n = o.total = 0;
    static const uint8_t head[8] = {'G', 'B', 'P', 'K', PK_FILE_VERSION, PK_FILE_INSTRUMENT, PK_FILE_MIX, 0};
    pkf_out_bytes(&o, head, 8);
    pkf_out_byte(&o, (uint8_t)(s->tempo & 0xFFu));
    pkf_out_byte(&o, (uint8_t)(s->tempo >> 8));
    pkf_out_byte(&o, (uint8_t)s->transpose);
    pkf_out_byte(&o, s->theme);
    pkf_out_bytes(&o, s->name, PK_SONG_NAME);
    for (int k = 0; k < 4; k++)
        pkf_out_byte(&o, (uint8_t)(s->seed >> (8 * k)));
    pkf_out_bytes(&o, s->rows, PK_ROWS * PK_TRACKS);
    for (int p = 0; p < PK_PHRASES; p++)
        for (int i = 0; i < PK_STEPS; i++) {
            const PkStep *st = &s->phrases[p].steps[i];
            const uint8_t b[6] = {st->note, st->instrument, st->volume, st->flags, st->cmd, st->cmd_value};
            pkf_out_bytes(&o, b, 6);
        }
    for (int i = 0; i < PK_INSTRUMENTS; i++) {
        const PkInstrument *in = &s->instruments[i];
        const uint8_t b[14] = {in->type,   in->volume,  in->shape,  (uint8_t)in->sweep, (uint8_t)in->fine,
                               in->crush,  in->attack,  in->decay,  in->sustain,        in->release,
                               in->repeat, in->lfo_shape, in->lfo_rate, in->lfo_sync};
        pkf_out_bytes(&o, b, 14);
        pkf_out_bytes(&o, in->name, PK_NAME);
        pkf_out_byte(&o, 0);
        const uint8_t ed[8] = {in->flt_mode, in->flt_cutoff, in->flt_reso, in->flt_key, (uint8_t)in->pitch_amt,
                               in->pitch_time, in->glide, (uint8_t)in->pan};
        pkf_out_bytes(&o, ed, 8);
        pkf_out_bytes(&o, in->engine, PK_ENGINE_BYTES);
        const uint8_t mod[7] = {in->env2_a, in->env2_d, in->env2_s, in->env2_r, in->lfo2_shape, in->lfo2_rate,
                                in->lfo2_sync};
        pkf_out_bytes(&o, mod, 7);
        pkf_out_bytes(&o, in->matrix, PK_MX_SOURCES * PK_MX_DESTS);
    }
    const PkMix *m = &s->mix;
    pkf_out_bytes(&o, m->volume, PK_TRACKS);
    pkf_out_bytes(&o, m->pan, PK_TRACKS);
    pkf_out_bytes(&o, m->filter, PK_TRACKS);
    pkf_out_bytes(&o, m->cutoff, PK_TRACKS);
    pkf_out_bytes(&o, m->resonance, PK_TRACKS);
    pkf_out_bytes(&o, m->drive, PK_TRACKS);
    pkf_out_bytes(&o, m->tone, PK_TRACKS);
    pkf_out_bytes(&o, m->send, PK_TRACKS);
    const uint8_t tail[6] = {m->mute, m->master, m->delay_time, m->delay_feedback, m->delay_tone, m->delay_return};
    pkf_out_bytes(&o, tail, 6);
    pkf_out_bytes(&o, m->drive_mix, PK_TRACKS);
    pkf_out_bytes(&o, m->drive_out, PK_TRACKS);
    pkf_out_byte(&o, m->delay_sync);
    if (o.n)
        put(ctx, o.buf, o.n);
    return o.total;
}

/* ---- reading ---- */

/* The song's pkf_layout from its head: 0, or -1 when the bytes are no song this reader knows. */
static int pkf_layout(const uint8_t *in, uint32_t n, uint32_t *inst_len, uint32_t *mix_len)
{
    if (!in || n < 28u || in[0] != 'G' || in[1] != 'B' || in[2] != 'P' || in[3] != 'K' ||
        (in[4] != 1 && in[4] != PK_FILE_VERSION))
        return -1;
    *inst_len = in[5];
    *mix_len = in[6];
    const uint32_t first = in[4] == 1 ? PK_FILE_V1_INSTRUMENT_FIRST : PK_FILE_INSTRUMENT_FIRST;
    if (*inst_len < first || *mix_len < PK_FILE_MIX_FIRST)  /* shorter than the first: not one */
        return -1;
    const uint32_t want = 28u + PK_ROWS * PK_TRACKS + PK_PHRASES * PK_STEPS * 6u + PK_INSTRUMENTS * *inst_len + *mix_len;
    return n == want ? 0 : -1;
}

static char pkf_name_char(uint8_t c) { return c >= 0x20u && c < 0x7Fu ? (char)c : 0; }

static void pkf_read_name(char *out, const uint8_t *in, int n)
{
    int end = 0;
    for (int i = 0; i < n; i++) {
        out[i] = end ? 0 : pkf_name_char(in[i]);
        end = end || !out[i];
    }
}

int pk_song_read_name(const uint8_t *in, uint32_t n, char *name)
{
    uint32_t il, ml;
    if (pkf_layout(in, n, &il, &ml))
        return -1;
    pkf_read_name(name, in + 12, PK_SONG_NAME);
    name[PK_SONG_NAME] = 0;
    return 0;
}

static uint8_t pkf_below(uint8_t v, unsigned max, uint8_t otherwise) { return v < max ? v : otherwise; }

static float pkf_sqrt(float x)                          /* (no libm here) Newton's, from above */
{
    if (x <= 0.0f)
        return 0.0f;
    float r = x > 1.0f ? x : 1.0f;
    for (int k = 0; k < 24; k++)
        r = 0.5f * (r + x / r);
    return r;
}

static int8_t pkf_amount(uint8_t b) { return (int8_t)(b == 0x80u ? 0x81u : b); }   /* -127..127 */

/* a matrix cell plus an amount (-1..1 of full), kept in range */
static void pkf_add_cell(PkInstrument *in, int src, int dst, float amount)
{
    float a = (float)in->matrix[src][dst] + amount * 127.0f;
    a = a < -127.0f ? -127.0f : a > 127.0f ? 127.0f : a;
    in->matrix[src][dst] = (int8_t)(a < 0.0f ? a - 0.5f : a + 0.5f);
}

/* Version 1's LFO target and depth, and its modulator (ENV 2 or LFO 2) with two routes, as matrix cells that sound
 * the same (near enough: an amount has 127 steps). LFO 2's depth scales its routes; a route to LFO 1's rate has
 * no cell and is gone. */
static void pkf_v1_matrix(PkInstrument *in, const uint8_t *p, int has_edit)
{
    enum { V1_PITCH = 1, V1_VOLUME, V1_CUTOFF, V1_PAN, V1_DUTY };          /* the LFO's targets */
    enum { R_PITCH = 1, R_CUTOFF, R_VOLUME, R_PAN, R_TIMBRE };               /* the routes' */
    const float depth = (float)p[14] / 255.0f;
    switch (p[11]) {
    case V1_PITCH: pkf_add_cell(in, PK_SRC_LFO1, PK_DST_PITCH, depth); break;   /* 12 x depth^2 either way */
    case V1_VOLUME: pkf_add_cell(in, PK_SRC_LFO1, PK_DST_VOLUME, depth); break;
    case V1_CUTOFF: pkf_add_cell(in, PK_SRC_LFO1, PK_DST_CUTOFF, depth * (4.0f / 6.0f)); break;   /* 4 octaves */
    case V1_PAN: pkf_add_cell(in, PK_SRC_LFO1, PK_DST_PAN, depth); break;
    case V1_DUTY:
        if (in->type == PK_PULSE)
            pkf_add_cell(in, PK_SRC_LFO1, PK_DST_ENG1, depth);
        break;
    default: break;
    }
    if (!has_edit)
        return;
    const uint8_t *e = p + 25;
    const int lfo = e[4] != 0;
    const int src = lfo ? PK_SRC_LFO2 : PK_SRC_ENV2;
    const float scale = lfo ? (float)e[11] / 255.0f : 1.0f;
    for (int r = 0; r < 2; r++) {
        const float a = (float)pkf_amount(e[15 + r]) / 127.0f * scale;
        if (a == 0.0f)
            continue;
        switch (e[13 + r]) {
        case R_PITCH: pkf_add_cell(in, src, PK_DST_PITCH, a < 0.0f ? -pkf_sqrt(-a) : pkf_sqrt(a)); break;   /* was 12 x a */
        case R_CUTOFF: pkf_add_cell(in, src, PK_DST_CUTOFF, a); break;
        case R_VOLUME: pkf_add_cell(in, src, PK_DST_VOLUME, a); break;
        case R_PAN: pkf_add_cell(in, src, PK_DST_PAN, a); break;
        case R_TIMBRE:
            if (in->type == PK_PULSE)
                pkf_add_cell(in, src, PK_DST_ENG1, a);
            break;
        default: break;
        }
    }
}

int pk_song_read(PkSong *s, const uint8_t *in, uint32_t n)
{
    uint32_t il, ml;
    if (pkf_layout(in, n, &il, &ml))
        return -1;
    pk_song_clear(s);
    const uint8_t *p = in + 8;
    unsigned tempo = (unsigned)p[0] | (unsigned)p[1] << 8;
    s->tempo = (uint16_t)(tempo < PK_MIN_TEMPO ? PK_MIN_TEMPO : tempo > PK_MAX_TEMPO ? PK_MAX_TEMPO : tempo);
    s->transpose = (int8_t)p[2];
    s->theme = p[3];                                      /* the screens take it modulo their themes */
    pkf_read_name(s->name, p + 4, PK_SONG_NAME);
    s->seed = (uint32_t)p[16] | (uint32_t)p[17] << 8 | (uint32_t)p[18] << 16 | (uint32_t)p[19] << 24;
    p = in + 28;
    for (int r = 0; r < PK_ROWS; r++)
        for (int t = 0; t < PK_TRACKS; t++, p++)
            s->rows[r][t] = pkf_below(*p, PK_PHRASES, PK_EMPTY);
    for (int ph = 0; ph < PK_PHRASES; ph++)
        for (int i = 0; i < PK_STEPS; i++, p += 6) {
            PkStep *st = &s->phrases[ph].steps[i];
            st->note = p[0] < PK_NOTES || p[0] == PK_NOTE_OFF ? p[0] : PK_NOTE_EMPTY;
            st->instrument = pkf_below(p[1], PK_INSTRUMENTS, PK_EMPTY);
            st->volume = p[2];
            st->flags = (uint8_t)(p[3] & PK_HAS_VOLUME);
            st->cmd = pkf_below(p[4], PK_COMMANDS, PK_CMD_NONE);
            st->cmd_value = st->cmd ? p[5] : 0;
        }
    const int v1 = in[4] == 1;
    for (int i = 0; i < PK_INSTRUMENTS; i++, p += il) {
        PkInstrument *in_ = &s->instruments[i];
        const uint8_t type = pkf_below(p[0], PK_TYPES, PK_NONE);
        *in_ = pk_instrument(type, 0);                    /* the defaults of what an older song has not */
        in_->type = type;                                 /* (an empty one's fields kept too, as they were) */
        in_->volume = p[1];
        in_->shape = type == PK_PULSE ? (p[2] ? p[2] : 1)
                   : type == PK_WAVE  ? pkf_below(p[2], PK_WAVE_SHAPES, 0)
                   : type == PK_NOISE ? pkf_below(p[2], PK_NOISE_MODES, 0)
                                      : p[2];
        in_->sweep = type == PK_PULSE || !v1 ? (int8_t)p[3] : 0;   /* (version 1: a pulse's only) */
        in_->fine = (int8_t)p[4];
        in_->crush = pkf_below(p[5], 16, 0);
        in_->attack = p[6];
        in_->decay = p[7];
        in_->sustain = p[8];
        in_->release = p[9];
        in_->repeat = p[10] ? 1 : 0;
        if (v1) {
            in_->lfo_shape = pkf_below(p[12], PK_LFO_SHAPES, 0);
            in_->lfo_rate = p[13];
            in_->lfo_sync = p[15] ? 1 : 0;
            pkf_read_name(in_->name, p + 16, PK_NAME);
            if (il >= PK_FILE_V1_INSTRUMENT) {            /* the EDIT page's (before them: pk_instrument's defaults) */
                const uint8_t *e = p + 25;
                in_->flt_mode = pkf_below(e[0], PK_FILTER_MODES, PK_FILTER_OFF);
                in_->flt_cutoff = e[1];
                in_->flt_reso = e[2];
                in_->flt_key = e[3];
                in_->env2_a = e[5], in_->env2_d = e[6], in_->env2_s = e[7], in_->env2_r = e[8];
                in_->lfo2_shape = pkf_below(e[9], PK_LFO_SHAPES, 0);
                in_->lfo2_rate = e[10];
                in_->lfo2_sync = e[12] ? 1 : 0;
                const int pa = (int8_t)e[17];
                in_->pitch_amt = (int8_t)(pa < -48 ? -48 : pa > 48 ? 48 : pa);
                in_->pitch_time = e[18];
                in_->glide = e[19];
                in_->pan = pkf_amount(e[20]);
            }
            pkf_v1_matrix(in_, p, il >= PK_FILE_V1_INSTRUMENT);
            continue;
        }
        in_->lfo_shape = pkf_below(p[11], PK_LFO_SHAPES, 0);
        in_->lfo_rate = p[12];
        in_->lfo_sync = p[13] ? 1 : 0;
        pkf_read_name(in_->name, p + 14, PK_NAME);
        const uint8_t *e = p + 23;
        in_->flt_mode = pkf_below(e[0], PK_FILTER_MODES, PK_FILTER_OFF);
        in_->flt_cutoff = e[1];
        in_->flt_reso = e[2];
        in_->flt_key = e[3];
        const int pa = (int8_t)e[4];
        in_->pitch_amt = (int8_t)(pa < -48 ? -48 : pa > 48 ? 48 : pa);
        in_->pitch_time = e[5];
        in_->glide = e[6];
        in_->pan = pkf_amount(e[7]);
        for (int k = 0; k < PK_ENGINE_BYTES; k++)
            in_->engine[k] = e[8 + k];
        const uint8_t *m = e + 8 + PK_ENGINE_BYTES;
        in_->env2_a = m[0], in_->env2_d = m[1], in_->env2_s = m[2], in_->env2_r = m[3];
        in_->lfo2_shape = pkf_below(m[4], PK_LFO_SHAPES, 0);
        in_->lfo2_rate = m[5];
        in_->lfo2_sync = m[6] ? 1 : 0;
        for (int k = 0; k < PK_MX_SOURCES * PK_MX_DESTS; k++)
            (&in_->matrix[0][0])[k] = pkf_amount(m[7 + k]);
        pk_instrument_fill(in_);                          /* (0.2's first build left a new instrument silent) */
    }
    PkMix *m = &s->mix;
    for (int t = 0; t < PK_TRACKS; t++) {
        m->volume[t] = p[t];
        m->pan[t] = p[8 + t];
        m->filter[t] = pkf_below(p[16 + t], PK_FILTER_MODES, PK_FILTER_OFF);
        m->cutoff[t] = p[24 + t];
        m->resonance[t] = p[32 + t];
        m->drive[t] = p[40 + t];
        m->tone[t] = p[48 + t];
        m->send[t] = p[56 + t];
    }
    m->mute = p[64];
    m->master = p[65];
    m->delay_time = p[66];
    if (ml < 87u) {                                       /* (0.1's curve: 20 x 50^(v/FF) ms, up to 500; now 20 x 25^(v/FF)) */
        const unsigned v = ((unsigned)p[66] * 12153u + 5000u) / 10000u;
        m->delay_time = (uint8_t)(v < 255u ? v : 255u);
    }
    m->delay_feedback = p[67];
    m->delay_tone = p[68];
    m->delay_return = p[69];
    if (ml >= 86u)                                        /* (before them: pk_song_clear's defaults) */
        for (int t = 0; t < PK_TRACKS; t++) {
            m->drive_mix[t] = p[70 + t];
            m->drive_out[t] = p[78 + t];
        }
    if (ml >= 87u)
        m->delay_sync = p[86] ? 1 : 0;
    return 0;
}

/* ---- the slots: two copies each, a head on each copy ---- */

#define PKF_MAGIC 0x31534247u                           /* "GBS1" */
typedef struct {
    uint32_t magic, seq, stamp, len, crc, hcrc;          /* seq: the copy's order in its slot; stamp: of all saves */
} PkfHead;

static uint32_t pkf_get32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static void pkf_put32(uint8_t *p, uint32_t v)
{
    for (int k = 0; k < 4; k++)
        p[k] = (uint8_t)(v >> (8 * k));
}

/* The copy at off, if whole (its head and its data's CRC): 1 and *h, else 0. */
static int pkf_copy_valid(const PkFlash *f, uint32_t off, PkfHead *h)
{
    const uint8_t *p = f->data(off);
    if (!p)
        return 0;
    h->magic = pkf_get32(p), h->seq = pkf_get32(p + 4), h->stamp = pkf_get32(p + 8), h->len = pkf_get32(p + 12);
    h->crc = pkf_get32(p + 16), h->hcrc = pkf_get32(p + 20);
    if (h->magic != PKF_MAGIC || h->hcrc != pk_crc32(0, p, 20) || h->len > PK_STORE_COPY - PK_STORE_HEAD)
        return 0;
    const uint8_t *d = f->data(off + PK_STORE_HEAD);
    return d && pk_crc32(0, d, h->len) == h->crc;
}

static uint32_t pkf_copy_at(uint32_t base, int slot, int which)
{
    return base + (uint32_t)slot * 2u * PK_STORE_COPY + (uint32_t)which * PK_STORE_COPY;
}

/* The slot's current copy (0 or 1), with its head, or -1. */
static int pkf_current(const PkFlash *f, uint32_t base, int slot, PkfHead *h)
{
    PkfHead a, b;
    const int va = pkf_copy_valid(f, pkf_copy_at(base, slot, 0), &a), vb = pkf_copy_valid(f, pkf_copy_at(base, slot, 1), &b);
    if (va && (!vb || (int32_t)(a.seq - b.seq) > 0)) {
        *h = a;
        return 0;
    }
    if (vb) {
        *h = b;
        return 1;
    }
    return -1;
}

const uint8_t *pk_store_song(const PkFlash *f, uint32_t base, int slot, uint32_t *n)
{
    PkfHead h = {0, 0, 0, 0, 0, 0};
    const int c = slot >= 0 && slot < PK_STORE_SLOTS ? pkf_current(f, base, slot, &h) : -1;
    if (c < 0)
        return 0;
    *n = h.len;
    return f->data(pkf_copy_at(base, slot, c) + PK_STORE_HEAD);
}

int pk_store_latest(const PkFlash *f, uint32_t base)
{
    int best = -1;
    uint32_t stamp = 0;
    for (int s = 0; s < PK_STORE_SLOTS; s++) {
        PkfHead h = {0, 0, 0, 0, 0, 0};
        if (pkf_current(f, base, s, &h) >= 0 && (best < 0 || (int32_t)(h.stamp - stamp) > 0)) {
            best = s;
            stamp = h.stamp;
        }
    }
    return best;
}

typedef struct {
    const PkFlash *f;
    uint32_t at, n, crc;
    int failed;
} PkfSaving;

static void pkf_save_put(void *ctx, const uint8_t *bytes, uint32_t n)
{
    PkfSaving *s = (PkfSaving *)ctx;
    if (s->failed || s->n + n > PK_STORE_COPY - PK_STORE_HEAD || s->f->write(s->at + s->n, bytes, n)) {
        s->failed = 1;
        return;
    }
    s->crc = pk_crc32(s->crc, bytes, n);
    s->n += n;
}

int pk_store_save(const PkFlash *f, uint32_t base, int slot, const PkSong *song)
{
    if (slot < 0 || slot >= PK_STORE_SLOTS)
        return -1;
    PkfHead cur = {0, 0, 0, 0, 0, 0};
    const int c = pkf_current(f, base, slot, &cur);
    uint32_t stamp = 0;
    for (int s = 0; s < PK_STORE_SLOTS; s++) {
        PkfHead h = {0, 0, 0, 0, 0, 0};
        if (pkf_current(f, base, s, &h) >= 0 && (int32_t)(h.stamp - stamp) > 0)
            stamp = h.stamp;
    }
    const uint32_t to = pkf_copy_at(base, slot, c == 0 ? 1 : 0);
    for (uint32_t k = 0; k < PK_STORE_COPY; k += 0x1000u)
        if (f->erase(to + k))
            return -1;
    PkfSaving sv;
    sv.f = f, sv.at = to + PK_STORE_HEAD, sv.n = 0, sv.crc = 0, sv.failed = 0;
    pk_song_write(song, pkf_save_put, &sv);
    const uint8_t *d = f->data(to + PK_STORE_HEAD);
    if (sv.failed || !d || pk_crc32(0, d, sv.n) != sv.crc)   /* read back: what the flash holds */
        return -1;
    uint8_t h[24];
    pkf_put32(h, PKF_MAGIC);
    pkf_put32(h + 4, c >= 0 ? cur.seq + 1u : 1u);
    pkf_put32(h + 8, stamp + 1u);
    pkf_put32(h + 12, sv.n);
    pkf_put32(h + 16, sv.crc);
    pkf_put32(h + 20, pk_crc32(0, h, 20));
    PkfHead check;
    if (f->write(to, h, sizeof h) || !pkf_copy_valid(f, to, &check))   /* the head last: now it is the pkf_current copy */
        return -1;
    return 0;
}
