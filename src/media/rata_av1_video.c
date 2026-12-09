/* AV1 in real time: one frame in, the same frame out, each guessed from the one before it by blocks that move.
   The picture goes in tiles, one for each core; nothing waits for frames to come. */

#include "media/rata_av1.h"
#include "media/rata_av1_core.h"

#include <windows.h>
#include <emmintrin.h>
#include <math.h>
#include <stdlib.h>


#include "media/rata_av1_scene.h"

typedef struct Mb { uint8_t lg, inter, skip, y, fresh; Mv mv; } Mb;      /* 8x8; lg: log2 of its block in 4x4s; fresh: the mv was written */
typedef struct Leaf { uint8_t inter, y; Mv mv; } Leaf;

typedef struct VTile {
    struct RataAv1Video* v;
    int      x0, y0, x1, y1;                       /* 4x4s */
    Cdf      cdf;
    Ec       ec;
    uint8_t  above[3][2][2048 + 32];               /* size and sign of the numbers above, by 4x4 of the plane, from the left of the tile */
    uint8_t  left[3][2][16];
    uint8_t  done[10][10];                         /* [y + 1][x + 1]: 8x8s of the 64 already made */
    int      sx, sy;
    int      made;                                 /* 4x4s that are not just moved */
    /* plan of the 64: a leaf for each 8x8, and which squares are cut, by size */
    Leaf     leaf[8][8];
    uint8_t  cut[5][8][8];
    size_t   size;
} VTile;

struct RataAv1Video {
    RataAv1VideoOpts o;
    int      w, h, bits, mw, mh, bw, bh;           /* 4x4s and 8x8s */
    Pool*    pool;
    Pic      src, old, rec[2];                     /* old: the source of the last frame */
    uint8_t* quiet;                                /* 16x16s that are as they were and were already looked at with these steps */
    uint8_t* tried;                                /* with which */
    int      cur;
    uint16_t* low[2];                              /* brightness at a quarter, this frame and the last */
    int      lw, lh, lst;
    Mv*      far_;                                 /* where each 32x32 comes from, in whole pixels, seen in the small picture */
    int      fw, fh;
    Mb*      mb;                                   /* with a row and a column before */
    int      mbst;
    Mv*      was;                                  /* mv of each 16x16 in the last frame, whole pixels */
    Mv*      now;
    int      cols, rows, lcols, lrows;
    VTile*   tile;
    Cdf      start;
    const uint8_t* in;
    bool     key;
    int      q, qdc, qac;
    float    lam, sl, round_i, round_p;
    int      lf;
    uint8_t* out;
    size_t   cap;
    /* rate */
    int64_t  count, since_key;
    int      keyint;
    double   target, err, cx[2], last_step;        /* bits for a frame; bits owed; bits times step, frames that move and whole ones */
    float*   past;                                 /* with a limit: bits of each frame of the last second */
    int      past_n;
    double   second;                               /* and their sum */
};

static double step_of(const RataAv1Video* v, int q) { return av1_ac_q(q, v->bits) / (v->bits > 8 ? 32.0 : 8.0); }

static int q_of(const RataAv1Video* v, double step) {
    int a = 1, b = 255;
    while (a < b) { const int m = (a + b) >> 1; if (step_of(v, m) < step) a = m + 1; else b = m; }
    return a;
}

static int q_quality(const RataAv1Video* v, int quality) {
    const int q = quality >= 100 ? 1 : quality < 1 ? 255 : (int)lround(255.0 * pow((100.0 - quality) / 99.0, 0.85));
    (void)v;
    return q < 1 ? 1 : q > 255 ? 255 : q;
}

typedef RataAv1Video Scene;
#define SM sl
#define Q_SHIFT 0
#define LEAST_STEP step_of(v, 12)
#define EDGE_W(v, p, i) (p)->w
#define EDGE_H(v, p, i) (p)->h
#include "media/rata_av1_scene.inc"

/* ---------------------------------------------------------------- guesses from the same picture */

static void edges(const VTile* t, const Pl* p, int pl, int x, int y, int lg, Edge* e) {      /* lg: log2 of the side in pixels */
    const RataAv1Video* v = t->v;
    const int ss = pl > 0, w = 1 << lg, st = p->stride, n = 2 * w, mid = 1 << (v->bits - 1);
    const uint16_t* s = p->p + y * st + x;
    const int mx = (v->mw * 4 >> ss) - 1 - x, my = (v->mh * 4 >> ss) - 1 - y;
    const bool ha = y > (t->y0 * 4 >> ss), hl = x > (t->x0 * 4 >> ss);
    e->a = e->b[0] + 16;
    e->l = e->b[1] + 16;
    e->ha = ha;
    e->hl = hl;
    if (ha) { const uint16_t* a = s - st; memcpy(e->a, a, (size_t)w * 2u); for (int i = mx + 1; i < w; i++) e->a[i] = a[mx]; for (int i = w; i < n; i++) e->a[i] = e->a[w - 1]; }
    else { const uint16_t c = (uint16_t)(hl ? s[-1] : mid - 1); for (int i = 0; i < n; i++) e->a[i] = c; }
    if (hl) { for (int i = 0; i < w; i++) e->l[i] = s[(i > my ? my : i) * st - 1]; for (int i = w; i < n; i++) e->l[i] = e->l[w - 1]; }
    else { const uint16_t c = (uint16_t)(ha ? s[-st] : mid + 1); for (int i = 0; i < n; i++) e->l[i] = c; }
    e->a[-1] = e->l[-1] = (uint16_t)(ha && hl ? s[-st - 1] : ha ? s[-st] : hl ? s[-1] : mid);
}

static const uint8_t kGuess[8] = { M_DC, M_V, M_H, M_SMOOTH, M_PAETH, M_D135, M_D113, M_D157 };       /* none looks to the right or below */
static const float   kGuessBits[8] = { 2, 3, 3, 3, 3, 5, 5, 5 };

/* The best guess looking at the source, not at what the decoder will have: it can be done before */
static float guess_best(const VTile* t, int x, int y, int lg, int* mode) {
    const RataAv1Video* v = t->v;
    const Pl* s = &v->src.pl[0];
    Edge     e;
    uint16_t p[4096];
    int16_t  r[4096];
    float    best = 1e30f;
    const int w = 1 << lg, n = lg > 4 ? 5 : v->o.speed < 20 ? 5 : 8;
    edges(t, s, 0, x, y, lg, &e);
    for (int i = 0; i < n; i++) {
        av1_guess(&e, kGuess[i], 0, lg, lg, v->bits, p);
        av1_kern.minus(s->p + y * s->stride + x, s->stride, p, 64, w, w, r);
        const float c = av1_kern.hard(r, lg, lg) + v->sl * kGuessBits[i];
        if (c < best) { best = c; *mode = kGuess[i]; }
    }
    return best;
}

/* ---------------------------------------------------------------- numbers of a difference */

typedef struct Coef { float c[1024]; int32_t lev[1024], dq[1024]; int eob, type; } Coef;

/* Numbers of the difference between the source and the guess; worthless ones go. Returns eob */
static int numbers(const RataAv1Video* v, int pl, int x, int y, int lg, const uint16_t* p, int type, bool inter, Coef* k) {
    const Pl* s = &v->src.pl[pl];
    const int w = 1 << lg, l5 = lg > 5 ? 5 : lg, n = 1 << (2 * l5), px = w * w, sh = (px > 256) + (px > 1024);
    int16_t r[4096];
    av1_kern.minus(s->p + y * s->stride + x, s->stride, p, 64, w, w, r);
    k->type = type;
    k->eob = 0;
    if (lg > 2) {                                  /* grain too fine for these steps: no need to look closer */
        int     most;
        int64_t sums;
        av1_kern.spread(r, w, w, &most, &sums);
        const float z = (float)v->qac * (float)v->qac;
        if ((float)most * 64.0f < z * 1.4f && (float)sums < z * 0.5f) return 0;
    }
    av1_kern.forward(r, lg, lg, type, k->c);
    const int some = av1_kern.quant(k->c, n, v->qdc, v->qac, sh, inter ? v->round_p : v->round_i, 1 << (v->bits + 7), k->lev, k->dq);
    if (!some) return 0;
    const Scan* sc = &av1_scan[l5 - 2][l5 - 2];
    int e = n;
    while (!k->lev[sc->pos[e - 1]]) e--;
    /* worth it? */
    if (some <= 12) {
        float gain = 0, bits = 5.0f + 1.0f * (float)lg2((uint32_t)e + 1) + 0.15f * (float)e / (float)some;
        for (int i = 0; i < e; i++) {
            const int l = abs(k->lev[sc->pos[i]]);
            if (!l) continue;
            const float a = fabsf(k->c[sc->pos[i]]), q = (float)(i ? v->qac : v->qdc), d = a - (float)l * q;
            gain += a * a - d * d;
            bits += l == 1 ? 2.5f : 3.5f + 2.0f * (float)lg2((uint32_t)l);
        }
        if (gain / 64.0f < v->lam * bits) return 0;
    }
    return k->eob = e;
}

/* What they cost, with what is lost: to compare */
static float price(const RataAv1Video* v, int lg, const Coef* k) {
    const int l5 = lg > 5 ? 5 : lg, n = 1 << (2 * l5);
    float d = 0, b = 0;
    if (!k->eob) { for (int i = 0; i < n; i++) d += k->c[i] * k->c[i]; return d / 64.0f; }
    const float q = (float)v->qac;
    for (int i = 1; i < n; i++) {
        const int   l = abs(k->lev[i]);
        const float e = fabsf(k->c[i]) - (float)l * q;
        d += e * e;
        b += l ? l > 2 ? 3.5f + 0.75f * (float)(l < 12 ? l : 12) : (float)l + 1.5f : 0.0f;
    }
    const int   l = abs(k->lev[0]);
    const float e = fabsf(k->c[0]) - (float)l * (float)v->qdc;
    d += e * e;
    b += l ? 2.0f + 2.0f * (float)lg2((uint32_t)l) : 0.0f;
    b += 2.0f + (float)lg2((uint32_t)k->eob) + 0.35f * (float)k->eob;
    return d / 64.0f + v->lam * b;
}

/* ---------------------------------------------------------------- plan of a 64 */

static void plan_fill(VTile* t, int bx, int by, int n, Leaf l) { for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) t->leaf[by + j][bx + i] = l; }

/* lg: log2 of the side in 4x4s; bx, by: 8x8s inside the 64 */
static float plan_still(VTile* t, int bx, int by, int lg) {
    const RataAv1Video* v = t->v;
    const int c = t->sx + bx * 2, r = t->sy + by * 2, n = 1 << lg >> 1;
    if (c >= v->mw || r >= v->mh) return 0;
    const bool in = c + (1 << lg >> 1) < v->mw && r + (1 << lg >> 1) < v->mh;
    float own = 1e30f;
    Leaf  l = { 0, M_DC, { 0, 0 } };
    if (in && lg < 4) {
        int m = 0;
        own = guess_best(t, c * 4, r * 4, lg + 2, &m) + v->sl * 4;
        l.y = (uint8_t)m;
    }
    if (lg > 1) {
        /* big blocks of flat pictures need no closer look */
        if (own < (float)(16 << (2 * lg)) * (float)v->qac * 0.004f) { t->cut[lg][by][bx] = 0; plan_fill(t, bx, by, n, l); return own; }
        float sum = v->sl * 2;
        for (int i = 0; i < 4; i++) sum += plan_still(t, bx + (i & 1) * (n >> 1), by + (i >> 1) * (n >> 1), lg - 1);
        if (sum < own) { t->cut[lg][by][bx] = 1; return sum; }
    }
    t->cut[lg][by][bx] = 0;
    plan_fill(t, bx, by, n, l);
    return own;
}

static void plan_move(VTile* t) {
    RataAv1Video* v = t->v;
    const float sl = v->sl;
    const int   st16 = (v->mw + 15) >> 2;
    Mv    m16[4][4], m8[8][8], m32[2][2];
    int   s16[4][4], j16[4][4], j32[2][2];
    const int still = (int)(256.0f * (0.35f + (float)v->qac * 0.006f)) ;       /* of a 16x16 that has not changed */
    memset(t->cut, 0, sizeof t->cut);
    for (int by = 0; by < 4; by++) for (int bx = 0; bx < 4; bx++) {
        const int c = t->sx + bx * 4, r = t->sy + by * 4;
        j16[by][bx] = s16[by][bx] = 0;
        m16[by][bx] = (Mv){ 0, 0 };
        if (c >= v->mw || r >= v->mh) continue;
        Me m;
        me_set(v, &m, c * 4, r * 4, 16, 16);
        Mv* g = &v->now[(r >> 2) * st16 + (c >> 2)];
        if (quiet_at(v, c, r, 4, 4)) { *g = (Mv){ 0, 0 }; for (int i = 0; i < 4; i++) m8[by * 2 + (i >> 1)][bx * 2 + (i & 1)] = *g; continue; }
        const int zero = me_sad(&m, 0, 0);
        Mv  b = { 0, 0 };
        int best = zero + (int)sl;
        if (zero > still) {
            Mv from[8];
            int n = 0;
            const Mv left = c > t->x0 ? g[-1] : (Mv){ 0, 0 }, up = r > t->y0 ? g[-st16] : left;
            from[n++] = (Mv){ 0, 0 };
            from[n++] = v->far_[(r >> 3) * v->fw + (c >> 3)];
            from[n++] = left;
            from[n++] = up;
            if (r > t->y0 && c + 4 < t->x1) from[n++] = g[1 - st16];
            from[n++] = v->was[(r >> 2) * st16 + (c >> 2)];
            best = me_walk(v, &m, from, n, left, v->o.speed < 20 ? 6 : 12, &b);
        }
        *g = m16[by][bx] = b;
        j16[by][bx] = best;
        s16[by][bx] = best;
        for (int i = 0; i < 4; i++) m8[by * 2 + (i >> 1)][bx * 2 + (i & 1)] = b;
        if (best > still * 4) {                    /* four of 8 instead? */
            int sum = (int)(sl * 4);
            Mv  s[4];
            for (int i = 0; i < 4; i++) {
                Me q;
                const Mv from[2] = { b, i ? s[i - 1] : b };
                me_set(v, &q, c * 4 + (i & 1) * 8, r * 4 + (i >> 1) * 8, 8, 8);
                sum += me_walk(v, &q, from, 1 + (i > 0), b, 3, &s[i]) + (int)(sl * 3);
            }
            if (sum < best) {
                t->cut[2][by * 2][bx * 2] = 1;
                j16[by][bx] = sum;
                for (int i = 0; i < 4; i++) m8[by * 2 + (i >> 1)][bx * 2 + (i & 1)] = s[i];
            }
        }
    }
    for (int by = 0; by < 2; by++) for (int bx = 0; bx < 2; bx++) {
        const int c = t->sx + bx * 8, r = t->sy + by * 8;
        m32[by][bx] = (Mv){ 0, 0 };
        j32[by][bx] = 0;
        if (c >= v->mw || r >= v->mh) continue;
        const bool in = c + 4 < v->mw && r + 4 < v->mh;
        int sum = (int)(sl * 4), best = 1 << 30;
        for (int i = 0; i < 4; i++) sum += j16[by * 2 + (i >> 1)][bx * 2 + (i & 1)] + (int)(sl * 3);
        if (in && quiet_at(v, c, r, 8, 8)) best = 0;
        else if (in) {
            Me m;
            me_set(v, &m, c * 4, r * 4, 32, 32);
            for (int i = 0; i < 4; i++) {
                const Mv a = me_clip(&m, m16[by * 2 + (i >> 1)][bx * 2 + (i & 1)]);
                bool again = false;
                for (int j = 0; j < i; j++) { const Mv b = m16[by * 2 + (j >> 1)][bx * 2 + (j & 1)]; again = again || (b.x == a.x && b.y == a.y); }
                if (again) continue;
                const int d = me_sad(&m, a.x, a.y) + (int)(sl * 3);
                if (d < best) { best = d; m32[by][bx] = a; }
            }
        }
        if (best <= sum) j32[by][bx] = best;
        else { t->cut[3][by * 4][bx * 4] = 1; j32[by][bx] = sum; }
    }
    const bool in = t->sx + 8 < v->mw && t->sy + 8 < v->mh;
    int sum = (int)(sl * 4), best = 1 << 30;
    Mv  m64 = { 0, 0 };
    for (int i = 0; i < 4; i++) sum += j32[i >> 1][i & 1] + (int)(sl * 3);
    if (in && quiet_at(v, t->sx, t->sy, 16, 16)) best = 0;
    else if (in) {
        Me m;
        me_set(v, &m, t->sx * 4, t->sy * 4, 64, 64);
        for (int i = 0; i < 4; i++) {
            const Mv a = me_clip(&m, m32[i >> 1][i & 1]);
            bool again = false;
            for (int j = 0; j < i; j++) again = again || (m32[j >> 1][j & 1].x == a.x && m32[j >> 1][j & 1].y == a.y);
            if (again) continue;
            const int d = me_sad(&m, a.x, a.y) + (int)(sl * 3);
            if (d < best) { best = d; m64 = a; }
        }
    }
    t->cut[4][0][0] = best > sum;
    /* what each ends up as */
    for (int by = 0; by < 8; by++) for (int bx = 0; bx < 8; bx++) {
        const Mv a = !t->cut[4][0][0] ? m64 : !t->cut[3][by & ~3][bx & ~3] ? m32[by >> 2][bx >> 2] : !t->cut[2][by & ~1][bx & ~1] ? m16[by >> 1][bx >> 1] : m8[by][bx];
        t->leaf[by][bx] = (Leaf){ 1, 0, { (int16_t)(a.y * 8), (int16_t)(a.x * 8) } };
    }
}

/* ---------------------------------------------------------------- movements of the neighbours, as the decoder lists them */

typedef struct Stack { Mv mv[9]; int w[9], n, near_n, fresh, newctx, refctx; } Stack;

static void stack_add(Stack* s, const Mb* m, int weight, int* match, bool count) {
    if (!m->inter) return;
    int i = 0;
    while (i < s->n && (s->mv[i].x != m->mv.x || s->mv[i].y != m->mv.y)) i++;
    if (i < s->n) s->w[i] += weight;
    else if (s->n < 8) { s->mv[s->n] = m->mv; s->w[s->n++] = weight; }
    if (count && m->fresh) s->fresh++;
    ++*match;
}

static void stack_row(const VTile* t, Stack* s, int c, int r, int n4, int off, int most, int* match, bool count, int* seen) {
    const RataAv1Video* v = t->v;
    const Mb* m = v->mb + ((r + off) >> 1) * v->mbst;
    int end = v->mw - c < n4 ? v->mw - c : n4;
    const int from = off < -1;
    for (int i = 0; i < end;) {
        const Mb* k = m + ((c + from + i) >> 1);
        const int n = 1 << k->lg;
        int len = n4 < n ? n4 : n, weight = 2;
        if (n4 >= 16) { if (len < 4) len = 4; }
        else if (off < -1 && len < 2) len = 2;
        if (n4 <= n) {
            int inc = -most + off + 1;
            if (inc > n) inc = n;
            if (inc > weight) weight = inc;
            *seen = inc - off - 1;
        }
        stack_add(s, k, len * weight, match, count);
        i += len;
    }
}

static void stack_col(const VTile* t, Stack* s, int c, int r, int n4, int off, int most, int* match, bool count, int* seen) {
    const RataAv1Video* v = t->v;
    const Mb* m = v->mb + ((c + off) >> 1);
    int end = v->mh - r < n4 ? v->mh - r : n4;
    const int from = off < -1;
    for (int i = 0; i < end;) {
        const Mb* k = m + ((r + from + i) >> 1) * v->mbst;
        const int n = 1 << k->lg;
        int len = n4 < n ? n4 : n, weight = 2;
        if (n4 >= 16) { if (len < 4) len = 4; }
        else if (off < -1 && len < 2) len = 2;
        if (n4 <= n) {
            int inc = -most + off + 1;
            if (inc > n) inc = n;
            if (inc > weight) weight = inc;
            *seen = inc - off - 1;
        }
        stack_add(s, k, len * weight, match, count);
        i += len;
    }
}

static void stack_sort(Stack* s, int a, int b) {
    while (b > a) {
        int last = a;
        for (int i = a + 1; i < b; i++) if (s->w[i - 1] < s->w[i]) {
            const Mv m = s->mv[i]; s->mv[i] = s->mv[i - 1]; s->mv[i - 1] = m;
            const int w = s->w[i]; s->w[i] = s->w[i - 1]; s->w[i - 1] = w;
            last = i;
        }
        b = last;
    }
}

/* With less than two, every neighbour counts: big blocks go past the small ones */
static void stack_more(const VTile* t, Stack* s, int c, int r, int n4) {
    const RataAv1Video* v = t->v;
    if (n4 > v->mw - c) n4 = v->mw - c;
    if (n4 > v->mh - r) n4 = v->mh - r;
    for (int side = 0; side < 2; side++) {
        if (side ? c <= t->x0 : r <= t->y0) continue;
        for (int i = 0; i < n4 && s->n < 2;) {
            const Mb* k = side ? v->mb + ((r + i) >> 1) * v->mbst + ((c - 1) >> 1) : v->mb + ((r - 1) >> 1) * v->mbst + ((c + i) >> 1);
            if (k->inter && !(s->n && s->mv[0].x == k->mv.x && s->mv[0].y == k->mv.y)) { s->mv[s->n] = k->mv; s->w[s->n++] = 2; }
            i += 1 << k->lg;
        }
    }
}

static void stack_make(const VTile* t, Stack* s, int c, int r, int lg) {
    const RataAv1Video* v = t->v;
    const int n4 = 1 << lg;
    int up = 0, lf = 0, sr = 0, sc = 0;
    memset(s, 0, sizeof *s);
    int mr = r > t->y0 ? -6 : 0, mc = c > t->x0 ? -6 : 0;
    if (mr < t->y0 - r) mr = t->y0 - r;
    if (mc < t->x0 - c) mc = t->x0 - c;
    if (mr <= -1) stack_row(t, s, c, r, n4, -1, mr, &up, true, &sr);
    if (mc <= -1) stack_col(t, s, c, r, n4, -1, mc, &lf, true, &sc);
    if (r > t->y0 && c + n4 < t->x1 && t->done[(r - t->sy) >> 1][((c - t->sx + n4) >> 1) + 1])
        stack_add(s, v->mb + ((r - 1) >> 1) * v->mbst + ((c + n4) >> 1), 4, &up, true);
    const int close = (up > 0) + (lf > 0);
    s->near_n = s->n;
    const int fresh = s->fresh;
    for (int i = 0; i < s->n; i++) s->w[i] += 640;
    if (r > t->y0 && c > t->x0) stack_add(s, v->mb + ((r - 1) >> 1) * v->mbst + ((c - 1) >> 1), 4, &up, false);
    for (int k = 2; k <= 3; k++) {
        const int off = -2 * k + 1;
        if (-off <= -mr && -off > sr) stack_row(t, s, c, r, n4, off, mr, &up, false, &sr);
        if (-off <= -mc && -off > sc) stack_col(t, s, c, r, n4, off, mc, &lf, false, &sc);
    }
    const int all = (up > 0) + (lf > 0);
    stack_sort(s, 0, s->near_n);
    stack_sort(s, s->near_n, s->n);
    if (s->n < 2) stack_more(t, s, c, r, n4);
    const int w = n4 * 4, x = c * 4, y = r * 4;
    const int lx = (-x - w - 16) * 8, hx = (v->mw * 4 - x + 16) * 8, ly = (-y - w - 16) * 8, hy = (v->mh * 4 - y + 16) * 8;
    for (int i = 0; i < s->n; i++) {
        Mv* m = &s->mv[i];
        m->x = (int16_t)(m->x < lx ? lx : m->x > hx ? hx : m->x);
        m->y = (int16_t)(m->y < ly ? ly : m->y > hy ? hy : m->y);
    }
    if (close == 0)      { s->newctx = all >= 1; s->refctx = all; }
    else if (close == 1) { s->newctx = fresh > 0 ? 2 : 3; s->refctx = all == 1 ? 3 : 4; }
    else                 { s->newctx = fresh >= 1 ? 4 : 5; s->refctx = 5; }
}

static int drl_ctx(const Stack* s, int i) { return s->w[i] >= 640 ? (s->w[i + 1] >= 640 ? 0 : 1) : s->w[i + 1] < 640 ? 2 : 0; }

static void put_mv1(Ec* e, MvCdf* m, int d) {
    SYM(e, m->sign, d < 0, 2);
    const int z = abs(d) - 1;                      /* z: bits above, 2 of fraction, 1 not sent */
    const int cls = z < 16 ? 0 : lg2((uint32_t)z) - 3;
    SYM(e, m->cls, cls, 11);
    const int rest = z - (cls ? 2 << (cls + 2) : 0), whole = rest >> 3, fr = rest >> 1 & 3;
    if (!cls) { SYM(e, m->class0, whole, 2); SYM(e, m->class0_fr[whole], fr, 4); }
    else { for (int i = 0; i < cls; i++) SYM(e, m->bits[i], whole >> i & 1, 2); SYM(e, m->fr, fr, 4); }
}

/* ---------------------------------------------------------------- a block */

static void near_ctx(const VTile* t, int pl, int x4, int y4, int n, int* zero, int* sign) {        /* x4: from the tile; y4: in the 64 */
    const RataAv1Video* v = t->v;
    const int ss = pl > 0, mx = (v->mw - t->x0) >> ss, my = (v->mh - t->sy) >> ss;
    const int w = x4 + n > mx ? mx - x4 : n, h = y4 + n > my ? my - y4 : n;
    const uint8_t *al = t->above[pl][0] + x4, *ad = t->above[pl][1] + x4, *ll = t->left[pl][0] + y4, *ld = t->left[pl][1] + y4;
    int s = 0, a = 0, l = 0;
    for (int i = 0; i < w; i++) { s += ad[i] == 2 ? 1 : ad[i] == 1 ? -1 : 0; a |= al[i] | ad[i]; }
    for (int i = 0; i < h; i++) { s += ld[i] == 2 ? 1 : ld[i] == 1 ? -1 : 0; l |= ll[i] | ld[i]; }
    *sign = s < 0 ? 1 : s > 0 ? 2 : 0;
    *zero = pl ? 7 + (a != 0) + (l != 0) : 0;
}

static void keep_ctx(VTile* t, int pl, int x4, int y4, int n, int level, int dc) {
    memset(t->above[pl][0] + x4, level, (size_t)n);
    memset(t->above[pl][1] + x4, dc, (size_t)n);
    memset(t->left[pl][0] + y4, level, (size_t)n);
    memset(t->left[pl][1] + y4, dc, (size_t)n);
}

static void rebuild(const RataAv1Video* v, int pl, int x, int y, int lg, const uint16_t* p, const Coef* k) {
    const Pl* d = &v->rec[v->cur].pl[pl];
    uint16_t* o = d->p + y * d->stride + x;
    const int w = 1 << lg;
    for (int j = 0; j < w; j++) memcpy(o + j * d->stride, p + j * 64, (size_t)w * 2u);
    if (!k->eob) return;
    const int l5 = lg > 5 ? 5 : lg;
    int rows = 1 << l5;
    while (rows > 8) {                             /* only eight by eight: the transform works that way */
        int any = 0;
        for (int i = (rows - 8) << l5; i < rows << l5; i++) any |= k->dq[i];
        if (any) break;
        rows -= 8;
    }
    av1_kern.inverse(k->dq, lg, lg, k->type, v->bits, o, d->stride, rows);
}

static const uint8_t kTxOf[14] = { T_DCT, T_ADST_DCT, T_DCT_ADST, T_DCT, T_ADST, T_ADST_DCT, T_DCT_ADST, T_DCT_ADST, T_ADST_DCT, T_ADST, T_ADST_DCT, T_DCT_ADST, T_ADST, T_DCT };
static const uint8_t kModeCtx[13] = { 0, 1, 2, 3, 4, 4, 4, 4, 3, 0, 1, 2, 0 };

/* Between pixels, around a whole one; keeps the guess in p */
static int me_fine(const RataAv1Video* v, const Me* m, Mv* a, Mv want, uint16_t* p) {
    const Pl* s = &v->src.pl[0];
    uint16_t q[4096];
    const int ix = a->x >> 3, iy = a->y >> 3;
    const uint16_t* src = s->p + m->y * s->stride + m->x;
    shift_luma(v, m->x, m->y, m->w, m->h, a->x, a->y, p);
    const int c = me_sad(m, ix, iy);
    int best = c + (int)(v->sl * (float)mv_bits((a->x - want.x) / 2, (a->y - want.y) / 2));
    /* a parabola through the neighbours says about where */
    const int l = me_sad(m, ix - 1, iy), r = me_sad(m, ix + 1, iy), u = me_sad(m, ix, iy - 1), d = me_sad(m, ix, iy + 1);
    const int dx = l + r - 2 * c > 0 ? (int)lrintf(2.0f * (float)(l - r) / (float)(l + r - 2 * c)) : 0;
    const int dy = u + d - 2 * c > 0 ? (int)lrintf(2.0f * (float)(u - d) / (float)(u + d - 2 * c)) : 0;
    Mv b = *a;
#define TRY(X, Y) do { \
        const int X_ = (X), Y_ = (Y); \
        if (X_ >> 3 >= m->lx && (X_ >> 3) + 1 <= m->hx && Y_ >> 3 >= m->ly && (Y_ >> 3) + 1 <= m->hy) { \
            shift_luma(v, m->x, m->y, m->w, m->h, X_, Y_, q); \
            const int e = av1_kern.sad(src, s->stride, q, 64, m->w, m->h) + (int)(v->sl * (float)mv_bits((X_ - want.x) / 2, (Y_ - want.y) / 2)); \
            if (e < best) { best = e; b = (Mv){ (int16_t)Y_, (int16_t)X_ }; for (int j = 0; j < m->h; j++) memcpy(p + j * 64, q + j * 64, (size_t)m->w * 2u); } \
        } } while (0)
    if (dx || dy) TRY(a->x + 2 * (dx > 2 ? 2 : dx < -2 ? -2 : dx), a->y + 2 * (dy > 2 ? 2 : dy < -2 ? -2 : dy));
    if (v->o.speed >= 10) {
        const Mv h = b;
        static const int8_t k[4][2] = { { 2, 0 }, { -2, 0 }, { 0, 2 }, { 0, -2 } };
        for (int i = 0; i < 4; i++) TRY(h.x + k[i][0], h.y + k[i][1]);
    }
#undef TRY
    *a = b;
    return best;
}

static void block(VTile* t, int c, int r, int lg) {
    RataAv1Video* v = t->v;
    Ec*   e = &t->ec;
    Cdf*  f = &t->cdf;
    Mb*   mb = v->mb + (r >> 1) * v->mbst + (c >> 1);
    const int x = c * 4, y = r * 4, l2 = lg + 2, w = 1 << l2, n8 = 1 << lg >> 1, cx = x >> 1, cy = y >> 1, cl = l2 - 1, cw = w >> 1;
    const bool up = r > t->y0, lf = c > t->x0;
    Leaf  l = t->leaf[(r - t->sy) >> 1][(c - t->sx) >> 1];
    uint16_t p[3][4096];
    Coef  k[3];
    Stack s;
    Edge  ed;
    Mb    b;
    memset(&b, 0, sizeof b);
    b.lg = (uint8_t)lg;
    int  mode = 0, idx = 0;                        /* 0 new, 1 zero, 2 nearest, 3 near; which of the list */
    int  uv = M_DC, au = 0, av = 0;
    const Pl* sy = &v->src.pl[0];
    const uint16_t* src = sy->p + y * sy->stride + x;

    const bool quiet = l.inter && quiet_at(v, c, r, 1 << lg, 1 << lg);
    if (quiet) {                                   /* as it was */
        stack_make(t, &s, c, r, lg);
        mode = s.n && !s.mv[0].x && !s.mv[0].y ? 2 : 1;
        l.mv = (Mv){ 0, 0 };
    } else if (l.inter) {
        Me m;
        me_set(v, &m, x, y, w, w);
        stack_make(t, &s, c, r, lg);
        const Mv first = s.mv[0];
        const int calm = (int)((float)(w * w) * (0.35f + (float)v->qac * 0.006f));
        int  best;
        Mv   mv = l.mv;
        const int plain = me_sad(&m, mv.x >> 3, mv.y >> 3);
        if (plain > calm) best = me_fine(v, &m, &mv, first, p[0]);
        else { shift_luma(v, x, y, w, w, mv.x, mv.y, p[0]); best = plain + (int)(v->sl * (float)mv_bits((mv.x - first.x) / 2, (mv.y - first.y) / 2)); }
        best += (int)(v->sl * 3);
        /* the ones that cost nothing to say */
        for (int i = 0; i < (s.n > 3 ? 3 : s.n) + 1; i++) {
            const Mv a = i < s.n && i < 3 ? s.mv[i] : (Mv){ 0, 0 };
            const bool zero = !(i < s.n && i < 3);
            const int  bits = zero ? 4 : i == 0 ? 1 : 2 + i, extra = (int)(v->sl * (float)bits);
            if (zero && s.n && !s.mv[0].x && !s.mv[0].y) continue;
            if (a.x == mv.x && a.y == mv.y) {
                const int was = best - (int)(v->sl * (float)(3 + mv_bits((mv.x - first.x) / 2, (mv.y - first.y) / 2)));
                if (mode == 0 && was + extra < best) { best = was + extra; mode = zero ? 1 : i ? 3 : 2; idx = i; }
                continue;
            }
            uint16_t q[4096];
            shift_luma(v, x, y, w, w, a.x, a.y, q);
            const int d = av1_kern.sad(src, sy->stride, q, 64, w, w) + extra;
            if (d < best) { best = d; mv = a; mode = zero ? 1 : i ? 3 : 2; idx = i; for (int j = 0; j < w; j++) memcpy(p[0] + j * 64, q + j * 64, (size_t)w * 2u); }
        }
        l.mv = mv;
        /* would a guess from the same picture do better? */
        if (lg < 4 && best > calm * 3) {
            int16_t d[4096];
            int     im = 0;
            av1_kern.minus(src, sy->stride, p[0], 64, w, w, d);
            const float a = av1_kern.hard(d, l2, l2) + v->sl * 6, g = guess_best(t, x, y, l2, &im) + v->sl * 8;
            if (g < a) { l.inter = 0; l.y = (uint8_t)im; }
        }
    }
    if (quiet) {
        b.inter = 1;
        for (int i = 0; i < 3; i++) {
            const Pl *a = &v->rec[v->cur ^ 1].pl[i], *d = &v->rec[v->cur].pl[i];
            const int n = i ? cw : w, o = (i ? cy : y) * a->stride + (i ? cx : x);
            for (int j = 0; j < n; j++) memcpy(d->p + o + j * d->stride, a->p + o + j * a->stride, (size_t)n * 2u);
            k[i].eob = 0;
        }
    } else if (l.inter) {
        b.inter = 1;
        b.mv = l.mv;
        b.fresh = mode == 0;
        for (int i = 1; i < 3; i++) {
            const Pl* q = &v->rec[v->cur ^ 1].pl[i];
            av1_kern.move(q->p + (cy + (l.mv.y >> 4)) * q->stride + cx + (l.mv.x >> 4), q->stride, l.mv.x & 15, l.mv.y & 15, cw, cw, v->bits, p[i], 64);
        }
        numbers(v, 0, x, y, l2, p[0], T_DCT, true, &k[0]);
        if (l2 < 6 && k[0].eob > 3) {              /* drawn things, with no transform */
            Coef o;
            if (numbers(v, 0, x, y, l2, p[0], T_ID, true, &o) && price(v, l2, &o) < price(v, l2, &k[0])) k[0] = o;
        }
        rebuild(v, 0, x, y, l2, p[0], &k[0]);
        for (int i = 1; i < 3; i++) { numbers(v, i, cx, cy, cl, p[i], k[0].eob ? k[0].type : T_DCT, true, &k[i]); rebuild(v, i, cx, cy, cl, p[i], &k[i]); }
    } else {
        edges(t, &v->rec[v->cur].pl[0], 0, x, y, l2, &ed);
        av1_guess(&ed, l.y, 0, l2, l2, v->bits, p[0]);
        numbers(v, 0, x, y, l2, p[0], l2 < 5 ? kTxOf[l.y] : T_DCT, false, &k[0]);
        if (l2 < 5 && k[0].eob > 3) {
            Coef o;
            if (numbers(v, 0, x, y, l2, p[0], T_ID, false, &o) && price(v, l2, &o) < price(v, l2, &k[0])) k[0] = o;
        }
        rebuild(v, 0, x, y, l2, p[0], &k[0]);
        b.y = l.y;
        /* colour: even, like the brightness, or with its shape */
        Edge    eu[2];
        int16_t sh[1024], d[4096];
        float   best = 1e30f;
        const Pl* rl = &v->rec[v->cur].pl[0];
        int   sum = 0, num[2] = { 0, 0 };
        for (int j = 0; j < cw; j++) for (int i = 0; i < cw; i++) {
            const uint16_t* q = rl->p + (y + j * 2) * rl->stride + x + i * 2;
            const int g = (q[0] + q[1] + q[rl->stride] + q[rl->stride + 1]) * 2;
            sh[j * cw + i] = (int16_t)g;
            sum += g;
        }
        sum = (sum + (cw * cw >> 1)) >> (2 * cl);
        float ll = 0, lr[2] = { 0, 0 };
        for (int i = 0; i < cw * cw; i++) { sh[i] = (int16_t)(sh[i] - sum); ll += (float)sh[i] * (float)sh[i]; }
        for (int i = 0; i < 2; i++) {
            const Pl* q = &v->src.pl[1 + i];
            edges(t, &v->rec[v->cur].pl[1 + i], 1 + i, cx, cy, cl, &eu[i]);
            av1_guess(&eu[i], M_DC, 0, cl, cl, v->bits, p[1 + i]);
            const int dc = p[1 + i][0];
            for (int j = 0; j < cw; j++) for (int h = 0; h < cw; h++) lr[i] += (float)sh[j * cw + h] * (float)(q->p[(cy + j) * q->stride + cx + h] - dc);
            if (ll > 0) num[i] = (int)lrintf(64.0f * lr[i] / ll);
            num[i] = num[i] < -16 ? -16 : num[i] > 16 ? 16 : num[i];
        }
        uint16_t g[2][4096];
        for (int m = 0; m < 3; m++) {
            const int md = m == 0 ? M_DC : m == 1 ? l.y : M_CFL;
            if ((m == 1 && l.y == M_DC) || (m == 2 && ((!num[0] && !num[1]) || lg > 3))) continue;
            float cost_ = v->sl * (m == 2 ? 8.0f : 2.0f);
            for (int i = 0; i < 2; i++) {
                const Pl* q = &v->src.pl[1 + i];
                av1_guess(&eu[i], md, 0, cl, cl, v->bits, g[i]);
                if (m == 2) {
                    const int top = (1 << v->bits) - 1;
                    for (int j = 0; j < cw; j++) for (int h = 0; h < cw; h++) {
                        const int a = num[i] * sh[j * cw + h], z = g[i][j * 64 + h] + (a < 0 ? -((-a + 32) >> 6) : (a + 32) >> 6);
                        g[i][j * 64 + h] = (uint16_t)(z < 0 ? 0 : z > top ? top : z);
                    }
                }
                av1_kern.minus(q->p + cy * q->stride + cx, q->stride, g[i], 64, cw, cw, d);
                cost_ += av1_kern.hard(d, cl, cl);
            }
            if (cost_ < best) { best = cost_; uv = md; for (int i = 0; i < 2; i++) for (int j = 0; j < cw; j++) memcpy(p[1 + i] + j * 64, g[i] + j * 64, (size_t)cw * 2u); }
        }
        if (uv == M_CFL) { au = num[0]; av = num[1]; }
        for (int i = 1; i < 3; i++) { numbers(v, i, cx, cy, cl, p[i], cl < 5 ? kTxOf[uv] : T_DCT, false, &k[i]); rebuild(v, i, cx, cy, cl, p[i], &k[i]); }
    }
    b.skip = !k[0].eob && !k[1].eob && !k[2].eob;
    if (!quiet) {
        const int w16 = (v->mw + 3) >> 2;
        for (int j = r >> 2; j < (r + n8 * 2 + 3) >> 2 && j * 4 < v->mh; j++) for (int i = c >> 2; i < (c + n8 * 2 + 3) >> 2 && i < w16; i++) v->tried[j * w16 + i] = (uint8_t)v->q;
        if (!b.skip || !b.inter) t->made += 1 << (2 * lg);
    }

    /* ---- and written */
    SYM(e, f->skip[(up && mb[-v->mbst].skip) + (lf && mb[-1].skip)], b.skip, 2);
    if (!v->key) {
        const int ai = up && !mb[-v->mbst].inter, li = lf && !mb[-1].inter;
        SYM(e, f->intra_inter[up && lf ? (ai && li ? 3 : ai || li) : up || lf ? 2 * (ai || li) : 0], b.inter, 2);
    }
    if (b.inter) {
        /* always the last frame: what the neighbours use only changes the contexts */
        const int refs = (up && mb[-v->mbst].inter) + (lf && mb[-1].inter), rc = refs ? 2 : 1;
        SYM(e, f->single_ref[rc * 6 + 0], 0, 2);
        SYM(e, f->single_ref[rc * 6 + 2], 0, 2);
        SYM(e, f->single_ref[rc * 6 + 3], 0, 2);
        int at = 0;
        if (mode == 0 && s.n > 1) {                /* from which of the list */
            int less = 1 << 30;
            for (int i = 0; i < (s.n > 3 ? 3 : s.n); i++) { const int z = mv_bits((l.mv.x - s.mv[i].x) / 2, (l.mv.y - s.mv[i].y) / 2) + i; if (z < less) { less = z; at = i; } }
        }
        if (mode == 0 && l.mv.x == s.mv[at].x && l.mv.y == s.mv[at].y) { mode = at ? 3 : 2; idx = at; b.fresh = 0; }        /* nothing new after all */
        if (mode == 2) idx = 0;
        SYM(e, f->newmv[s.newctx], mode != 0, 2);
        if (mode) {
            SYM(e, f->zeromv[0], mode != 1, 2);
            if (mode != 1) SYM(e, f->refmv[s.refctx], mode == 3, 2);
        }
        if (mode == 0) { for (int i = 0; i < 2 && s.n > i + 1; i++) { SYM(e, f->drl[drl_ctx(&s, i)], at > i, 2); if (at <= i) break; } }
        else if (mode == 3) { for (int i = 1; i < 3 && s.n > i + 1; i++) { SYM(e, f->drl[drl_ctx(&s, i)], idx > i, 2); if (idx <= i) break; } }
        if (mode == 0) {
            const int dy = l.mv.y - s.mv[at].y, dx = l.mv.x - s.mv[at].x;
            SYM(e, f->mv_joint[0], (dy != 0) * 2 + (dx != 0), 4);
            if (dy) put_mv1(e, &f->mv[0], dy);
            if (dx) put_mv1(e, &f->mv[1], dx);
        }
    } else {
        if (v->key) SYM(e, f->kf_y[(up ? kModeCtx[mb[-v->mbst].y] : 0) * 5 + (lf ? kModeCtx[mb[-1].y] : 0)], b.y, 13);
        else        SYM(e, f->y_mode[lg > 3 ? 3 : lg], b.y, 13);
        if (b.y >= M_V && b.y <= M_D67) SYM(e, f->angle[b.y - 1], 3, 7);
        const bool cfl = lg <= 3;
        SYM(e, f->uv_mode[cfl * 13 + b.y], uv, cfl ? 14 : 13);
        if (uv == M_CFL) {
            const int gu = au > 0 ? 2 : au < 0, gv = av > 0 ? 2 : av < 0;
            SYM(e, f->cfl_sign[0], gu * 3 + gv - 1, 8);
            if (gu) SYM(e, f->cfl_alpha[(gu - 1) * 3 + gv], abs(au) - 1, 16);
            if (gv) SYM(e, f->cfl_alpha[(gv - 1) * 3 + gu], abs(av) - 1, 16);
        }
        if (uv >= M_V && uv <= M_D67) SYM(e, f->angle[uv - 1], 3, 7);
    }
    const int x4 = c - t->x0, y4 = r - t->sy, n4 = 1 << lg;
    for (int i = 0; i < 3; i++) {
        const int a = i ? x4 >> 1 : x4, o = i ? y4 >> 1 : y4, n = i ? n4 >> 1 : n4, ls = i ? cl : l2;
        int zc, sg, level = 0, dc = 0;
        if (!b.skip) {
            near_ctx(t, i, a, o, n, &zc, &sg);
            SYM(e, f->txb_skip[size_ctx(ls, ls) * 13 + zc], k[i].eob == 0, 2);
            if (k[i].eob) {
                if (!i && b.inter && ls < 6) SYM(e, f->inter_tx[8 + ls - 2], k[0].type == T_DCT, 2);
                else if (!i && !b.inter && ls < 5) {
                    const int tx = k[0].type;
                    SYM(e, f->intra_tx[(4 + ls - 2) * 13 + b.y], tx == T_ID ? 0 : tx == T_DCT ? 1 : tx == T_ADST ? 2 : tx == T_ADST_DCT ? 3 : 4, 5);
                }
                av1_put_coefs(e, f, i > 0, ls, ls, k[i].lev, k[i].eob, sg, &level, &dc);
            }
        }
        keep_ctx(t, i, a, o, n, level, dc);
    }
    for (int j = 0; j < n8 && (r >> 1) + j < v->bh; j++) for (int i = 0; i < n8 && (c >> 1) + i < v->bw; i++) mb[j * v->mbst + i] = b;
    for (int j = 0; j < n8; j++) memset(&t->done[((r - t->sy) >> 1) + 1 + j][((c - t->sx) >> 1) + 1], 1, (size_t)n8);
}

static void square(VTile* t, int c, int r, int lg) {
    const RataAv1Video* v = t->v;
    const int h = 1 << lg >> 1;
    if (c >= v->mw || r >= v->mh) return;
    const bool down = r + h < v->mh, right = c + h < v->mw;
    const Mb*  mb = v->mb + (r >> 1) * v->mbst + (c >> 1);
    const int  ctx = (lg - 1) * 4 + (c > t->x0 && mb[-1].lg < lg) * 2 + (r > t->y0 && mb[-v->mbst].lg < lg);
    uint16_t*  pf = t->cdf.partition[ctx];
    bool cut = lg > 1 && t->cut[lg][(r - t->sy) >> 1][(c - t->sx) >> 1];
    if (down && right) ec_sym(&t->ec, pf, cut ? P_SPLIT : P_NONE, lg == 1 ? 4 : 10, 11);
    else {
        cut = true;
        if (down || right) {                       /* cut across or in four: the sum of the cuts of each kind */
            static const uint8_t a[6] = { P_VERT, P_SPLIT, 4, 6, 7, 9 }, d[6] = { P_HORZ, P_SPLIT, 4, 5, 6, 8 };
            const uint8_t* w = right ? a : d;
            int sum = 0;
            for (int i = 0; i < 6; i++) sum += (w[i] ? pf[w[i] - 1] : 32768) - pf[w[i]];
            ec_put(&t->ec, (unsigned)sum, 0, 0);
        }
    }
    if (!cut) block(t, c, r, lg);
    else for (int i = 0; i < 4; i++) square(t, c + (i & 1) * h, r + (i >> 1) * h, lg - 1);
}

static void tile_run(void* ctx, int i) {
    RataAv1Video* v = (RataAv1Video*)ctx;
    VTile* t = &v->tile[i];
    t->cdf = v->start;
    ec_start(&t->ec);
    t->made = 0;
    memset(t->above, 0, sizeof t->above);
    for (t->sy = t->y0; t->sy < t->y1; t->sy += 16) {
        memset(t->left, 0, sizeof t->left);
        for (t->sx = t->x0; t->sx < t->x1; t->sx += 16) {
            memset(t->done, 0, sizeof t->done);
            for (int x = -1; x <= 8; x++) t->done[0][x + 1] = t->sx + x * 2 < t->x1;
            for (int y = 0; y < 8; y++) t->done[y + 1][0] = t->sy + y * 2 < t->y1;
            if (v->key) plan_still(t, 0, 0, 4); else plan_move(t);
            square(t, t->sx, t->sy, 4);
        }
    }
    t->size = ec_end(&t->ec);
}

/* ---------------------------------------------------------------- edges of the blocks, softened as the decoder does */

static inline __m128i vabs(__m128i a, __m128i b) { return _mm_or_si128(_mm_subs_epu16(a, b), _mm_subs_epu16(b, a)); }     /* of their difference */
static inline __m128i sel(__m128i m, __m128i a, __m128i b) { return _mm_or_si128(_mm_and_si128(m, a), _mm_andnot_si128(m, b)); }

static inline void turn8(__m128i* v) {
    __m128i t[8];
    for (int k = 0; k < 3; k++) {
        for (int j = 0; j < 4; j++) { t[j * 2] = _mm_unpacklo_epi16(v[j], v[j + 4]); t[j * 2 + 1] = _mm_unpackhi_epi16(v[j], v[j + 4]); }
        for (int j = 0; j < 8; j++) v[j] = t[j];
    }
}

/* One edge of n pixels, 8 or 4: s at its first pixel after it; down: the pixels across go down, else to the right */
static void soft(uint16_t* s, int st, bool down, int n, int size, int lvl, int bits, bool colour) {
    const int sh = bits - 8, half = size < 8 ? 2 : colour ? 3 : size < 16 ? 4 : 7, from = half > 4 ? 8 : 4;
    __m128i v_[16], *v = v_ + from;
    if (down) for (int i = -half; i < half; i++) v[i] = n == 8 ? _mm_loadu_si128((const __m128i*)(s + i * st)) : _mm_loadl_epi64((const __m128i*)(s + i * st));
    else {
        for (int k = 0; k < from * 2; k += 8) {
            for (int j = 0; j < 8; j++) v_[k + j] = j < n ? _mm_loadu_si128((const __m128i*)(s + j * st - from + k)) : _mm_setzero_si128();
            turn8(v_ + k);
        }
    }
    const __m128i lim = _mm_set1_epi16((short)(lvl << sh)), zero = _mm_setzero_si128(), all = _mm_cmpeq_epi16(zero, zero);
    const __m128i p1 = v[-2], p0 = v[-1], q0 = v[0], q1 = v[1], dp = vabs(p1, p0), dq = vabs(q1, q0), pq = vabs(p0, q0);
    __m128i top = _mm_max_epi16(dp, dq), on = _mm_cmpgt_epi16(_mm_add_epi16(_mm_add_epi16(pq, pq), _mm_srli_epi16(vabs(p1, q1), 1)), _mm_set1_epi16((short)((2 * (lvl + 2) + lvl) << sh)));
    if (half > 2) top = _mm_max_epi16(top, _mm_max_epi16(vabs(v[-3], p1), vabs(v[2], q1)));
    if (half > 3) top = _mm_max_epi16(top, _mm_max_epi16(vabs(v[-4], v[-3]), vabs(v[3], v[2])));
    on = _mm_andnot_si128(_mm_or_si128(on, _mm_cmpgt_epi16(top, lim)), all);
    if (n == 4) on = _mm_move_epi64(on);
    if (!_mm_movemask_epi8(on)) return;
    __m128i flat = zero, far2 = zero, o[14];
    if (half > 2) {
        __m128i m = _mm_max_epi16(_mm_max_epi16(dp, dq), _mm_max_epi16(vabs(v[-3], p0), vabs(v[2], q0)));
        if (half > 3) m = _mm_max_epi16(m, _mm_max_epi16(vabs(v[-4], p0), vabs(v[3], q0)));
        flat = _mm_andnot_si128(_mm_cmpgt_epi16(m, _mm_set1_epi16((short)(1 << sh))), on);
    }
    if (half > 4 && _mm_movemask_epi8(flat)) {
        __m128i m = zero;
        for (int i = 4; i < 7; i++) m = _mm_max_epi16(m, _mm_max_epi16(vabs(v[-1 - i], p0), vabs(v[i], q0)));
        far2 = _mm_andnot_si128(_mm_cmpgt_epi16(m, _mm_set1_epi16((short)(1 << sh))), flat);
    }
    __m128i w[14];                                 /* what comes out, from -7 */
    for (int i = 7 - half; i < 7 + half; i++) w[i] = v[i - 7];
    const __m128i thin = _mm_andnot_si128(flat, on);
    if (_mm_movemask_epi8(thin)) {
        const __m128i mid = _mm_set1_epi16((short)(128 << sh)), lo = _mm_set1_epi16((short)-(128 << sh)), hi = _mm_set1_epi16((short)((128 << sh) - 1));
        const __m128i a1 = _mm_sub_epi16(p1, mid), a0 = _mm_sub_epi16(p0, mid), b0 = _mm_sub_epi16(q0, mid), b1 = _mm_sub_epi16(q1, mid);
#define CL(x) _mm_max_epi16(_mm_min_epi16(x, hi), lo)
        const __m128i hev = _mm_cmpgt_epi16(_mm_max_epi16(dp, dq), _mm_set1_epi16((short)(lvl >> 4 << sh))), d = _mm_sub_epi16(b0, a0);
        const __m128i f = CL(_mm_add_epi16(_mm_and_si128(hev, CL(_mm_sub_epi16(a1, b1))), _mm_add_epi16(d, _mm_add_epi16(d, d))));
        const __m128i f1 = _mm_srai_epi16(CL(_mm_add_epi16(f, _mm_set1_epi16(4))), 3), f2 = _mm_srai_epi16(CL(_mm_add_epi16(f, _mm_set1_epi16(3))), 3);
        const __m128i g = _mm_andnot_si128(hev, _mm_srai_epi16(_mm_add_epi16(f1, _mm_set1_epi16(1)), 1));
        w[7] = sel(thin, _mm_add_epi16(CL(_mm_sub_epi16(b0, f1)), mid), q0);
        w[6] = sel(thin, _mm_add_epi16(CL(_mm_add_epi16(a0, f2)), mid), p0);
        w[8] = sel(thin, _mm_add_epi16(CL(_mm_sub_epi16(b1, g)), mid), q1);
        w[5] = sel(thin, _mm_add_epi16(CL(_mm_add_epi16(a1, g)), mid), p1);
#undef CL
    }
    if (_mm_movemask_epi8(flat)) {
        const __m128i four = _mm_set1_epi16(4);
#define ADD(a, b) _mm_add_epi16(a, b)
        if (half == 3) {
            const __m128i p2 = v[-3], q2 = v[2], c = ADD(ADD(p0, q0), four), e = ADD(ADD(p1, p0), ADD(q0, q1));
            o[5] = ADD(ADD(ADD(p2, p2), ADD(p2, p1)), ADD(ADD(p1, p0), c));
            o[6] = ADD(ADD(ADD(p2, p1), ADD(p0, q0)), ADD(e, four));
            o[7] = ADD(ADD(ADD(q2, q1), ADD(p0, q0)), ADD(e, four));
            o[8] = ADD(ADD(ADD(q2, q2), ADD(q2, q1)), ADD(ADD(q1, q0), c));
            for (int i = 5; i < 9; i++) w[i] = sel(flat, _mm_srli_epi16(o[i], 3), w[i]);
        } else {
            const __m128i p3 = v[-4], p2 = v[-3], q2 = v[2], q3 = v[3];
            __m128i z = ADD(ADD(ADD(p3, p3), ADD(p3, p2)), ADD(ADD(p2, p1), ADD(ADD(p0, q0), four)));
            o[4] = z;
            z = _mm_sub_epi16(ADD(z, ADD(p1, q1)), ADD(p3, p2)); o[5] = z;
            z = _mm_sub_epi16(ADD(z, ADD(p0, q2)), ADD(p3, p1)); o[6] = z;
            z = _mm_sub_epi16(ADD(z, ADD(q0, q3)), ADD(p3, p0)); o[7] = z;
            z = _mm_sub_epi16(ADD(z, ADD(q1, q3)), ADD(p2, q0)); o[8] = z;
            z = _mm_sub_epi16(ADD(z, ADD(q2, q3)), ADD(p1, q1)); o[9] = z;
            for (int i = 4; i < 10; i++) w[i] = sel(flat, _mm_srli_epi16(o[i], 3), w[i]);
        }
        if (_mm_movemask_epi8(far2)) for (int i = 0; i < 12; i++) {
            __m128i z = _mm_set1_epi16(8);
            for (int j = -6; j <= 6; j++) {
                int k = i + 1 + j;
                k = k < 0 ? 0 : k > 13 ? 13 : k;
                z = ADD(z, abs(j) <= 1 ? ADD(v[k - 7], v[k - 7]) : v[k - 7]);
            }
            w[i + 1] = sel(far2, _mm_srli_epi16(z, 4), w[i + 1]);
        }
#undef ADD
    }
    if (down) for (int i = half < 3 ? 5 : 8 - half; i < (half < 3 ? 9 : 6 + half); i++) { if (n == 8) _mm_storeu_si128((__m128i*)(s + (i - 7) * st), w[i]); else _mm_storel_epi64((__m128i*)(s + (i - 7) * st), w[i]); }
    else {
        for (int i = 7 - half; i < 7 + half; i++) v[i - 7] = w[i];
        for (int k = 0; k < from * 2; k += 8) {
            turn8(v_ + k);
            for (int j = 0; j < n; j++) _mm_storeu_si128((__m128i*)(s + j * st - from + k), v_[k + j]);
        }
    }
}

/* A row of 64s; first all the upright edges of the picture, then the lying ones */
static void soft_row(const RataAv1Video* v, int k, int pass) {
    const Pic* p = &v->rec[v->cur];
    for (int by = k * 8; by < k * 8 + 8 && by < v->bh; by++) for (int bx = 0; bx < v->bw; bx++) {
        if (pass ? by == 0 : bx == 0) continue;
        if (bx * 8 >= v->w || by * 8 >= v->h) continue;
        const Mb *m = v->mb + by * v->mbst + bx, *q = pass ? m - v->mbst : m - 1;
        const int n = 1 << m->lg >> 1;
        if (((pass ? by : bx) & (n - 1)) != 0) continue;        /* inside a block */
        const int side = 4 << (m->lg < q->lg ? m->lg : q->lg);
        for (int i = 0; i < 3; i++) {
            const Pl* o = &p->pl[i];
            uint16_t* s = o->p + (by * (i ? 4 : 8)) * o->stride + bx * (i ? 4 : 8);
            soft(s, o->stride, pass, i ? 4 : 8, i ? (side >> 1 > 8 ? 8 : side >> 1) : side > 16 ? 16 : side, v->lf, v->bits, i > 0);
        }
    }
}
static void soft_v(void* ctx, int k) { soft_row((const RataAv1Video*)ctx, k, 0); }
static void soft_h(void* ctx, int k) { soft_row((const RataAv1Video*)ctx, k, 1); }

/* ---------------------------------------------------------------- headers */

size_t rata_av1_sequence(const RataAv1Video* v, uint8_t* out) {
    const RataAv1Format* f = &v->o.f;
    uint8_t b_[64] = { 0 };
    Bw b = { b_, sizeof b_, 0, 0 };
    const int level = rata_av1_level(f->w, f->h, v->o.fps_den ? (double)v->o.fps_num / v->o.fps_den : 30.0);
    put(&b, 0, 3);                                 /* profile 0: 8 or 10 bits, 4:2:0 */
    put(&b, 0, 2);                                 /* not a still */
    put(&b, 0, 2);                                 /* no times, no delays */
    put(&b, 0, 5);
    put(&b, 0, 12);
    put(&b, (uint32_t)level, 5);
    if (level > 7) put(&b, 0, 1);
    av1_put_size(&b, f->w, f->h);
    put(&b, 0, 1);                                 /* frames without number */
    put(&b, 0, 3);                                 /* squares of 64, no filtered guesses */
    put(&b, 0, 4);                                 /* no mixed guesses, no warps, no two filters */
    put(&b, 0, 1);                                 /* no order hints */
    put(&b, 0, 2);                                 /* never tools for drawn pictures */
    put(&b, 0, 3);                                 /* no change of size, cdef or restoration */
    av1_put_colour(&b, f->bits, true, f->prim, f->trc, f->matrix, f->full);
    put(&b, 0, 1);
    put(&b, 1, 1);
    pad(&b);
    out[0] = 1 << 3 | 2;
    out[1] = (uint8_t)b.n;
    memcpy(out + 2, b_, b.n);
    return b.n + 2;
}

static void put_frame(const RataAv1Video* v, Bw* b, int learn) {
    put(b, 0, 1);
    put(b, v->key ? 0 : 1, 2);
    put(b, 1, 1);                                  /* shown */
    if (!v->key) put(b, 0, 1);
    put(b, 0, 1);                                  /* probabilities learn */
    put(b, 0, 1);                                  /* the size of the sequence */
    if (!v->key) {
        put(b, 0, 3);                              /* probabilities of the first reference */
        put(b, 255, 8);                            /* it takes the place of all */
        for (int i = 0; i < 7; i++) put(b, 0, 3);
    }
    put(b, 0, 1);                                  /* shown at its own size */
    if (!v->key) {
        put(b, 0, 1);                              /* quarters of a pixel */
        put(b, 0, 1);
        put(b, 0, 2);                              /* one filter: the normal one */
        put(b, 0, 1);                              /* plain movement */
    }
    put(b, 0, 1);                                  /* what is learned stays */
    av1_put_tiles(b, v->mw, v->mh, v->lcols, v->lrows, learn);
    put(b, (uint32_t)v->q, 8);
    put(b, 0, 3);
    put(b, 0, 1);
    put(b, 0, 1);
    put(b, 0, 1);
    put(b, (uint32_t)v->lf, 6);
    put(b, (uint32_t)v->lf, 6);
    if (v->lf) { put(b, (uint32_t)v->lf, 6); put(b, (uint32_t)v->lf, 6); }
    put(b, 0, 3);
    put(b, 0, 1);
    put(b, 0, 1);                                  /* each block, one transform */
    if (!v->key) put(b, 0, 1);                     /* one reference for each */
    put(b, 1, 1);                                  /* the short list of transforms */
    if (!v->key) put(b, 0, 7);
}

/* ---------------------------------------------------------------- frames */

bool rata_av1_frame(RataAv1Video* v, const void* px, bool key, const uint8_t** out, size_t* n, bool* was_key) {
    v->in = (const uint8_t*)px;
    v->key = key || !v->count || (v->keyint && v->since_key >= v->keyint);
    v->cur ^= 1;
    uint16_t* low = v->low[0]; v->low[0] = v->low[1]; v->low[1] = low;
    const Pic src = v->src; v->src = v->old; v->old = src;
    const int strips = (v->h + 63) >> 6;
    choose_q(v);
    av1_pool_run(v->pool, load_rows, v, strips);
    v->qdc = av1_dc_q(v->q, v->bits);
    v->qac = av1_ac_q(v->q, v->bits);
    v->lam = 0.08f * (float)v->qac * (float)v->qac / 64.0f;
    v->sl = 0.5f * sqrtf(v->lam);
    if (v->key) { av1_cdf_start(&v->start, v->q); v->since_key = 0; memset(v->now, 0, (size_t)((v->mw + 15) >> 2) * (size_t)((v->mh + 15) >> 2) * sizeof(Mv)); }
    else av1_pool_run(v->pool, far_row, v, v->fh);
    const int64_t qa = v->qac;
    int lf = v->bits > 8 ? (int)((qa * 20723 + 4060632 + (1 << 19)) >> 20) - (v->key ? 4 : 0) : v->key ? (int)((qa * 17563 - 421574 + (1 << 17)) >> 18) : (int)((qa * 6017 + 650707 + (1 << 17)) >> 18);
    { Mv* m = v->was; v->was = v->now; v->now = m; }
    const int tiles = v->cols * v->rows;
    av1_pool_run(v->pool, tile_run, v, tiles);
    int made = 0;
    for (int i = 0; i < tiles; i++) made += v->tile[i].made;
    v->lf = lf < 0 || made * 50 < v->mw * v->mh ? 0 : lf > 63 ? 63 : lf;        /* softening again what did not change only blurs it */
    if (v->lf) { av1_pool_run(v->pool, soft_v, v, strips); av1_pool_run(v->pool, soft_h, v, strips); }
    av1_pool_run(v->pool, border, v, 3);

    size_t all = 512;
    int    learn = 0;
    for (int i = 0; i < tiles; i++) {
        if (v->tile[i].ec.bad) return false;
        all += v->tile[i].size + 4u;
        if (v->tile[i].size > v->tile[learn].size) learn = i;
    }
    if (all > v->cap) {
        uint8_t* p = (uint8_t*)realloc(v->out, all * 2u);
        if (!p) return false;
        v->out = p;
        v->cap = all * 2u;
    }
    size_t at = v->key ? rata_av1_sequence(v, v->out) : 0;
    uint8_t* o = v->out + at;
    uint8_t* body = o + 6;                         /* the length in 5 bytes */
    memset(o, 0, 256);
    o[0] = 6 << 3 | 2;
    Bw b = { body, 240, 0, 0 };
    put_frame(v, &b, learn);
    pad(&b);
    if (tiles > 1) { put(&b, 0, 1); pad(&b); }
    size_t m = b.n;
    for (int i = 0; i < tiles; i++) {
        const VTile* t = &v->tile[i];
        if (i < tiles - 1) { const uint32_t s = (uint32_t)(t->size - 1); memcpy(body + m, &s, 4); m += 4; }
        for (size_t k = 0; k < t->size; k++) body[m + k] = (uint8_t)t->ec.buf[k];
        m += t->size;
    }
    leb(o + 1, m, 5);
    v->start = v->tile[learn].cdf;
    av1_cdf_rest(&v->start);
    *out = v->out;
    *n = at + 6 + m;
    *was_key = v->key;
    learn_rate(v, *n);
    v->count++;
    v->since_key++;
    return true;
}

void rata_av1_set_kbps(RataAv1Video* v, uint32_t kbps) { scene_kbps(v, kbps); }

int rata_av1_q(const RataAv1Video* v) { return v->q; }

static bool tiles_make(RataAv1Video* v) {
    const int sc = (v->mw + 15) >> 4, sr = (v->mh + 15) >> 4, th = av1_pool_threads(v->pool);
    int lc = log2_up(64, sc), lr = 0;
    const int least = log2_up(2304, sc * sr);
    while (lc < 6 && (sc >> (lc + 1)) >= 4 && (1 << lc) * (1 << lc) < th * 2) lc++;
    while (lr < 6 && ((sr >> (lr + 1) >= 2 && (1 << (lc + lr)) < th + (th >> 1)) || lc + lr < least)) lr++;
    const int tw = (sc + (1 << lc) - 1) >> lc, tr = (sr + (1 << lr) - 1) >> lr;
    v->cols = (sc + tw - 1) / tw;
    v->rows = (sr + tr - 1) / tr;
    v->lcols = lc;
    v->lrows = lr;
    v->tile = (VTile*)calloc((size_t)(v->cols * v->rows), sizeof(VTile));
    if (!v->tile) return false;
    for (int i = 0; i < v->cols * v->rows; i++) {
        VTile* t = &v->tile[i];
        t->v = v;
        t->x0 = i % v->cols * tw * 16;
        t->y0 = i / v->cols * tr * 16;
        t->x1 = t->x0 + tw * 16 < v->mw ? t->x0 + tw * 16 : v->mw;
        t->y1 = t->y0 + tr * 16 < v->mh ? t->y0 + tr * 16 : v->mh;
    }
    return true;
}

RataAv1Video* rata_av1_open(const RataAv1VideoOpts* o) {
    const int w = o->f.w, h = o->f.h;
    if (w < 16 || h < 16 || w > 8192 || h > 8192 || !o->f.half || (o->f.bits != 8 && o->f.bits != 10)) return NULL;
    av1_prepare();
    RataAv1Video* v = (RataAv1Video*)calloc(1, sizeof(RataAv1Video));
    if (!v) return NULL;
    v->o = *o;
    v->w = w;
    v->h = h;
    v->bits = o->f.bits;
    v->bw = (w + 7) >> 3;
    v->bh = (h + 7) >> 3;
    v->mw = v->bw * 2;
    v->mh = v->bh * 2;
    v->round_i = 0.40f;
    v->round_p = 0.20f;
    v->lw = (w + 3) >> 2;
    v->lh = (h + 3) >> 2;
    v->lst = ((w + 63) >> 6 << 4) + 32;
    v->fw = (w + 31) >> 5;
    v->fh = (h + 31) >> 5;
    v->mbst = v->bw + 2;
    const double fps = o->fps_den ? (double)o->fps_num / o->fps_den : 30.0;
    v->keyint = o->keyint_ms ? (int)lround(fps * o->keyint_ms / 1000.0) : (int)lround(fps * 4.0);
    if (v->keyint < 1) v->keyint = 1;
    rata_av1_set_kbps(v, o->kbps);
    v->past_n = fps < 1.0 ? 1 : (int)ceil(fps);
    if (o->rc == 0 && o->max_kbps) v->past = (float*)calloc((size_t)v->past_n, sizeof(float));
    const size_t n16 = (size_t)((v->mw + 15) >> 2) * (size_t)((v->mh + 15) >> 2);
    const size_t nl = (size_t)v->lst * (size_t)(((h + 63) >> 6 << 4) + 32);
    v->pool = av1_pool_open(o->threads);
    bool ok = v->pool != NULL;
    ok = pic_make(&v->src, w, h, 0) && ok;
    ok = pic_make(&v->old, w, h, 0) && ok;
    ok = (v->quiet = (uint8_t*)calloc(n16, 1)) && ok;
    ok = (v->tried = (uint8_t*)calloc(n16, 1)) && ok;
    ok = pic_make(&v->rec[0], w, h, PAD) && ok;
    ok = pic_make(&v->rec[1], w, h, PAD) && ok;
    ok = (v->low[0] = (uint16_t*)calloc(nl, 2)) && ok;
    ok = (v->low[1] = (uint16_t*)calloc(nl, 2)) && ok;
    ok = (v->far_ = (Mv*)calloc((size_t)(v->fw * v->fh), sizeof(Mv))) && ok;
    ok = (v->was = (Mv*)calloc(n16, sizeof(Mv))) && ok;
    ok = (v->now = (Mv*)calloc(n16, sizeof(Mv))) && ok;
    ok = (v->mb = (Mb*)calloc((size_t)v->mbst * (size_t)(v->bh + 2), sizeof(Mb))) && ok;
    ok = ok && tiles_make(v);
    if (!ok) { rata_av1_close(v); return NULL; }
    return v;
}

void rata_av1_close(RataAv1Video* v) {
    if (!v) return;
    av1_pool_close(v->pool);
    pic_free(&v->src);
    pic_free(&v->old);
    free(v->quiet);
    free(v->past);
    free(v->tried);
    pic_free(&v->rec[0]);
    pic_free(&v->rec[1]);
    free(v->low[0]);
    free(v->low[1]);
    free(v->far_);
    free(v->was);
    free(v->now);
    free(v->mb);
    if (v->tile) for (int i = 0; i < v->cols * v->rows; i++) free(v->tile[i].ec.buf);
    free(v->tile);
    free(v->out);
    free(v);
}

