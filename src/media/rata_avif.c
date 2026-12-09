#include "media/rata_avif.h"
#include "media/rata_av1.h"
#include "media/rata_av2.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

typedef struct Box { uint8_t* p; size_t n; size_t open[8]; int depth; } Box;

static void u8(Box* b, unsigned v) { b->p[b->n++] = (uint8_t)v; }
static void u16(Box* b, unsigned v) { u8(b, v >> 8); u8(b, v); }
static void u32(Box* b, uint32_t v) { u16(b, v >> 16); u16(b, v & 0xffffu); }
static void tag(Box* b, const char* t) { memcpy(b->p + b->n, t, 4); b->n += 4; }
static void text(Box* b, const char* t) { const size_t n = strlen(t) + 1; memcpy(b->p + b->n, t, n); b->n += n; }
static void open_(Box* b, const char* t) { b->open[b->depth++] = b->n; u32(b, 0); tag(b, t); }
static void full(Box* b, const char* t, uint32_t ver) { open_(b, t); u32(b, ver); }
static void set32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void close_(Box* b) { const size_t s = b->open[--b->depth]; set32(b->p + s, (uint32_t)(b->n - s)); }

/* pl: three whole planes; they are changed */
static bool av2_still(const RataAv1Format* f, uint16_t* const* pl, int quality, uint8_t** out, size_t* n) {
    const int    w = f->w, h = f->h, cw = (w + 1) >> 1, ch = (h + 1) >> 1, wide = f->bits > 8;
    const size_t luma = (size_t)w * (size_t)h;
    uint8_t* px = (uint8_t*)malloc((luma + (size_t)cw * (size_t)ch * 2u) << wide);
    if (!px) return false;
    uint16_t* p16 = (uint16_t*)(void*)px;
    if (wide) for (size_t i = 0; i < luma; i++) p16[i] = (uint16_t)(pl[0][i] << 6);
    else for (size_t i = 0; i < luma; i++) px[i] = (uint8_t)pl[0][i];
    for (int y = 0; y < ch; y++) for (int x = 0; x < cw; x++) {          /* beside the first pixel of each two, between the rows */
        const int l = x ? 2 * x - 1 : 0, c = 2 * x, r = c + 1 < w ? c + 1 : w - 1;
        for (int k = 0; k < 2; k++) {
            const uint16_t *a = pl[1 + k] + (size_t)(2 * y) * (size_t)w, *b = 2 * y + 1 < h ? a + w : a;
            const int v = (a[l] + 2 * a[c] + a[r] + b[l] + 2 * b[c] + b[r] + 4) >> 3;
            const size_t at = luma + ((size_t)y * (size_t)cw + (size_t)x) * 2u + (size_t)k;
            if (wide) p16[at] = (uint16_t)(v << 6); else px[at] = (uint8_t)v;
        }
    }
    RataAv1VideoOpts o;
    memset(&o, 0, sizeof o);
    o.f = *f;
    o.f.half = true;
    o.rc = 2;
    o.quality = quality < 1 ? 1 : quality > 100 ? 100 : quality;
    o.speed = 100;
    o.fps_num = o.fps_den = 1;
    RataAv2*       v = rata_av2_open(&o, true);
    const uint8_t* z = NULL;
    bool           key, ok = v && rata_av2_frame(v, px, true, &z, n, &key);
    *out = ok ? (uint8_t*)malloc(*n) : NULL;
    if (*out) memcpy(*out, z, *n);
    rata_av2_close(v);
    free(px);
    return *out != NULL;
}

bool rata_avif(const uint16_t* rgb, int w, int h, int bits, RataAvifColour col, int quality, bool av2, uint8_t** out, size_t* nout) {
    *out = NULL;
    if (w < 1 || h < 1 || (bits != 8 && bits != 10)) return false;
    const size_t n = (size_t)w * (size_t)h;
    uint16_t* px = (uint16_t*)malloc(n * 6u);
    if (!px) return false;
    uint16_t* pl[3] = { px, px + n, px + 2 * n };
    const bool  pq = col == RATA_AVIF_PQ;
    const float top = (float)((1 << bits) - 1), in = top / 65535.0f, mid = (float)(1 << (bits - 1));
    const float kr = pq ? 0.2627f : 0.299f, kb = pq ? 0.0593f : 0.114f, kg = 1.0f - kr - kb, cb = 0.5f / (1.0f - kb), cr = 0.5f / (1.0f - kr);
    for (size_t i = 0; i < n; i++) {
        const float r = (float)rgb[i * 3] * in, g = (float)rgb[i * 3 + 1] * in, b = (float)rgb[i * 3 + 2] * in;
        const float y = kr * r + kg * g + kb * b, u = (b - y) * cb + mid, v = (r - y) * cr + mid;
        pl[0][i] = (uint16_t)(y + 0.5f);
        pl[1][i] = (uint16_t)(u + 0.5f > top ? top : u + 0.5f);
        pl[2][i] = (uint16_t)(v + 0.5f > top ? top : v + 0.5f);
    }
    /* quality 100: step of 1 */
    const int q = quality >= 100 ? 1 : quality < 1 ? 255 : (int)lround(255.0 * pow((100.0 - quality) / 99.0, 0.85));
    const RataAv1Format f = { w, h, bits, false, pq ? 9 : 1, pq ? 16 : 13, pq ? 9 : 6, true };
    uint8_t* z = NULL;
    size_t   m = 0, seq = 0;
    const bool ok = av2 ? av2_still(&f, pl, quality, &z, &m) : rata_av1_still(&f, (const uint16_t* const*)pl, q, &z, &m, &seq);
    free(px);
    uint8_t* o = ok ? (uint8_t*)malloc(m + 1024u) : NULL;
    if (o) {
        Box b = { o, 0, { 0 }, 0 };
        open_(&b, "ftyp"); tag(&b, "avif"); u32(&b, 0); tag(&b, "avif"); tag(&b, "mif1"); tag(&b, "miaf"); tag(&b, "MA1A"); close_(&b);
        full(&b, "meta", 0);
        full(&b, "hdlr", 0); u32(&b, 0); tag(&b, "pict"); u32(&b, 0); u32(&b, 0); u32(&b, 0); u8(&b, 0); close_(&b);
        full(&b, "pitm", 0); u16(&b, 1); close_(&b);
        full(&b, "iloc", 0); u8(&b, 0x44); u8(&b, 0); u16(&b, 1); u16(&b, 1); u16(&b, 0); u16(&b, 1);
        const size_t where = b.n;
        u32(&b, 0); u32(&b, (uint32_t)m); close_(&b);
        full(&b, "iinf", 0); u16(&b, 1); full(&b, "infe", 2u << 24); u16(&b, 1); u16(&b, 0); tag(&b, av2 ? "av02" : "av01"); text(&b, "Color"); close_(&b); close_(&b);
        open_(&b, "iprp"); open_(&b, "ipco");
        full(&b, "ispe", 0); u32(&b, (uint32_t)w); u32(&b, (uint32_t)h); close_(&b);
        full(&b, "pixi", 0); u8(&b, 3); for (int i = 0; i < 3; i++) u8(&b, (unsigned)bits); close_(&b);
        if (av2) { open_(&b, "av2C"); u8(&b, 0x81); u8(&b, (unsigned)rata_av2_level(w, h, 1)); u8(&b, (bits > 8 ? 0x40u : 0u) | 0x0Cu); u8(&b, 0); close_(&b); }
        else     { open_(&b, "av1C"); u8(&b, 0x81); u8(&b, 1u << 5 | (unsigned)rata_av1_level(w, h, 1)); u8(&b, bits > 8 ? 0x40 : 0); u8(&b, 0); close_(&b); }
        open_(&b, "colr"); tag(&b, "nclx"); u16(&b, (unsigned)f.prim); u16(&b, (unsigned)f.trc); u16(&b, (unsigned)f.matrix); u8(&b, 0x80); close_(&b);
        close_(&b);
        full(&b, "ipma", 0); u32(&b, 1); u16(&b, 1); u8(&b, 4); u8(&b, 1); u8(&b, 2); u8(&b, 0x83); u8(&b, 4); close_(&b);
        close_(&b);
        close_(&b);
        open_(&b, "mdat");
        set32(o + where, (uint32_t)b.n);
        memcpy(o + b.n, z, m);
        b.n += m;
        close_(&b);
        *out = o;
        *nout = b.n;
    }
    free(z);
    return o != NULL;
}
