#include "media/rata_image.h"
#include "media/rata_avif.h"
#include "media/rata_deflate.h"
#include "media/rata_hdr.h"
#include "media/rata_jxl.h"
#include "media/rata_webp.h"

#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- Work spread over the cores ----------------------------------------------------------- */

typedef struct Job {
    void (*fn)(void* ctx, int i);
    void*         ctx;
    int           n;
    volatile LONG next;
} Job;

static DWORD WINAPI job_thread(LPVOID p) {
    Job* j = (Job*)p;
    for (int i; (i = (int)InterlockedIncrement(&j->next) - 1) < j->n;) j->fn(j->ctx, i);
    return 0;
}

static void spread(void (*fn)(void*, int), void* ctx, int n) {
    Job    j = { fn, ctx, n, 0 };
    HANDLE th[15];
    DWORD  k = 0;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    while (k < 15u && k + 1u < si.dwNumberOfProcessors && (int)k + 1 < n && (th[k] = CreateThread(NULL, 0, job_thread, &j, 0, NULL)) != NULL) k++;
    job_thread(&j);
    if (k) WaitForMultipleObjects(k, th, TRUE, INFINITE);
    for (DWORD i = 0; i < k; i++) CloseHandle(th[i]);
}

/* ---- Rows --------------------------------------------------------------------------------- */

typedef struct Conv {
    const RataImage* im;
    uint16_t*        lut;         /* F16 pictures: every half float to the wanted number */
    uint16_t         lut8[256];   /* BGRA8 */
    int              bytes;       /* per channel of what comes out: 1 or 2 */
    float*           nits;        /* HDR: light of every half float, for MaxCLL */
} Conv;

enum { TO_U8, TO_U16, TO_PQ16, TO_LIN_F16 };

static bool conv_init(Conv* c, const RataImage* im, int to) {
    memset(c, 0, sizeof(*c));
    c->im    = im;
    c->bytes = to == TO_U8 ? 1 : 2;
    if (im->pix == RATA_IMAGE_BGRA8) {
        for (int i = 0; i < 256; i++) {
            c->lut8[i] = (uint16_t)(to == TO_U8 ? i : to == TO_U16 ? i * 257 : rata_float_to_half(rata_srgb_to_linear((float)i / 255.0f)));
        }
        return to != TO_PQ16;
    }
    c->lut = (uint16_t*)malloc(65536u * 2u);
    if (!c->lut) return false;
    for (uint32_t i = 0; i < 65536u; i++) {
        float v = rata_half_to_float((uint16_t)i);
        if (v != v) v = 0.0f;
        if (to == TO_LIN_F16) c->lut[i] = rata_float_to_half(rata_srgb_to_linear(v));
        else {
            if (to == TO_PQ16) v = rata_pq_from_nits(RATA_HDR_WHITE * rata_srgb_to_linear(v));
            v = v < 0.0f ? 0.0f : v > 1.0f ? 1.0f : v;
            c->lut[i] = (uint16_t)lrintf(v * (to == TO_U8 ? 255.0f : 65535.0f));
        }
    }
    return true;
}

/* Row y as R, G, B (8 bits, or 16 in the order of this machine) */
static void conv_row(const Conv* c, int y, uint8_t* d) {
    const uint8_t* s = (const uint8_t*)c->im->px + (size_t)y * c->im->stride;
    const int      w = c->im->w;
    uint16_t*      d2 = (uint16_t*)(void*)d;
    if (c->im->pix == RATA_IMAGE_BGRA8) {
        if (c->bytes == 1) for (int x = 0; x < w; x++, s += 4, d += 3) { d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; }
        else               for (int x = 0; x < w; x++, s += 4, d2 += 3) { d2[0] = c->lut8[s[2]]; d2[1] = c->lut8[s[1]]; d2[2] = c->lut8[s[0]]; }
        return;
    }
    const uint16_t* h = (const uint16_t*)(const void*)s;
    if (c->bytes == 1) for (int x = 0; x < w; x++, h += 4, d += 3)  for (int k = 0; k < 3; k++) d[k]  = (uint8_t)c->lut[h[k]];
    else               for (int x = 0; x < w; x++, h += 4, d2 += 3) for (int k = 0; k < 3; k++) d2[k] = c->lut[h[k]];
}

static void swap16(uint8_t* p, int n) {
    for (int i = 0; i < n; i++, p += 2) { uint8_t t = p[0]; p[0] = p[1]; p[1] = t; }
}

/* ---- File --------------------------------------------------------------------------------- */

static void be32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static void le32(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void le16(uint8_t* p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static bool wr(FILE* f, const void* p, size_t n) { return fwrite(p, 1, n, f) == n; }

/* ---- PNG ---------------------------------------------------------------------------------- */

typedef struct Png {
    Conv     c;
    size_t   row;                 /* bytes of a row with its filter number */
    uint8_t* flat;                /* all rows, filtered */
    int      rows;                /* per piece */
    size_t   cap;                 /* room of a piece in z */
    uint8_t* z;
    size_t*  zn;
    uint32_t* crc;
    volatile LONG bad;
    double   sum;                 /* HDR: light */
    float    peak;
    CRITICAL_SECTION cs;
} Png;

#define PNG_HEAD 10               /* length, "IDAT" and the two bytes that start the stream */

static int png_pieces(const Png* p) { return (p->c.im->h + p->rows - 1) / p->rows; }

static void png_filter(void* ctx, int i) {
    Png*         p  = (Png*)ctx;
    const int    n  = (int)p->row - 1, bpp = 3 * p->c.bytes, y0 = i * p->rows;
    const int    y1 = y0 + p->rows < p->c.im->h ? y0 + p->rows : p->c.im->h;
    uint8_t*     m  = (uint8_t*)calloc(1, (size_t)(n + bpp) * 2u + (size_t)n * 5u);
    double       sum = 0.0;
    float        peak = 0.0f;
    if (!m) { InterlockedExchange(&p->bad, 1); return; }
    uint8_t* up = m + bpp, *cur = up + n + bpp, *f = cur + n;
    if (y0 > 0) { conv_row(&p->c, y0 - 1, up); if (p->c.bytes == 2) swap16(up, n / 2); }
    for (int y = y0; y < y1; y++) {
        conv_row(&p->c, y, cur);
        if (p->c.nits) {
            const uint16_t* h = (const uint16_t*)(const void*)((const uint8_t*)p->c.im->px + (size_t)y * p->c.im->stride);
            for (int x = 0; x < p->c.im->w; x++, h += 4) {
                float a = p->c.nits[h[0]], b = p->c.nits[h[1]], c = p->c.nits[h[2]];
                if (b > a) a = b;
                if (c > a) a = c;
                sum += (double)a;
                if (a > peak) peak = a;
            }
        }
        if (p->c.bytes == 2) swap16(cur, n / 2);
        int      best = 0;
        uint32_t least = UINT32_MAX;
        for (int k = 0; k < 5; k++) {
            uint8_t* d = f + (size_t)k * (size_t)n;
            uint32_t s = 0;
            for (int x = 0; x < n; x++) {
                int a = cur[x - bpp], b = up[x], c = up[x - bpp], v = 0;
                if (k == 1)      v = a;
                else if (k == 2) v = b;
                else if (k == 3) v = (a + b) >> 1;
                else if (k == 4) {
                    int pa = abs(b - c), pb = abs(a - c), pc = abs(a + b - 2 * c);
                    v = pa <= pb && pa <= pc ? a : (pb <= pc ? b : c);
                }
                d[x] = (uint8_t)(cur[x] - v);
                s += (uint32_t)abs((int8_t)d[x]);
            }
            if (s < least) { least = s; best = k; }
        }
        uint8_t* o = p->flat + (size_t)y * p->row;
        o[0] = (uint8_t)best;
        memcpy(o + 1, f + (size_t)best * (size_t)n, (size_t)n);
        memcpy(up, cur, (size_t)n);
    }
    free(m);
    if (p->c.nits) {
        EnterCriticalSection(&p->cs);
        p->sum += sum;
        if (peak > p->peak) p->peak = peak;
        LeaveCriticalSection(&p->cs);
    }
}

static void png_pack(void* ctx, int i) {
    Png*     p   = (Png*)ctx;
    int      n   = png_pieces(p);
    size_t   at  = (size_t)i * (size_t)p->rows * p->row, all = (size_t)p->c.im->h * p->row;
    size_t   len = i == n - 1 ? all - at : (size_t)p->rows * p->row;
    uint8_t* z   = p->z + (size_t)i * p->cap;
    size_t   k   = rata_deflate(p->flat + at, len, at, i == n - 1, z + PNG_HEAD);
    if (!k) { InterlockedExchange(&p->bad, 1); return; }
    memcpy(z + 4, "IDAT", 4);
    z[8] = 0x78; z[9] = 0x9C;
    size_t lead = i == 0 ? 2 : 0;                                /* only the first one starts the stream */
    if (!lead) memcpy(z + 6, "IDAT", 4);
    uint8_t* s = z + (lead ? 4 : 6);
    if (i == n - 1) {                                            /* and the last one ends it */
        be32(z + PNG_HEAD + k, rata_adler32(1, p->flat, all));
        k += 4;
    }
    p->zn[i] = k + lead;
    be32(s - 4, (uint32_t)p->zn[i]);
    be32(s + 4 + p->zn[i], rata_crc32(0, s, 4 + p->zn[i]));
}

static bool png_chunk(FILE* f, const char* id, const uint8_t* p, uint32_t n) {
    uint8_t b[64];
    be32(b, n);
    memcpy(b + 4, id, 4);
    memcpy(b + 8, p, n);
    be32(b + 8 + n, rata_crc32(0, b + 4, n + 4));
    return wr(f, b, n + 12u);
}

static bool png_write(FILE* f, const RataImage* im, RataImageDepth depth) {
    Png p;
    memset(&p, 0, sizeof(p));
    InitializeCriticalSection(&p.cs);
    bool hdr = depth == RATA_IMAGE_HDR;
    bool ok  = conv_init(&p.c, im, hdr ? TO_PQ16 : depth == RATA_IMAGE_16 ? TO_U16 : TO_U8);
    p.row  = (size_t)im->w * 3u * (size_t)p.c.bytes + 1u;
    p.rows = (int)(400000u / p.row) + 1;
    p.cap  = PNG_HEAD + 8 + rata_deflate_bound((size_t)p.rows * p.row);
    int n  = png_pieces(&p);
    p.flat = (uint8_t*)malloc((size_t)im->h * p.row);
    p.z    = (uint8_t*)malloc((size_t)n * p.cap);
    p.zn   = (size_t*)calloc((size_t)n, sizeof(size_t));
    if (hdr && ok) {
        p.c.nits = (float*)malloc(65536u * sizeof(float));
        for (uint32_t i = 0; p.c.nits && i < 65536u; i++) {
            float v = RATA_HDR_WHITE * rata_srgb_to_linear(rata_half_to_float((uint16_t)i));
            p.c.nits[i] = v > 0.0f ? (v < 10000.0f ? v : 10000.0f) : 0.0f;
        }
        ok = p.c.nits != NULL;
    }
    ok = ok && p.flat && p.z && p.zn;
    if (ok) spread(png_filter, &p, n);
    if (ok && !p.bad) spread(png_pack, &p, n);
    ok = ok && !p.bad;

    uint8_t h[16];
    be32(h, (uint32_t)im->w);
    be32(h + 4, (uint32_t)im->h);
    h[8] = (uint8_t)(8 * p.c.bytes); h[9] = 2; h[10] = h[11] = h[12] = 0;
    ok = ok && wr(f, "\x89PNG\r\n\x1A\n", 8) && png_chunk(f, "IHDR", h, 13);
    if (ok && hdr) {
        static const uint8_t cicp[4] = { 9, 16, 0, 1 };          /* BT.2020 colours, PQ, RGB, whole range */
        be32(h, (uint32_t)lrint((double)p.peak * 10000.0));
        be32(h + 4, (uint32_t)lrint(p.sum / ((double)im->w * im->h) * 10000.0));
        ok = png_chunk(f, "cICP", cicp, 4) && png_chunk(f, "cLLI", h, 8);
    } else if (ok) {
        ok = png_chunk(f, "sRGB", (const uint8_t*)"", 1);
    }
    for (int i = 0; ok && i < n; i++) {
        uint8_t* s = p.z + (size_t)i * p.cap + (i == 0 ? 0 : 2);
        ok = wr(f, s, p.zn[i] + 12u);
    }
    ok = ok && png_chunk(f, "IEND", h, 0);
    free(p.flat); free(p.z); free(p.zn); free(p.c.lut); free(p.c.nits);
    DeleteCriticalSection(&p.cs);
    return ok;
}

/* ---- Strips: TIFF and OpenEXR ------------------------------------------------------------- */

typedef struct Strips {
    Conv     c;
    bool     exr;
    int      rows, n;
    size_t   cap;
    uint8_t* z;
    size_t*  zn;
    volatile LONG bad;
} Strips;

static void strip_pack(void* ctx, int i) {
    Strips*      p  = (Strips*)ctx;
    const int    w  = p->c.im->w, y0 = i * p->rows;
    const int    y1 = y0 + p->rows < p->c.im->h ? y0 + p->rows : p->c.im->h;
    const size_t row = (size_t)w * 3u * (size_t)p->c.bytes, all = row * (size_t)(y1 - y0);
    uint8_t*     a = (uint8_t*)malloc(all * 2u + row);
    if (!a) { InterlockedExchange(&p->bad, 1); return; }
    uint8_t* b = a + all, *r = b + all;
    if (p->exr) {
        uint16_t* t = (uint16_t*)(void*)r;
        for (int y = y0; y < y1; y++) {                          /* a row: all its B, then G, then R */
            uint16_t* d = (uint16_t*)(void*)(a + (size_t)(y - y0) * row);
            conv_row(&p->c, y, r);
            for (int x = 0; x < w; x++) { d[x] = t[x * 3 + 2]; d[x + w] = t[x * 3 + 1]; d[x + 2 * w] = t[x * 3]; }
        }
        size_t half = (all + 1u) / 2u;                           /* low bytes, then high ones, each from the one before */
        for (size_t k = 0; k < all; k++) b[(k & 1u) ? half + k / 2u : k / 2u] = a[k];
        for (size_t k = all - 1u; k > 0; k--) b[k] = (uint8_t)(b[k] - b[k - 1] + 128);
    } else {
        for (int y = y0; y < y1; y++) {
            uint8_t* d = b + (size_t)(y - y0) * row;
            conv_row(&p->c, y, d);
            if (p->c.bytes == 1) for (int x = w * 3 - 1; x >= 3; x--) d[x] = (uint8_t)(d[x] - d[x - 3]);
            else {
                uint16_t* v = (uint16_t*)(void*)d;
                for (int x = w * 3 - 1; x >= 3; x--) v[x] = (uint16_t)(v[x] - v[x - 3]);
            }
        }
    }
    uint8_t* z = p->z + (size_t)i * p->cap;
    size_t   k = rata_deflate(b, all, 0, true, z + 2);
    if (!k) InterlockedExchange(&p->bad, 1);
    z[0] = 0x78; z[1] = 0x9C;
    be32(z + 2 + k, rata_adler32(1, b, all));
    k += 6;
    if (p->exr && k >= all) { memcpy(z, a, all); k = all; }      /* as it is */
    p->zn[i] = k;
    free(a);
}

static bool strips_make(Strips* p, const RataImage* im, int to, int rows) {
    bool ok = conv_init(&p->c, im, to);
    p->exr  = to == TO_LIN_F16;
    p->rows = rows;
    p->n    = (im->h + rows - 1) / rows;
    p->cap  = 8 + rata_deflate_bound((size_t)im->w * 3u * (size_t)p->c.bytes * (size_t)rows);
    p->z    = (uint8_t*)malloc((size_t)p->n * p->cap);
    p->zn   = (size_t*)calloc((size_t)p->n, sizeof(size_t));
    ok = ok && p->z && p->zn;
    if (ok) spread(strip_pack, p, p->n);
    return ok && !p->bad;
}

static void strips_free(Strips* p) { free(p->z); free(p->zn); free(p->c.lut); }

static uint8_t* tag(uint8_t* p, uint32_t id, uint32_t type, uint32_t n, uint32_t v) {
    le16(p, id); le16(p + 2, type); le32(p + 4, n); le32(p + 8, v);
    return p + 12;
}

static bool tiff_write(FILE* f, const RataImage* im, RataImageDepth depth) {
    Strips p;
    memset(&p, 0, sizeof(p));
    size_t row = (size_t)im->w * (depth == RATA_IMAGE_16 ? 6u : 3u);
    bool   ok  = strips_make(&p, im, depth == RATA_IMAGE_16 ? TO_U16 : TO_U8, (int)(262144u / row) + 1);
    /* Header, directory, its longer values, the strips */
    enum { TAGS = 14 };
    const uint32_t n = (uint32_t)p.n, x = 8 + 2 + TAGS * 12 + 4, at = x + 6 + 16 + 8 * n;
    uint8_t* h = (uint8_t*)calloc(1, at);
    if (ok && h) {
        memcpy(h, "II*\0\x08\0\0\0", 8);
        le16(h + 8, TAGS);
        uint8_t* t = h + 10;
        t = tag(t, 256, 4, 1, (uint32_t)im->w);
        t = tag(t, 257, 4, 1, (uint32_t)im->h);
        t = tag(t, 258, 3, 3, x);                                /* bits of each channel */
        t = tag(t, 259, 3, 1, 8);                                /* deflate */
        t = tag(t, 262, 3, 1, 2);                                /* RGB */
        t = tag(t, 273, 4, n, n == 1 ? at : x + 22);             /* where the strips are */
        t = tag(t, 277, 3, 1, 3);
        t = tag(t, 278, 4, 1, (uint32_t)p.rows);
        t = tag(t, 279, 4, n, n == 1 ? (uint32_t)p.zn[0] : x + 22 + 4 * n);
        t = tag(t, 282, 5, 1, x + 6);                            /* 96 per inch */
        t = tag(t, 283, 5, 1, x + 14);
        t = tag(t, 284, 3, 1, 1);
        t = tag(t, 296, 3, 1, 2);
        tag(t, 317, 3, 1, 2);                                    /* each pixel from the one before */
        for (int k = 0; k < 3; k++) le16(h + x + 2 * k, depth == RATA_IMAGE_16 ? 16 : 8);
        le32(h + x + 6, 96);  le32(h + x + 10, 1);
        le32(h + x + 14, 96); le32(h + x + 18, 1);
        uint32_t o = at;
        for (uint32_t i = 0; i < n; i++) {
            le32(h + x + 22 + 4 * i, o);
            le32(h + x + 22 + 4 * n + 4 * i, (uint32_t)p.zn[i]);
            o += (uint32_t)p.zn[i];
        }
        ok = wr(f, h, at);
        for (uint32_t i = 0; ok && i < n; i++) ok = wr(f, p.z + i * p.cap, p.zn[i]);
    } else {
        ok = false;
    }
    free(h);
    strips_free(&p);
    return ok;
}

static uint8_t* attr(uint8_t* p, const char* name, const char* type, uint32_t n, const void* v) {
    size_t a = strlen(name) + 1, b = strlen(type) + 1;
    memcpy(p, name, a); p += a;
    memcpy(p, type, b); p += b;
    le32(p, n);
    memcpy(p + 4, v, n);
    return p + 4 + n;
}

static bool exr_write(FILE* f, const RataImage* im) {
    Strips p;
    memset(&p, 0, sizeof(p));
    bool    ok = strips_make(&p, im, TO_LIN_F16, 16);
    uint8_t h[640], ch[64], *t = h;
    memset(ch, 0, sizeof(ch));
    for (int k = 0; k < 3; k++) {                                /* name, half, flags, every pixel of every row */
        uint8_t* c = ch + k * 18;
        c[0] = (uint8_t)"BGR"[k];
        le32(c + 2, 1); le32(c + 10, 1); le32(c + 14, 1);
    }
    const int32_t win[4] = { 0, 0, im->w - 1, im->h - 1 };
    const float   one = 1.0f, zero2[2] = { 0.0f, 0.0f }, white = RATA_HDR_WHITE;
    const float   chr[2][8] = { { 0.64f, 0.33f, 0.30f, 0.60f, 0.15f, 0.06f, 0.3127f, 0.3290f },
                                { 0.708f, 0.292f, 0.170f, 0.797f, 0.131f, 0.046f, 0.3127f, 0.3290f } };
    const uint8_t zip = 3, up = 0;
    le32(t, 20000630); le32(t + 4, 2);
    t += 8;
    t = attr(t, "channels", "chlist", 55, ch);
    t = attr(t, "chromaticities", "chromaticities", 32, chr[im->pix == RATA_IMAGE_RGBA_F16_HDR]);
    t = attr(t, "compression", "compression", 1, &zip);
    t = attr(t, "dataWindow", "box2i", 16, win);
    t = attr(t, "displayWindow", "box2i", 16, win);
    t = attr(t, "lineOrder", "lineOrder", 1, &up);
    t = attr(t, "pixelAspectRatio", "float", 4, &one);
    t = attr(t, "screenWindowCenter", "v2f", 8, zero2);
    t = attr(t, "screenWindowWidth", "float", 4, &one);
    t = attr(t, "whiteLuminance", "float", 4, &white);
    *t++ = 0;
    uint64_t  o  = (uint64_t)(t - h) + 8u * (uint64_t)p.n;
    uint64_t* ix = (uint64_t*)malloc((size_t)p.n * 8u);
    ok = ok && ix;
    for (int i = 0; ok && i < p.n; i++) { ix[i] = o; o += 8u + p.zn[i]; }
    ok = ok && wr(f, h, (size_t)(t - h)) && wr(f, ix, (size_t)p.n * 8u);
    for (int i = 0; ok && i < p.n; i++) {
        uint8_t b[8];
        le32(b, (uint32_t)(i * p.rows));
        le32(b + 4, (uint32_t)p.zn[i]);
        ok = wr(f, b, 8) && wr(f, p.z + (size_t)i * p.cap, p.zn[i]);
    }
    free(ix);
    strips_free(&p);
    return ok;
}

/* ---- The 8-bit ones ----------------------------------------------------------------------- */

static bool bmp_write(FILE* f, const RataImage* im, const Conv* c) {
    uint32_t row = ((uint32_t)im->w * 3u + 3u) & ~3u, all = row * (uint32_t)im->h;
    uint8_t  h[54] = { 'B', 'M' };
    le32(h + 2, 54 + all); le32(h + 10, 54); le32(h + 14, 40);
    le32(h + 18, (uint32_t)im->w); le32(h + 22, (uint32_t)im->h);
    h[26] = 1; h[28] = 24;
    le32(h + 34, all); le32(h + 38, 3780); le32(h + 42, 3780);
    uint8_t* b = (uint8_t*)calloc(1, row);
    bool     ok = b && wr(f, h, 54);
    for (int y = im->h - 1; ok && y >= 0; y--) {
        conv_row(c, y, b);
        for (int x = 0; x < im->w; x++) { uint8_t t = b[x * 3]; b[x * 3] = b[x * 3 + 2]; b[x * 3 + 2] = t; }
        ok = wr(f, b, row);
    }
    free(b);
    return ok;
}

static bool jxl_write(FILE* f, const RataImage* im, RataImageDepth depth, int quality) {
    Conv c;
    const bool all = quality >= 100, small = depth == RATA_IMAGE_8 && all;
    const int  bits = depth == RATA_IMAGE_8 ? 8 : 16;
    const size_t row = (size_t)im->w * 3u;
    uint16_t* px = (uint16_t*)malloc(row * (size_t)im->h * 2u);
    uint8_t*  z = NULL;
    size_t    n = 0;
    bool      ok = conv_init(&c, im, depth == RATA_IMAGE_HDR ? TO_PQ16 : small ? TO_U8 : TO_U16) && px;
    for (int y = 0; ok && y < im->h; y++) {
        uint16_t* d = px + (size_t)y * row;
        conv_row(&c, y, (uint8_t*)d);
        if (small) for (size_t x = row; x-- > 0;) d[x] = ((const uint8_t*)d)[x];      /* from the end: in the same place */
    }
    const RataJxlColour col = depth == RATA_IMAGE_HDR ? RATA_JXL_PQ : RATA_JXL_SRGB;
    ok = ok && (all ? rata_jxl_lossless(px, im->w, im->h, bits, col, &z, &n) : rata_jxl_lossy(px, im->w, im->h, bits, col, quality, &z, &n)) && wr(f, z, n);
    free(z);
    free(px);
    free(c.lut);
    return ok;
}

static bool avif_write(FILE* f, const RataImage* im, RataImageDepth depth, int quality, bool av2) {
    Conv c;
    const size_t row = (size_t)im->w * 3u;
    uint16_t* px = (uint16_t*)malloc(row * (size_t)im->h * 2u);
    uint8_t*  z = NULL;
    size_t    n = 0;
    bool      ok = conv_init(&c, im, depth == RATA_IMAGE_HDR ? TO_PQ16 : TO_U16) && px;
    for (int y = 0; ok && y < im->h; y++) conv_row(&c, y, (uint8_t*)(px + (size_t)y * row));
    ok = ok && rata_avif(px, im->w, im->h, depth == RATA_IMAGE_8 ? 8 : 10, depth == RATA_IMAGE_HDR ? RATA_AVIF_PQ : RATA_AVIF_SRGB, quality, av2, &z, &n) && wr(f, z, n);
    free(z);
    free(px);
    free(c.lut);
    return ok;
}

bool rata_image_has_quality(RataImageFormat f) { return f == RATA_IMAGE_JPEG || f == RATA_IMAGE_JXL || f == RATA_IMAGE_AVIF || f == RATA_IMAGE_AV2; }

bool rata_image_lossless(RataImageFormat f, int quality) { return f == RATA_IMAGE_JXL ? quality >= 100 : !rata_image_has_quality(f); }

unsigned rata_image_depths(RataImageFormat f) {
    if (f == RATA_IMAGE_PNG || f == RATA_IMAGE_JXL || f == RATA_IMAGE_AVIF || f == RATA_IMAGE_AV2) return 1u << RATA_IMAGE_8 | 1u << RATA_IMAGE_16 | 1u << RATA_IMAGE_HDR;
    if (f == RATA_IMAGE_TIFF) return 1u << RATA_IMAGE_8 | 1u << RATA_IMAGE_16;
    return f == RATA_IMAGE_EXR ? 1u << RATA_IMAGE_HDR : 1u << RATA_IMAGE_8;
}

const wchar_t* rata_image_ext(RataImageFormat f) {
    static const wchar_t* const k[RATA_IMAGE_FORMAT_COUNT] = { L"png", L"jpg", L"webp", L"tif", L"bmp", L"exr", L"jxl", L"avif", L"avif" };
    return k[(unsigned)f < RATA_IMAGE_FORMAT_COUNT ? f : 0];
}

bool rata_image_write(const wchar_t* path, const RataImage* im, RataImageFormat fmt, RataImageDepth depth, int quality, RataJpegSub sub) {
    if (im->w < 1 || im->h < 1 || !(rata_image_depths(fmt) >> depth & 1u)) return false;
    if (fmt != RATA_IMAGE_EXR && depth == RATA_IMAGE_HDR && im->pix != RATA_IMAGE_RGBA_F16_HDR) return false;
    if (fmt != RATA_IMAGE_EXR && depth != RATA_IMAGE_HDR && im->pix == RATA_IMAGE_RGBA_F16_HDR) return false;

    /* JPEG and WebP start from packed 8-bit pixels */
    const uint8_t* px = (const uint8_t*)im->px;
    uint8_t*       own = NULL;
    if ((fmt == RATA_IMAGE_WEBP || fmt == RATA_IMAGE_JPEG) && (im->pix != RATA_IMAGE_BGRA8 || im->stride != (size_t)im->w * 4u)) {
        Conv c;
        own = (uint8_t*)malloc((size_t)im->w * (size_t)im->h * 4u);
        if (!own || !conv_init(&c, im, TO_U8)) { free(own); return false; }
        for (int y = 0; y < im->h; y++) {
            uint8_t* d = own + (size_t)y * (size_t)im->w * 4u;
            conv_row(&c, y, d);
            for (int x = im->w - 1; x >= 0; x--) {
                uint8_t r = d[x * 3], g = d[x * 3 + 1], b = d[x * 3 + 2];
                d[x * 4] = b; d[x * 4 + 1] = g; d[x * 4 + 2] = r; d[x * 4 + 3] = 255;
            }
        }
        free(c.lut);
        px = own;
    }
    if (fmt == RATA_IMAGE_WEBP) {
        bool ok = rata_webp_write(path, (const uint32_t*)(const void*)px, im->w, im->h);
        free(own);
        return ok;
    }

    FILE* f  = _wfopen(path, L"wb");
    bool  ok = f != NULL;
    if (ok && fmt == RATA_IMAGE_JPEG) {
        RataJpegEnc*   e = rata_jpeg_create(im->w, im->h, quality, sub, 0);
        const uint8_t* b = NULL;
        size_t         n = e ? rata_jpeg_encode_bgra(e, px, im->w * 4, &b) : 0;
        ok = n && wr(f, b, n);
        rata_jpeg_destroy(e);
    } else if (ok && fmt == RATA_IMAGE_BMP) {
        Conv c;
        ok = conv_init(&c, im, TO_U8) && bmp_write(f, im, &c);
        free(c.lut);
    } else if (ok) {
        ok = fmt == RATA_IMAGE_AVIF || fmt == RATA_IMAGE_AV2 ? avif_write(f, im, depth, quality, fmt == RATA_IMAGE_AV2) : fmt == RATA_IMAGE_JXL ? jxl_write(f, im, depth, quality) : fmt == RATA_IMAGE_PNG ? png_write(f, im, depth) : fmt == RATA_IMAGE_TIFF ? tiff_write(f, im, depth) : exr_write(f, im);
    }
    if (f) ok = fclose(f) == 0 && ok;
    if (f && !ok) DeleteFileW(path);
    free(own);
    return ok;
}
