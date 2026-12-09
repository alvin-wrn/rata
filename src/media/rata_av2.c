/* AV2: each frame from itself or from the one before it, by blocks that move. The picture goes in tiles, one for each core.
   The tools of the norm that take long and give little are left off in the sequence header. */

#include "media/rata_av2.h"
#include "media/rata_av1_core.h"
#include "media/rata_av1_scene.h"
#include "media/rata_av2_tab.h"

#include <windows.h>
#include <immintrin.h>
#include <math.h>
#include <stdlib.h>

typedef int32_t I8 __attribute__((vector_size(32)));
typedef float   F8 __attribute__((vector_size(32)));

typedef struct Mb { uint8_t lw, lh, inter, skip, joint, cfl, cw, ch, soft, plain, fresh; Mv mv; } Mb;      /* 8x8; lw, lh: log2 of its block in 4x4s; cw, ch: of the one of its colour; soft: its guess was smooth; plain: without transform; fresh: its movement was written */
typedef struct Rim { uint16_t b[2][16 + 208]; uint16_t *a, *l; bool ha, hl, sa, sl; int nw, nh; } Rim;     /* pixels above and at the left, from -2; sa, sl: there it was smooth; nw, nh: in the picture */

typedef struct Cdf2 {                              /* a row: the numbers, how fast it learns and how many times it was used */
#define X(name, rows, width, q) uint16_t name[rows][width];
    AV2_CDFS(X)
#undef X
} Cdf2;

typedef struct Cost {                              /* in bits, from the probabilities of the moment */
    float zero[2][5][10][2], zero_v[12][2], eob[7][3][8], eob_more[2], sign[3][2];
    float low_end[5][4][5], low[5][21][6], high_end[5][4][3], high[5][15][4];
    float ulow_end[4][5], ulow[2][4][6], uhigh_end[4][3], uhigh[2][4][4], more_low[14][4], more[7][4], umore[4][4];
    float bob[3][3][3], id_base[3][7][4], id_more[3][7][4], id_sign[3][9][2];
} Cost;

/* A way to make the brightness of a block */
typedef struct Try { float j; uint8_t cut, plain, n, type[16]; uint16_t eob[16]; int32_t lev[4096]; uint16_t px[4096]; } Try;

typedef struct Ctx { uint8_t al[16], ad[16], ll[16], ld[16]; } Ctx;

typedef struct Tile {
    struct RataAv2* v;
    int      x0, y0, x1, y1;                       /* 4x4s */
    Cdf2     cdf;
    Cost     cost;
    Ec       ec;
    uint8_t  above[3][2][2048 + 32];               /* size and sign of the numbers above, by 4x4 of the plane, from the left of the tile */
    uint8_t  left[3][2][16];
    uint8_t  done[2][18][36];                      /* [colour][y + 1][x + 1]: 4x4s of the 64 already made, and of the next one above */
    int      sx, sy;
    float    best[4][4][8][8];                     /* plan of the 64: what each block costs, and how it is cut: 0 no, 1 across, 2 down */
    float    each[4][4][8][8][3];                  /* what each way to cut it costs */
    uint8_t  way[4][4][8][8];
    uint8_t  sure[4][4][8][8];                     /* way comes from trying */
    bool     sa[2], sl[2];                         /* [colour]: the block above and the one at the left are smooth */
    bool     apart, cfl_ok;                        /* the colour has its own cuts; it may be made from the brightness */
    Mv       go[4][4][8][8];                       /* where each block would come from */
    int      made;                                 /* 4x4s that are not just moved */
    Try      tr[2];
    size_t   size;
} Tile;

struct RataAv2 {
    RataAv1VideoOpts o;
    bool     still;
    int      w, h, bits, mw, mh, bw, bh;           /* 4x4s and 8x8s */
    Pool*    pool;
    Pic      src, old, rec[2];                     /* old: the source of the last frame */
    uint8_t* quiet;                                /* 16x16s that are as they were and were already looked at with these steps */
    uint8_t* tried;                                /* with which */
    uint16_t* low[2];                              /* brightness at a quarter, this frame and the last */
    int      lw, lh, lst;
    Mv*      far_;                                 /* where each 32x32 comes from, in whole pixels, seen in the small picture */
    int      fw, fh;
    Mv*      was;                                  /* mv of each 16x16 in the last frame, whole pixels */
    Mv*      now;
    int      cur;
    Mb*      mb;                                   /* with a row and a column before, whole 64s */
    int      mbst;
    uint8_t* tx[2];                                /* log2 of the sides of the transform at each 4x4 of the plane, in pixels */
    int      txst[2];
    int      cols, rows, lcols, lrows;
    int      tc[65], tr[65];                       /* where the tiles start, in 64s */
    Tile*    tile;
    Cdf2     start;
    const uint8_t* in;
    bool     key;
    int      q, step8;                             /* step8: 64 times the step of an orthonormal transform */
    float    step;                                 /* of one times 8 */
    float    lam, sl, sm;                          /* sm: bits against sums of differences */
    int      thr, side;
    uint8_t* out;
    size_t   cap;
    /* rate */
    int64_t  count, since_key;
    int      pace;                                 /* 0 tries all, to 3, the least: it follows the time there is */
    float    took;                                 /* a frame, against that time */
    int      keyint;
    double   target, err, cx[2], last_step;        /* bits for a frame; bits owed; bits times step, frames that move and whole ones */
    float*   past;                                 /* with a limit: bits of each frame of the last second */
    int      past_n;
    double   second;                               /* and their sum */
};

/* ---------------------------------------------------------------- arithmetic coder: as in AV1, with finer probabilities */

static inline void ec_go(Ec* e, uint32_t l, uint32_t r, int d) {
    int c = e->cnt, s = c + d;
    if (s >= 0) {
        if (e->n + 8 > e->cap) { ec_room(e); if (e->bad) return; }
        uint32_t m;
        c += 16;
        m = (1u << c) - 1u;
        if (s >= 8) {
            e->buf[e->n++] = (uint16_t)(l >> c);
            l &= m;
            c -= 8;
            m >>= 8;
        }
        e->buf[e->n++] = (uint16_t)(l >> c);
        s = c + d - 24;
        l &= m;
    }
    e->low = l << d;
    e->rng = r;
    e->cnt = s;
}

static inline void sym(Ec* e, uint16_t* f, int s, int n) {                /* f: n - 1 numbers, how fast, how many */
    const uint8_t* inc = &kAv2_inc[(n - 2) * 8];
    const uint32_t R = e->rng;
    const uint32_t cur = s == n - 1 ? 0 : ((R >> 8) * (((uint32_t)f[s] >> 7 << 4) + inc[s]) >> 7) << 3;
    const uint32_t prev = s ? ((R >> 8) * (((uint32_t)f[s - 1] >> 7 << 4) + inc[s - 1]) >> 7) << 3 : R;
    const uint32_t r = prev - cur;
    const int d = 15 - lg2(r);
    ec_go(e, e->low + R - prev, r << d, d);
    uint16_t* cnt = &f[n];
    const int t = (*cnt > 15) + (*cnt > 31), rate = 3 + t + (n > 3 ? 2 : 1) + kAv2_learn[f[n - 1] * 3 + t];
    for (int i = 0; i < n - 1; i++) f[i] = (uint16_t)(i < s ? f[i] + ((32768 - f[i]) >> rate) : f[i] - (f[i] >> rate));
    if (*cnt < 32) ++*cnt;
}
#define S2(e, row, s) sym(e, row, s, (int)(sizeof(row) / 2) - 1)

static inline void raw(Ec* e, uint32_t v, int n) {
    while (n-- > 0) { const uint32_t half = e->rng >> 1; ec_go(e, v >> n & 1u ? e->low + e->rng - half : e->low, e->rng, 1); }
}

static void cdf_start(Cdf2* c, int q) {
    const int set = q <= 90 ? 0 : q <= 140 ? 1 : q <= 190 ? 2 : 3;
#define X(name, rows, width, per) memcpy(c->name, kAv2_##name + (per ? set * (rows) * (width) : 0), sizeof c->name);
    AV2_CDFS(X)
#undef X
}

/* What the tiles learned, put together as the norm says */
static void cdf_join(struct RataAv2* v) {
    const int n = v->cols * v->rows, lg = n > 7 ? 3 : lg2((uint32_t)n);
    uint16_t* d = (uint16_t*)&v->start;
#define X(name, rows, width, per) for (int r = 0; r < (rows); r++, d += (width)) { \
        for (int i = 0; i < (width); i++) { \
            if (i == (width) - 2) { d[i] = v->tile[0].cdf.name[r][i]; continue; } \
            int s = 0; \
            for (int k = 0; k < 1 << lg; k++) s += v->tile[k].cdf.name[r][i] >> lg; \
            d[i] = (uint16_t)(i == (width) - 1 ? (3 * s) >> 2 : s); } }
    AV2_CDFS(X)
#undef X
}

/* ---------------------------------------------------------------- transforms and guesses */

enum { W_COS = 0, W_UP, W_DOWN, W_ID };            /* one direction: cosines, waves that grow, waves that shrink, none */
static const uint8_t kWay[10][2] = { { 0, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 2 }, { 2, 0 }, { 2, 2 }, { 2, 1 }, { 1, 2 }, { 3, 3 } };  /* along the rows, down the columns */
static const int8_t* const kWave[2][3] = { { kAv2_adst4, kAv2_adst8, kAv2_adst16 }, { kAv2_fdst4, kAv2_fdst8, kAv2_fdst16 } };
static float fwave[3][4][2][32 * 32 + 8];          /* forward; the second one turned */

static void shifts(int lw, int lh, int* r, int* c) {
    const int a = lw < lh ? lw : lh, b = lw < lh ? lh : lw, d = b - a;
    *r = a + b < 6 || b == 3 || a + b == 7 ? 7 : 6;
    *c = a + b < 6 ? 10 : b == 3 || (a + b == 7) ? 11 : d == 0 ? 13 : d == 1 || b == 4 || (a == 3 && b == 6) ? 12 : 13;
}

static inline int about(int num, int den) {        /* a division as the decoder does it */
    const int n = lg2((uint32_t)den), f = den - (1 << n), i = n > 7 ? (f + (1 << (n - 7) >> 1)) >> (n - 7) : f << (7 - n);
    return (int)(((int64_t)num * kAv2_div[i] + (1ll << (n + 8))) >> (n + 9));
}

static const int16_t kAngle[9] = { 0, 90, 180, 45, 135, 113, 157, 203, 67 };

static int wide(int mode, int lw, int lh, int* ang) {       /* long blocks look further along their long side */
    static const uint8_t lim[5] = { 0, 61, 73, 82, 86 };
    if (lh > lw && *ang < lim[lh - lw]) { *ang += 180; return M_D203; }
    if (lw > lh && *ang > 270 - lim[lw - lh]) { *ang -= 180; return M_D45; }
    return mode;
}
static uint8_t fade[90][256];                      /* [angle]: how much of the near edge, against the other one */

static void fade_make(void) {
    for (int k = 1; k < 90; k++) {
        const int dy = kAv2_slope[90 - (k < 39 ? 39 : k)];
        for (int r = 0; r < 16; r++) for (int c = 0, y = dy; c < 16; c++, y += dy) {
            const int den = ((r + 1) << 6) + y, n = lg2((uint32_t)den), f = den - (1 << n), i = n > 7 ? (f + (1 << (n - 7) >> 1)) >> (n - 7) : f << (7 - n);
            fade[k][r * 16 + c] = (uint8_t)(((int64_t)y * kAv2_div[i] + (1ll << (n + 1))) >> (n + 2));
        }
    }
}

static int strength(int both, bool smooth, int d) {        /* how much an edge is softened; both: the sides added */
    d = abs(d);
    if (smooth) return both <= 8 ? (d >= 40) + (d >= 64) : both <= 16 ? (d >= 20) + (d >= 48) : both <= 24 ? (d >= 4 ? 3 : 0) : 3;
    if (both <= 8) return d >= 56;
    if (both <= 16) return d >= 40;
    if (both <= 24) return (d >= 8) + (d >= 16) + (d >= 32);
    return both <= 32 ? 1 + (d >= 4) + (d >= 32) : 3;
}
static inline bool slanted(int m) { return m >= M_V && m <= M_D67; }
static int seen_mode(int mode, int turn, int lw, int lh) { int a; if (!slanted(mode)) return mode; a = kAngle[mode] + 3 * turn; return wide(mode, lw, lh, &a); }

#define WIDE 0
#define K(n) n##_
#include "media/rata_av2_kern.inc"
#undef WIDE
#undef K
#pragma GCC push_options
#pragma GCC target("avx2")
#define WIDE 1
#define K(n) n##_wide
#include "media/rata_av2_kern.inc"
#undef WIDE
#undef K
#pragma GCC pop_options

static struct {
    void (*inverse)(const int32_t* c, int lw, int lh, int type, int bits, uint16_t* d, int stride, int rows, int cols);
    void (*waves)(const int16_t* r, int lw, int lh, int type, float* c);
    int  (*quant)(const float* c, int n, int q, int shift, float round, int32_t top, int32_t* lev, int32_t* d);
    void (*guess)(const Rim* e, int mode, int turn, int lw, int lh, int bits, bool luma, uint16_t* d);
} kern;

/* ---------------------------------------------------------------- order of the numbers */

typedef struct Order { uint16_t pos[1024], at[1024]; uint8_t low[1024], off[1024], cap[1024]; } Order;      /* at: in the padded square; low to cap: brightness */
static Order g_order[4][4];

static void order_make(Order* s, int lw, int lh) {
    const int w = 1 << lw, h = 1 << lh;
    int n = 0;
    for (int d = 0; d < w + h - 1; d++) for (int y = d; y >= 0; y--) {
        const int x = d - y;
        if (x >= w || y >= h) continue;
        s->pos[n] = (uint16_t)(y * w + x);
        s->at[n] = (uint16_t)(y * (w + 4) + x);
        s->low[n] = d < 4;
        s->off[n] = (uint8_t)(d == 0 ? 0 : d < 2 ? 9 : d < 4 ? 16 : d < 6 ? 0 : d < 8 ? 5 : 10);
        s->cap[n++] = (uint8_t)(d == 0 ? 8 : d < 2 ? 6 : 4);
    }
}

static LONG g_ready;

static void prepare(void) {
    if (InterlockedCompareExchange(&g_ready, 1, 0) != 0) { while (g_ready != 2) Sleep(0); return; }
    av1_prepare();
    fade_make();
    for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) order_make(&g_order[a][b], a + 2, b + 2);
    static const int8_t* const cosines[4] = { kAv2_dct4, kAv2_dct8, kAv2_dct16, kAv2_dct32 };
    for (int k = 0; k < 3; k++) for (int l = 0; l < (k ? 3 : 4); l++) {
        const int n = 4 << l;
        const int8_t* s = k ? kWave[k - 1][l] : cosines[l];
        for (int j = 0; j < n; j++) {
            for (int i = 0; i < n; i++) fwave[k][l][0][j * n + i] = fwave[k][l][1][i * n + j] = (float)s[j * n + i] / (64.0f * sqrtf((float)n));
        }
    }
    const bool big = __builtin_cpu_supports("avx2");
#define W(n) kern.n = big ? n##_wide : n##_;
    W(inverse) W(waves) W(quant) W(guess)
#undef W
    MemoryBarrier();
    g_ready = 2;
}

/* r: rows of 64. c: an orthonormal transform times 8, the first 32 x 32; r does not stay as it was in sides of 64 */
static void forward(int16_t* r, int lw, int lh, int type, float* c) {
    if (lw > 5 || lh > 5) {                        /* two by two, then one of 32 */
        const int dx = lw > 5, dy = lh > 5, w = 1 << (lw - dx), h = 1 << (lh - dy);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            const int16_t* p = r + (y << dy) * 64 + (x << dx);
            r[y * 64 + x] = (int16_t)(dx && dy ? p[0] + p[1] + p[64] + p[65] : dx ? p[0] + p[1] : p[0] + p[64]);
        }
        av1_kern.forward(r, lw - dx, lh - dy, T_DCT, c);
        const float k = dx && dy ? 0.5f : 0.70710678f;
        for (int i = 0; i < w * h; i++) c[i] *= k;
    } else if (!type && abs(lw - lh) < 3) av1_kern.forward(r, lw, lh, T_DCT, c);
    else kern.waves(r, lw, lh, type, c);
}

/* ---------------------------------------------------------------- pictures and movement: as in AV1 */

static int q_top(int bits) { return bits > 8 ? 303 : 255; }
static int step8_of(int q) { return q < 25 ? kAv2_step[q] : kAv2_step[(q - 1) % 24 + 1] << ((q - 1) / 24); }
static double step_of(const RataAv2* v, int q) { return step8_of(q) / (v->bits > 8 ? 256.0 : 64.0); }      /* for 8 bits, in pixels */

static int q_of(const RataAv2* v, double step) {
    int a = 1, b = q_top(v->bits);
    while (a < b) { const int m = (a + b) >> 1; if (step_of(v, m) < step) a = m + 1; else b = m; }
    return a;
}

static int q_quality(const RataAv2* v, int quality) { return q_of(v, 0.625 * pow(2.0, (100 - quality) / 12.0)); }

typedef RataAv2 Scene;
#define SM sm
#define Q_SHIFT 1
#define LEAST_STEP 2.0
#define EDGE_W(v, p, i) ((v)->mw * 4 >> ((i) > 0))
#define EDGE_H(v, p, i) ((v)->mh * 4 >> ((i) > 0))
#include "media/rata_av1_scene.inc"

/* ---------------------------------------------------------------- neighbours */

/* right, below: how many pixels past the corners are there too */
static void rim(const Tile* t, const Pl* p, int pl, int x, int y, int lw, int lh, int right, int below, Rim* e) {
    const RataAv2* v = t->v;
    const int ss = pl > 0, w = 1 << lw, h = 1 << lh, st = p->stride, n = w + h, mid = 1 << (v->bits - 1);
    const uint16_t* s = p->p + y * st + x;
    const int mx = (v->mw * 4 >> ss) - 1 - x, my = (v->mh * 4 >> ss) - 1 - y;
    const bool ha = y > (t->y0 * 4 >> ss), hl = x > (t->x0 * 4 >> ss);
    e->a = e->b[0] + 16;
    e->l = e->b[1] + 16;
    e->ha = ha;
    e->hl = hl;
    e->sa = t->sa[ss];
    e->sl = t->sl[ss];
    e->nw = mx + 1 < w ? mx + 1 : w;
    e->nh = my + 1 < h ? my + 1 : h;
    int i;
    if (ha) {
        int last = w + right - 1 < mx ? w + right - 1 : mx;
        if (last > n - 1) last = n - 1;
        memcpy(e->a, s - st, (size_t)(last + 1) * 2u);
        for (i = last + 1; i < n + w + 8; i++) e->a[i] = e->a[last];
    } else { const uint16_t c = (uint16_t)(hl ? s[-1] : mid - 1); for (i = 0; i < n + w + 8; i++) e->a[i] = c; }
    if (hl) {
        int last = h + below - 1 < my ? h + below - 1 : my;
        if (last > n - 1) last = n - 1;
        for (i = 0; i <= last; i++) e->l[i] = s[i * st - 1];
        for (; i < n + h + 8; i++) e->l[i] = e->l[last];
    } else { const uint16_t c = (uint16_t)(ha ? s[-st] : mid + 1); for (i = 0; i < n + h + 8; i++) e->l[i] = c; }
    e->a[-1] = e->a[-2] = e->l[-1] = e->l[-2] = (uint16_t)(ha && hl ? s[-st - 1] : ha ? s[-st] : hl ? s[-1] : mid);
}

static void corners(const Tile* t, int pl, int x, int y, int lw, int lh, int* right, int* below) {        /* of what is already made */
    const int ss = pl > 0, bx = (x - (t->sx * 4 >> ss)) >> 2, by = (y - (t->sy * 4 >> ss)) >> 2, w = 1 << lw >> 2, h = 1 << lh >> 2;
    int i = 0, j = 0;
    while (i < w && t->done[ss][by][bx + w + i + 1]) i++;
    while (j < h && by + h + j < 17 && t->done[ss][by + h + j + 1][bx]) j++;
    *right = i * 4;
    *below = j * 4;
}

static int turn_order(int x, int y) { int r = 0; for (int i = 0; i < 3; i++) r |= (x >> i & 1) << (2 * i) | (y >> i & 1) << (2 * i + 1); return r; }

static void corners_plan(const Tile* t, int bx, int by, int lw, int lh, int* right, int* below) {        /* 8x8s of the 64: about what there will be */
    const int w = 1 << lw >> 3, h = 1 << lh >> 3, me = turn_order(bx, by);
    const int ax = t->sx + (bx + w) * 2;
    *right = by == 0 ? (ax < t->x1 ? w * 8 : 0) : bx + w < 8 && turn_order(bx + w, by - 1) < me ? w * 8 : 0;
    *below = by + h >= 8 ? 0 : bx == 0 || turn_order(bx - 1, by + h) < me ? h * 8 : 0;
}

static void smooth_near(Tile* t, int c, int r, int ss) {
    const RataAv2* v = t->v;
    const Mb* mb = v->mb + (r >> 1) * v->mbst + (c >> 1);
#define SOFT(m) (ss ? (m).soft : (m).joint > 0 && (m).joint < 4)
    t->sa[ss] = r > t->y0 && SOFT(mb[-v->mbst]);
    t->sl[ss] = c > t->x0 && SOFT(mb[-1]);
#undef SOFT
}

/* The order in which the decoder lists the guesses of a block: where each of the 61 is */
static void mode_list(const Tile* t, int c, int r, int lw, int lh, uint8_t* at, int* ctx) {
    static const uint8_t base[56] = { 17, 45, 3, 10, 24, 31, 38, 52, 15, 19, 43, 47, 1, 5, 8, 12, 22, 26, 29, 33, 36, 40, 50, 54,
        16, 18, 44, 46, 2, 4, 9, 11, 23, 25, 30, 32, 37, 39, 51, 53, 14, 20, 42, 48, 0, 6, 7, 13, 21, 27, 28, 34, 35, 41, 49, 55 };
    const RataAv2* v = t->v;
    const int w4 = 1 << lw >> 2, h4 = 1 << lh >> 2, rb = r + h4 - 1, ca = c + w4 - 1;
    const int l = c > t->x0 && rb < t->y1 ? v->mb[(rb >> 1) * v->mbst + ((c - 1) >> 1)].joint : 0;
    const int a = r > t->y0 && ca < t->x1 ? v->mb[((r - 1) >> 1) * v->mbst + (ca >> 1)].joint : 0;
    int n = 5, dir[2], k = 0;
    for (int i = 0; i < 5; i++) at[i] = (uint8_t)i;
    memset(at + 5, 255, 56);
    *ctx = (l >= 5) + (a >= 5);
    if (l >= 5) { dir[k++] = l - 5; at[l] = (uint8_t)n++; }
    if (a >= 5 && at[a] == 255) { dir[k++] = a - 5; at[a] = (uint8_t)n++; }
    if (lw + lh > 6) for (int i = 1; i <= 4; i++) for (int j = 0; j < k; j++) for (int s = -1; s <= 1; s += 2) {
        const int m = (dir[j] + i * s + 56) % 56 + 5;
        if (at[m] == 255) at[m] = (uint8_t)n++;
    }
    for (int i = 0; i < 56; i++) if (at[base[i] + 5] == 255) at[base[i] + 5] = (uint8_t)n++;
}

static const uint8_t kPlain[5] = { M_DC, M_SMOOTH, M_SMOOTH_V, M_SMOOTH_H, M_PAETH };
static const uint8_t kSlant[8] = { M_D45, M_D67, M_V, M_D113, M_D135, M_D157, M_H, M_D203 };
static inline int joint_mode(int j) { return j < 5 ? kPlain[j] : kSlant[(j - 5) / 7]; }
static inline int joint_turn(int j) { return j < 5 ? 0 : (j - 5) % 7 - 3; }

static float mode_bits(const Cdf2* f, int at, int ctx) {
    if (at >= 13) return cost(f->y_set[0], 1 + (at - 13) / 16) + 4.0f;
    return cost(f->y_set[0], 0) + cost(f->y_idx[ctx], at < 7 ? at : 7) + (at < 7 ? 0 : cost(f->y_off[ctx], at - 7));
}

static int uv_at(int y, int uv) {                  /* where a guess for the colours is in their list */
    static const uint8_t base[13] = { M_DC, M_SMOOTH, M_SMOOTH_V, M_SMOOTH_H, M_PAETH, M_V, M_H, M_D45, M_D135, M_D67, M_D113, M_D157, M_D203 };
    int n = 0;
    if (slanted(y)) { if (uv == y) return 0; n = 1; }
    for (int i = 0; base[i] != uv; i++) if (!slanted(y) || base[i] != y) n++;
    return n;
}

/* ---------------------------------------------------------------- numbers */

static void costs(const Cdf2* c, Cost* o) {
    int i, s;
#define E(dst, name, rows, n) for (i = 0; i < (rows); i++) for (s = 0; s < (n); s++) ((float*)o->dst)[i * (n) + s] = cost(c->name[i], s);
    E(zero, zero, 100, 2) E(zero_v, zero_v, 12, 2) E(sign, dc_sign, 3, 2) E(eob_more, eob_more, 1, 2)
    E(low_end, low_end, 20, 5) E(high_end, high_end, 20, 3) E(ulow_end, ulow_end, 4, 5) E(ulow, ulow, 8, 6) E(uhigh_end, uhigh_end, 4, 3) E(uhigh, uhigh, 8, 4)
    E(more_low, more_low, 14, 4) E(more, more, 7, 4) E(umore, umore, 4, 4)
    E(bob, bob, 9, 3) E(id_base, id_base, 21, 4) E(id_more, id_more, 21, 4) E(id_sign, id_sign, 27, 2)
#undef E
    for (int z = 0; z < 5; z++) {
        for (i = 0; i < 21; i++) for (s = 0; s < 6; s++) o->low[z][i][s] = cost(c->low[(z * 33 + i) * 2], s);
        for (i = 0; i < 15; i++) for (s = 0; s < 4; s++) o->high[z][i][s] = cost(c->high[(z * 20 + i) * 2], s);
    }
#define E(j, name) for (i = 0; i < 3; i++) for (s = 0; s < (j < 3 ? 5 + j : 8); s++) o->eob[j][i][s] = cost(c->name[i], s);
    E(0, eob16) E(1, eob32) E(2, eob64) E(3, eob128) E(4, eob256) E(5, eob512) E(6, eob1024)
#undef E
}

static inline int rest_m(int avg) { const int m = avg ? lg2((uint32_t)avg) : 0; return m < 1 ? 1 : m > 6 ? 6 : m; }

static int rest_bits(int x, int avg) {             /* of what a number has over what its symbols can say */
    const int m = rest_m(avg), k = m + 1, most = m + 4 < 6 ? m + 4 : 6;
    if (x >> m < most) return (x >> m) + 1 + m;
    const int len = lg2((uint32_t)(x - (most << m) + (1 << k)));
    return most + len - k + 1 + len;
}

static void put_rest(Ec* e, int x, int avg) {
    const int m = rest_m(avg), k = m + 1, most = m + 4 < 6 ? m + 4 : 6;
    if (x >> m < most) { raw(e, 1, (x >> m) + 1); raw(e, (uint32_t)x & ((1u << m) - 1u), m); return; }
    const uint32_t r = (uint32_t)(x - (most << m) + (1 << k));
    const int len = lg2(r);
    raw(e, 0, most);
    raw(e, 1, len - k + 1);
    raw(e, r & ((1u << len) - 1u), len);
}

/* Contexts for "nothing here" and for the sign of the first */
static void near_ctx(const Tile* t, int pl, int x, int y, int lw, int lh, bool whole, int* zero, int* sign) {        /* pixels of the plane */
    const RataAv2* v = t->v;
    const int ss = pl > 0, x4 = (x >> 2) - (t->x0 >> ss), y4 = (y >> 2) - (t->sy >> ss), mx = (v->mw - t->x0) >> ss, my = (v->mh - t->sy) >> ss;
    const int w = 1 << lw >> 2, h = 1 << lh >> 2, we = x4 + w > mx ? mx - x4 : w, he = y4 + h > my ? my - y4 : h;
    const uint8_t *al = t->above[pl][0] + x4, *ad = t->above[pl][1] + x4, *ll = t->left[pl][0] + y4, *ld = t->left[pl][1] + y4;
    int s = 0, a = 0, l = 0, ad_ = 0, ld_ = 0;
    for (int i = 0; i < we; i++) { s += ad[i] == 2 ? 1 : ad[i] == 1 ? -1 : 0; a |= al[i]; ad_ |= ad[i]; }
    for (int i = 0; i < he; i++) { s += ld[i] == 2 ? 1 : ld[i] == 1 ? -1 : 0; l |= ll[i]; ld_ |= ld[i]; }
    *sign = s < 0 ? 1 : s > 0 ? 2 : 0;
    if (pl) *zero = (a || ad_) + (l || ld_);
    else *zero = whole ? 0 : ((a < 4 ? a : 4) + (l < 4 ? l : 4) + 3) >> 1;
}

static void keep_ctx(Tile* t, int pl, int x, int y, int lw, int lh, int level, int dc) {
    const int ss = pl > 0, x4 = (x >> 2) - (t->x0 >> ss), y4 = (y >> 2) - (t->sy >> ss);
    const size_t w = (size_t)(1 << lw >> 2), h = (size_t)(1 << lh >> 2);
    memset(t->above[pl][0] + x4, level, w);
    memset(t->above[pl][1] + x4, dc, w);
    memset(t->left[pl][0] + y4, level, h);
    memset(t->left[pl][1] + y4, dc, h);
}

static inline void keep_lev(Tile* t, int pl, int x, int y, int lw, int lh, const int32_t* lev, int eob) {
    const int n = 1 << ((lw > 5 ? 5 : lw) + (lh > 5 ? 5 : lh));
    int s = 0;
    if (eob) for (int i = 0; i < n && s < 4; i++) s += abs(lev[i]);
    keep_ctx(t, pl, x, y, lw, lh, s > 4 ? 4 : s, eob && lev[0] ? (lev[0] < 0 ? 1 : 2) : 0);
}

static inline float eob_bits(const Cost* k, int cls, int c, int eob) {
    const int   cl = eob_class(eob), es = cl - 3;
    const float* ec = k->eob[cls][c];
    float r = cl > 8 || (cls > 3 && cl == 8) ? ec[7] + (cls == 4 ? 1.0f : 2.0f) : ec[cl - 1];
    if (es >= 0) r += k->eob_more[(eob - (1 << (cl - 2)) - 1) >> es & 1] + (float)es;
    return r;
}

/* Chooses the numbers: for each, from the last, the one that costs less counting error and bits. zero: what "there is something"
   and the opposite cost. Returns the cost of all */
static float choose(const Tile* t, int pl, int inter, int lw, int lh, const float* c, const float* zero, int sctx, int32_t* lev, int* eob) {
    const Cost* k = &t->cost;
    const int cw = lw > 5 ? 5 : lw, ch = lh > 5 ? 5 : lh, n = 1 << (cw + ch), S = (1 << cw) + 4, sc = size_ctx(lw, lh), ec_ = pl ? 2 : inter, cls = cw + ch - 4;
    const Order* s = &g_order[cw - 2][ch - 2];
    const float lam = t->v->lam, q = t->v->step, iq = 1.0f / q, sq = 1.0f / 64.0f;
    uint8_t m[36 * 36 + 8];
    int last = n - 1;
    *eob = 0;
    const float lim = 0.55f * q;
    while (last > 0 && fabsf(c[s->pos[last]]) < lim) last--;
    float away = 0;
    for (int i = n - 1; i > last; i--) { const float a = c[s->pos[i]]; away += a * a; }
    away *= sq;
    const float zc = lam * zero[1], nz = lam * zero[0];
    memset(m, 0, (size_t)(((1 << ch) + 4) * S));
    memset(lev, 0, (size_t)n * 4u);
    float best = 1e30f;
    int   end = 0, avg = 0;
    const int q1 = n >> 3, q2 = n >> 2;
    for (int i = last; i >= 0; i--) {
        const int   p = s->pos[i];
        const float a = fabsf(c[p]), z = a * a * sq;
        const int   hi = (int)(a * iq + 0.5f);
        uint8_t* b = m + s->at[i];
        if (hi == 0 && !end) { away += z; continue; }
        const bool low = pl ? i == 0 : s->low[i];
        const float *bk, *le, *rk = NULL;
        const int ee = i == 0 ? 0 : i <= q1 ? 1 : i <= q2 ? 2 : 3;
        int mag, most, base;                       /* most: what the symbols can say; base: what the first one can */
        if (low) mag = b[1] + b[S] + b[S + 1] + (pl ? 0 : b[2] + b[2 * S]);
        else {
            mag = (b[1] < 3 ? b[1] : 3) + (b[S] < 3 ? b[S] : 3) + (b[S + 1] < 3 ? b[S + 1] : 3);
            if (!pl) mag += (b[2] < 3 ? b[2] : 3) + (b[2 * S] < 3 ? b[2 * S] : 3);
        }
        mag = (mag + 1) >> 1;
        int rx = (b[1] + b[S] + b[S + 1] + 1) >> 1;
        if (pl) {
            if (mag > 3) mag = 3;
            if (low) { bk = k->ulow[pl - 1][mag]; le = k->ulow_end[ee]; base = 5; most = 5; }
            else { bk = k->uhigh[pl - 1][mag]; le = k->uhigh_end[ee]; rk = k->umore[rx > 3 ? 3 : rx]; base = 3; most = 6; }
        } else {
            if (mag > s->cap[i]) mag = s->cap[i];
            if (rx > 6) rx = 6;
            if (low) { bk = k->low[sc][mag + s->off[i]]; le = k->low_end[sc][ee]; rk = k->more_low[rx + (i ? 7 : 0)]; base = 5; most = 8; }
            else { bk = k->high[sc][mag + s->off[i]]; le = k->high_end[sc][ee]; rk = k->more[rx]; base = 3; most = 6; }
        }
        if (hi == 0) { best += z + lam * bk[0]; away += z; continue; }
        const float  sg = i || pl ? 1.0f : k->sign[sctx][c[p] < 0];
        float g0 = z + lam * bk[0], g1 = 1e30f;      /* after others; as the last one */
        int   v0 = 0, v1 = 0;
        for (int v = hi; v >= 1 && v >= hi - 1; v--) {
            const float d = a - (float)v * q;
            float r = sg;
            if (v >= base && rk) r += rk[v - base > 3 ? 3 : v - base];
            if (v >= most) r += (float)rest_bits(v - most, avg);
            const float j = d * d * sq + lam * r;
            const float j0 = j + lam * bk[v < base ? v : base], j1 = j + lam * le[(v < base ? v : base) - 1];
            if (j0 < g0) { g0 = j0; v0 = v; }
            if (j1 < g1) { g1 = j1; v1 = v; }
        }
        float alone = away + g1;
        if (!end || (alone < best + g0 && (alone += lam * eob_bits(k, cls, ec_, i + 1)) < best + g0)) {
            if (!end) alone += lam * eob_bits(k, cls, ec_, i + 1);
            if (end) for (int j = i + 1; j < end; j++) { m[s->at[j]] = 0; lev[s->pos[j]] = 0; }
            best = alone;
            end = i + 1;
            v0 = v1;
            avg = 0;
        } else best += g0;
        if (v0 >= most) avg = (v0 - most + avg) >> 1;
        b[0] = (uint8_t)(v0 > 5 ? 5 : v0);
        lev[p] = c[p] < 0 ? -v0 : v0;
        away += z;
    }
    if (!end || away + zc <= best + nz) { memset(lev, 0, (size_t)n * 4u); return away + zc; }
    *eob = end;
    return best + nz;
}

/* Without transform the numbers go from the first one that is not 0 to the corner, each looking at its left and above */
static inline int sign_ctx(const int8_t* g, int W, int level) {
    const int s = g[-1] + g[-W] + g[-W - 1], c = s > 2 ? 5 : s < -2 ? 6 : s > 0 ? 1 : s < 0 ? 2 : 0;
    return c && level > 3 ? c + 2 : c;
}

static float choose_plain(const Tile* t, int inter, int lw, int lh, const float* c, const float* zero, int32_t* lev, int* eob) {
    const Cost* k = &t->cost;
    const int n = 1 << (lw + lh), w = 1 << lw, W = w + 1, sz = size_ctx(lw, lh), sc = sz > 2 ? 2 : sz, cls = lw + lh - 4;
    const Order* s = &g_order[lw - 2][lh - 2];
    const float lam = t->v->lam, q = t->v->step, iq = 1.0f / q, sq = 1.0f / 64.0f;
    uint8_t m_[33 * 33] = { 0 }, *m = m_ + W + 1;
    int8_t  g_[33 * 33] = { 0 }, *g = g_ + W + 1;
    float   away = 0, best = 1e30f;
    int     from = -1, avg = 0;
    memset(lev, 0, (size_t)n * 4u);
    *eob = 0;
    for (int i = 0; i < n; i++) {
        const int   p = s->pos[i], at = (p >> lw) * W + (p & (w - 1));
        const float a = fabsf(c[p]), z = a * a * sq;
        const int   hi = (int)(a * iq + 0.5f), neg = c[p] < 0;
        if (from < 0 && !hi) { away += z; continue; }
        const int l = m[at - 1], u = m[at - W];
        const float* bk = k->id_base[sc][(l < 3 ? l : 3) + (u < 3 ? u : 3)];
        float g0 = z + lam * bk[0], g1 = 1e30f;
        int   v0 = 0, v1 = 0;
        if (hi) {
            const int    rx = (l < 5 ? l : 5) + (u < 5 ? u : 5);
            const float* rk = k->id_more[sc][rx > 6 ? 6 : rx];
            const float* be = k->bob[sc][i <= n >> 3 ? 0 : i <= n >> 2 ? 1 : 2];
            for (int v = hi; v >= 1 && v >= hi - 1; v--) {
                const float d = a - (float)v * q;
                float r = k->id_sign[sc][sign_ctx(g + at, W, v > 6 ? 6 : v)][neg];
                if (v >= 3) r += rk[v > 6 ? 3 : v - 3];
                if (v >= 6) r += (float)rest_bits(v - 6, avg);
                const float j = d * d * sq + lam * r, j0 = j + lam * bk[v < 3 ? v : 3], j1 = j + lam * be[(v < 3 ? v : 3) - 1];
                if (j0 < g0) { g0 = j0; v0 = v; }
                if (j1 < g1) { g1 = j1; v1 = v; }
            }
            const float alone = away + lam * eob_bits(k, cls, inter, n - i) + g1;
            if (from < 0 || alone < best + g0) {
                if (from >= 0) { memset(m_, 0, sizeof m_); memset(g_, 0, sizeof g_); memset(lev, 0, (size_t)n * 4u); }
                best = alone;
                from = i;
                v0 = v1;
                avg = 0;
            } else best += g0;
        } else best += g0;
        if (v0 >= 6) avg = (v0 - 6 + avg) >> 1;
        m[at] = (uint8_t)(v0 > 6 ? 6 : v0);
        g[at] = (int8_t)(v0 ? (neg ? -1 : 1) : 0);
        lev[p] = neg ? -v0 : v0;
        away += z;
    }
    if (from < 0 || away + lam * zero[1] <= best + lam * zero[0]) { memset(lev, 0, (size_t)n * 4u); return away + lam * zero[1]; }
    *eob = n - from;
    return best + lam * zero[0];
}

static void put_plain(Ec* e, Cdf2* f, int lw, int lh, const int32_t* lev, int eob) {
    const int n = 1 << (lw + lh), w = 1 << lw, W = w + 1, sz = size_ctx(lw, lh), sc = sz > 2 ? 2 : sz, from = n - eob;
    const Order* s = &g_order[lw - 2][lh - 2];
    uint8_t m_[33 * 33] = { 0 }, *m = m_ + W + 1;
    int8_t  g_[33 * 33] = { 0 }, *g = g_ + W + 1;
    for (int i = from; i < n; i++) {
        const int p = s->pos[i], at = (p >> lw) * W + (p & (w - 1)), v = abs(lev[p]), l = m[at - 1], u = m[at - W], rx = (l < 5 ? l : 5) + (u < 5 ? u : 5);
        if (i == from) S2(e, f->bob[sc * 3 + (i <= n >> 3 ? 0 : i <= n >> 2 ? 1 : 2)], (v < 3 ? v : 3) - 1);
        else S2(e, f->id_base[sc * 7 + (l < 3 ? l : 3) + (u < 3 ? u : 3)], v < 3 ? v : 3);
        if (v >= 3) S2(e, f->id_more[sc * 7 + (rx > 6 ? 6 : rx)], v > 6 ? 3 : v - 3);
        m[at] = (uint8_t)(v > 6 ? 6 : v);
    }
    int avg = 0;
    for (int i = from; i < n; i++) {
        const int p = s->pos[i], at = (p >> lw) * W + (p & (w - 1)), l = lev[p], v = abs(l);
        if (!v) continue;
        S2(e, f->id_sign[sc * 9 + sign_ctx(g + at, W, m[at])], l < 0);
        g[at] = (int8_t)(l < 0 ? -1 : 1);
        if (v >= 6) { put_rest(e, v - 6, avg); avg = (v - 6 + avg) >> 1; }
    }
}

/* Writes the numbers of a transform, after its kind */
static void put_levels(Ec* e, Cdf2* f, int pl, int lw, int lh, const int32_t* lev, int eob, int sctx) {
    const int cw = lw > 5 ? 5 : lw, ch = lh > 5 ? 5 : lh, n = 1 << (cw + ch), S = (1 << cw) + 4, sc = size_ctx(lw, lh);
    const Order* s = &g_order[cw - 2][ch - 2];
    uint8_t m[36 * 36 + 8];
    memset(m, 0, (size_t)(((1 << ch) + 4) * S));
    for (int i = eob - 1; i >= 0; i--) {
        const int  v = abs(lev[s->pos[i]]);
        const bool low = pl ? i == 0 : s->low[i];
        uint8_t*   b = m + s->at[i];
        if (i == eob - 1) {
            const int ee = i == 0 ? 0 : i <= n >> 3 ? 1 : i <= n >> 2 ? 2 : 3;
            if (low) sym(e, pl ? f->ulow_end[ee] : f->low_end[sc * 4 + ee], (v < 5 ? v : 5) - 1, 5);
            else     sym(e, pl ? f->uhigh_end[ee] : f->high_end[sc * 4 + ee], (v < 3 ? v : 3) - 1, 3);
        } else {
            int mag;
            if (low) mag = b[1] + b[S] + b[S + 1] + (pl ? 0 : b[2] + b[2 * S]);
            else {
                mag = (b[1] < 3 ? b[1] : 3) + (b[S] < 3 ? b[S] : 3) + (b[S + 1] < 3 ? b[S + 1] : 3);
                if (!pl) mag += (b[2] < 3 ? b[2] : 3) + (b[2 * S] < 3 ? b[2 * S] : 3);
            }
            mag = (mag + 1) >> 1;
            if (pl) { if (mag > 3) mag = 3; mag += (pl - 1) * 4; }
            else { if (mag > s->cap[i]) mag = s->cap[i]; mag += s->off[i]; }
            if (low) sym(e, pl ? f->ulow[mag] : f->low[(sc * 33 + mag) * 2], v < 5 ? v : 5, 6);
            else     sym(e, pl ? f->uhigh[mag] : f->high[(sc * 20 + mag) * 2], v < 3 ? v : 3, 4);
        }
        const int base = low ? 5 : 3;
        if (v >= base && !(low && pl)) {
            int rx = (b[1] + b[S] + b[S + 1] + 1) >> 1;
            if (rx > (pl ? 3 : 6)) rx = pl ? 3 : 6;
            sym(e, pl ? f->umore[rx] : low ? f->more_low[rx + (i ? 7 : 0)] : f->more[rx], v - base > 3 ? 3 : v - base, 4);
        }
        b[0] = (uint8_t)(v > 5 ? 5 : v);
    }
    int avg = 0;
    for (int i = eob - 1; i >= 0; i--) {
        const int l = lev[s->pos[i]], v = abs(l), most = pl ? (i ? 6 : 5) : s->low[i] ? 8 : 6;
        if (!v) continue;
        if (!i && !pl) S2(e, f->dc_sign[sctx], l < 0); else raw(e, l < 0, 1);
        if (v >= most) { put_rest(e, v - most, avg); avg = (v - most + avg) >> 1; }
    }
}

static void put_eob(Ec* e, Cdf2* f, int pl, int inter, int lw, int lh, int eob) {
    const int cls = (lw > 5 ? 5 : lw) + (lh > 5 ? 5 : lh) - 4, c = pl ? 2 : inter, cl = eob_class(eob), s = cl > 8 || (cls > 3 && cl == 8) ? 7 : cl - 1;
    switch (cls) {
        case 0: S2(e, f->eob16[c], s); break;
        case 1: S2(e, f->eob32[c], s); break;
        case 2: S2(e, f->eob64[c], s); break;
        case 3: S2(e, f->eob128[c], s); break;
        case 4: S2(e, f->eob256[c], s); break;
        case 5: S2(e, f->eob512[c], s); break;
        default: S2(e, f->eob1024[c], s);
    }
    if (cls > 3 && s == 7) raw(e, (uint32_t)(cl - 8), cls == 4 ? 1 : 2);
    if (cl >= 3) {
        const int es = cl - 3, rest = eob - (1 << (cl - 2)) - 1;
        S2(e, f->eob_more[0], rest >> es & 1);
        raw(e, (uint32_t)rest & ((1u << es) - 1u), es);
    }
}

/* Kinds of transform a block of the same picture may have. The first is always the cosines */
static int kinds(int mode, int turn, int lw, int lh, uint8_t* k) {
    static const uint8_t size[3][3] = { { 0, 0, 1 }, { 0, 1, 1 }, { 1, 1, 2 } };
    if (lw > 5 || lh > 5 || (lw == 5 && lh == 5)) { k[0] = 0; return 1; }
    if (lw > 4 || lh > 4) { k[0] = 0; k[1] = lw > lh ? 1 : 2; k[2] = lw > lh ? 4 : 5; return 3; }
    memcpy(k, kAv2_kinds + (size[lw - 2][lh - 2] * 13 + seen_mode(mode, turn, lw, lh)) * 7, 7);
    return 7;
}

static void put_kind(Ec* e, Cdf2* f, int lw, int lh, int s) {             /* s: which of the list */
    const int a = (lw < lh ? lw : lh) - 2;
    if (lw > 4 && lh > 4) return;
    if (lw > 4 || lh > 4) { if (lw < 6 && lh < 6) S2(e, f->long_dct[0], 1); S2(e, f->intra_long[a], s); }
    else S2(e, f->intra_tx[a], s);
}

static float kind_bits(const Cdf2* f, int lw, int lh, int s) {
    const int a = (lw < lh ? lw : lh) - 2;
    if (lw > 4 && lh > 4) return 0;
    if (lw > 4 || lh > 4) return cost(f->intra_long[a], s);
    return cost(f->intra_tx[a], s);
}

static int uv_kind(int mode, int turn, int lw, int lh) {
    static const uint8_t of[14] = { 0, 1, 2, 0, 3, 1, 2, 2, 1, 3, 1, 2, 3, 0 };
    const int k = of[seen_mode(mode, turn, lw, lh)];
    if (lw < 5 && lh < 5) return k;
    if (lw > 4 && lh > 4) return 0;
    return lw > lh ? (k == 1 ? 1 : 0) : k == 2 ? 2 : 0;
}

/* Adds to the guess in d what the decoder will */
static void rebuild(const RataAv2* v, int lw, int lh, int type, const int32_t* lev, uint16_t* d, int stride) {
    int32_t c[1024];
    const int cw = lw > 5 ? 5 : lw, ch = lh > 5 ? 5 : lh, w = 1 << cw, h = 1 << ch, px = 1 << (lw + lh), sh = (px > 256) + (px > 1024);
    const int32_t top = 1 << (v->bits + 7);
    int rows = 0, cols = 0;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const int l = lev[y * w + x];
        int32_t z = 0;
        if (l) {
            rows = y + 1;
            if (x >= cols) cols = x + 1;
            z = (int32_t)((((uint32_t)abs(l) * (uint32_t)v->step8 & 0xFFFFFFu) + 4u) >> 3 >> sh);
            if (l < 0) z = z > top ? -top : -z; else if (z > top - 1) z = top - 1;
        }
        c[y * w + x] = z;
    }
    kern.inverse(c, lw, lh, type, v->bits, d, stride, rows, cols);
}

/* ---------------------------------------------------------------- brightness of a block */

enum { MOVE_CUTS = 4, MOVE_DEEP = 1 };           /* ways to cut the transform of what moves, and kinds: 2 all, 1 cosines and none */
enum { CUT_NONE = 0, CUT_FOUR, CUT_H, CUT_V, CUT_H4, CUT_V4 };
static const uint8_t kCutW[6] = { 0, 1, 0, 1, 0, 2 }, kCutH[6] = { 0, 1, 1, 0, 2, 0 };     /* log2 of the pieces across and down */

static int block_size(int lw, int lh) {            /* the number the norm gives it */
    static const uint8_t n[5][5] = { { 0, 1, 19, 25, 29 }, { 2, 3, 4, 21, 27 }, { 20, 5, 6, 7, 23 }, { 26, 22, 8, 9, 10 }, { 30, 28, 24, 11, 12 } };
    return n[lw - 2][lh - 2];
}

static int cut_group(int bs) { static const uint8_t g[13] = { 0, 0, 0, 1, 2, 2, 3, 4, 4, 5, 6, 6, 7 }; return bs > 12 ? 8 : g[bs]; }
static int how_group(int bs) { return bs > 12 ? bs - 21 + 10 : bs - 3; }

static float cut_bits(const Cdf2* f, int plain, int inter, int lw, int lh, int cut) {
    const int bs = block_size(lw, lh);
    const uint16_t* a = f->tx_cut[plain * 18 + inter * 9 + cut_group(bs)];
    return cut ? cost(a, 1) + cost(f->tx_how[plain * 28 + inter * 14 + how_group(bs)], cut - 1) : cost(a, 0);
}

static bool cut_ok(int lw, int lh, int cut) {
    const int a = lw - kCutW[cut], b = lh - kCutH[cut];
    return a >= 2 && b >= 2 && abs(a - b) < 3;
}

static void ctx_save(const Tile* t, int x4, int y4, Ctx* c) {            /* brightness; from the tile, in the 64 */
    memcpy(c->al, t->above[0][0] + x4, 16); memcpy(c->ad, t->above[0][1] + x4, 16);
    memcpy(c->ll, t->left[0][0], 16); memcpy(c->ld, t->left[0][1], 16);
    (void)y4;
}
static void ctx_load(Tile* t, int x4, const Ctx* c) {
    memcpy(t->above[0][0] + x4, c->al, 16); memcpy(t->above[0][1] + x4, c->ad, 16);
    memcpy(t->left[0][0], c->ll, 16); memcpy(t->left[0][1], c->ld, 16);
}

static void mark(Tile* t, int ss, int x, int y, int lw, int lh, int on) {       /* pixels of the plane */
    const int bx = (x - (t->sx * 4 >> ss)) >> 2, by = (y - (t->sy * 4 >> ss)) >> 2;
    for (int j = 0; j < 1 << lh >> 2; j++) memset(&t->done[ss][by + 1 + j][bx + 1], on, (size_t)(1 << lw >> 2));
}

/* Makes the brightness with one guess and one cut, in the picture itself; stops when it costs more than most */
static bool try_luma(Tile* t, int x, int y, int lw, int lh, int mode, int turn, int cut, bool plain, int deep, float side, float most, Try* o) {
    RataAv2* v = t->v;
    const Pl *s = &v->src.pl[0], *d = &v->rec[v->cur].pl[0];
    const int tw = lw - kCutW[cut], th = lh - kCutH[cut], w = 1 << tw, h = 1 << th, area = 1 << ((tw > 5 ? 5 : tw) + (th > 5 ? 5 : th)), sc = size_ctx(tw, th);
    const float lam = v->lam;
    uint8_t  kd[7];
    const int nk = plain ? 1 : kinds(mode, turn, tw, th, kd), tries = deep > 1 ? nk : deep ? (nk > 4 ? 4 : nk) : 1;
    if (plain) kd[0] = 9;
    int n = 0;
    o->j = side;
    o->cut = (uint8_t)cut;
    o->plain = plain;
    mark(t, 0, x, y, lw, lh, 0);
    for (int py = 0; py < 1 << kCutH[cut]; py++) for (int px = 0; px < 1 << kCutW[cut]; px++, n++) {
        const int X = x + px * w, Y = y + py * h;
        o->eob[n] = 0;
        o->type[n] = 0;
        if (X >= v->mw * 4 || Y >= v->mh * 4) continue;
        Rim      e;
        uint16_t g[4096];
        int16_t  r[4096], r2[4096];
        float    c[1024];
        int      right, below, zc, sg;
        corners(t, 0, X, Y, tw, th, &right, &below);
        rim(t, d, 0, X, Y, tw, th, right, below, &e);
        kern.guess(&e, mode, turn, tw, th, v->bits, true, g);
        av1_kern.minus(s->p + Y * s->stride + X, s->stride, g, 64, w, h, r);
        near_ctx(t, 0, X, Y, tw, th, cut == 0, &zc, &sg);
        int32_t* lev = o->lev + n * area;
        float    extra = 0, best = 1e30f;
        if (tw > 5 || th > 5) { float all = 0; for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) all += (float)(r[j * 64 + i] * r[j * 64 + i]); extra = all; memcpy(r2, r, sizeof r); }
        for (int k = 0; k < tries; k++) {
            int32_t l2[1024];
            int     eob;
            if (kd[k] > 9) continue;
            forward(tw > 5 || th > 5 ? r2 : r, tw, th, kd[k], c);
            if (extra > 0) { float in = 0; for (int i = 0; i < area; i++) in += c[i] * c[i]; extra -= in / 64.0f; if (extra < 0) extra = 0; }
            float j = plain ? choose_plain(t, 0, tw, th, c, t->cost.zero[1][sc][9], lev, &eob) : choose(t, 0, 0, tw, th, c, t->cost.zero[0][sc][zc], sg, k ? l2 : lev, &eob);
            if (k && eob < 2) continue;            /* only cosines go without saying it */
            if (eob > 1 && !plain) j += lam * kind_bits(&t->cdf, tw, th, k);
            if (j < best) {
                best = j;
                o->eob[n] = (uint16_t)eob;
                o->type[n] = (uint8_t)k;
                if (k) memcpy(lev, l2, (size_t)area * 4u);
            }
            if (!k && !eob) break;
        }
        o->j += best + extra;
        if (o->j >= most) return false;
        uint16_t* q = d->p + Y * d->stride + X;
        for (int j = 0; j < h; j++) memcpy(q + j * d->stride, g + j * 64, (size_t)w * 2u);
        if (o->eob[n]) rebuild(v, tw, th, kd[o->type[n]], lev, q, d->stride);
        keep_lev(t, 0, X, Y, tw, th, lev, o->eob[n]);
        mark(t, 0, X, Y, tw, th, 1);
    }
    o->n = (uint8_t)n;
    return true;
}

static void px_copy(const Pl* p, int x, int y, int w, int h, uint16_t* b, bool out) {
    for (int j = 0; j < h; j++) { uint16_t* a = p->p + (y + j) * p->stride + x; if (out) memcpy(b + j * 64, a, (size_t)w * 2u); else memcpy(a, b + j * 64, (size_t)w * 2u); }
}

/* ---------------------------------------------------------------- colour */

/* The shape of the brightness under a colour block, in eighths, without what is around it */
static void shape(const Tile* t, int x, int y, int lw, int lh, int16_t* d) {    /* x, y: colour pixels */
    const RataAv2* v = t->v;
    const Pl* p = &v->rec[v->cur].pl[0];
    const int w = 1 << lw, h = 1 << lh, st = p->stride;
    const uint16_t* s = p->p + y * 2 * st + x * 2;
    int64_t sum = 0;
    int n = 0, last = 1 << (v->bits - 1);
    if (y * 2 > t->y0 * 4) {
        const int up = y * 2 == t->sy * 4 ? 1 : 2, in = (v->mw * 4 - x * 2) >> 1;
        for (int i = 0; i < w; i++) {
            if (i < in) { const uint16_t *a = s - up * st + i * 2, *b = s - st + i * 2; last = 2 * (a[0] + a[1] + b[0] + b[1]); }
            sum += last;
        }
        n += w;
    }
    last = 1 << (v->bits - 1);
    if (x * 2 > t->x0 * 4) {
        const int in = (v->mh * 4 - y * 2) >> 1;
        for (int j = 0; j < h; j++) {
            if (j < in) { const uint16_t* a = s + j * 2 * st - 2; last = 2 * (a[0] + a[1] + a[st] + a[st + 1]); }
            sum += last;
        }
        n += h;
    }
    int mid = 8 << (v->bits - 1);
    if (n) { mid = about((int)sum, n); if (mid > (8 << v->bits) - 1) mid = (8 << v->bits) - 1; }
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { const uint16_t* a = s + j * 2 * st + i * 2; d[j * 64 + i] = (int16_t)(2 * (a[0] + a[1] + a[st] + a[st + 1]) - mid); }
}

static void add_shape(uint16_t* d, const int16_t* s, int alpha, int w, int h, int bits) {
    const int top = (1 << bits) - 1;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const int m = alpha * 32 * s[y * 64 + x], v = d[y * 64 + x] + (m < 0 ? -((-m + 1024) >> 11) : (m + 1024) >> 11);
        d[y * 64 + x] = (uint16_t)(v < 0 ? 0 : v > top ? top : v);
    }
}

typedef struct Uv { int mode, au, av, eob[2], type, plain; int32_t lev[2][1024]; } Uv;

static void code_uv(Tile* t, int x, int y, int lw, int lh, int ymode, int yturn, Uv* o) {        /* x, y: colour pixels */
    RataAv2* v = t->v;
    const int   w = 1 << lw, h = 1 << lh, bits = v->bits, sc = size_ctx(lw, lh), area = 1 << (lw + lh);
    const float lam = v->lam, sl = v->sl;
    const Cdf2* f = &t->cdf;
    const Mb*   mb = v->mb + (y >> 2) * v->mbst + (x >> 2);
    const int   cctx = (y * 2 > t->y0 * 4 && mb[-v->mbst].cfl) + (x * 2 > t->x0 * 4 && mb[-1].cfl);
    const Pl*   sp[2] = { &v->src.pl[1], &v->src.pl[2] };
    const Pl*   dp[2] = { &v->rec[v->cur].pl[1], &v->rec[v->cur].pl[2] };
    Rim      e[2];
    uint16_t g[2][4096];
    int16_t  sh[4096], r[4096];
    float    c[1024];
    int      right, below, modes[16], n = 0, num[2] = { 0, 0 };
    float    score[16];
    corners(t, 1, x, y, lw, lh, &right, &below);
    for (int p = 0; p < 2; p++) rim(t, dp[p], 1 + p, x, y, lw, lh, right, below, &e[p]);
    shape(t, x, y, lw, lh, sh);
    float ll = 0;
    for (int p = 0; p < 2; p++) {
        float lr = 0;
        kern.guess(&e[p], M_DC, 0, lw, lh, bits, false, g[0]);
        av1_kern.minus(sp[p]->p + y * sp[p]->stride + x, sp[p]->stride, g[0], 64, w, h, r);
        for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { const float z = sh[j * 64 + i]; if (!p) ll += z * z; lr += z * r[j * 64 + i]; }
        if (ll > 0) num[p] = (int)lrintf(64.0f * lr / ll);
        num[p] = num[p] < -8 ? -8 : num[p] > 8 ? 8 : num[p];
    }
    if (t->cfl_ok && (num[0] || num[1])) modes[n++] = M_CFL;
    modes[n++] = M_DC;
    if (slanted(ymode)) modes[n++] = ymode;
    modes[n++] = M_SMOOTH;
    if (v->still) { modes[n++] = M_PAETH; if (ymode != M_V) modes[n++] = M_V; if (ymode != M_H) modes[n++] = M_H; }
    const float bc = cost(f->is_cfl[cctx], 1), bn = t->cfl_ok ? cost(f->is_cfl[cctx], 0) : 0;
#define UV_BITS(m) ((m) == M_CFL ? bc + 7.0f : bn + cost(f->uv_mode[slanted(ymode)], uv_at(ymode, m) < 7 ? uv_at(ymode, m) : 7) + (uv_at(ymode, m) < 7 ? 0.0f : 3.0f))
    for (int i = 0; i < n; i++) {
        const int m = modes[i];
        float z = sl * UV_BITS(m);
        for (int p = 0; p < 2; p++) {
            kern.guess(&e[p], m, m == ymode ? yturn : 0, lw, lh, bits, false, g[0]);
            if (m == M_CFL) add_shape(g[0], sh, num[p], w, h, bits);
            av1_kern.minus(sp[p]->p + y * sp[p]->stride + x, sp[p]->stride, g[0], 64, w, h, r);
            z += av1_kern.hard(r, lw, lh);
        }
        int j = i;
        while (j > 0 && z < score[j - 1]) { score[j] = score[j - 1]; modes[j] = modes[j - 1]; j--; }
        score[j] = z;
        modes[j] = m;
    }
    float best = 1e30f;
    int   zc[2], sg;
    for (int p = 0; p < 2; p++) near_ctx(t, 1 + p, x, y, lw, lh, true, &zc[p], &sg);
    for (int i = 0; i < (v->still ? 3 : 1) && i < n; i++) {
        if (i && score[i] > score[0] * 1.3f) break;
        const int m = modes[i], turn = m == ymode ? yturn : 0, ty = uv_kind(m, turn, lw, lh);
        int32_t lev[2][1024];
        int     eob[2];
        float   j = lam * UV_BITS(m);
        for (int p = 0; p < 2; p++) {
            kern.guess(&e[p], m, turn, lw, lh, bits, false, g[p]);
            if (m == M_CFL) add_shape(g[p], sh, num[p], w, h, bits);
            av1_kern.minus(sp[p]->p + y * sp[p]->stride + x, sp[p]->stride, g[p], 64, w, h, r);
            forward(r, lw, lh, ty, c);
            j += choose(t, 1 + p, 0, lw, lh, c, p ? t->cost.zero_v[zc[1] + (eob[0] ? 6 : 0)] : t->cost.zero[o->plain][sc][6 + zc[0]], 0, lev[p], &eob[p]);
        }
        if (j >= best) continue;
        best = j;
        o->mode = m;
        o->au = m == M_CFL ? num[0] : 0;
        o->av = m == M_CFL ? num[1] : 0;
        o->type = ty;
        for (int p = 0; p < 2; p++) {
            o->eob[p] = eob[p];
            memcpy(o->lev[p], lev[p], (size_t)area * 4u);
            px_copy(dp[p], x, y, w, h, g[p], false);
        }
    }
#undef UV_BITS
    for (int p = 0; p < 2; p++) if (o->eob[p]) rebuild(v, lw, lh, o->type, o->lev[p], dp[p]->p + y * dp[p]->stride + x, dp[p]->stride);
}

/* ---------------------------------------------------------------- a block */

static void put_mode(Tile* t, int at, int ctx) {
    Ec* e = &t->ec;
    Cdf2* f = &t->cdf;
    if (at >= 13) { S2(e, f->y_set[0], 1 + (at - 13) / 16); raw(e, (uint32_t)((at - 13) % 16), 4); return; }
    S2(e, f->y_set[0], 0);
    S2(e, f->y_idx[ctx], at < 7 ? at : 7);
    if (at >= 7) S2(e, f->y_off[ctx], at - 7);
}

static void put_cut(Tile* t, int plain, int inter, int lw, int lh, int cut) {
    const int bs = block_size(lw, lh);
    S2(&t->ec, t->cdf.tx_cut[plain * 18 + inter * 9 + cut_group(bs)], cut > 0);
    if (cut) S2(&t->ec, t->cdf.tx_how[plain * 28 + inter * 14 + how_group(bs)], cut - 1);
}

/* Looks at the guesses by how hard what is left is to write; the best few, in order */
enum { KEEP = 4 };
typedef struct Best { float s[KEEP]; int joint[KEEP]; } Best;

static void look(Tile* t, const Rim* e, int x, int y, int lw, int lh, const uint8_t* at, int ctx, int much, Best* b) {
    const RataAv2* v = t->v;
    const Pl* s = &v->src.pl[0];
    const uint16_t* p = s->p + y * s->stride + x;
    const int w = 1 << lw, h = 1 << lh;
    uint16_t g[4096];
    int16_t  r[4096];
    uint8_t  seen[61] = { 0 };
    for (int i = 0; i < KEEP; i++) { b->s[i] = 1e30f; b->joint[i] = 0; }
#define LOOK(J) do { const int J_ = (J); if (!seen[J_]) { \
        seen[J_] = 1; \
        kern.guess(e, joint_mode(J_), joint_turn(J_), lw, lh, v->bits, true, g); \
        av1_kern.minus(p, s->stride, g, 64, w, h, r); \
        const float z = av1_kern.hard(r, lw, lh) + v->sl * mode_bits(&t->cdf, at[J_], ctx); \
        int i_ = KEEP; \
        while (i_ > 0 && z < b->s[i_ - 1]) i_--; \
        if (i_ < KEEP) { for (int j_ = KEEP - 1; j_ > i_; j_--) { b->s[j_] = b->s[j_ - 1]; b->joint[j_] = b->joint[j_ - 1]; } b->s[i_] = z; b->joint[i_] = J_; } } } while (0)
    LOOK(0); LOOK(1);
    if (much < 0) { LOOK(5 + 2 * 7 + 3); LOOK(5 + 6 * 7 + 3); return; }
    LOOK(4);
    if (much) { LOOK(2); LOOK(3); }
    LOOK(5 + 2 * 7 + 3); LOOK(5 + 6 * 7 + 3);      /* down and across */
    if (much || lw + lh < 10) for (int k = 0; k < 8; k++) if (k != 2 && k != 6) LOOK(5 + k * 7 + 3);
    if (much) {
        for (int j = 5; j < 61; j++) if (at[j] < 7) LOOK(j);       /* as the neighbours */
        for (int step = 2; step; step >>= 1) for (int k = 0; k < 2; k++) {
            const int c = b->joint[k];
            if (c >= 5) { LOOK((c - 5 - step + 56) % 56 + 5); LOOK((c - 5 + step) % 56 + 5); }
        }
    }
#undef LOOK
}

/* The colour of a block; c, r, lw, lh: of the brightness under it. plain: both go together and that one has no transform */
static void uv_choose(Tile* t, int c, int r, int lw, int lh, int joint, int plain, Uv* uv) {
    uv->plain = plain;
    smooth_near(t, c, r, 1);
    code_uv(t, c * 2, r * 2, lw - 1, lh - 1, joint_mode(joint), joint_turn(joint), uv);
    mark(t, 1, c * 2, r * 2, lw - 1, lh - 1, 1);
}

static void uv_head(Tile* t, int c, int r, int joint, const Uv* uv) {
    const RataAv2* v = t->v;
    const Mb* mb = v->mb + (r >> 1) * v->mbst + (c >> 1);
    Ec*   e = &t->ec;
    Cdf2* f = &t->cdf;
    const bool cfl = uv->mode == M_CFL;
    const int  mode = joint_mode(joint);
    if (t->cfl_ok) S2(e, f->is_cfl[(r > t->y0 && mb[-v->mbst].cfl) + (c > t->x0 && mb[-1].cfl)], cfl);
    if (cfl) {
        const int gu = uv->au > 0 ? 2 : uv->au < 0, gv = uv->av > 0 ? 2 : uv->av < 0;
        S2(e, f->cfl_idx[0], 0);
        S2(e, f->cfl_sign[0], gu * 3 + gv - 1);
        if (gu) S2(e, f->cfl_alpha[(gu - 1) * 3 + gv], abs(uv->au) - 1);
        if (gv) S2(e, f->cfl_alpha[(gv - 1) * 3 + gu], abs(uv->av) - 1);
    } else {
        const int k = uv_at(mode, uv->mode);
        S2(e, f->uv_mode[slanted(mode)], k < 7 ? k : 7);
        if (k >= 7) raw(e, (uint32_t)(k - 7), 3);
    }
}

static void uv_body(Tile* t, int c, int r, int lw, int lh, const Uv* uv) {
    RataAv2* v = t->v;
    Ec*   e = &t->ec;
    Cdf2* f = &t->cdf;
    const int cx = c * 2, cy = r * 2, ul = lw - 1, uh = lh - 1;
    int zc, sg;
    for (int p = 0; p < 2; p++) {
        near_ctx(t, 1 + p, cx, cy, ul, uh, true, &zc, &sg);
        if (p) S2(e, f->zero_v[zc + (uv->eob[0] ? 6 : 0)], uv->eob[1] == 0);
        else S2(e, f->zero[uv->plain * 50 + size_ctx(ul, uh) * 10 + 6 + zc], uv->eob[0] == 0);
        if (uv->eob[p]) { put_eob(e, f, 1 + p, 0, ul, uh, uv->eob[p]); put_levels(e, f, 1 + p, ul, uh, uv->lev[p], uv->eob[p], 0); }
        keep_lev(t, 1 + p, cx, cy, ul, uh, uv->lev[p], uv->eob[p]);
    }
    for (int j = 0; j < 1 << uh >> 2; j++) memset(v->tx[1] + ((cy >> 2) + j) * v->txst[1] + (cx >> 2), ul | uh << 4, (size_t)(1 << ul >> 2));
    Mb* mb = v->mb + (r >> 1) * v->mbst + (c >> 1);
    for (int j = 0; j < 1 << lh >> 3; j++) for (int i = 0; i < 1 << lw >> 3; i++) {
        Mb* m = &mb[j * v->mbst + i];
        m->cfl = uv->mode == M_CFL;
        m->soft = uv->mode >= M_SMOOTH && uv->mode <= M_SMOOTH_H;
        m->cw = (uint8_t)(lw - 2);
        m->ch = (uint8_t)(lh - 2);
    }
}

static uint16_t* plain_row(Tile* t, int c, int r, int lw, int lh) {      /* probabilities of going without transform: what the first two neighbours of the same row of 64s do */
    static const uint8_t gs[3][3] = { { 2, 3, 4 }, { 3, 4, 5 }, { 4, 5, 5 } };
    const RataAv2* v = t->v;
    const int h4 = 1 << lh >> 2, w4 = 1 << lw >> 2;
    const bool up = r > t->sy, lf = c > t->x0;
    int n = 0, s = 0;
    if (!t->apart) return t->cdf.fsc[3 * 6 + gs[lw - 3][lh - 3]];
#define BY(R, C) do { if (n < 2) { n++; s += v->mb[((R) >> 1) * v->mbst + ((C) >> 1)].plain; } } while (0)
    if (lf && r + h4 - 1 < t->y1) BY(r + h4 - 1, c - 1);
    if (up && c + w4 - 1 < t->x1) BY(r - 1, c + w4 - 1);
    if (lf) BY(r, c - 1);
    if (up) BY(r - 1, c);
#undef BY
    return t->cdf.fsc[s * 6 + gs[lw - 3][lh - 3]];
}

static void mb_fill(const RataAv2* v, int c, int r, int lw, int lh, const Mb* b) {
    Mb* mb = v->mb + (r >> 1) * v->mbst + (c >> 1);
    for (int j = 0; j < 1 << lh >> 3; j++) for (int i = 0; i < 1 << lw >> 3; i++) mb[j * v->mbst + i] = *b;
}

/* The best way to make the brightness of a block, left made in the picture. Numbers around it: as if it was not there yet */
static Try* pick(Tile* t, int c, int r, int lw, int lh, bool quick, uint8_t* at, int* ctx_, int* joint_) {
    RataAv2* v = t->v;
    Cdf2* f = &t->cdf;
    const int x = c * 4, y = r * 4, w = 1 << lw, h = 1 << lh;
    int     ctx, right, below, joint = 0;
    mode_list(t, c, r, lw, lh, at, &ctx);
    smooth_near(t, c, r, 0);
    Rim  m;
    Best l;
    const Pl* d = &v->rec[v->cur].pl[0];
    corners(t, 0, x, y, lw, lh, &right, &below);
    rim(t, d, 0, x, y, lw, lh, right, below, &m);
    look(t, &m, x, y, lw, lh, at, ctx, v->still ? 1 : -1, &l);
    Ctx  was;
    Try *best = &t->tr[0], *o = &t->tr[1];
    const int x4 = c - t->x0, few = v->still && !quick ? 3 : 1, cuts = v->still ? (quick ? 4 : 6) : 1;
    const bool may = lw < 6 && lh < 6;             /* without transform too */
    const uint16_t* pr = may ? plain_row(t, c, r, lw, lh) : NULL;
    const float no = may ? v->lam * cost(pr, 0) : 0;
    best->j = 1e30f;
    ctx_save(t, x4, 0, &was);
    for (int i = 0; i < few && l.s[i] < 1e29f; i++) {
        if (i && l.s[i] > l.s[0] * 1.2f + v->sl * 4) break;
        const int   mode = joint_mode(l.joint[i]), turn = joint_turn(l.joint[i]);
        const float side = v->lam * mode_bits(f, at[l.joint[i]], ctx) + no;
        for (int cut = 0; cut < cuts; cut++) {
            if (!cut_ok(lw, lh, cut)) continue;
            if (cut > 3 && best->cut == 0) continue;
            ctx_load(t, x4, &was);
            if (try_luma(t, x, y, lw, lh, mode, turn, cut, false, v->still && !quick && !i ? 2 : 1, side + v->lam * cut_bits(f, 0, 0, lw, lh, cut), best->j, o)) {
                px_copy(d, x, y, w, h, o->px, true);
                Try* z = best; best = o; o = z;
                joint = l.joint[i];
            }
        }
    }
    bool some = false;
    for (int i = 0; i < best->n; i++) some = some || best->eob[i] > 1;
    if (may && some) for (int i = 0; i < few && l.s[i] < 1e29f; i++) {
        if (i && l.s[i] > l.s[0] * 1.2f + v->sl * 4) break;
        const float side = v->lam * (mode_bits(f, at[l.joint[i]], ctx) + cost(pr, 1));
        for (int cut = 0; cut < (v->still && !quick ? 4 : 1); cut++) {
            if (!cut_ok(lw, lh, cut)) continue;
            ctx_load(t, x4, &was);
            if (try_luma(t, x, y, lw, lh, joint_mode(l.joint[i]), joint_turn(l.joint[i]), cut, true, 0, side + v->lam * cut_bits(f, 1, 0, lw, lh, cut), best->j, o)) {
                px_copy(d, x, y, w, h, o->px, true);
                Try* z = best; best = o; o = z;
                joint = l.joint[i];
            }
        }
    }
    px_copy(d, x, y, w, h, best->px, false);
    ctx_load(t, x4, &was);
    mark(t, 0, x, y, lw, lh, 1);
    *ctx_ = ctx;
    *joint_ = joint;
    return best;
}

/* The numbers that stay around a block for the next ones */
static void around(Tile* t, int c, int r, int lw, int lh, const Try* o) {
    const RataAv2* v = t->v;
    const int tw = lw - kCutW[o->cut], th = lh - kCutH[o->cut], area = 1 << ((tw > 5 ? 5 : tw) + (th > 5 ? 5 : th));
    int n = 0;
    for (int py = 0; py < 1 << kCutH[o->cut]; py++) for (int px = 0; px < 1 << kCutW[o->cut]; px++, n++) {
        const int X = c * 4 + (px << tw), Y = r * 4 + (py << th);
        if (X < v->mw * 4 && Y < v->mh * 4) keep_lev(t, 0, X, Y, tw, th, o->lev + n * area, o->eob[n]);
    }
}

/* ---------------------------------------------------------------- blocks that move */

typedef struct Near { Mv mv[6]; int n, tests, ctx; } Near;       /* movements of the neighbours, as the decoder lists them; tests: comparisons it has made */

static void near_add(Near* s, Mv m) {
    if (s->tests < 16) for (int i = 0; i < s->n; i++) { s->tests++; if (s->mv[i].x == m.x && s->mv[i].y == m.y) return; }
    if (s->n < 6) s->mv[s->n++] = m;
}

static const Mb* mb_at(const Tile* t, int c, int r) {            /* or nothing: outside, or not made yet */
    const RataAv2* v = t->v;
    if (c < t->x0 || r < t->y0 || c >= t->x1 || r >= t->y1) return NULL;
    if (c >= t->sx - 1 && r >= t->sy - 1 && !t->done[0][r - t->sy + 1][c - t->sx + 1]) return NULL;
    return v->mb + (r >> 1) * v->mbst + (c >> 1);
}

static void near_scan(const Tile* t, Near* s, int c, int r) { const Mb* m = mb_at(t, c, r); if (m && m->inter) near_add(s, m->mv); }

static void near_make(const Tile* t, Near* s, int c, int r, int lw, int lh) {
    const RataAv2* v = t->v;
    const int w = 1 << lw >> 2, h = 1 << lh >> 2, top = r == t->sy;
    memset(s, 0, sizeof *s);
    const Mb* by[4] = { mb_at(t, c - 1, r + h - 1), mb_at(t, c + w - 1, r - 1), mb_at(t, c - 1, r), mb_at(t, c, r - 1) };
    int side[2] = { 0, 0 }, fresh = 0;
    for (int i = 0; i < 4; i++) if (by[i] && by[i]->inter) { side[i & 1] = 1; fresh |= by[i]->fresh; }
    s->ctx = side[0] + side[1] + 2 * fresh;
    near_scan(t, s, c - 1, r + h - 1);
    near_scan(t, s, c + (w - 1 - top > 0 ? w - 1 - top : 0), r - 1);
    near_scan(t, s, c - 1, r);
    if (w >= (top ? 4 : 2)) near_scan(t, s, c, r - 1);
    near_scan(t, s, c - 1, r + h);
    near_scan(t, s, c + w, r - 1);
    near_scan(t, s, c - 1 - top, r - 1);
    for (int i = 0; i < 2; i++) {
        const int  y = i ? r : r + h - 1;
        const Mb  *a = mb_at(t, c - 1, y), *b = mb_at(t, c - 3, y);
        if (a && b && ((c - 1) & -(1 << a->lw)) != ((c - 3) & -(1 << b->lw))) near_scan(t, s, c - 3, y);
    }
    const int ly = -(r + h) * 32 - 128, hy = (v->mh - r) * 32 + 128, lx = -(c + w) * 32 - 128, hx = (v->mw - c) * 32 + 128;
#define CLAMP(m) do { (m).x = (int16_t)((m).x < lx ? lx : (m).x > hx ? hx : (m).x); (m).y = (int16_t)((m).y < ly ? ly : (m).y > hy ? hy : (m).y); } while (0)
    for (int i = 0; i < s->n; i++) CLAMP(s->mv[i]);
    if (s->n < 6) near_add(s, (Mv){ 0, 0 });
    if (w > 8 && h > 8) {
        static const uint8_t mix[6][2] = { { 0, 1 }, { 1, 0 }, { 0, 2 }, { 2, 0 }, { 1, 2 }, { 2, 1 } };
        const int n = s->n;
        for (int i = 0; i < (n > 2 ? 6 : n > 1 ? 2 : 0); i++) if (s->n < 6) near_add(s, (Mv){ s->mv[mix[i][0]].y, s->mv[mix[i][1]].x });
        for (int i = 0; i < s->n; i++) CLAMP(s->mv[i]);
    }
#undef CLAMP
}

static void put_mv(Ec* e, Cdf2* f, int dy, int dx) {             /* quarters of a pixel */
    const int ay = abs(dy), ax = abs(dx), s = ay + ax, cls = s < 2 ? 0 : lg2((uint32_t)s), off = cls ? s - (1 << cls) : s;
    S2(e, f->shell_set[0], cls >= 8);
    if (cls >= 8) S2(e, f->shell5_1[0], cls - 8); else S2(e, f->shell5_0[0], cls);
    if (cls < 2) S2(e, f->off_low[cls], off);
    else if (cls == 2) { S2(e, f->off_2[0], off > 0); if (off) { raw(e, off > 1, 1); if (off > 1) raw(e, off > 2, 1); } }
    else for (int i = 0; i < cls; i++) S2(e, f->off_more[i], off >> i & 1);
    if (s) {
        const int col = ax < ay ? ax : ay, top = s >> 1;
        for (int i = 0; i < top && i < 2; i++) { S2(e, f->col_more[i], col > i); if (col <= i) break; }
        if (top > 2 && col >= 2) {
            const int n = top - 1, w = lg2((uint32_t)n) + 1, m = (1 << w) - n, z = col - 2;
            if (z < m) raw(e, (uint32_t)z, w - 1); else raw(e, (uint32_t)(z + m), w);
        }
        if (col != top || s & 1) S2(e, f->col_idx[cls < 3 ? cls : 3], ax != col);
    }
    if (dy) raw(e, dy < 0, 1);
    if (dx) raw(e, dx < 0, 1);
}

/* Kinds of transform of what moves: where each is in the lists of the norm */
static const uint8_t kMove1[10] = { 7, 8, 9, 12, 10, 11, 13, 14, 15, 0 }, kMove2[10] = { 3, 4, 5, 8, 6, 7, 9, 10, 11, 0 };

static int end_ctx(int lw, int lh, int eob) {
    const int wl = lw > 5 ? 5 : lw, hl = lh > 5 ? 5 : lh, y = (eob - 1) >> wl, d = eob - 1 - (y << wl) + y;
    return d < 2 ? 1 : d > (1 << wl) + (1 << hl) - 4 ? 2 : 0;
}

static float move_kind(Ec* e, Cdf2* f, int lw, int lh, int eob, int type) {        /* what it costs; with e, written too */
    const int a = (lw < lh ? lw : lh) - 2, b = (lw > lh ? lw : lh) - 2, x = end_ctx(lw, lh, eob);
    float z = 0;
#define GO(row, s) do { if (e) S2(e, row, s); else z += cost(row, s); } while (0)
    if (a > 2) { if (b == 3) GO(f->inter_tx3[x * 4 + 3], type == 0); return z; }
    if (b > 2) {
        if (b == 3) GO(f->long_dct[1], type != 9);
        GO(f->inter_long[x * 4 + a], type == 9 ? 3 : type ? (type > 3 ? 2 : 1) : 0);
    } else if (a == 2) {
        const int k = kMove2[type];
        GO(f->inter_tx2[x], k >> 3);
        if (k > 7) GO(f->inter_o2[x], k & 7); else GO(f->inter_i2[x], k);
    } else {
        const int k = kMove1[type];
        GO(f->inter_tx1[x * 2 + a], k >> 3);
        if (k > 7) GO(f->inter_o1[x], k & 7); else GO(f->inter_i1[x], k);
    }
#undef GO
    return z;
}

static bool move_has(int lw, int lh, int type) {                 /* that size has that kind */
    if (lw < 5 && lh < 5) return true;
    if (lw > 5 || lh > 5) return type == 0;
    if (lw == lh) return type == 0 || type == 9;
    return type == 0 || type == 9 || (lw > lh ? type == 1 || type == 4 : type == 2 || type == 5);
}

static bool even(const RataAv2* v, const int16_t* r, int w, int h) {     /* too fine for these steps: no need to look closer */
    int     most;
    int64_t sums;
    av1_kern.spread(r, w, h, &most, &sums);
    const float z = v->step * v->step;
    return (float)most * 64.0f < z * 1.4f && (float)sums < z * 0.5f;
}

/* Numbers of the brightness of a block that moves, cut in one way. r: what the guess misses, rows of 64 */
static bool try_moved(Tile* t, int x, int y, int lw, int lh, int16_t* r, int cut, int deep, float side, float most, Try* o) {
    const RataAv2* v = t->v;
    const int tw = lw - kCutW[cut], th = lh - kCutH[cut], w = 1 << tw, h = 1 << th, area = 1 << ((tw > 5 ? 5 : tw) + (th > 5 ? 5 : th)), sc = size_ctx(tw, th);
    const bool  big = tw > 5 || th > 5;
    const float lam = v->lam;
    static const uint8_t order[10] = { 0, 9, 3, 1, 2, 6, 4, 5, 7, 8 };
    int n = 0;
    o->j = side;
    o->cut = (uint8_t)cut;
    o->plain = 0;
    for (int py = 0; py < 1 << kCutH[cut]; py++) for (int px = 0; px < 1 << kCutW[cut]; px++, n++) {
        const int X = x + px * w, Y = y + py * h;
        o->eob[n] = 0;
        o->type[n] = 0;
        if (X >= v->mw * 4 || Y >= v->mh * 4) continue;
        int16_t* q = r + py * h * 64 + px * w;
        int32_t* lev = o->lev + n * area;
        int      zc, sg;
        near_ctx(t, 0, X, Y, tw, th, cut == 0, &zc, &sg);
        const float* zero = t->cost.zero[1][sc][zc];
        const bool   none = even(v, q, w, h);
        float best = 1e30f, err = 0;
        if (big || none) for (int j = 0; j < h; j++) { int e = 0; for (int i = 0; i < w; i++) e += q[j * 64 + i] * q[j * 64 + i]; err += (float)e; }
        if (none) { best = err + lam * zero[1]; memset(lev, 0, (size_t)area * 4u); err = 0; }
        else for (int k = 0; k < (deep > 1 ? 10 : deep ? 2 : 1); k++) {
            const int ty = order[k];
            int32_t  l2[1024];
            float    c[1024];
            int      eob;
            if (!move_has(tw, th, ty)) continue;
            if (big) {
                int16_t r2[4096];
                for (int j = 0; j < h; j++) memcpy(r2 + j * 64, q + j * 64, (size_t)w * 2u);
                forward(r2, tw, th, ty, c);
                float in = 0;
                for (int i = 0; i < area; i++) in += c[i] * c[i];
                err -= in / 64.0f;
                if (err < 0) err = 0;
            } else forward(q, tw, th, ty, c);
            float j = ty == 9 ? choose_plain(t, 1, tw, th, c, zero, l2, &eob) : choose(t, 0, 1, tw, th, c, zero, sg, k ? l2 : lev, &eob);
            if (k && !eob) continue;
            if (eob) j += lam * move_kind(NULL, &t->cdf, tw, th, eob, ty);
            if (j < best) {
                best = j;
                o->eob[n] = (uint16_t)eob;
                o->type[n] = (uint8_t)ty;
                if (k) memcpy(lev, l2, (size_t)area * 4u);
            }
            if (!k && eob < 3) break;
        }
        o->j += best + err;
        if (o->j >= most) return false;
        keep_lev(t, 0, X, Y, tw, th, lev, o->eob[n]);
    }
    o->n = (uint8_t)n;
    return true;
}

static void px_copy64(uint16_t* d, const uint16_t* s, int w, int h) { for (int j = 0; j < h; j++) memcpy(d + j * 64, s + j * 64, (size_t)w * 2u); }

static void near_two(const Tile* t, int c, int r, int lw, int lh, const Mb** o) {          /* the first two of the four around */
    const int w = 1 << lw >> 2, h = 1 << lh >> 2, at[4][2] = { { c - 1, r + h - 1 }, { c + w - 1, r - 1 }, { c - 1, r }, { c, r - 1 } };
    int n = 0;
    o[0] = o[1] = NULL;
    for (int i = 0; i < 4 && n < 2; i++) { const Mb* m = mb_at(t, at[i][0], at[i][1]); if (m) o[n++] = m; }
}

static void put_inter(Tile* t, int c, int r, int lw, int lh, int inter) {
    const Mb* m[2];
    near_two(t, c, r, lw, lh, m);
    const int a = m[0] && !m[0]->inter, b = m[1] && !m[1]->inter;
    S2(&t->ec, t->cdf.is_inter[m[1] ? (a && b ? 3 : a || b) : 2 * a], inter);
}

static float guess_best(Tile* t, int bx, int by, int lw, int lh);

/* A block that comes from the last frame. false: a guess from this same one is better, nothing is written yet */
static bool moved(Tile* t, int c, int r, int lw, int lh) {
    RataAv2* v = t->v;
    Ec*   e = &t->ec;
    Cdf2* f = &t->cdf;
    const int x = c * 4, y = r * 4, w = 1 << lw, h = 1 << lh, cx = x >> 1, cy = y >> 1, ul = lw - 1, uh = lh - 1, cw = w >> 1, ch = h >> 1, w4 = w >> 2, h4 = h >> 2;
    const Pl *sy = &v->src.pl[0], *dy = &v->rec[v->cur].pl[0];
    const uint16_t* src = sy->p + y * sy->stride + x;
    const float sm = v->sm;
    uint16_t p[3][4096];
    Near  s;
    Mb    b;
    Mv    mv = t->go[lw - 3][lh - 3][(r - t->sy) >> 1][(c - t->sx) >> 1];
    int   mode = 2, idx = 0;                       /* 0 as a neighbour, 1 stays, 2 new; which of the list */
    const bool quiet = quiet_at(v, c, r, w4, h4);
    Try*    best = NULL;
    int32_t ulev[2][1024];
    int     ueob[2] = { 0, 0 };
    float   bits[4], say[3];
    memset(&b, 0, sizeof b);
    b.lw = b.cw = (uint8_t)(lw - 2);
    b.lh = b.ch = (uint8_t)(lh - 2);
    b.inter = 1;
    near_make(t, &s, c, r, lw, lh);
    for (int i = 0; i < 3; i++) say[i] = cost(f->single_mode[s.ctx], i);
    for (int i = 0; i < 4; i++) { bits[i] = 0; for (int j = 0; j < 3 && j <= i; j++) bits[i] += cost(f->drl[j * 5 + s.ctx], i > j); }
    if (quiet) {                                   /* as it was */
        mv = (Mv){ 0, 0 };
        mode = 1;
        for (int i = 0; i < 4 && i < s.n; i++) if (!s.mv[i].x && !s.mv[i].y && say[0] + bits[i] < say[1]) { mode = 0; idx = i; break; }
        for (int i = 0; i < 3; i++) {
            const Pl *a = &v->rec[v->cur ^ 1].pl[i], *d = &v->rec[v->cur].pl[i];
            const int o = (i ? cy : y) * a->stride + (i ? cx : x);
            for (int j = 0; j < (i ? ch : h); j++) memcpy(d->p + o + j * d->stride, a->p + o + j * a->stride, (size_t)(i ? cw : w) * 2u);
        }
        b.skip = 1;
    } else {
        Me m;
        me_set(v, &m, x, y, w, h);
        const int calm = (int)((float)(w * h) * (0.35f + v->step * 0.006f));
        const Mv  first = s.mv[0];
        shift_luma(v, x, y, w, h, mv.x, mv.y, p[0]);
        const int plain = av1_kern.sad(src, sy->stride, p[0], 64, w, h);
        int  all = plain + (int)(sm * (float)mv_bits((mv.x - first.x) / 2, (mv.y - first.y) / 2));
        if (plain > calm) {                        /* a little to each side */
            static const int8_t to[4][2] = { { 2, 0 }, { -2, 0 }, { 0, 2 }, { 0, -2 } };
            const Mv at = mv;
            for (int i = 0; i < 4; i++) {
                const Mv a = { (int16_t)(at.y + to[i][1]), (int16_t)(at.x + to[i][0]) };
                uint16_t q[4096];
                shift_luma(v, x, y, w, h, a.x, a.y, q);
                const int d = av1_kern.sad(src, sy->stride, q, 64, w, h) + (int)(sm * (float)mv_bits((a.x - first.x) / 2, (a.y - first.y) / 2));
                if (d < all) { all = d; mv = a; px_copy64(p[0], q, w, h); }
            }
        }
        int bare = all - (int)(sm * (float)mv_bits((mv.x - first.x) / 2, (mv.y - first.y) / 2));
        all += (int)(sm * (say[2] + bits[0]));
        for (int i = 0; i < 4 && i < s.n; i++) {   /* the ones that cost little to say */
            const Mv  a = s.mv[i];
            const int extra = (int)(sm * (say[0] + bits[i]));
            if (a.x == mv.x && a.y == mv.y) { if (bare + extra < all) { all = bare + extra; mode = 0; idx = i; } continue; }
            uint16_t q[4096];
            shift_luma(v, x, y, w, h, a.x, a.y, q);
            const int d = av1_kern.sad(src, sy->stride, q, 64, w, h);
            if (d + extra < all) { all = d + extra; bare = d; mv = a; mode = 0; idx = i; px_copy64(p[0], q, w, h); }
        }
        int16_t d[4096];
        av1_kern.minus(src, sy->stride, p[0], 64, w, h, d);
        if (all > calm * 3 && (lw < 6 || lh < 6)) {        /* would a guess from the same picture do better? */
            const float a = av1_kern.hard(d, lw, lh) + v->sl * 4, g = guess_best(t, (c - t->sx) >> 1, (r - t->sy) >> 1, lw, lh) + v->sl * 6;
            if (g < a) return false;
        }
        for (int i = 1; i < 3; i++) {
            const Pl* q = &v->rec[v->cur ^ 1].pl[i];
            av1_kern.move(q->p + (cy + (mv.y >> 4)) * q->stride + cx + (mv.x >> 4), q->stride, mv.x & 15, mv.y & 15, cw, ch, v->bits, p[i], 64);
        }
        Ctx  was;
        Try* o = &t->tr[1];
        best = &t->tr[0];
        best->j = 1e30f;
        const int x4 = c - t->x0;
        ctx_save(t, x4, 0, &was);
        for (int k = 0; k < (v->pace > 1 ? 1 : MOVE_CUTS); k++) {
            if (!cut_ok(lw, lh, k)) continue;
            ctx_load(t, x4, &was);
            if (try_moved(t, x, y, lw, lh, d, k, v->pace > 2 || (v->pace && k) ? 0 : MOVE_DEEP, v->lam * cut_bits(f, 0, 1, lw, lh, k), best->j, o)) { Try* z = best; best = o; o = z; }
            if (!k && best->eob[0] < (v->pace ? 1 << (lw + lh - 4) : 4)) break;
        }
        ctx_load(t, x4, &was);
        bool some = false;
        for (int i = 0; i < best->n; i++) some = some || best->eob[i];
        const int ty = move_has(ul, uh, best->type[0]) ? best->type[0] : 0;
        for (int i = 0; i < 2; i++) {
            const Pl* q = &v->src.pl[1 + i];
            int   zc, sg;
            float k[1024];
            near_ctx(t, 1 + i, cx, cy, ul, uh, true, &zc, &sg);
            av1_kern.minus(q->p + cy * q->stride + cx, q->stride, p[1 + i], 64, cw, ch, d);
            if (even(v, d, cw, ch)) { memset(ulev[i], 0, (size_t)(4 << (ul + uh))); continue; }
            forward(d, ul, uh, ty, k);
            choose(t, 1 + i, 1, ul, uh, k, i ? t->cost.zero_v[zc + (ueob[0] ? 6 : 0)] : t->cost.zero[1][size_ctx(ul, uh)][6 + zc], 0, ulev[i], &ueob[i]);
        }
        b.skip = !some && !ueob[0] && !ueob[1];
        px_copy(dy, x, y, w, h, p[0], false);
        const int tw = lw - kCutW[best->cut], th = lh - kCutH[best->cut], area = 1 << ((tw > 5 ? 5 : tw) + (th > 5 ? 5 : th));
        for (int i = 0; i < best->n; i++) if (best->eob[i]) {
            const int X = x + ((i & ((1 << kCutW[best->cut]) - 1)) << tw), Y = y + ((i >> kCutW[best->cut]) << th);
            rebuild(v, tw, th, best->type[i], best->lev + i * area, dy->p + Y * dy->stride + X, dy->stride);
        }
        for (int i = 0; i < 2; i++) {
            const Pl* q = &v->rec[v->cur].pl[1 + i];
            px_copy(q, cx, cy, cw, ch, p[1 + i], false);
            if (ueob[i]) rebuild(v, ul, uh, ty, ulev[i], q->p + cy * q->stride + cx, q->stride);
        }
        if (!b.skip) t->made += w4 * h4;
    }

    /* ---- and written */
    const Mb* m[2];
    put_inter(t, c, r, lw, lh, 1);
    near_two(t, c, r, lw, lh, m);
    S2(e, f->skip[(m[0] && m[0]->skip) + (m[1] && m[1]->skip)], b.skip);
    if (mode == 2) {                               /* from which of the list */
        float less = 1e30f;
        for (int i = 0; i < 4; i++) {
            const float z = (float)mv_bits((mv.x - s.mv[i].x) / 2, (mv.y - s.mv[i].y) / 2) + bits[i];
            if (mv.x == s.mv[i].x && mv.y == s.mv[i].y) { mode = 0; idx = i; break; }
            if (z < less) { less = z; idx = i; }
        }
    }
    S2(e, f->single_mode[s.ctx], mode);
    if (mode != 1) for (int i = 0; i < 3; i++) { S2(e, f->drl[i * 5 + s.ctx], idx > i); if (idx <= i) break; }
    if (mode == 2) put_mv(e, f, (mv.y - s.mv[idx].y) / 2, (mv.x - s.mv[idx].x) / 2);
    b.mv = mv;
    b.fresh = mode == 2;
    if (b.skip) {
        for (int i = 0; i < 3; i++) keep_ctx(t, i, i ? cx : x, i ? cy : y, i ? ul : lw, i ? uh : lh, 0, 0);
        for (int j = 0; j < h4; j++) memset(v->tx[0] + (r + j) * v->txst[0] + c, lw | lh << 4, (size_t)w4);
    } else {
        put_cut(t, 0, 1, lw, lh, best->cut);
        const int tw = lw - kCutW[best->cut], th = lh - kCutH[best->cut], area = 1 << ((tw > 5 ? 5 : tw) + (th > 5 ? 5 : th));
        int n = 0, zc, sg;
        for (int py = 0; py < 1 << kCutH[best->cut]; py++) for (int px = 0; px < 1 << kCutW[best->cut]; px++, n++) {
            const int X = x + (px << tw), Y = y + (py << th), eob = best->eob[n];
            const int32_t* lev = best->lev + n * area;
            if (X >= v->mw * 4 || Y >= v->mh * 4) continue;
            near_ctx(t, 0, X, Y, tw, th, best->cut == 0, &zc, &sg);
            S2(e, f->zero[50 + size_ctx(tw, th) * 10 + zc], eob == 0);
            if (eob) {
                put_eob(e, f, 0, 1, tw, th, eob);
                move_kind(e, f, tw, th, eob, best->type[n]);
                if (best->type[n] == 9) put_plain(e, f, tw, th, lev, eob); else put_levels(e, f, 0, tw, th, lev, eob, sg);
            }
            keep_lev(t, 0, X, Y, tw, th, lev, eob);
            for (int j = 0; j < 1 << th >> 2; j++) memset(v->tx[0] + ((Y >> 2) + j) * v->txst[0] + (X >> 2), tw | th << 4, (size_t)(1 << tw >> 2));
        }
        for (int i = 0; i < 2; i++) {
            near_ctx(t, 1 + i, cx, cy, ul, uh, true, &zc, &sg);
            if (i) S2(e, f->zero_v[zc + (ueob[0] ? 6 : 0)], ueob[1] == 0);
            else S2(e, f->zero[50 + size_ctx(ul, uh) * 10 + 6 + zc], ueob[0] == 0);
            if (ueob[i]) { put_eob(e, f, 1 + i, 1, ul, uh, ueob[i]); put_levels(e, f, 1 + i, ul, uh, ulev[i], ueob[i], 0); }
            keep_lev(t, 1 + i, cx, cy, ul, uh, ulev[i], ueob[i]);
        }
    }
    for (int j = 0; j < ch >> 2; j++) memset(v->tx[1] + ((cy >> 2) + j) * v->txst[1] + (cx >> 2), ul | uh << 4, (size_t)(cw >> 2));
    mb_fill(v, c, r, lw, lh, &b);
    mark(t, 0, x, y, lw, lh, 1);
    mark(t, 1, cx, cy, ul, uh, 1);
    return true;
}

static void block(Tile* t, int c, int r, int lw, int lh) {
    RataAv2* v = t->v;
    Ec*   e = &t->ec;
    Cdf2* f = &t->cdf;
    const int x = c * 4, y = r * 4;
    uint8_t at[61];
    int     ctx, joint;
    Mb      b;
    memset(&b, 0, sizeof b);
    b.lw = (uint8_t)(lw - 2);
    b.lh = (uint8_t)(lh - 2);
    if (!v->key) {
        if (moved(t, c, r, lw, lh)) return;
        t->made += 1 << (lw + lh - 4);
    }
    const Try* best = pick(t, c, r, lw, lh, false, at, &ctx, &joint);
    b.joint = (uint8_t)joint;
    b.plain = best->plain;
    Uv uv;
    if (!t->apart) uv_choose(t, c, r, lw, lh, joint, best->plain, &uv);

    /* ---- and written */
    if (!v->key) put_inter(t, c, r, lw, lh, 0);
    put_mode(t, at[joint], ctx);
    if (lw < 6 && lh < 6) sym(e, plain_row(t, c, r, lw, lh), best->plain, 2);
    if (!t->apart) uv_head(t, c, r, joint, &uv);
    put_cut(t, best->plain, 0, lw, lh, best->cut);
    const int tw = lw - kCutW[best->cut], th = lh - kCutH[best->cut], area = 1 << ((tw > 5 ? 5 : tw) + (th > 5 ? 5 : th));
    int n = 0, zc, sg;
    for (int py = 0; py < 1 << kCutH[best->cut]; py++) for (int px = 0; px < 1 << kCutW[best->cut]; px++, n++) {
        const int X = x + (px << tw), Y = y + (py << th), eob = best->eob[n];
        const int32_t* lev = best->lev + n * area;
        if (X >= v->mw * 4 || Y >= v->mh * 4) continue;
        near_ctx(t, 0, X, Y, tw, th, best->cut == 0, &zc, &sg);
        S2(e, f->zero[best->plain ? 50 + size_ctx(tw, th) * 10 + 9 : size_ctx(tw, th) * 10 + zc], eob == 0);
        if (eob) {
            put_eob(e, f, 0, 0, tw, th, eob);
            if (eob > 1 && !best->plain) put_kind(e, f, tw, th, best->type[n]);
            if (best->plain) put_plain(e, f, tw, th, lev, eob); else put_levels(e, f, 0, tw, th, lev, eob, sg);
        }
        keep_lev(t, 0, X, Y, tw, th, lev, eob);
        for (int j = 0; j < 1 << th >> 2; j++) memset(v->tx[0] + ((Y >> 2) + j) * v->txst[0] + (X >> 2), tw | th << 4, (size_t)(1 << tw >> 2));
    }
    mb_fill(v, c, r, lw, lh, &b);
    if (!t->apart) uv_body(t, c, r, lw, lh, &uv);
}

/* ---------------------------------------------------------------- how a 64 is cut */

/* What the border of the picture leaves: 0 as one wants, 1 across, 2 down; *whole: it may stay in one */
static int forced(const RataAv2* v, int c, int r, int lw, int lh, bool* whole) {        /* sides: log2 pixels */
    const int w4 = 1 << lw >> 2, h4 = 1 << lh >> 2;
    const bool down = r + (h4 >> 1) < v->mh, right = c + (w4 >> 1) < v->mw;
    *whole = down && right;
    if (down && right) return 0;
    if (lw == lh) return down ? 2 : 1;
    if (lh > lw) return !down || (w4 >= 4 && c + (w4 >> 2) >= v->mw) ? 1 : 0;
    return !right || (h4 >= 4 && r + (h4 >> 2) >= v->mh) ? 2 : 0;
}

static float guess_best(Tile* t, int bx, int by, int lw, int lh) {       /* by the source: it can be done before */
    const RataAv2* v = t->v;
    const int x = t->sx * 4 + bx * 8, y = t->sy * 4 + by * 8;
    static const uint8_t flat[61] = { 0, 1, 2, 3, 4, 20, 20, 20, 8, 20, 20, 20, 20, 20, 20, 8, 20, 20, 20, 20, 20, 20, 6, 20, 20, 20, 20, 20, 20, 8, 20, 20, 20, 20, 20, 20, 8,
        20, 20, 20, 20, 20, 20, 8, 20, 20, 20, 20, 20, 20, 6, 20, 20, 20, 20, 20, 20, 8, 20, 20, 20 };
    Rim  m;
    Best l;
    int  right, below;
    corners_plan(t, bx, by, lw, lh, &right, &below);
    rim(t, &v->src.pl[0], 0, x, y, lw, lh, right, below, &m);
    look(t, &m, x, y, lw, lh, flat, 1, v->still ? 0 : -1, &l);
    return l.s[0];
}

/* four squares of half the size against one: when it is this clear, nothing else is tried */
#define CLEAR_ONE  1.10f
#define CLEAR_FOUR 0.80f
static float plan(Tile* t, int bx, int by, int lw, int lh) {
    const RataAv2* v = t->v;
    const int c = t->sx + bx * 2, r = t->sy + by * 2, a = lw - 3, b = lh - 3;
    if (c >= v->mw || r >= v->mh) return 0;
    float* keep = &t->best[a][b][by][bx];
    if (*keep >= 0) return *keep;
    bool  whole;
    const int must = forced(v, c, r, lw, lh, &whole);
    float own = 1e30f, *each = t->each[a][b][by][bx];
    int   way = 0;
    each[0] = each[1] = each[2] = 1e30f;
    if (whole) each[0] = own = guess_best(t, bx, by, lw, lh) + v->sl * 5;
    bool sure = whole && own <= (float)(1 << (lw + lh)) * v->step * (v->still ? 0.006f : 0.02f);
    if (!sure && !v->still && whole && lw == lh && lw > 3 && c + (1 << lw >> 2) <= v->mw && r + (1 << lh >> 2) <= v->mh) {      /* in video: when four halves the size say it clearly, nothing between */
        const int h = 1 << a >> 1;
        const float p[4] = { plan(t, bx, by, lw - 1, lh - 1), plan(t, bx + h, by, lw - 1, lh - 1), plan(t, bx, by + h, lw - 1, lh - 1), plan(t, bx + h, by + h, lw - 1, lh - 1) };
        const float four = p[0] + p[1] + p[2] + p[3] + v->sl * 3;
        if (four > own * CLEAR_ONE) sure = true;
        else if (four < own * CLEAR_FOUR) {
            sure = true;
            way = 1;
            own = four;
            t->way[a][b - 1][by][bx] = t->way[a][b - 1][by + h][bx] = 2;
            t->best[a][b - 1][by][bx] = p[0] + p[1] + v->sl;
            t->best[a][b - 1][by + h][bx] = p[2] + p[3] + v->sl;
        }
    }
    if (!sure) {
        for (int k = 1; k <= 2; k++) {
            if (must && must != k) continue;
            const int w2 = lw - (k == 2), h2 = lh - (k == 1);
            if (w2 < 3 || h2 < 3 || abs(w2 - h2) > (whole ? 1 : 2)) continue;
            const float s = plan(t, bx, by, w2, h2) + plan(t, bx + (k == 2 ? 1 << w2 >> 3 : 0), by + (k == 1 ? 1 << h2 >> 3 : 0), w2, h2) + v->sl * 1;
            each[k] = s;
            if (s < own) { own = s; way = k; }
        }
    }
    t->way[a][b][by][bx] = (uint8_t)way;
    return *keep = own;
}

/* Where each part of the 64 comes from: first by 16s, each then in four if it helps; then every block takes the best of those */
enum { MOST = 24, LOOK_AT = 10 };
typedef struct Go { Mv mv[MOST]; int n, votes[MOST], sad[LOOK_AT][8][8]; } Go;

static void go_add(Go* g, Mv m, int votes) {
    for (int i = 0; i < g->n; i++) if (g->mv[i].x == m.x && g->mv[i].y == m.y) { g->votes[i] += votes; return; }
    if (g->n < MOST) { g->votes[g->n] = votes; g->mv[g->n++] = m; }
}

/* A parabola through the neighbours says where it is between pixels, about */
static Mv between(const Me* m, Mv a) {
    const int c = me_sad(m, a.x, a.y), l = me_sad(m, a.x - 1, a.y), r = me_sad(m, a.x + 1, a.y), u = me_sad(m, a.x, a.y - 1), d = me_sad(m, a.x, a.y + 1);
    int dx = l + r - 2 * c > 0 ? (int)lrintf(2.0f * (float)(l - r) / (float)(l + r - 2 * c)) : 0;
    int dy = u + d - 2 * c > 0 ? (int)lrintf(2.0f * (float)(u - d) / (float)(u + d - 2 * c)) : 0;
    dx = dx > 2 ? 2 : dx < -2 ? -2 : dx;
    dy = dy > 2 ? 2 : dy < -2 ? -2 : dy;
    return (Mv){ (int16_t)(a.y * 8 + dy * 2), (int16_t)(a.x * 8 + dx * 2) };
}

static float plan_go(Tile* t, const Go* g, int bx, int by, int lw, int lh) {
    const RataAv2* v = t->v;
    const int c = t->sx + bx * 2, r = t->sy + by * 2, a = lw - 3, b = lh - 3, w8 = 1 << a, h8 = 1 << b;
    if (c >= v->mw || r >= v->mh) return 0;
    float* keep = &t->best[a][b][by][bx];
    if (*keep >= 0) return *keep;
    bool whole;
    const int must = forced(v, c, r, lw, lh, &whole);
    float own = 1e30f;
    int   way = 0;
    if (whole) {
        int less = 1 << 30, at = 0;
        for (int i = 0; i < g->n; i++) {
            int s = 0;
            for (int y = 0; y < h8; y++) for (int x = 0; x < w8; x++) s += g->sad[i][by + y][bx + x];
            if (s < less) { less = s; at = i; }
        }
        t->go[a][b][by][bx] = g->mv[at];
        own = (float)less + v->sm * 12;
    }
    if (!whole || own > v->sm * 12 + (float)(w8 * h8) * 64.0f * (0.2f + v->step * 0.004f)) for (int k = 1; k <= 2; k++) {
        if (must && must != k) continue;
        const int w2 = lw - (k == 2), h2 = lh - (k == 1);
        if (w2 < 3 || h2 < 3 || abs(w2 - h2) > (whole ? 1 : 2)) continue;
        const float s = plan_go(t, g, bx, by, w2, h2) + plan_go(t, g, bx + (k == 2 ? 1 << w2 >> 3 : 0), by + (k == 1 ? 1 << h2 >> 3 : 0), w2, h2) + v->sm * 5;
        if (s < own) { own = s; way = k; }
    }
    t->way[a][b][by][bx] = (uint8_t)way;
    return *keep = own;
}

static void plan_move(Tile* t) {
    RataAv2* v = t->v;
    const float sm = v->sm;
    const int   st16 = (v->mw + 15) >> 2, w16 = (v->mw + 3) >> 2;
    const int   still = (int)(256.0f * (0.35f + v->step * 0.006f));      /* of a 16x16 that has not changed */
    Go g;
    g.n = 0;
    go_add(&g, (Mv){ 0, 0 }, 1000);
    bool calm = true;
    for (int by = 0; by < 4; by++) for (int bx = 0; bx < 4; bx++) {
        const int c = t->sx + bx * 4, r = t->sy + by * 4;
        if (c >= v->mw || r >= v->mh) continue;
        Mv* o = &v->now[(r >> 2) * st16 + (c >> 2)];
        *o = (Mv){ 0, 0 };
        if (quiet_at(v, c, r, 4, 4)) continue;
        calm = false;
        v->tried[(r >> 2) * w16 + (c >> 2)] = (uint8_t)(v->q >> Q_SHIFT);
        Me m;
        me_set(v, &m, c * 4, r * 4, 16, 16);
        if (me_sad(&m, 0, 0) <= still) continue;
        Mv from[8], b;
        int n = 0;
        const Mv left = c > t->x0 ? o[-1] : (Mv){ 0, 0 }, up = r > t->y0 ? o[-st16] : left;
        from[n++] = (Mv){ 0, 0 };
        from[n++] = v->far_[(r >> 3) * v->fw + (c >> 3)];
        from[n++] = left;
        from[n++] = up;
        if (r > t->y0 && c + 4 < t->x1) from[n++] = o[1 - st16];
        from[n++] = v->was[(r >> 2) * st16 + (c >> 2)];
        const int best = me_walk(v, &m, from, n, left, v->o.speed < 20 ? 6 : 12, &b);
        *o = b;
        go_add(&g, between(&m, b), 4);
        if (best > still * 4) {                    /* four of 8 instead? */
            int sum = (int)(sm * 4);
            Mv  s[4];
            for (int i = 0; i < 4; i++) {
                Me q;
                const Mv f[2] = { b, i ? s[i - 1] : b };
                me_set(v, &q, c * 4 + (i & 1) * 8, r * 4 + (i >> 1) * 8, 8, 8);
                sum += me_walk(v, &q, f, 1 + (i > 0), b, 3, &s[i]) + (int)(sm * 3);
            }
            if (sum < best + (best >> 4)) for (int i = 0; i < 4; i++) {
                Me q;
                me_set(v, &q, c * 4 + (i & 1) * 8, r * 4 + (i >> 1) * 8, 8, 8);
                go_add(&g, between(&q, s[i]), 1);
            }
        }
    }
    if (calm) g.n = 1;
    for (int i = 1; i < g.n; i++) for (int j = i; j > 1 && g.votes[j] > g.votes[j - 1]; j--) {
        const Mv m = g.mv[j]; g.mv[j] = g.mv[j - 1]; g.mv[j - 1] = m;
        const int k = g.votes[j]; g.votes[j] = g.votes[j - 1]; g.votes[j - 1] = k;
    }
    { const int most = v->pace > 2 ? 6 : v->pace > 1 ? 8 : LOOK_AT; if (g.n > most) g.n = most; }
    if (!calm) for (int i = 0; i < g.n; i++) {     /* the whole 64, or what there is of it, with each */
        const int w = (v->mw - t->sx) * 4 < 64 ? (v->mw - t->sx) * 4 : 64, h = (v->mh - t->sy) * 4 < 64 ? (v->mh - t->sy) * 4 : 64;
        const Pl* s = &v->src.pl[0];
        uint16_t p[4096];
        shift_luma(v, t->sx * 4, t->sy * 4, w > 32 ? 64 : w > 16 ? 32 : w > 8 ? 16 : 8, h, g.mv[i].x, g.mv[i].y, p);
        for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++)
            g.sad[i][y][x] = x * 8 >= w || y * 8 >= h ? 0 : av1_kern.sad(s->p + (t->sy * 4 + y * 8) * s->stride + t->sx * 4 + x * 8, s->stride, p + y * 8 * 64 + x * 8, 64, 8, 8);
    }
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) {
        const int  c = t->sx + x * 2, r = t->sy + y * 2;
        const bool in = c < v->mw && r < v->mh, q = in && quiet_at(v, c, r, 2, 2);
        if (calm || q) for (int i = 0; i < g.n; i++) g.sad[i][y][x] = i ? 1 << 16 : 0;
    }
    plan_go(t, &g, 0, 0, 6, 6);
}

/* How hard the colour of a block is, about */
static float guess_uv(Tile* t, int bx, int by, int lw, int lh) {
    const RataAv2* v = t->v;
    const int c = t->sx + bx * 2, r = t->sy + by * 2, x = c * 2, y = r * 2, ul = lw - 1, uh = lh - 1, w = 1 << ul, h = 1 << uh;
    const int joint = v->mb[(r >> 1) * v->mbst + (c >> 1)].joint, ymode = joint_mode(joint), yturn = joint_turn(joint);
    const int modes[3] = { M_DC, M_SMOOTH, ymode }, n = slanted(ymode) ? 3 : 2;
    float z[4] = { 0, v->sl * 2, v->sl * 2, v->sl * 6 };
    int   right, below;
    int16_t sh[4096], s[4096], d[4096];
    uint16_t g[4096];
    corners_plan(t, bx, by, lw, lh, &right, &below);
    if (t->cfl_ok) shape(t, x, y, ul, uh, sh);
    for (int p = 1; p < 3; p++) {
        const Pl* q = &v->src.pl[p];
        const uint16_t* o = q->p + y * q->stride + x;
        Rim e;
        rim(t, q, p, x, y, ul, uh, right >> 1, below >> 1, &e);
        for (int k = 0; k < n; k++) {
            kern.guess(&e, modes[k], k == 2 ? yturn : 0, ul, uh, v->bits, false, g);
            av1_kern.minus(o, q->stride, g, 64, w, h, d);
            z[k] += av1_kern.hard(d, ul, uh);
            if (k || !t->cfl_ok) continue;
            float ll = 0, lr = 0;
            for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) { const float a = sh[j * 64 + i]; ll += a * a; lr += a * d[j * 64 + i]; }
            int m = ll > 0 ? (int)lrintf(64.0f * lr / ll) : 0;
            m = m < -8 ? -8 : m > 8 ? 8 : m;
            if (!m) { z[3] += z[0]; continue; }
            add_shape(g, sh, m, w, h, v->bits);
            av1_kern.minus(o, q->stride, g, 64, w, h, s);
            z[3] += av1_kern.hard(s, ul, uh);
        }
    }
    float best = z[0] < z[1] ? z[0] : z[1];
    if (n == 3 && z[2] < best) best = z[2];
    return t->cfl_ok && z[3] < best ? z[3] : best;
}

static float plan_uv(Tile* t, int bx, int by, int lw, int lh, int must) {       /* must: -1 as one wants, or what the 64 has to do */
    const RataAv2* v = t->v;
    const int c = t->sx + bx * 2, r = t->sy + by * 2, a = lw - 3, b = lh - 3;
    if (c >= v->mw || r >= v->mh) return 0;
    float* keep = &t->best[a][b][by][bx];
    if (must < 0 && *keep >= 0) return *keep;
    bool  whole;
    const int edge = forced(v, c, r, lw, lh, &whole), only = must >= 0 ? must : edge ? edge : -1;
    const int luma = t->way[a][b][by][bx];         /* in video: as the brightness or in less pieces */
    float own = 1e30f;
    int   way = 0;
    if (only == 0 || (only < 0 && whole) || (lw == 3 && lh == 3)) own = guess_uv(t, bx, by, lw, lh) + v->sl * 5;
    if (only && (!whole || own > (float)(1 << (lw + lh - 1)) * v->step * (v->still ? 0.006f : 0.02f))) for (int k = 1; k <= 2; k++) {
        if (only > 0 ? only != k : !v->still && k != luma) continue;
        const int w2 = lw - (k == 2), h2 = lh - (k == 1);
        if (w2 < 3 || h2 < 3 || abs(w2 - h2) > (whole ? 1 : 2)) continue;
        const float s = plan_uv(t, bx, by, w2, h2, -1) + plan_uv(t, bx + (k == 2 ? 1 << w2 >> 3 : 0), by + (k == 1 ? 1 << h2 >> 3 : 0), w2, h2, -1) + v->sl * 1;
        if (s < own) { own = s; way = k; }
    }
    t->way[a][b][by][bx] = (uint8_t)way;
    return *keep = own;
}

static int way_of(const Tile* t, int c, int r, int lw, int lh) {
    bool whole;
    const int must = forced(t->v, c, r, lw, lh, &whole);
    return must ? must : t->way[lw - 3][lh - 3][(r - t->sy) >> 1][(c - t->sx) >> 1];
}

static const uint8_t kSplitOf[25] = { 0, 0, 0, 0, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
static const uint8_t kRectOf[25] = { 0, 0, 0, 0, 1, 2, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 13, 14, 13, 14 };

static float way_bits(const Tile* t, int c, int r, int lw, int lh, int way) {
    const RataAv2* v = t->v;
    bool whole;
    const int must = forced(v, c, r, lw, lh, &whole), bs = block_size(lw, lh);
    if (bs >= 25) return 0;
    const Mb* mb = v->mb + (r >> 1) * v->mbst + (c >> 1);
    const int near_ = ((c > t->x0 ? mb[-1].lh : 9) < lh - 2) * 2 + ((r > t->y0 ? mb[-v->mbst].lw : 9) < lw - 2);
    return (whole ? cost(t->cdf.split[kSplitOf[bs] * 4 + near_], way > 0) : 0) + (way && !must ? cost(t->cdf.rect[kRectOf[bs] * 4 + near_], way - 1) : 0);
}

/* Tries the ways to cut a block that looked good, making each; leaves the best one made. Returns what it costs */
static float search(Tile* t, int c, int r, int lw, int lh, float most) {
    RataAv2* v = t->v;
    if (c >= v->mw || r >= v->mh) return 0;
    const int a = lw - 3, b = lh - 3, by = (r - t->sy) >> 1, bx = (c - t->sx) >> 1, x4 = c - t->x0, w8 = 1 << a, h8 = 1 << b;
    uint8_t *way = &t->way[a][b][by][bx], *sure = &t->sure[a][b][by][bx];
    const float* each = t->each[a][b][by][bx];
    const float least = t->best[a][b][by][bx];
    bool whole;
    const int must = forced(v, c, r, lw, lh, &whole), first = must ? must : *way;
    const Pl* d = &v->rec[v->cur].pl[0];
    uint16_t px[4096];
    Mb    keep[64];
    Ctx   was, end;
    float best = 1e30f;
    int   got = 0, tried = 0;
    ctx_save(t, x4, 0, &was);
    end = was;
    for (int i = 0; i < 3; i++) {
        const int k = i == 0 ? first : i == (first == 0 ? 1 : first) ? (first ? 0 : 1) : first == 2 ? 1 : 2;
        if (i && (*sure || must || each[k] > least * 4.0f + v->sl * 100.0f)) continue;
        if (tried) { ctx_load(t, x4, &was); mark(t, 0, c * 4, r * 4, lw, lh, 0); }
        tried++;
        const float lim = best < most ? best : most;
        float j = v->lam * way_bits(t, c, r, lw, lh, k);
        if (!k) {
            uint8_t at[61];
            int     ctx, joint;
            Mb      m;
            const Try* o = pick(t, c, r, lw, lh, true, at, &ctx, &joint);
            memset(&m, 0, sizeof m);
            m.lw = (uint8_t)(lw - 2);
            m.lh = (uint8_t)(lh - 2);
            m.joint = (uint8_t)joint;
            m.plain = o->plain;
            j += o->j;
            around(t, c, r, lw, lh, o);
            mb_fill(v, c, r, lw, lh, &m);
        } else {
            const int w2 = lw - (k == 2), h2 = lh - (k == 1);
            j += search(t, c, r, w2, h2, lim - j);
            if (j < lim || best > 1e29f) j += search(t, c + (k == 2 ? 1 << w2 >> 2 : 0), r + (k == 1 ? 1 << h2 >> 2 : 0), w2, h2, lim - j);
        }
        if (j >= best) continue;
        best = j;
        got = k;
        px_copy(d, c * 4, r * 4, 1 << lw, 1 << lh, px, true);
        ctx_save(t, x4, 0, &end);
        for (int y = 0; y < h8; y++) memcpy(keep + y * w8, v->mb + ((r >> 1) + y) * v->mbst + (c >> 1), (size_t)w8 * sizeof(Mb));
    }
    if (tried > 1) {
        px_copy(d, c * 4, r * 4, 1 << lw, 1 << lh, px, false);
        ctx_load(t, x4, &end);
        mark(t, 0, c * 4, r * 4, lw, lh, 1);
        for (int y = 0; y < h8; y++) memcpy(v->mb + ((r >> 1) + y) * v->mbst + (c >> 1), keep + y * w8, (size_t)w8 * sizeof(Mb));
    }
    *way = (uint8_t)got;
    *sure = 1;
    return best;
}

/* uv: the cuts of the colour when it has its own; known: what the first one has to be, which is not written, or -1 */
static void walk(Tile* t, int c, int r, int lw, int lh, bool uv, int known) {
    const RataAv2* v = t->v;
    if (c >= v->mw || r >= v->mh) return;
    bool whole;
    const int must = forced(v, c, r, lw, lh, &whole), bs = block_size(lw, lh);
    const int way = known >= 0 ? known : way_of(t, c, r, lw, lh);
    const Mb* mb = v->mb + (r >> 1) * v->mbst + (c >> 1);
    const int lo = c > t->x0 ? (uv ? mb[-1].ch : mb[-1].lh) : 9, up = r > t->y0 ? (uv ? mb[-v->mbst].cw : mb[-v->mbst].lw) : 9;
    const int near_ = (lo < lh - 2) * 2 + (up < lw - 2) + (uv ? 64 : 0);
    if (bs < 25 && known < 0 && !(uv && lw == 3 && lh == 3)) {
        if (whole) S2(&t->ec, t->cdf.split[kSplitOf[bs] * 4 + near_], way > 0);
        if (way && !must && !(uv && (lw == 3 || lh == 3))) S2(&t->ec, t->cdf.rect[kRectOf[bs] * 4 + near_], way - 1);
    }
    if (!way) {
        if (!uv) block(t, c, r, lw, lh);
        else {
            Uv o;
            const int joint = mb->joint;
            uv_choose(t, c, r, lw, lh, joint, 0, &o);
            uv_head(t, c, r, joint, &o);
            uv_body(t, c, r, lw, lh, &o);
        }
        return;
    }
    const int w2 = lw - (way == 2), h2 = lh - (way == 1);
    walk(t, c, r, w2, h2, uv, -1);
    walk(t, c + (way == 2 ? 1 << w2 >> 2 : 0), r + (way == 1 ? 1 << h2 >> 2 : 0), w2, h2, uv, -1);
}

static void plan_clear(Tile* t) { for (int k = 0; k < 4 * 4 * 64; k++) ((float*)t->best)[k] = -1.0f; }

static void walk_uv(Tile* t) {                     /* the colour of a 64 after its brightness: its first cut may come from there */
    t->sa[1] = t->sl[1] = false;
    const RataAv2* v = t->v;
    const int c = t->sx, r = t->sy, top = way_of(t, c, r, 6, 6);
    bool same = true;
    if (top) for (int k = 0; k < 2; k++) {
        const int w2 = 6 - (top == 2), h2 = 6 - (top == 1), c2 = c + (k && top == 2 ? 8 : 0), r2 = r + (k && top == 1 ? 8 : 0);
        if (c2 >= v->mw || r2 >= v->mh) continue;
        const int way = way_of(t, c2, r2, w2, h2);
        if (!way || way == top) same = false;
    }
    if (same) { plan_clear(t); t->cfl_ok = true; plan_uv(t, 0, 0, 6, 6, top); walk(t, c, r, 6, 6, true, top); return; }
    bool whole;
    const int edge = forced(v, c, r, 6, 6, &whole);
    float cost_[3];
    int   best = edge ? edge : v->still ? 0 : top;
    for (int k = 0; k < 3 && v->still; k++) {      /* what may be made from the brightness depends on this cut */
        cost_[k] = 1e30f;
        if (edge && k != edge) continue;
        plan_clear(t);
        t->cfl_ok = !k || k == top;
        cost_[k] = plan_uv(t, 0, 0, 6, 6, k);
        if (cost_[k] < cost_[best]) best = k;
    }
    plan_clear(t);
    t->cfl_ok = !best || best == top;
    plan_uv(t, 0, 0, 6, 6, best);
    walk(t, c, r, 6, 6, true, -1);
}

static void tile_run(void* ctx, int i) {
    RataAv2* v = (RataAv2*)ctx;
    Tile* t = &v->tile[i];
    t->cdf = v->start;
    t->apart = v->key;
    t->made = 0;
    t->cfl_ok = true;
    ec_start(&t->ec);
    memset(t->above, 0, sizeof t->above);
    for (t->sy = t->y0; t->sy < t->y1; t->sy += 16) {
        memset(t->left, 0, sizeof t->left);
        for (t->sx = t->x0; t->sx < t->x1; t->sx += 16) {
            memset(t->done, 0, sizeof t->done);
            for (int s = 0; s < 2; s++) {
                for (int x = -1; x <= 32 >> s; x++) t->done[s][0][x + 1] = x < (t->x1 - t->sx) >> s;
                for (int y = 0; y < 16 >> s; y++) t->done[s][y + 1][0] = y < (t->y1 - t->sy) >> s;
            }
            costs(&t->cdf, &t->cost);
            plan_clear(t);
            t->sa[0] = t->sl[0] = false;
            if (v->key) plan(t, 0, 0, 6, 6); else plan_move(t);
            if (v->still) {
                Ctx was;
                ctx_save(t, t->sx - t->x0, 0, &was);
                memset(t->sure, 0, sizeof t->sure);
                search(t, t->sx, t->sy, 6, 6, 1e30f);
                ctx_load(t, t->sx - t->x0, &was);
                mark(t, 0, t->sx * 4, t->sy * 4, 6, 6, 0);
            }
            walk(t, t->sx, t->sy, 6, 6, false, -1);
            if (t->apart) walk_uv(t);
        }
    }
    t->size = ec_end(&t->ec);
}

/* ---------------------------------------------------------------- edges of the transforms, softened as the decoder does */

/* Four pixels of an edge: a: to the next pixel across it, n: to the next one along it. How far it goes on each side */
static int soft_width(const uint16_t* s, int a, int n, int neg, int pos, int thr, int side) {
    const uint16_t* t = s + 3 * n;
#define D(k) ((abs(s[((k) - 1) * a] - 2 * s[(k) * a] + s[((k) + 1) * a]) + abs(t[((k) - 1) * a] - 2 * t[(k) * a] + t[((k) + 1) * a]) + 1) >> 1)
    const int dp = D(-2), dq = D(1);
    if (dp > side || dq > side) return 0;
    if (pos == 1) return 1;
    if (dp > side >> 2 || dq > side >> 2) return 1;
    const int sum = D(-1) + D(0);
#undef D
    if (sum > 4 * thr) return 1;
    if (dp > side >> 3 || dq > side >> 3 || sum > 3 * thr) return 2;
#define L(u, n_) abs(u[-a] - u[-((n_) + 1) * a] - (n_) * (u[-a] - u[-2 * a]))
#define R(u, n_) abs(u[0] - u[(n_) * a] - (n_) * (u[0] - u[a]))
    const int end = (3 * side) >> 4;
    if (neg > 2 && (L(s, 3) + L(t, 3) + 1) >> 1 > end) return 2;
    if ((R(s, 3) + R(t, 3) + 1) >> 1 > end) return 2;
    if (pos == 3) return 3;
    static const uint8_t first[9] = { 45, 43, 40, 35, 32, 32, 32, 32, 32 };
    int prev = 3;
    for (int d = 4; d <= pos; d += 2) {
        const int k = d < 7 ? d : 7, e = (side * d) >> 4;
        if (sum << 4 > thr * first[d - 4]) return prev;
        if (neg >= k && (L(s, k) + L(t, k) + 1) >> 1 > e) return prev;
        if ((R(s, k) + R(t, k) + 1) >> 1 > e) return prev;
        prev = d;
    }
#undef L
#undef R
    return pos;
}

static void soft(uint16_t* s, int a, int n, int neg, int pos, int thr, int side, int top) {
    static const uint8_t mult[8] = { 32, 25, 19, 19, 18, 18, 17, 17 }, part[8] = { 85, 51, 37, 28, 23, 20, 17, 15 };
    const int width = soft_width(s, a, n, neg, pos, thr, side);
    if (!width) return;
    const int wn = width < neg ? width : neg, wp = width < pos ? width : pos, lim = thr * mult[(wn > wp ? wn : wp) - 1];
    for (int i = 0; i < 4; i++, s += n) {
        int d = 4 * (s[-2 * a] - s[a] + 3 * (s[0] - s[-a]));
        d = d < -lim ? -lim : d > lim ? lim : d;
        const int dn = d * part[wn - 1], dp = d * part[wp - 1];
        for (int k = 0; k < wp; k++) { const int z = s[k * a] - ((dp * (wp - k) + 1024) >> 11); s[k * a] = (uint16_t)(z < 0 ? 0 : z > top ? top : z); }
        for (int k = 0; k < wn; k++) { uint16_t* p = &s[-(k + 1) * a]; const int z = *p + ((dn * (wn - k) + 1024) >> 11); *p = (uint16_t)(z < 0 ? 0 : z > top ? top : z); }
    }
}

/* A row of 64s; first all the upright edges of the picture, then the lying ones */
static void soft_row(const RataAv2* v, int k, int pass) {
    const int top = (1 << v->bits) - 1;
    for (int pl = 0; pl < 3; pl++) {
        const int ss = pl > 0, W = v->mw >> ss, H = v->mh >> ss, st = v->txst[ss], rows = 16 >> ss;
        const Pl* p = &v->rec[v->cur].pl[pl];
        for (int y = k * rows; y < (k + 1) * rows && y < H; y++) for (int x = 0; x < W; x++) {
            if (pass ? !y : !x) continue;
            const uint8_t* m = v->tx[ss] + y * st + x;
            const int lg = pass ? *m >> 4 : *m & 15, at = (pass ? y : x) * 4;
            if (at & ((1 << lg) - 1)) continue;
            const int lo = pass ? m[-st] >> 4 : m[-1] & 15, all = (pass ? H : W) * 4;
            int size = 1 << (lg < lo ? lg : lo);
            if (at + (16 >> ss) >= all + 1 && size > 16 >> ss) size = 16 >> ss;
            int pos = size <= 4 ? 1 : size == 8 ? 3 : ss ? 4 : size == 16 ? 6 : 8, neg = pos;
            bool thin = pass && (y & (rows - 1)) == 0;
            if (!pass && (x & (rows - 1)) == 0) for (int i = 1; i < v->cols; i++) thin = thin || v->tc[i] * rows == x;
            if (thin) { const int z = ss ? 2 : 6; if (neg > z) neg = z; }
            soft(p->p + y * 4 * p->stride + x * 4, pass ? p->stride : 1, pass ? 1 : p->stride, neg, pos, v->thr, v->side, top);
        }
    }
}
static void soft_v(void* ctx, int k) { soft_row((const RataAv2*)ctx, k, 0); }
static void soft_h(void* ctx, int k) { soft_row((const RataAv2*)ctx, k, 1); }

/* ---------------------------------------------------------------- headers */


static void uvlc(Bw* b, uint32_t v) { const int n = lg2(v + 1); put(b, 0, n); put(b, v + 1, n + 1); }

static const struct { uint32_t size; uint16_t side; double show; } kLevel[13] = {
    { 147456, 640, 4423680 }, { 278784, 880, 8363520 }, { 665856, 1360, 19975680 }, { 1065024, 1720, 31950720 }, { 2359296, 2560, 70778880 }, { 2359296, 2560, 141557760 },
    { 8912896, 4975, 267386880 }, { 8912896, 4975, 534773760 }, { 8912896, 4975, 1069547520 }, { 8912896, 4975, 1069547520 },
    { 35651584, 9951, 1069547520 }, { 35651584, 9951, 2139095040 }, { 35651584, 9951, 4278190080.0 } };

int rata_av2_level(int w, int h, double fps) {
    for (int i = 0; i < 13; i++) if ((uint32_t)w * (uint32_t)h <= kLevel[i].size && w <= kLevel[i].side && h <= kLevel[i].side && (double)w * h * fps <= kLevel[i].show) return i;
    return 31;
}

static int level_of(const RataAv2* v) { return rata_av2_level(v->w, v->h, v->still ? 1.0 : v->o.fps_den ? (double)v->o.fps_num / v->o.fps_den : 30.0); }

static size_t obu(uint8_t* out, int type, Bw* b) {                        /* its length, its header and what b has, closed */
    put(b, 0, 1);                                  /* nothing after */
    put(b, 1, 1);
    pad(b);
    out[0] = (uint8_t)(b->n + 1);
    out[1] = (uint8_t)(type << 2);
    memcpy(out + 2, b->p, b->n);
    return b->n + 2;
}

size_t rata_av2_sequence(const RataAv2* v, uint8_t* out) {
    const RataAv1Format* f = &v->o.f;
    const bool one = v->still;
    uint8_t b_[64] = { 0 };
    Bw b = { b_, sizeof b_, 0, 0 };
    const int level = level_of(v);
    uvlc(&b, 0);
    put(&b, 0, 5);                                 /* main: 4:2:0, 8 or 10 bits */
    put(&b, one, 1);
    put(&b, (uint32_t)level, 5);
    if (level > 3 && !one) put(&b, 0, 1);
    uvlc(&b, 0);                                   /* 4:2:0 */
    uvlc(&b, f->bits > 8 ? 0 : 1);
    if (!one) { put(&b, 0, 3); put(&b, 0, 1); put(&b, 0, 2); put(&b, 0, 3); put(&b, 1, 1); }       /* not a still, one layer, shown in order */
    av1_put_size(&b, f->w, f->h);
    put(&b, 0, 1);                                 /* not cropped */
    if (!one) put(&b, 0, 2);
    put(&b, 0, 1); put(&b, 0, 1);                  /* squares of 64 */
    put(&b, 1, 1);                                 /* in whole frames the colour has its own cuts */
    if (!one) put(&b, 0, 1);
    put(&b, 0, 1);                                 /* only in halves */
    put(&b, 0, 1);                                 /* up to 8 to 1 */
    put(&b, 0, 2);                                 /* segments */
    put(&b, 0, 1); put(&b, 1, 1); put(&b, 0, 1);   /* guesses by tables, with softened edges, from further lines */
    put(&b, 1, 1); put(&b, 0, 2);                  /* colour from brightness, by the mean of four */
    put(&b, 0, 1); put(&b, 1, 1);                  /* with three numbers; mixed with the other side */
    if (one) { put(&b, 0, 1); put(&b, 1, 1); put(&b, 0, 1); put(&b, 0, 1); put(&b, 0, 1); }        /* nothing that copies from the same picture */
    else {
        put(&b, 0, 4);                             /* only plain movement */
        put(&b, 0, 1);
        put(&b, 0, 1);                             /* nothing from the movement of other frames */
        put(&b, 6, 4);                             /* 7 bits to count frames */
        put(&b, 0, 1);
        put(&b, 1, 1);                             /* the list of movements as it comes */
        put(&b, 1, 1);                             /* each frame says what it looks at */
        put(&b, 1, 1); put(&b, 1, 4);              /* two kept */
        put(&b, 0, 3);
        put(&b, 2, 2);                             /* up to four to choose from */
        put(&b, 0, 1);
        put(&b, 0, 1);
        put(&b, 0, 1);
        put(&b, 0, 2);
        put(&b, 0, 6);
        put(&b, 0, 2);
        put(&b, 0, 7);
        put(&b, 0, 2);                             /* never tools for drawn pictures */
    }
    put(&b, 1, 1);                                 /* blocks without transform */
    put(&b, 0, 1); if (1) put(&b, 0, 1);           /* second transforms */
    put(&b, 0, 1);                                 /* colour with every kind */
    if (!one) put(&b, 0, 1);
    put(&b, 0, 1);
    put(&b, 0, 1);                                 /* colours mixed */
    put(&b, 0, 1);                                 /* numbers that depend on the last */
    put(&b, 0, 1);                                 /* hidden bits */
    if (!one) put(&b, 3, 2);                       /* the tiles learn together */
    put(&b, 0, 1);
    put(&b, 1, 1);                                 /* one step for all */
    put(&b, 23, 5);
    put(&b, 0, 1);
    put(&b, 0, 1); put(&b, 0, 1); put(&b, 0, 1); put(&b, 0, 1); put(&b, 0, 1);     /* edges across tiles; no other filters */
    if (!one) put(&b, 1, 1);
    put(&b, 0, 2);
    put(&b, 0, 1);
    put(&b, 0, 1);
    const size_t n = obu(out, 1, &b);
    uint8_t c_[32] = { 0 };
    Bw c = { c_, sizeof c_, 0, 0 };
    put(&c, 0, 2);
    put(&c, 1, 1); put(&c, 1, 1); put(&c, 0, 1); put(&c, 0, 1);
    put(&c, 0, 2);
    put(&c, 0, 3);
    put(&c, (uint32_t)f->prim, 8);
    put(&c, (uint32_t)f->trc, 8);
    put(&c, (uint32_t)f->matrix, 8);
    put(&c, f->full, 1);
    uvlc(&c, 0);                                   /* colour beside the first pixel of each two, between the rows */
    uvlc(&c, 0);
    return n + obu(out + n, 24, &c);
}

static void tile_bits(const RataAv2* v, Bw* b) {
    const int sc = (v->mw + 15) >> 4, sr = (v->mh + 15) >> 4;
    const bool free_ = level_of(v) > 30;
    const int minc = free_ ? 0 : log2_up(64, sc), maxc = log2_up(1, sc < 64 ? sc : 64), maxr = log2_up(1, sr < 64 ? sr : 64);
    int least = free_ ? 0 : log2_up(2304, sc * sr);
    if (least < minc) least = minc;
    least -= log2_up(1, v->cols);
    put(b, 1, 1);
    for (int i = minc; i < v->lcols; i++) put(b, 1, 1);
    if (v->lcols < maxc) put(b, 0, 1);
    for (int i = least > 0 ? least : 0; i < v->lrows; i++) put(b, 1, 1);
    if (v->lrows < maxr) put(b, 0, 1);
    if (v->cols * v->rows > 1) put(b, 3, 2);
}

static void put_frame(const RataAv2* v, Bw* b) {
    const bool one = v->still;
    put(b, 1, 1);
    uvlc(b, 0);
    uvlc(b, 0);
    if (!v->key) put(b, 1, 1);
    if (!one) {
        put(b, 1, 1);                              /* shown at once */
        put(b, 0, 1);                              /* the same size */
        put(b, (uint32_t)(v->since_key & 127), 7);
    } else put(b, 0, 1);                           /* no tools for drawn pictures */
    if (!v->key) {
        put(b, 1, 1); put(b, 0, 1); put(b, 0, 3);  /* goes on with what the last one learned */
        put(b, 1, 2);                              /* kept in the first place */
        put(b, 1, 1); put(b, 1, 3); put(b, 0, 1);  /* looks at one: that */
    }
    put(b, 0, 1);                                  /* nothing copied from the same picture */
    if (!v->key) { put(b, 1, 1); put(b, 0, 1); put(b, 0, 2); }            /* quarters of a pixel, one filter: the normal one */
    put(b, 0, 1);                                  /* probabilities learn */
    tile_bits(v, b);
    put(b, (uint32_t)v->q, v->bits > 8 ? 9 : 8);
    put(b, 0, 1);
    put(b, 0, 1);
    put(b, 0, 1);
    const uint32_t on = v->thr && v->side;
    put(b, on, 1); put(b, on, 1);
    if (on) { put(b, 1, 1); put(b, 1, 1); put(b, 0, 4); }
    put(b, 1, 1);                                  /* each block cuts its transforms */
    if (!v->key) put(b, 0, 2);                     /* one reference for each */
    put(b, 0, 2);                                  /* all the kinds */
    if (v->cols * v->rows > 1) put(b, 0, 1);
    pad(b);
}

/* ---------------------------------------------------------------- frames */

/* Every frame has to be out before the next one comes, with time left for the rest of the work */
static void keep_pace(RataAv2* v, float s) {
    const int   least = v->o.speed < 20 ? 2 : v->o.speed < 45 ? 1 : 0;
    const float z = s * (float)v->o.fps_num / (float)(v->o.fps_den ? v->o.fps_den : 1);
    v->took += (z - v->took) * 0.3f;
    if (z > 1.5f && v->pace < 3) { v->pace = 3; v->took = 0.5f; }
    else if (v->took > 0.7f && v->pace < 3) { v->pace++; v->took = 0.5f; }
    else if (v->took < 0.3f && v->pace > least) { v->pace--; v->took = 0.45f; }
    if (v->pace < least) v->pace = least;
}

bool rata_av2_frame(RataAv2* v, const void* px, bool key, const uint8_t** out, size_t* n, bool* was_key) {
    LARGE_INTEGER t0, t1, fr;
    QueryPerformanceCounter(&t0);
    v->in = (const uint8_t*)px;
    v->key = v->still || key || !v->count || (v->keyint && v->since_key >= v->keyint);
    v->cur ^= 1;
    { uint16_t* l = v->low[0]; v->low[0] = v->low[1]; v->low[1] = l; }
    { const Pic s = v->src; v->src = v->old; v->old = s; }
    { Mv* m = v->was; v->was = v->now; v->now = m; }
    const int strips = (v->h + 63) >> 6;
    if (v->still) v->q = q_quality(v, v->o.quality); else choose_q(v);
    av1_pool_run(v->pool, load_rows, v, strips);
    v->step8 = step8_of(v->q);
    v->step = (float)v->step8 / 8.0f;
    v->lam = (v->key ? 0.10f : 0.28f) * v->step * v->step / 64.0f;
    v->sl = sqrtf(v->lam);
    v->sm = 0.02f * v->step;
    v->thr = ((v->step8 + 4) >> 3) >> 6;
    {
        int i = v->q - 24 * (v->bits - 8);
        i = i < 0 ? 0 : i > 295 ? 295 : i;
        i = kAv2_side[i] + (1 << (12 - v->bits));
        v->side = (i < 0 ? 0 : i) >> (13 - v->bits);
    }
    if (v->key) { cdf_start(&v->start, v->q); v->since_key = 0; memset(v->now, 0, (size_t)((v->mw + 15) >> 2) * (size_t)((v->mh + 15) >> 2) * sizeof(Mv)); }
    else av1_pool_run(v->pool, far_row, v, v->fh);
    const int tiles = v->cols * v->rows;
    av1_pool_run(v->pool, tile_run, v, tiles);
    int made = 0;
    for (int i = 0; i < tiles; i++) made += v->tile[i].made;
    if (!v->key && made * 50 < v->mw * v->mh) v->thr = 0;                /* softening again what did not change only blurs it */
    if (v->thr && v->side) { av1_pool_run(v->pool, soft_v, v, strips); av1_pool_run(v->pool, soft_h, v, strips); }
    if (!v->still) av1_pool_run(v->pool, border, v, 3);

    size_t all = 512;
    for (int i = 0; i < tiles; i++) { if (v->tile[i].ec.bad) return false; all += v->tile[i].size + 4u; }
    if (all > v->cap) {
        uint8_t* p = (uint8_t*)realloc(v->out, all * 2u);
        if (!p) return false;
        v->out = p;
        v->cap = all * 2u;
    }
    size_t at = 2;
    v->out[0] = 1;                                 /* a moment starts */
    v->out[1] = 2 << 2;
    if (v->key) at += rata_av2_sequence(v, v->out + at);
    uint8_t head[240] = { 0 };
    Bw b = { head, sizeof head, 0, 0 };
    put_frame(v, &b);
    size_t m = b.n, len = 1 + m + 4u * (size_t)(tiles - 1);
    for (int i = 0; i < tiles; i++) len += v->tile[i].size;
    const int ln = 1 + (len > 127) + (len > 16383) + (len > 2097151) + (len > 268435455);
    leb(v->out + at, len, ln);
    uint8_t* body = v->out + at + ln + 1;
    body[-1] = (uint8_t)((v->key ? 4 : 7) << 2);
    memcpy(body, head, m);
    for (int i = 0; i < tiles; i++) {
        const Tile* t = &v->tile[i];
        if (i < tiles - 1) { const uint32_t s = (uint32_t)(t->size - 1); memcpy(body + m, &s, 4); m += 4; }
        for (size_t k = 0; k < t->size; k++) body[m + k] = (uint8_t)t->ec.buf[k];
        m += t->size;
    }
    cdf_join(v);
    *out = v->out;
    *n = at + (size_t)ln + 1 + m;
    *was_key = v->key;
    learn_rate(v, *n);
    v->count++;
    v->since_key++;
    QueryPerformanceCounter(&t1);
    QueryPerformanceFrequency(&fr);
    if (!v->key) keep_pace(v, (float)((double)(t1.QuadPart - t0.QuadPart) / (double)fr.QuadPart));
    return true;
}

void rata_av2_set_kbps(RataAv2* v, uint32_t kbps) { scene_kbps(v, kbps); }

static void tiles_split(int sbs, int mis, int lg, int* at, int* n) {       /* the first ones get what is left over */
    const int full = mis >> 4, each = full >> lg, extra = each ? full - (each << lg) : sbs;
    int x = 0, k = 0;
    while (x < sbs && k < 1 << lg) { at[k] = x; x += each + (k < extra); k++; }
    at[k] = sbs;
    *n = k;
}

static bool tiles_make(RataAv2* v) {
    const int sc = (v->mw + 15) >> 4, sr = (v->mh + 15) >> 4, th = av1_pool_threads(v->pool), level = level_of(v);
    const int most = level < 2 ? 3 : level < 4 ? 4 : level < 6 ? 5 : level < 10 ? 6 : 7, mc = level < 4 ? 2 : level < 10 ? 3 : 4;      /* log2 of the tiles it allows */
    int lc = level > 30 ? 0 : log2_up(64, sc), lr = 0;
    const int least = level > 30 ? 0 : log2_up(2304, sc * sr);
    while (lc < mc && (sc >> (lc + 1)) >= 4 && (1 << lc) * (1 << lc) < th * 2) lc++;
    while (lc + lr < most && ((sr >> (lr + 1) >= 2 && (1 << (lc + lr)) < th + (th >> 1)) || lc + lr < least)) lr++;
    tiles_split(sc, v->mw, lc, v->tc, &v->cols);
    tiles_split(sr, v->mh, lr, v->tr, &v->rows);
    v->lcols = lc;
    v->lrows = lr;
    v->tile = (Tile*)calloc((size_t)(v->cols * v->rows), sizeof(Tile));
    if (!v->tile) return false;
    for (int i = 0; i < v->cols * v->rows; i++) {
        Tile* t = &v->tile[i];
        const int a = i % v->cols, b = i / v->cols;
        t->v = v;
        t->x0 = v->tc[a] * 16;
        t->y0 = v->tr[b] * 16;
        t->x1 = v->tc[a + 1] * 16 < v->mw ? v->tc[a + 1] * 16 : v->mw;
        t->y1 = v->tr[b + 1] * 16 < v->mh ? v->tr[b + 1] * 16 : v->mh;
    }
    return true;
}

RataAv2* rata_av2_open(const RataAv1VideoOpts* o, bool still) {
    const int w = o->f.w, h = o->f.h, least = still ? 1 : 16;
    if (w < least || h < least || w > 8192 || h > 8192 || !o->f.half || (o->f.bits != 8 && o->f.bits != 10)) return NULL;
    prepare();
    RataAv2* v = (RataAv2*)calloc(1, sizeof(RataAv2));
    if (!v) return NULL;
    v->o = *o;
    v->still = still;
    v->w = w;
    v->h = h;
    v->bits = o->f.bits;
    v->bw = (w + 7) >> 3;
    v->bh = (h + 7) >> 3;
    v->mw = v->bw * 2;
    v->mh = v->bh * 2;
    const int aw = (w + 63) >> 6, ah = (h + 63) >> 6;
    v->mbst = aw * 8 + 2;
    v->txst[0] = aw * 16;
    v->txst[1] = aw * 8;
    v->lw = (w + 3) >> 2;
    v->lh = (h + 3) >> 2;
    v->lst = ((w + 63) >> 6 << 4) + 32;
    v->fw = (w + 31) >> 5;
    v->fh = (h + 31) >> 5;
    const double fps = o->fps_den ? (double)o->fps_num / o->fps_den : 30.0;
    v->keyint = o->keyint_ms ? (int)lround(fps * o->keyint_ms / 1000.0) : (int)lround(fps * 4.0);
    if (v->keyint < 1) v->keyint = 1;
    scene_kbps(v, o->kbps);
    v->past_n = fps < 1.0 ? 1 : (int)ceil(fps);
    if (!still && o->rc == 0 && o->max_kbps) v->past = (float*)calloc((size_t)v->past_n, sizeof(float));
    const size_t n16 = (size_t)((v->mw + 15) >> 2) * (size_t)((v->mh + 15) >> 2);
    const size_t nl = (size_t)v->lst * (size_t)(((h + 63) >> 6 << 4) + 32);
    v->pool = av1_pool_open(o->threads);
    bool ok = v->pool != NULL;
    ok = pic_make(&v->src, w, h, 0) && ok;
    ok = pic_make(&v->old, w, h, 0) && ok;
    ok = (v->quiet = (uint8_t*)calloc(n16, 1)) && ok;
    ok = (v->tried = (uint8_t*)calloc(n16, 1)) && ok;
    ok = (v->low[0] = (uint16_t*)calloc(nl, 2)) && ok;
    ok = (v->low[1] = (uint16_t*)calloc(nl, 2)) && ok;
    ok = (v->far_ = (Mv*)calloc((size_t)(v->fw * v->fh), sizeof(Mv))) && ok;
    ok = (v->was = (Mv*)calloc(n16, sizeof(Mv))) && ok;
    ok = (v->now = (Mv*)calloc(n16, sizeof(Mv))) && ok;
    ok = pic_make(&v->rec[0], w, h, PAD) && ok;
    ok = pic_make(&v->rec[1], w, h, PAD) && ok;
    ok = (v->mb = (Mb*)calloc((size_t)v->mbst * (size_t)(ah * 8 + 1), sizeof(Mb))) && ok;
    ok = (v->tx[0] = (uint8_t*)calloc((size_t)(aw * 16) * (size_t)(ah * 16), 1)) && ok;
    ok = (v->tx[1] = (uint8_t*)calloc((size_t)(aw * 8) * (size_t)(ah * 8), 1)) && ok;
    ok = ok && tiles_make(v);
    if (!ok) { rata_av2_close(v); return NULL; }
    return v;
}

void rata_av2_close(RataAv2* v) {
    if (!v) return;
    av1_pool_close(v->pool);
    pic_free(&v->src);
    pic_free(&v->old);
    free(v->quiet);
    free(v->tried);
    free(v->low[0]);
    free(v->low[1]);
    free(v->far_);
    free(v->was);
    free(v->now);
    free(v->past);
    pic_free(&v->rec[0]);
    pic_free(&v->rec[1]);
    free(v->mb);
    free(v->tx[0]);
    free(v->tx[1]);
    if (v->tile) for (int i = 0; i < v->cols * v->rows; i++) free(v->tile[i].ec.buf);
    free(v->tile);
    free(v->out);
    free(v);
}

