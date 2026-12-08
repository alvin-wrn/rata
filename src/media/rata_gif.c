#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include "media/rata_gif.h"

#include <windows.h>
#include <emmintrin.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define GIF_CELLS   262144          /* 6 bits per channel */
#define GIF_NONE    0xFFFFu
#define GIF_THREADS 8
#define GIF_GAP     8               /* pixels */
#define GIF_JOBS    (GIF_THREADS + 2)

typedef struct Lab { float l, a, b, pad; } Lab;

typedef struct Palette {
    int     n;
    uint8_t rgb[256][3];
    float   l[256], a[256], b[256];         /* filled up to a multiple of 4 with colors nothing is near */
} Palette;

/* ---- Color ---------------------------------------------------------------------------------- */

static INIT_ONCE g_once = INIT_ONCE_STATIC_INIT;
static float     g_lin[256];
static Lab       g_cell[GIF_CELLS];         /* the middle of each cell */

static int cell_of(int r, int g, int b) { return (r >> 2) << 12 | (g >> 2) << 6 | (b >> 2); }

static Lab lab_of(int r8, int g8, int b8) {
    const float r = g_lin[r8], g = g_lin[g8], b = g_lin[b8];
    const float l = cbrtf(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
    const float m = cbrtf(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
    const float s = cbrtf(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
    return (Lab){ 0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
                  1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
                  0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s, 0.0f };
}

static BOOL CALLBACK color_init(PINIT_ONCE o, PVOID p, PVOID* c) {
    (void)o; (void)p; (void)c;
    for (int i = 0; i < 256; ++i) {
        const float v = (float)i / 255.0f;
        g_lin[i] = v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f);
    }
    for (int i = 0; i < GIF_CELLS; ++i) {
        const int r = i >> 12, g = (i >> 6) & 63, b = i & 63;
        g_cell[i] = lab_of(r << 2 | r >> 4, g << 2 | g >> 4, b << 2 | b >> 4);
    }
    return TRUE;
}

static void palette_lab(Palette* p) {
    for (int i = 0; i < 256; ++i) {
        const Lab c = i < p->n ? lab_of(p->rgb[i][0], p->rgb[i][1], p->rgb[i][2]) : (Lab){ 1e9f, 1e9f, 1e9f, 0.0f };
        p->l[i] = c.l;
        p->a[i] = c.a;
        p->b[i] = c.b;
    }
}

static int nearest(const Palette* p, const Lab* c, float* dist) {
    const __m128 l = _mm_set1_ps(c->l), a = _mm_set1_ps(c->a), b = _mm_set1_ps(c->b);
    __m128  best = _mm_set1_ps(1e30f);
    __m128i at = _mm_setzero_si128(), i = _mm_set_epi32(3, 2, 1, 0);
    for (int k = 0; k < p->n; k += 4) {
        const __m128 dl = _mm_sub_ps(_mm_loadu_ps(p->l + k), l), da = _mm_sub_ps(_mm_loadu_ps(p->a + k), a), db = _mm_sub_ps(_mm_loadu_ps(p->b + k), b);
        const __m128 d  = _mm_add_ps(_mm_mul_ps(dl, dl), _mm_add_ps(_mm_mul_ps(da, da), _mm_mul_ps(db, db)));
        const __m128i m = _mm_castps_si128(_mm_cmplt_ps(d, best));
        best = _mm_min_ps(best, d);
        at   = _mm_or_si128(_mm_and_si128(m, i), _mm_andnot_si128(m, at));
        i    = _mm_add_epi32(i, _mm_set1_epi32(4));
    }
    float   d[4];
    int32_t n[4];
    _mm_storeu_ps(d, best);
    _mm_storeu_si128((__m128i*)(void*)n, at);
    int w = 0;
    for (int k = 1; k < 4; ++k) if (d[k] < d[w] || (d[k] == d[w] && n[k] < n[w])) w = k;
    if (dist) *dist = d[w];
    return n[w];
}

/* ---- Jobs ----------------------------------------------------------------------------------- */

typedef struct Cell { int32_t at; float w; } Cell;

/* What a worker needs besides the picture */
typedef struct Work {
    uint32_t  cnt[GIF_CELLS], sum[GIF_CELLS][3];
    Cell      cell[GIF_CELLS];
    uint16_t  near_at[GIF_CELLS];
    int32_t*  err;                          /* two rows of the error diffusion */
    /* LZW */
    uint32_t  key[8192];
    uint16_t  val[8192];
    uint16_t  child[4097], sibling[4097];
    uint8_t   sym[4097];
    float     dist[256][256];
} Work;

typedef struct Job {
    uint32_t* px;                           /* BGR, and 255 on top where it changed */
    uint8_t*  idx;
    uint8_t*  out;
    size_t    len, cap;
    int       x, y, w, h;
    int64_t   start;                        /* 1/100 s */
    bool      first;                        /* its colors are for the whole file */
    bool      global, failed;
    Palette   pal;
    volatile LONG done;
} Job;

struct RataGif {
    RataGifOpts o;
    HANDLE    file;
    DWORD     error;                        /* of the first write that failed */
    uint64_t  bytes;
    int       tol;                          /* difference of a channel that is left out */
    float     lossy;                        /* and of a color, squared */
    uint32_t* ref;                          /* the source of each pixel when it was last written */
    uint32_t* late;                         /* a picture too close to the one before */
    bool      late_on;
    bool      any;
    int64_t   t0;                           /* start of the newest picture */

    Job       job[GIF_JOBS];
    int       n_job, n_th;
    uint64_t  head, tail;                   /* pictures begun, and written */
    uint64_t  next;                         /* to be taken by a worker (lock) */
    uint64_t  given;
    bool      quit;
    Palette   pal;                          /* of the file: ready after the first job */
    volatile LONG pal_ready;
    SRWLOCK            lock;
    CONDITION_VARIABLE work_cv, done_cv;
    HANDLE    th[GIF_THREADS];
};

/* Every color as it is when there are at most `max`; the pixels get their numbers */
static bool exact_colors(Job* j, int stride, int max) {
    uint32_t key[1024];
    uint8_t  at[1024];
    memset(key, 0, sizeof(key));
    Palette* p = &j->pal;
    p->n = 0;
    uint32_t last = 0u;
    uint8_t  last_at = 0u;
    for (int y = 0; y < j->h; ++y) {
        const uint32_t* s = j->px + (size_t)(j->y + y) * (size_t)stride + j->x;
        uint8_t*        d = j->idx + (size_t)y * (size_t)j->w;
        for (int x = 0; x < j->w; ++x) {
            const uint32_t c = s[x];
            if (!(c >> 24)) continue;
            if (c != last) {
                uint32_t h = (c * 2654435761u) >> 22;
                while (key[h] && key[h] != c) h = (h + 1u) & 1023u;
                if (!key[h]) {
                    if (p->n >= max) return false;
                    key[h] = c;
                    at[h]  = (uint8_t)p->n;
                    p->rgb[p->n][0] = (uint8_t)(c >> 16);
                    p->rgb[p->n][1] = (uint8_t)(c >> 8);
                    p->rgb[p->n][2] = (uint8_t)c;
                    p->n++;
                }
                last    = c;
                last_at = at[h];
            }
            d[x] = last_at;
        }
    }
    return true;
}

/* Short gaps of "not changed" inside what did change cost more than they save: they are written as well */
static void close_gaps(Job* j, int stride) {
    for (int y = 0; y < j->h; ++y) {
        uint32_t* s = j->px + (size_t)(j->y + y) * (size_t)stride + j->x;
        int last = -100;
        for (int x = 0; x < j->w; ++x) {
            if (!(s[x] >> 24)) continue;
            if (x - last <= GIF_GAP) for (int i = last + 1; i < x; ++i) s[i] |= 0xFF000000u;
            last = x;
        }
    }
}

static int histogram(Work* k, const Job* j, int stride) {
    memset(k->cnt, 0, sizeof(k->cnt));
    memset(k->sum, 0, sizeof(k->sum));
    const int step = (int64_t)j->w * j->h > 8000000 ? 2 : 1;
    for (int y = 0; y < j->h; y += step) {
        const uint32_t* s = j->px + (size_t)(j->y + y) * (size_t)stride + j->x;
        for (int x = 0; x < j->w; ++x) {
            const uint32_t c = s[x];
            if (!(c >> 24)) continue;
            const int r = (int)(c >> 16 & 255u), g = (int)(c >> 8 & 255u), b = (int)(c & 255u), i = cell_of(r, g, b);
            k->cnt[i]++;
            k->sum[i][0] += (uint32_t)r;
            k->sum[i][1] += (uint32_t)g;
            k->sum[i][2] += (uint32_t)b;
        }
    }
    int n = 0;
    for (int i = 0; i < GIF_CELLS; ++i) {
        if (k->cnt[i]) k->cell[n++] = (Cell){ i, powf((float)k->cnt[i], 0.75f) };   /* large areas do not take it all */
    }
    return n;
}

typedef struct Box { int from, to, axis; float cut, err; } Box;

static void box_look(const Cell* c, Box* b) {
    double w = 0.0, m[3] = { 0 }, q[3] = { 0 };
    for (int i = b->from; i < b->to; ++i) {
        const Lab*   p = &g_cell[c[i].at];
        const double k = (double)c[i].w, v[3] = { (double)p->l, (double)p->a, (double)p->b };
        w += k;
        for (int a = 0; a < 3; ++a) { m[a] += k * v[a]; q[a] += k * v[a] * v[a]; }
    }
    double most = -1.0, all = 0.0;
    for (int a = 0; a < 3; ++a) {
        const double e = q[a] - m[a] * m[a] / w;
        all += e;
        if (e > most) { most = e; b->axis = a; b->cut = (float)(m[a] / w); }
    }
    b->err = b->to - b->from > 1 ? (float)all : 0.0f;
}

static float axis_of(const Lab* p, int a) { return a == 0 ? p->l : (a == 1 ? p->a : p->b); }

/* Boxes split where they are worst, then some rounds of k-means */
static void cluster(Work* k, int n, int max, Palette* p) {
    Box box[256];
    int nb = 1;
    Cell* c = k->cell;
    box[0] = (Box){ 0, n, 0, 0.0f, 0.0f };
    box_look(c, &box[0]);
    while (nb < max) {
        int w = 0;
        for (int i = 1; i < nb; ++i) if (box[i].err > box[w].err) w = i;
        if (box[w].err <= 1e-9f) break;
        int lo = box[w].from, hi = box[w].to;
        while (lo < hi) {
            if (axis_of(&g_cell[c[lo].at], box[w].axis) <= box[w].cut) ++lo;
            else { const Cell t = c[lo]; c[lo] = c[--hi]; c[hi] = t; }
        }
        if (lo == box[w].from || lo == box[w].to) { box[w].err = 0.0f; continue; }     /* equal but for rounding */
        box[nb] = (Box){ lo, box[w].to, 0, 0.0f, 0.0f };
        box[w].to = lo;
        box_look(c, &box[w]);
        box_look(c, &box[nb++]);
    }
    p->n = nb;
    for (int i = 0; i < 256; ++i) p->l[i] = p->a[i] = p->b[i] = 1e9f;
    for (int i = 0; i < nb; ++i) {
        double w = 0.0, l = 0.0, a = 0.0, b = 0.0;
        for (int q = box[i].from; q < box[i].to; ++q) {
            const Lab* v = &g_cell[c[q].at];
            w += c[q].w; l += (double)(c[q].w * v->l); a += (double)(c[q].w * v->a); b += (double)(c[q].w * v->b);
        }
        p->l[i] = (float)(l / w); p->a[i] = (float)(a / w); p->b[i] = (float)(b / w);
    }
    double   s[256][4];
    uint64_t rgb[256][4];
    const int rounds = n > 60000 ? 2 : 4;
    for (int r = 0; r < rounds; ++r) {
        memset(s, 0, sizeof(s));
        memset(rgb, 0, sizeof(rgb));
        for (int i = 0; i < n; ++i) {
            const int  at = c[i].at;
            const Lab* v  = &g_cell[at];
            const int  q  = nearest(p, v, NULL);
            s[q][0] += c[i].w; s[q][1] += (double)(c[i].w * v->l); s[q][2] += (double)(c[i].w * v->a); s[q][3] += (double)(c[i].w * v->b);
            rgb[q][0] += k->cnt[at];
            for (int a = 0; a < 3; ++a) rgb[q][a + 1] += k->sum[at][a];
        }
        for (int i = 0; i < nb; ++i) {
            if (s[i][0] <= 0.0) continue;
            p->l[i] = (float)(s[i][1] / s[i][0]); p->a[i] = (float)(s[i][2] / s[i][0]); p->b[i] = (float)(s[i][3] / s[i][0]);
        }
    }
    /* The colors themselves come from the pixels, not from the middle of the cells */
    int m = 0;
    for (int i = 0; i < nb; ++i) {
        if (!rgb[i][0]) continue;
        for (int a = 0; a < 3; ++a) p->rgb[m][a] = (uint8_t)((rgb[i][a + 1] + rgb[i][0] / 2u) / rgb[i][0]);
        ++m;
    }
    p->n = m;
    palette_lab(p);
}

/* Mean squared distance of the picture to a palette */
static float palette_error(const Work* k, int n, const Palette* p) {
    double w = 0.0, e = 0.0;
    for (int i = 0; i < n; ++i) {
        float d;
        nearest(p, &g_cell[k->cell[i].at], &d);
        w += k->cell[i].w;
        e += (double)(k->cell[i].w * d);
    }
    return w > 0.0 ? (float)(e / w) : 0.0f;
}

static int clamp8(int v) { return v < 0 ? 0 : (v > 255 ? 255 : v); }

static int near_cell(Work* k, const Palette* p, int r, int g, int b) {
    const int i = cell_of(r, g, b);
    if (k->near_at[i] == GIF_NONE) k->near_at[i] = (uint16_t)nearest(p, &g_cell[i], NULL);
    return k->near_at[i];
}

static void map_plain(Work* k, Job* j, int stride, const Palette* p, int amp) {
    static const uint8_t kBayer[8][8] = {
        {  0, 32,  8, 40,  2, 34, 10, 42 }, { 48, 16, 56, 24, 50, 18, 58, 26 }, { 12, 44,  4, 36, 14, 46,  6, 38 }, { 60, 28, 52, 20, 62, 30, 54, 22 },
        {  3, 35, 11, 43,  1, 33,  9, 41 }, { 51, 19, 59, 27, 49, 17, 57, 25 }, { 15, 47,  7, 39, 13, 45,  5, 37 }, { 63, 31, 55, 23, 61, 29, 53, 21 }
    };
    for (int y = 0; y < j->h; ++y) {
        const uint32_t* s = j->px + (size_t)(j->y + y) * (size_t)stride + j->x;
        uint8_t*        d = j->idx + (size_t)y * (size_t)j->w;
        for (int x = 0; x < j->w; ++x) {
            const uint32_t c = s[x];
            if (!(c >> 24)) continue;
            /* By the place in the whole picture, so that it stays where it is */
            const int o = amp ? ((2 * kBayer[(j->y + y) & 7][(j->x + x) & 7] - 63) * amp) / 126 : 0;
            d[x] = (uint8_t)near_cell(k, p, clamp8((int)(c >> 16 & 255u) + o), clamp8((int)(c >> 8 & 255u) + o), clamp8((int)(c & 255u) + o));
        }
    }
}

/* More than this comes out as specks of another color */
static int carried(int e) { e >>= 4; return e < -32 ? -32 : (e > 32 ? 32 : e); }

/* Floyd-Steinberg, each row the other way */
static void map_diffuse(Work* k, Job* j, int stride, const Palette* p) {
    const size_t row = ((size_t)j->w + 2u) * 3u;
    int32_t *now = k->err, *below = k->err + row;
    memset(k->err, 0, 2u * row * sizeof(int32_t));
    for (int y = 0; y < j->h; ++y) {
        const uint32_t* s = j->px + (size_t)(j->y + y) * (size_t)stride + j->x;
        uint8_t*        d = j->idx + (size_t)y * (size_t)j->w;
        const int dir = (y & 1) ? -1 : 1;
        int x = dir > 0 ? 0 : j->w - 1;
        for (int i = 0; i < j->w; ++i, x += dir) {
            const uint32_t c = s[x];
            if (!(c >> 24)) continue;               /* the error ends at what stays */
            int32_t* e = now + (x + 1) * 3;
            const int v[3] = { clamp8((int)(c >> 16 & 255u) + carried(e[0])), clamp8((int)(c >> 8 & 255u) + carried(e[1])), clamp8((int)(c & 255u) + carried(e[2])) };
            const int q = near_cell(k, p, v[0], v[1], v[2]);
            d[x] = (uint8_t)q;
            int32_t *f = e + dir * 3, *b = below + (x + 1) * 3;
            for (int a = 0; a < 3; ++a) {
                const int r = v[a] - p->rgb[q][a];
                f[a]            += r * 7;
                b[a - dir * 3]  += r * 3;
                b[a]            += r * 5;
                b[a + dir * 3]  += r;
            }
        }
        int32_t* t = now;
        now   = below;
        below = t;
        memset(below, 0, row * sizeof(int32_t));
    }
}

/* ---- LZW ------------------------------------------------------------------------------------ */

typedef struct Bits { Job* j; uint32_t acc; int n; size_t block; } Bits;

static bool out_room(Job* j, size_t more) {
    if (j->len + more <= j->cap) return true;
    size_t   cap = (j->len + more) * 2u;
    uint8_t* p   = (uint8_t*)realloc(j->out, cap);
    if (!p) return false;
    j->out = p;
    j->cap = cap;
    return true;
}

static void put_byte(Bits* b, uint8_t v) {
    Job* j = b->j;
    if (j->len - b->block == 256u) {                /* a block holds up to 255 bytes, and says how many first */
        j->out[b->block] = 255u;
        b->block = j->len++;
    }
    j->out[j->len++] = v;
}

static void put_code(Bits* b, uint32_t code, int size) {
    b->acc |= code << b->n;
    b->n   += size;
    while (b->n >= 8) {
        put_byte(b, (uint8_t)b->acc);
        b->acc >>= 8;
        b->n    -= 8;
    }
}

static uint32_t lzw_find(const Work* k, uint32_t key) {
    uint32_t h = (key * 2654435761u) >> 19;
    while (k->key[h] && k->key[h] != key) h = (h + 1u) & 8191u;
    return h;
}

/* lossy: another color up to that far away is taken when the sequence goes on with it. `clear_at`: the
   number for "not changed", that nothing else can stand for. */
static bool lzw(Work* k, Job* j, int bits, int clear_at, const Palette* p, float lossy) {
    const uint32_t clear = 1u << bits, end = clear + 1u;
    const size_t   n = (size_t)j->w * (size_t)j->h;
    if (lossy > 0.0f) {
        for (int a = 0; a < p->n; ++a) {
            for (int b = 0; b < p->n; ++b) {
                const float l = p->l[a] - p->l[b], u = p->a[a] - p->a[b], v = p->b[a] - p->b[b];
                k->dist[a][b] = l * l + u * u + v * v;
            }
        }
    }
    if (!out_room(j, n + n / 2u + n / 64u + 1024u)) return false;   /* 12 bits for each, at worst */
    j->out[j->len++] = (uint8_t)bits;
    Bits b = { j, 0u, 0, j->len };
    j->len++;
    int      size = bits + 1;
    uint32_t next = end + 1u;
    memset(k->key, 0, sizeof(k->key));
    memset(k->child, 0, sizeof(k->child));
    put_code(&b, clear, size);
    uint32_t cur = j->idx[0];
    for (size_t i = 1; i < n; ++i) {
        const uint8_t  c   = j->idx[i];
        const uint32_t key = (cur << 8 | c) + 1u, h = lzw_find(k, key);
        if (k->key[h]) { cur = k->val[h]; continue; }
        if (lossy > 0.0f && c != clear_at) {
            float    least = lossy;
            uint32_t to    = 0u;
            for (uint32_t q = k->child[cur]; q; q = k->sibling[q]) {
                if (k->sym[q] != clear_at && k->dist[c][k->sym[q]] < least) { least = k->dist[c][k->sym[q]]; to = q; }
            }
            if (to) { cur = to; continue; }
        }
        put_code(&b, cur, size);
        if (next < 4096u) {
            k->key[h] = key;
            k->val[h] = (uint16_t)next;
            k->sym[next]     = c;
            k->sibling[next] = k->child[cur];
            k->child[cur]    = (uint16_t)next;
            if (next == (1u << size) && size < 12) ++size;
            ++next;
        } else {
            put_code(&b, clear, size);
            size = bits + 1;
            next = end + 1u;
            memset(k->key, 0, sizeof(k->key));
            memset(k->child, 0, sizeof(k->child));
        }
        cur = c;
    }
    put_code(&b, cur, size);
    if (next == (1u << size) && size < 12) ++size;      /* the reader has learned one more by now */
    put_code(&b, end, size);
    if (b.n > 0) put_byte(&b, (uint8_t)b.acc);
    j->out[b.block] = (uint8_t)(j->len - b.block - 1u);
    if (j->len - b.block > 1u) j->out[j->len++] = 0u;
    return true;
}

static int bits_for(int n) {
    int b = 1;
    while ((1 << b) < n) ++b;
    return b;
}

static void put16(uint8_t* p, int v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

static size_t put_table(uint8_t* o, const Palette* p, int bits) {
    memset(o, 0, (size_t)3 << bits);
    memcpy(o, p->rgb, (size_t)p->n * 3u);
    return (size_t)3 << bits;
}

/* ---- A picture ------------------------------------------------------------------------------ */

static void job_run(RataGif* g, Job* j, Work* k) {
    const int stride = g->o.w, max = g->o.colors > 255 ? 255 : g->o.colors;       /* one number is for "not changed" */
    const size_t n = (size_t)j->w * (size_t)j->h;
    bool exact = exact_colors(j, stride, max);
    int  cells = 0;
    if (exact) palette_lab(&j->pal);
    if (!exact) {
        if (g->tol) close_gaps(j, stride);
        cells = histogram(k, j, stride);
        cluster(k, cells, max, &j->pal);
    }
    if (j->first) {
        AcquireSRWLockExclusive(&g->lock);
        g->pal = j->pal;
        g->pal_ready = 1;
        ReleaseSRWLockExclusive(&g->lock);
        WakeAllConditionVariable(&g->done_cv);
        j->global = true;
    } else {
        AcquireSRWLockExclusive(&g->lock);
        while (!g->pal_ready) SleepConditionVariableSRW(&g->done_cv, &g->lock, INFINITE, 0);
        ReleaseSRWLockExclusive(&g->lock);
        if (exact) {
            uint8_t to[256] = { 0 };
            bool    all = true;
            for (int i = 0; i < j->pal.n && all; ++i) {
                int q = 0;
                while (q < g->pal.n && memcmp(g->pal.rgb[q], j->pal.rgb[i], 3) != 0) ++q;
                all   = q < g->pal.n;
                to[i] = (uint8_t)q;
            }
            if (all) {
                for (size_t i = 0; i < n; ++i) j->idx[i] = to[j->idx[i]];      /* of those that did not change, anything */
                j->global = true;
            }
        } else {
            j->global = palette_error(k, cells, &g->pal) <= 1.1f * palette_error(k, cells, &j->pal);
        }
    }
    const Palette* p = j->global ? &g->pal : &j->pal;
    if (!exact) {
        memset(k->near_at, 0xFF, sizeof(k->near_at));
        if (g->o.dither == RATA_GIF_DITHER_DIFFUSION) {
            map_diffuse(k, j, stride, p);
        } else {
            /* As strong as the steps between the colors of this picture */
            float amp = g->o.dither == RATA_GIF_DITHER_PATTERN ? 255.0f * 2.5f * sqrtf(palette_error(k, cells, p)) : 0.0f;
            map_plain(k, j, stride, p, amp > 64.0f ? 64 : (int)(amp + 0.5f));
        }
    }
    const int none = p->n, table = bits_for(p->n + 1);
    for (int y = 0; y < j->h; ++y) {
        const uint32_t* s = j->px + (size_t)(j->y + y) * (size_t)stride + j->x;
        uint8_t*        d = j->idx + (size_t)y * (size_t)j->w;
        for (int x = 0; x < j->w; ++x) if (!(s[x] >> 24)) d[x] = (uint8_t)none;
    }

    j->len = 0;
    if (!out_room(j, 1024u)) { j->failed = true; return; }
    uint8_t* o = j->out;
    o[0] = 0x2C;
    put16(o + 1, j->x);
    put16(o + 3, j->y);
    put16(o + 5, j->w);
    put16(o + 7, j->h);
    o[9] = j->global ? 0u : (uint8_t)(0x80 | (table - 1));
    j->len = 10u;
    if (!j->global) j->len += put_table(o + j->len, &j->pal, table);
    j->failed = !lzw(k, j, table < 2 ? 2 : table, none, p, g->lossy);
}

static DWORD WINAPI gif_worker(LPVOID user) {
    RataGif* g = (RataGif*)user;
    Work*    k = (Work*)calloc(1, sizeof(Work));
    if (k) k->err = (int32_t*)malloc(((size_t)g->o.w + 2u) * 6u * sizeof(int32_t));
    AcquireSRWLockExclusive(&g->lock);
    for (;;) {
        while (!g->quit && g->next == g->given) SleepConditionVariableSRW(&g->work_cv, &g->lock, INFINITE, 0);
        if (g->next == g->given) break;
        Job* j = &g->job[g->next++ % (uint64_t)g->n_job];
        ReleaseSRWLockExclusive(&g->lock);
        if (k && k->err) job_run(g, j, k);
        else             j->failed = true;
        AcquireSRWLockExclusive(&g->lock);
        if (j->first) g->pal_ready = 1;             /* nobody waits for one that failed */
        j->done = 1;
        WakeAllConditionVariable(&g->done_cv);
    }
    ReleaseSRWLockExclusive(&g->lock);
    if (k) free(k->err);
    free(k);
    return 0;
}

/* ---- File ----------------------------------------------------------------------------------- */

static bool gif_write(RataGif* g, const void* p, size_t n) {
    if (g->error) return false;
    DWORD w = 0;
    if (!WriteFile(g->file, p, (DWORD)n, &w, NULL) || w != (DWORD)n) {
        g->error = GetLastError();
        if (!g->error) g->error = ERROR_DISK_FULL;
        return false;
    }
    g->bytes += n;
    return true;
}

static bool gif_header(RataGif* g) {
    uint8_t h[13 + 768 + 19];
    const int bits = bits_for(g->pal.n + 1);
    memcpy(h, "GIF89a", 6);
    put16(h + 6, g->o.w);
    put16(h + 8, g->o.h);
    h[10] = (uint8_t)(0xF0 | (bits - 1));
    h[11] = h[12] = 0u;
    size_t n = 13u + put_table(h + 13, &g->pal, bits);
    if (g->o.loop) {
        memcpy(h + n, "\x21\xFF\x0BNETSCAPE2.0\x03\x01\x00\x00\x00", 19);
        n += 19u;
    }
    return gif_write(g, h, n);
}

static bool gif_control(RataGif* g, int none, int64_t delay) {
    uint8_t c[8] = { 0x21, 0xF9, 4, 0x05, 0, 0, (uint8_t)none, 0 };     /* stays, one number is transparent */
    put16(c + 4, (int)delay);
    return gif_write(g, c, 8);
}

/* The oldest picture, shown until `end` */
static void write_oldest(RataGif* g, int64_t end) {
    Job* j = &g->job[g->tail % (uint64_t)g->n_job];
    AcquireSRWLockExclusive(&g->lock);
    while (!j->done) SleepConditionVariableSRW(&g->done_cv, &g->lock, INFINITE, 0);
    ReleaseSRWLockExclusive(&g->lock);
    if (j->failed && !g->error) g->error = ERROR_NOT_ENOUGH_MEMORY;
    if (g->tail == 0u && !g->error) gif_header(g);
    const int none = j->global ? g->pal.n : j->pal.n;
    int64_t   d    = end - j->start;
    if (d < 2) d = 2;
    if (gif_control(g, none, d > 65535 ? 65535 : d)) gif_write(g, j->out, j->len);
    for (d -= 65535; d > 0; d -= 65535) {           /* nothing new, for longer than one can say */
        const int     gn  = g->pal.n, bits = bits_for(gn + 1) < 2 ? 2 : bits_for(gn + 1);
        uint32_t      v   = (1u << bits) | (uint32_t)gn << (bits + 1) | ((1u << bits) + 1u) << (2 * (bits + 1));
        const uint8_t im[] = { 0x2C, 0, 0, 0, 0, 1, 0, 1, 0, 0, (uint8_t)bits, 4, (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24), 0 };
        if (!gif_control(g, gn, d > 65535 ? 65535 : (d < 2 ? 2 : d))) break;
        gif_write(g, im, sizeof(im));
    }
    g->tail++;
}

static int64_t start_of(RataGif* g, uint64_t no) { return g->job[no % (uint64_t)g->n_job].start; }

/* Takes what changed: false when nothing did */
static bool take_changes(RataGif* g, Job* j, const uint8_t* bgra, int stride) {
    const int w = g->o.w, h = g->o.h;
    const __m128i rgb = _mm_set1_epi32(0x00FFFFFF), top = _mm_set1_epi32((int)0xFF000000u), tol = _mm_set1_epi8((char)g->tol), zero = _mm_setzero_si128();
    int x0 = w, x1 = -1, y0 = h, y1 = -1;
    for (int y = 0; y < h; ++y) {
        const uint8_t* s = bgra + (size_t)y * (size_t)stride;
        uint32_t*      r = g->ref + (size_t)y * (size_t)w;
        uint32_t*      d = j->px + (size_t)y * (size_t)w;
        int a = w, b = -1, x = 0;
        for (; x + 4 <= w; x += 4) {
            const __m128i v = _mm_and_si128(_mm_loadu_si128((const __m128i*)(const void*)(s + (size_t)x * 4u)), rgb);
            const __m128i o = _mm_loadu_si128((const __m128i*)(void*)(r + x));
            const __m128i q = _mm_subs_epu8(_mm_or_si128(_mm_subs_epu8(v, o), _mm_subs_epu8(o, v)), tol);
            const __m128i same = g->any ? _mm_cmpeq_epi32(q, zero) : zero;
            _mm_storeu_si128((__m128i*)(void*)(d + x), _mm_or_si128(v, _mm_andnot_si128(same, top)));
            _mm_storeu_si128((__m128i*)(void*)(r + x), _mm_or_si128(_mm_and_si128(same, o), _mm_andnot_si128(same, v)));
            if (_mm_movemask_epi8(same) != 0xFFFF) { if (a > x) a = x; b = x + 3; }
        }
        for (; x < w; ++x) {
            uint32_t v;
            memcpy(&v, s + (size_t)x * 4u, 4);
            v &= 0x00FFFFFFu;
            bool same = g->any;
            for (int c = 0; c < 24 && same; c += 8) same = abs((int)(v >> c & 255u) - (int)(r[x] >> c & 255u)) <= g->tol;
            d[x] = v | (same ? 0u : 0xFF000000u);
            if (!same) { r[x] = v; if (a > x) a = x; b = x; }
        }
        if (b < 0) continue;
        while (!(d[a] >> 24)) ++a;
        while (!(d[b] >> 24)) --b;
        if (a < x0) x0 = a;
        if (b > x1) x1 = b;
        if (y0 == h) y0 = y;
        y1 = y;
    }
    if (y1 < 0) return false;
    j->x = x0;
    j->y = y0;
    j->w = x1 - x0 + 1;
    j->h = y1 - y0 + 1;
    return true;
}

static bool add_picture(RataGif* g, const uint8_t* bgra, int stride, int64_t start) {
    if (g->head - g->tail == (uint64_t)g->n_job) write_oldest(g, start_of(g, g->tail + 1u));
    Job* j = &g->job[g->head % (uint64_t)g->n_job];
    g->t0 = start;
    if (!take_changes(g, j, bgra, stride)) return !g->error;      /* the one before goes on */
    j->start  = start;
    j->first  = !g->any;
    j->global = j->failed = false;
    j->done   = 0;
    g->any    = true;
    g->head++;
    AcquireSRWLockExclusive(&g->lock);
    g->given = g->head;
    ReleaseSRWLockExclusive(&g->lock);
    WakeConditionVariable(&g->work_cv);
    while (g->head - g->tail > 1u && InterlockedCompareExchange(&g->job[g->tail % (uint64_t)g->n_job].done, 0, 0)) write_oldest(g, start_of(g, g->tail + 1u));
    return !g->error;
}

static int64_t to_cs(int64_t t) { return t <= 0 ? 0 : (t + 50000) / 100000; }

bool rata_gif_frame(RataGif* g, const uint8_t* bgra, int stride, int64_t t) {
    if (!g || g->error) { if (g) SetLastError(g->error); return false; }
    const int64_t at = to_cs(t);
    bool ok = true;
    if (g->any && at < g->t0 + 2) {                 /* kept, in case it is the last one for a while */
        for (int y = 0; y < g->o.h; ++y) memcpy(g->late + (size_t)y * (size_t)g->o.w, bgra + (size_t)y * (size_t)stride, (size_t)g->o.w * 4u);
        g->late_on = true;
        return true;
    }
    if (g->late_on && at >= g->t0 + 4) ok = add_picture(g, (const uint8_t*)g->late, g->o.w * 4, g->t0 + 2);
    g->late_on = false;
    if (ok) ok = add_picture(g, bgra, stride, at);
    if (!ok) SetLastError(g->error);
    return ok;
}

static void gif_free(RataGif* g) {
    AcquireSRWLockExclusive(&g->lock);
    g->quit = true;
    ReleaseSRWLockExclusive(&g->lock);
    WakeAllConditionVariable(&g->work_cv);
    for (int i = 0; i < g->n_th; ++i) {
        WaitForSingleObject(g->th[i], INFINITE);
        CloseHandle(g->th[i]);
    }
    for (int i = 0; i < GIF_JOBS; ++i) { free(g->job[i].px); free(g->job[i].idx); free(g->job[i].out); }
    if (g->file != INVALID_HANDLE_VALUE) CloseHandle(g->file);
    free(g->ref);
    free(g->late);
    free(g);
}

RataGif* rata_gif_open(const wchar_t* path, const RataGifOpts* o) {
    if (!o || o->w < 1 || o->h < 1 || o->w > 65535 || o->h > 65535) { SetLastError(ERROR_INVALID_PARAMETER); return NULL; }
    InitOnceExecuteOnce(&g_once, color_init, NULL, NULL);
    RataGif* g = (RataGif*)calloc(1, sizeof(*g));
    if (!g) { SetLastError(ERROR_NOT_ENOUGH_MEMORY); return NULL; }
    g->o    = *o;
    g->file = INVALID_HANDLE_VALUE;
    if (g->o.colors < 2)   g->o.colors = 2;
    if (g->o.colors > 256) g->o.colors = 256;
    const int less = o->quality < 1 ? 99 : (o->quality > 100 ? 0 : 100 - o->quality);
    g->tol   = less / 4;
    g->lossy = 0.0025f * 0.0025f * (float)(less * less);
    InitializeSRWLock(&g->lock);
    InitializeConditionVariable(&g->work_cv);
    InitializeConditionVariable(&g->done_cv);

    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const size_t px = (size_t)o->w * (size_t)o->h;
    int th = o->threads > 0 ? o->threads : (int)si.dwNumberOfProcessors;
    if (th > GIF_THREADS) th = GIF_THREADS;
    while (th > 1 && (size_t)(th + 2) * px * 7u > (size_t)600 << 20) --th;
    g->n_job = th + 2;
    g->ref   = (uint32_t*)calloc(px, 4);
    g->late  = (uint32_t*)malloc(px * 4u);
    bool ok  = g->ref && g->late;
    for (int i = 0; i < g->n_job && ok; ++i) {
        g->job[i].px  = (uint32_t*)malloc(px * 4u);
        g->job[i].idx = (uint8_t*)calloc(px, 1);
        ok = g->job[i].px && g->job[i].idx;
    }
    DWORD err = ok ? 0 : ERROR_NOT_ENOUGH_MEMORY;
    if (ok) {
        g->file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
        if (g->file == INVALID_HANDLE_VALUE) err = GetLastError();
    }
    for (int i = 0; i < th && !err; ++i) {
        g->th[g->n_th] = CreateThread(NULL, 0, gif_worker, g, 0, NULL);
        if (g->th[g->n_th]) { SetThreadPriority(g->th[g->n_th], THREAD_PRIORITY_BELOW_NORMAL); g->n_th++; }
    }
    if (!err && g->n_th == 0) err = GetLastError();
    if (err) {
        const bool made = g->file != INVALID_HANDLE_VALUE;
        gif_free(g);
        if (made) DeleteFileW(path);
        SetLastError(err);
        return NULL;
    }
    return g;
}

bool rata_gif_close(RataGif* g, int64_t end) {
    if (!g) return true;
    const int64_t at = to_cs(end);
    if (g->late_on && !g->error && at >= g->t0 + 2) add_picture(g, (const uint8_t*)g->late, g->o.w * 4, g->t0 + 2);
    while (g->tail < g->head) write_oldest(g, g->tail + 1u < g->head ? start_of(g, g->tail + 1u) : at);
    gif_write(g, ";", 1);
    const DWORD err = g->error;
    gif_free(g);
    if (err) SetLastError(err);
    return err == 0;
}

uint64_t rata_gif_size(const RataGif* g) { return g ? g->bytes : 0u; }
