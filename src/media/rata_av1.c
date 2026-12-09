#include "media/rata_av1.h"
#include "media/rata_av1_core.h"

#include <windows.h>
#include <math.h>
#include <stdlib.h>

/* ---------------------------------------------------------------- what a symbol costs, in bits */

typedef struct Cost {                              /* of the numbers, from the probabilities of the moment */
    float zero[5][13][2], eob[7][2][12], extra[5][2][9][2], sign[2][3][2], base_eob[5][2][4][3], base[5][2][42][4], br[4][2][21][14];
} Cost;

/* ---------------------------------------------------------------- the picture */

static const uint8_t  kTxOf[14] = { T_DCT, T_ADST_DCT, T_DCT_ADST, T_DCT, T_ADST, T_ADST_DCT, T_DCT_ADST, T_DCT_ADST, T_ADST_DCT, T_ADST, T_ADST_DCT, T_DCT_ADST, T_ADST, T_DCT };
static const uint8_t  kModeCtx[13] = { 0, 1, 2, 3, 4, 4, 4, 4, 3, 0, 1, 2, 0 };

typedef struct Leaf {                              /* a block; a copy in each 4x4 it covers */
    uint8_t  lw, lh;                               /* log2 of the 4x4s across and down */
    uint8_t  y, uv, skip, tx;
    int8_t   dy, duv;                              /* turns of 3 degrees */
    int8_t   au, av;                               /* colour from brightness, in eighths */
    uint16_t eob[3];
    uint32_t coef;                                 /* where its numbers start */
} Leaf;

typedef struct Plane { uint16_t* p; int stride, w, h; } Plane;       /* w, h: whole 64s */

typedef struct Frame {
    RataAv1Format f;
    int      mw, mh, mstride;                      /* in 4x4s */
    Plane    src[3], rec[3];
    Leaf*    mi;
    int      q, qdc, qac;
    float    lam;                                  /* squared error worth a bit */
    int      cols, rows, *cx, *ry;                 /* tiles, in 4x4s */
    int      lcols, lrows;
    Cdf      start;
    struct Tile* tile;
} Frame;

typedef struct Ctx { uint8_t al[3][16], ad[3][16], ll[3][16], ld[3][16]; } Ctx;      /* of a 64 square */

typedef struct Tile {
    const Frame* f;
    int      x0, y0, x1, y1;                       /* 4x4s */
    Cdf      cdf;
    Ec       ec;
    Cost*    cost;
    uint8_t* above[3][2];                          /* size and sign of the numbers above, by 4x4 of the plane */
    uint8_t  left[3][2][16];
    uint8_t  done[3][18][18];                      /* [plane][y + 1][x + 1]: 4x4s of the 64 already made */
    int      sx, sy;                               /* the 64 */
    int32_t* coef[3];                              /* numbers of the 64 in the order of the blocks */
    struct Save* save;
    size_t   size;
    bool     ok;
} Tile;

typedef struct Save { uint16_t px[3][4096]; Leaf mi[256]; int32_t coef[3][4096]; Ctx out, in; } Save;

/* ---------------------------------------------------------------- guesses */

static void edges(const Tile* t, int pl, int x, int y, int lw, int lh, Edge* e) {
    const Frame* f = t->f;
    const int ss = pl && f->f.half, w = 1 << lw, h = 1 << lh, st = f->rec[pl].stride, n = w + h;
    const uint16_t* p = f->rec[pl].p + y * st + x;
    const int mx = (f->mw * 4 >> ss) - 1, my = (f->mh * 4 >> ss) - 1, mid = 1 << (f->f.bits - 1);
    const bool ha = y > (t->y0 * 4 >> ss), hl = x > (t->x0 * 4 >> ss);
    const int bx = (x - (t->sx * 4 >> ss)) >> 2, by = (y - (t->sy * 4 >> ss)) >> 2;
    e->a = e->b[0] + 16;
    e->l = e->b[1] + 16;
    e->ha = ha;
    e->hl = hl;
    if (ha) {
        const bool rt = t->done[pl][by][bx + (w >> 2) + 1];
        const uint16_t* a = p - st;
        for (int i = 0; i < n; i++) { int k = i < w ? i : rt ? (i < 2 * w ? i : 2 * w - 1) : w - 1; if (x + k > mx) k = mx - x; e->a[i] = a[k]; }
    } else { const uint16_t v = (uint16_t)(hl ? p[-1] : mid - 1); for (int i = 0; i < n; i++) e->a[i] = v; }
    if (hl) {
        const bool bl = t->done[pl][by + (h >> 2) + 1][bx];
        for (int i = 0; i < n; i++) { int k = i < h ? i : bl ? (i < 2 * h ? i : 2 * h - 1) : h - 1; if (y + k > my) k = my - y; e->l[i] = p[k * st - 1]; }
    } else { const uint16_t v = (uint16_t)(ha ? p[-st] : mid + 1); for (int i = 0; i < n; i++) e->l[i] = v; }
    e->a[-1] = e->l[-1] = (uint16_t)(ha && hl ? p[-st - 1] : ha ? p[-st] : hl ? p[-1] : mid);
}

/* The shape of the brightness under a colour block, in eighths, without its middle */
static void shape(const Frame* f, int x, int y, int lw, int lh, int16_t* d) {
    const int w = 1 << lw, h = 1 << lh, ss = f->f.half, st = f->rec[0].stride;
    const uint16_t* p = f->rec[0].p + (y << ss) * st + (x << ss);
    int sum = 0;
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) {
        const uint16_t* s = p + (j << ss) * st + (i << ss);
        const int v = ss ? (s[0] + s[1] + s[st] + s[st + 1]) * 2 : s[0] * 8;
        d[j * 64 + i] = (int16_t)v;
        sum += v;
    }
    sum = (sum + (1 << (lw + lh) >> 1)) >> (lw + lh);
    for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) d[j * 64 + i] = (int16_t)(d[j * 64 + i] - sum);
}

static void add_shape(uint16_t* d, const int16_t* s, int alpha, int w, int h, int bits) {
    const int top = (1 << bits) - 1;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const int m = alpha * s[y * 64 + x], v = d[y * 64 + x] + (m < 0 ? -((-m + 32) >> 6) : (m + 32) >> 6);
        d[y * 64 + x] = (uint16_t)(v < 0 ? 0 : v > top ? top : v);
    }
}

/* ---------------------------------------------------------------- the numbers of a block */

/* Contexts for "nothing here" and for the sign of the first; n: 4x4s of the plane inside the picture */
static void near_ctx(const Tile* t, int pl, int x, int y, int lw, int lh, bool whole, int* zero, int* sign) {
    const Frame* f = t->f;
    const int ss = pl && f->f.half, x4 = x >> 2, y4 = (y >> 2) & (15 >> ss), mx = (f->mw + ss) >> ss, my = (f->mh + ss) >> ss;
    int w = 1 << lw >> 2, h = 1 << lh >> 2, s = 0, a = 0, l = 0;
    if (x4 + w > mx) w = mx - x4;
    if ((y >> 2) + h > my) h = my - (y >> 2);
    const uint8_t *al = t->above[pl][0] + x4, *ad = t->above[pl][1] + x4, *ll = t->left[pl][0] + y4, *ld = t->left[pl][1] + y4;
    for (int i = 0; i < w; i++) { s += ad[i] == 2 ? 1 : ad[i] == 1 ? -1 : 0; a |= al[i] | ad[i]; }
    for (int i = 0; i < h; i++) { s += ld[i] == 2 ? 1 : ld[i] == 1 ? -1 : 0; l |= ll[i] | ld[i]; }
    *sign = s < 0 ? 1 : s > 0 ? 2 : 0;
    *zero = pl ? 7 + (a != 0) + (l != 0) : 0;
    (void)whole;                                  /* a transform always takes the whole block */
}

static void keep_ctx(Tile* t, int pl, int x, int y, int lw, int lh, int level, int dc) {
    const int ss = pl && t->f->f.half, x4 = x >> 2, y4 = (y >> 2) & (15 >> ss), w = 1 << lw >> 2, h = 1 << lh >> 2;
    memset(t->above[pl][0] + x4, level, (size_t)w);
    memset(t->above[pl][1] + x4, dc, (size_t)w);
    memset(t->left[pl][0] + y4, level, (size_t)h);
    memset(t->left[pl][1] + y4, dc, (size_t)h);
}

static void costs(const Cdf* c, Cost* o) {
    int i, k, s;
    for (i = 0; i < 65; i++) for (s = 0; s < 2; s++) o->zero[i / 13][i % 13][s] = cost(c->txb_skip[i], s);
    for (i = 0; i < 90; i++) for (s = 0; s < 2; s++) o->extra[i / 18][i / 9 % 2][i % 9][s] = cost(c->eob_extra[i], s);
    for (i = 0; i < 6; i++) for (s = 0; s < 2; s++) o->sign[i / 3][i % 3][s] = cost(c->dc_sign[i], s);
    for (i = 0; i < 40; i++) for (s = 0; s < 3; s++) o->base_eob[i / 8][i / 4 % 2][i % 4][s] = cost(c->base_eob[i], s);
    for (i = 0; i < 420; i++) for (s = 0; s < 4; s++) o->base[i / 84][i / 42 % 2][i % 42][s] = cost(c->base[i], s);
    for (i = 0; i < 168; i++) {
        float* d = o->br[i / 42][i / 21 % 2][i % 21], sum = 0;
        for (k = 0; k < 4; k++) { for (s = 0; s < 3; s++) d[k * 3 + s] = sum + cost(c->br[i], s); sum += cost(c->br[i], 3); }
        d[12] = d[13] = sum;
    }
#define E(j, name) for (i = 0; i < 2; i++) for (s = 0; s < 5 + j; s++) o->eob[j][i][s] = cost(c->name[i * 2], s);
    E(0, eob16) E(1, eob32) E(2, eob64) E(3, eob128) E(4, eob256) E(5, eob512) E(6, eob1024)
#undef E
}

/* Chooses the numbers: for each, from the last, the one that costs less counting error and bits. Returns that cost */
static float choose(const Tile* t, int pl, int lw, int lh, const float* c, int zctx, int sctx, int32_t* lev, int* eob, float* none) {
    const Cost* k = t->cost;
    const int cw = lw > 5 ? 5 : lw, ch = lh > 5 ? 5 : lh, n = 1 << (cw + ch), S = (1 << cw) + 4, sc = size_ctx(lw, lh), pt = pl > 0, bc = sc < 3 ? sc : 3;
    const Scan* s = &av1_scan[cw - 2][ch - 2];
    const float lam = t->f->lam, qd = (float)t->f->qdc, qa = (float)t->f->qac, ia = 1.0f / qa, id = 1.0f / qd, sq = 1.0f / 64.0f;
    const float* ec = k->eob[cw + ch - 4][pt];
    uint8_t m[36 * 36 + 8];
    int last = n - 1;
    *eob = 0;
    const float lim = 0.55f * qa;
    while (last > 0 && fabsf(c[s->pos[last]]) < lim) last--;
    float away = 0;
    for (int i = n - 1; i > last; i--) { const float a = c[s->pos[i]]; away += a * a; }
    away *= sq;
    const float zc = lam * k->zero[sc][zctx][1], nz = lam * k->zero[sc][zctx][0];
    memset(m, 0, (size_t)(((1 << ch) + 4) * S));
    memset(lev, 0, (size_t)n * 4u);
    float best = 1e30f;
    int   end = 0;
    const int q1 = n >> 3, q2 = n >> 2;
    for (int i = last; i >= 0; i--) {
        const int   p = s->pos[i], at = s->at[i];
        const float a = fabsf(c[p]), q = i ? qa : qd;
        int   hi = (int)(a * (i ? ia : id) + 0.5f);
        const float z = a * a * sq;
        uint8_t* b = m + at;
        if (hi == 0 && !end) { away += z; continue; }
        int bx = (b[1] < 3 ? b[1] : 3) + (b[S] < 3 ? b[S] : 3) + (b[S + 1] < 3 ? b[S + 1] : 3) + (b[2] < 3 ? b[2] : 3) + (b[2 * S] < 3 ? b[2 * S] : 3);
        bx = (bx + 1) >> 1;
        if (bx > 4) bx = 4;
        const int ctx = i ? bx + s->off[i] : 0;
        const float* bk = k->base[sc][pt][ctx];
        if (hi == 0) { best += z + lam * bk[0]; away += z; continue; }
        int rx = (b[1] + b[S] + b[S + 1] + 1) >> 1;
        if (rx > 6) rx = 6;
        const float* rk = k->br[bc][pt][rx + s->mag[i]];
        const float  sg = i ? 1.0f : k->sign[pt][sctx][c[p] < 0];
        const int    cl = eob_class(i + 1), es = cl - 3;
        float er = ec[cl - 1];
        if (es >= 0) er += k->extra[sc][pt][es][(i + 1 - (1 << (cl - 2)) - 1) >> es & 1] + (float)es;
        const float* le = k->base_eob[sc][pt][i == 0 ? 0 : i <= q1 ? 1 : i <= q2 ? 2 : 3];
        float g0 = z + lam * bk[0], g1 = 1e30f;      /* after others; as the last one */
        int   v0 = 0, v1 = 0;
        for (int v = hi; v >= 1 && v >= hi - 1; v--) {
            const float d = a - (float)v * q;
            float r = sg;
            if (v > 2) r += rk[v > 14 ? 12 : v - 3];
            if (v > 14) r += (float)(2 * lg2((uint32_t)(v - 14)) + 1);
            const float j = d * d * sq + lam * r;
            const float j0 = j + lam * bk[v < 3 ? v : 3], j1 = j + lam * le[v < 3 ? v - 1 : 2];
            if (j0 < g0) { g0 = j0; v0 = v; }
            if (j1 < g1) { g1 = j1; v1 = v; }
        }
        const float alone = away + lam * er + g1;
        if (!end || alone < best + g0) {
            if (end) for (int j = i + 1; j < end; j++) { m[s->at[j]] = 0; lev[s->pos[j]] = 0; }
            best = alone;
            end = i + 1;
            v0 = v1;
        } else best += g0;
        b[0] = (uint8_t)(v0 > 15 ? 15 : v0);
        lev[p] = c[p] < 0 ? -v0 : v0;
        away += z;
    }
    *none = away + zc;
    if (!end || away + zc <= best + nz) { memset(lev, 0, (size_t)n * 4u); return away + zc; }
    *eob = end;
    return best + nz;
}

/* Writes the numbers; returns nothing but leaves the contexts */
static void put_coefs(Tile* t, int pl, int x, int y, int lw, int lh, const int32_t* lev, int eob, int txsym, int ymode) {
    Ec*  e = &t->ec;
    Cdf* f = &t->cdf;
    int  zc, sg;
    near_ctx(t, pl, x, y, lw, lh, true, &zc, &sg);
    const int sc = size_ctx(lw, lh), pt = pl > 0;
    SYM(e, f->txb_skip[sc * 13 + zc], eob == 0, 2);
    if (!eob) { keep_ctx(t, pl, x, y, lw, lh, 0, 0); return; }
    const int big = lw > lh ? lw : lh, small = lw < lh ? lw : lh;
    if (!pl && big < 5) SYM(e, f->intra_tx[(1 * 4 + small - 2) * 13 + ymode], txsym, 5);
    int level, dc;
    av1_put_coefs(e, f, pt, lw, lh, lev, eob, sg, &level, &dc);
    keep_ctx(t, pl, x, y, lw, lh, level, dc);
}

/* What the decoder will add to the guess already in d */
static void rebuild(const Frame* f, int lw, int lh, int type, const int32_t* lev, uint16_t* d, int stride) {
    int32_t c[1024];
    const int cw = lw > 5 ? 5 : lw, ch = lh > 5 ? 5 : lh, n = 1 << (cw + ch), px = 1 << (lw + lh), sh = (px > 256) + (px > 1024);
    const int32_t top = 1 << (f->f.bits + 7);
    int rows = 0;
    for (int i = 0; i < n; i++) {
        int64_t v = (int64_t)abs(lev[i]) * (i ? f->qac : f->qdc);
        if (v) rows = (i >> cw) + 1;
        v = (v & 0xffffff) >> sh;
        if (lev[i] < 0) { v = -v; if (v < -top) v = -top; } else if (v > top - 1) v = top - 1;
        c[i] = (int32_t)v;
    }
    av1_kern.inverse(c, lw, lh, type, f->f.bits, d, stride, rows);
}

/* ---------------------------------------------------------------- choosing */

static int tx_sym(int tx) { return tx == T_ID ? 0 : tx == T_DCT ? 1 : tx == T_ADST ? 2 : tx == T_ADST_DCT ? 3 : 4; }

typedef struct Work { uint16_t p[2][4096]; int16_t r[4096], sh[4096]; float c[1024]; int32_t lev[2][1024]; } Work;

/* Tries a guess already made in p (one or more transforms); keeps it in lev[0] when it beats *best */
static bool try_tx(Tile* t, Work* k, int pl, int x, int y, int lw, int lh, const uint16_t* p, int tx, float side, float* best, int* eob) {
    const Plane* s = &t->f->src[pl];
    const int w = 1 << lw, h = 1 << lh;
    int zc, sg, e;
    float none, extra = 0;
    near_ctx(t, pl, x, y, lw, lh, true, &zc, &sg);
    av1_kern.minus(s->p + y * s->stride + x, s->stride, p, 64, w, h, k->r);
    av1_kern.forward(k->r, lw, lh, tx, k->c);
    if (lw > 5 || lh > 5) {                        /* what the missing numbers held */
        const int n = (lw > 5 ? 32 : w) * (lh > 5 ? 32 : h);
        float all = 0, in = 0;
        for (int j = 0; j < h; j++) for (int i = 0; i < w; i++) all += (float)(k->r[j * 64 + i] * k->r[j * 64 + i]);
        for (int i = 0; i < n; i++) in += k->c[i] * k->c[i];
        extra = all - in / 64.0f;
        if (extra < 0) extra = 0;
    }
    const float j = choose(t, pl, lw, lh, k->c, zc, sg, k->lev[1], &e, &none) + side + extra;
    if (j >= *best) return false;
    *best = j;
    *eob = e;
    memcpy(k->lev[0], k->lev[1], sizeof(int32_t) << ((lw > 5 ? 5 : lw) + (lh > 5 ? 5 : lh)));
    return true;
}

static int lev_ctx(const int32_t* l, int n) { int s = 0; for (int i = 0; i < n && s < 63; i++) s += abs(l[i]); return s > 63 ? 63 : s; }

static void settle(Tile* t, int pl, int x, int y, int lw, int lh, const int32_t* lev, int eob) {
    const int n = 1 << ((lw > 5 ? 5 : lw) + (lh > 5 ? 5 : lh)), ss = pl && t->f->f.half;
    keep_ctx(t, pl, x, y, lw, lh, eob ? lev_ctx(lev, n) : 0, eob && lev[0] ? (lev[0] < 0 ? 1 : 2) : 0);
    const int bx = (x - (t->sx * 4 >> ss)) >> 2, by = (y - (t->sy * 4 >> ss)) >> 2;
    for (int j = 0; j < 1 << lh >> 2; j++) memset(&t->done[pl][by + 1 + j][bx + 1], 1, (size_t)(1 << lw >> 2));
}

static float try_block(Tile* t, int c, int r, int lw4, int lh4, uint32_t at) {
    const Frame* f = t->f;
    Work  k;
    Edge  e;
    const int lw = lw4 + 2, lh = lh4 + 2, bits = f->f.bits, x = c * 4, y = r * 4, w = 1 << lw, h = 1 << lh;
    const float lam = f->lam, sl = sqrtf(lam) * 1.0f;
    Leaf  b;
    memset(&b, 0, sizeof b);
    b.lw = (uint8_t)lw4;
    b.lh = (uint8_t)lh4;
    b.coef = at;
    Leaf* mi = &f->mi[r * f->mstride + c];
    const int ma = r > t->y0 ? kModeCtx[mi[-f->mstride].y] : 0, ml = c > t->x0 ? kModeCtx[mi[-1].y] : 0;
    const uint16_t* yf = t->cdf.kf_y[ma * 5 + ml];

    /* brightness: the guesses that look best */
    enum { KEEP = 3 };
    float  bs[KEEP] = { 1e30f, 1e30f, 1e30f };
    int    bm[KEEP] = { 0 }, bt[KEEP] = { 0 };
    const Plane* sy = &f->src[0];
    const uint16_t* s = sy->p + y * sy->stride + x;
    const bool turns = lw4 + lh4 >= 2 && lw4 && lh4;       /* 8x8 and up */
    const bool turned = turns || lw4 + lh4 >= 3;
    edges(t, 0, x, y, lw, lh, &e);
#define LOOK(mode, turn) do { \
        av1_guess(&e, mode, turn, lw, lh, bits, k.p[1]); \
        av1_kern.minus(s, sy->stride, k.p[1], 64, w, h, k.r); \
        float v = av1_kern.hard(k.r, lw, lh) + sl * (cost(yf, mode) + (turned && mode >= M_V && mode <= M_D67 ? cost(t->cdf.angle[mode - 1], (turn) + 3) : 0)); \
        int i = KEEP; \
        while (i > 0 && v < bs[i - 1]) i--; \
        if (i < KEEP) { for (int j = KEEP - 1; j > i; j--) { bs[j] = bs[j - 1]; bm[j] = bm[j - 1]; bt[j] = bt[j - 1]; } bs[i] = v; bm[i] = mode; bt[i] = turn; } \
    } while (0)
    for (int m = M_DC; m <= M_PAETH; m++) LOOK(m, 0);
    if (turned && bm[0] >= M_V && bm[0] <= M_D67) {
        const int m = bm[0];
        for (int d = -2; d <= 2; d += 4) LOOK(m, d);
        const int c0 = bm[0] == m ? bt[0] : 0;
        for (int d = c0 - 1; d <= c0 + 1; d += 2) if (d && d >= -3 && d <= 3) LOOK(m, d);
    }
    float best = 1e30f;
    int   eob = 0;
    const int big = lw > lh ? lw : lh, small = lw < lh ? lw : lh;
    for (int i = 0; i < KEEP && bs[i] < 1e29f; i++) {
        if (i && bs[i] > bs[0] * 1.25f + sl * 4) break;
        av1_guess(&e, bm[i], bt[i], lw, lh, bits, k.p[1]);
        const float side = lam * (cost(yf, bm[i]) + (turned && bm[i] >= M_V && bm[i] <= M_D67 ? cost(t->cdf.angle[bm[i] - 1], bt[i] + 3) : 0));
        static const uint8_t kinds[5] = { T_DCT, T_ADST, T_ADST_DCT, T_DCT_ADST, T_ID };
        const uint16_t* tf = t->cdf.intra_tx[(4 + small - 2) * 13 + bm[i]];
        for (int j = 0; j < (big < 5 ? 5 : 1); j++) {
            if (try_tx(t, &k, 0, x, y, lw, lh, k.p[1], kinds[j], side + (big < 5 ? lam * cost(tf, tx_sym(kinds[j])) : 0), &best, &eob)) {
                b.y = (uint8_t)bm[i];
                b.dy = (int8_t)bt[i];
                b.tx = kinds[j];
                memcpy(k.p[0], k.p[1], sizeof k.p[0]);
            }
        }
    }
#undef LOOK
    float total = best;
    uint16_t* d = f->rec[0].p + y * f->rec[0].stride + x;
    for (int j = 0; j < h; j++) memcpy(d + j * f->rec[0].stride, k.p[0] + j * 64, (size_t)w * 2u);
    if (eob) rebuild(f, lw, lh, b.tx, k.lev[0], d, f->rec[0].stride);
    b.eob[0] = (uint16_t)eob;
    if (eob) memcpy(t->coef[0] + at, k.lev[0], sizeof(int32_t) << ((lw > 5 ? 5 : lw) + (lh > 5 ? 5 : lh)));
    settle(t, 0, x, y, lw, lh, k.lev[0], eob);

    /* colour: with the last of the small ones that share it */
    const int ss = f->f.half;
    if (!ss || ((lw4 || (c & 1)) && (lh4 || (r & 1)))) {
        const int ux = (c >> ss) * 4, uy = (r >> ss) * 4;
        int ul = lw - ss, uh = lh - ss;
        if (ul < 2) ul = 2;
        if (uh < 2) uh = 2;
        if (ul > 5 && uh > 5) ul = uh = 6;
        const bool cfl = lw <= 5 && lh <= 5;
        const uint16_t* uf = t->cdf.uv_mode[cfl * 13 + b.y];
        const int uw = 1 << ul, uhh = 1 << uh;
        Edge eu[2];
        edges(t, 1, ux, uy, ul, uh, &eu[0]);
        edges(t, 2, ux, uy, ul, uh, &eu[1]);
        const uint16_t* su[2];
        for (int p = 0; p < 2; p++) su[p] = f->src[1 + p].p + uy * f->src[1 + p].stride + ux;
        int modes[8], n = 0, au = 0, av = 0;
        float scores[8];
        if (cfl) {
            int num[2] = { 0, 0 };
            shape(f, ux, uy, ul, uh, k.sh);
            float ll = 0, lr[2] = { 0, 0 };
            for (int p = 0; p < 2; p++) {
                av1_guess(&eu[p], M_DC, 0, ul, uh, bits, k.p[1]);
                av1_kern.minus(su[p], f->src[1 + p].stride, k.p[1], 64, uw, uhh, k.r);
                for (int j = 0; j < uhh; j++) for (int i = 0; i < uw; i++) { const float q = k.sh[j * 64 + i]; if (!p) ll += q * q; lr[p] += q * k.r[j * 64 + i]; }
                if (ll > 0) num[p] = (int)lrintf(64.0f * lr[p] / ll);
                num[p] = num[p] < -16 ? -16 : num[p] > 16 ? 16 : num[p];
            }
            au = num[0];
            av = num[1];
            if (au || av) modes[n++] = M_CFL;
        }
        modes[n++] = M_DC;
        if (b.y != M_DC) modes[n++] = b.y;
        if (b.y != M_SMOOTH) modes[n++] = M_SMOOTH;
        if (b.y != M_PAETH) modes[n++] = M_PAETH;
        if (b.y != M_V) modes[n++] = M_V;
        if (b.y != M_H) modes[n++] = M_H;
        for (int i = 0; i < n; i++) {
            const int m = modes[i];
            float v = sl * cost(uf, m);
            for (int p = 0; p < 2; p++) {
                av1_guess(&eu[p], m, m == b.y ? b.dy : 0, ul, uh, bits, k.p[1]);
                if (m == M_CFL) add_shape(k.p[1], k.sh, p ? av : au, uw, uhh, bits);
                av1_kern.minus(su[p], f->src[1 + p].stride, k.p[1], 64, uw, uhh, k.r);
                v += av1_kern.hard(k.r, ul, uh);
            }
            if (m == M_CFL) v += sl * 6;
            int j = i;
            while (j > 0 && v < scores[j - 1]) { scores[j] = scores[j - 1]; modes[j] = modes[j - 1]; j--; }
            scores[j] = v;
            modes[j] = m;
        }
        float ub = 1e30f;
        int32_t lv[2][1024];
        static const int kTry = 2;
        for (int i = 0; i < kTry && i < n; i++) {
            const int m = modes[i], turn = m == b.y ? b.dy : 0, tx = ul < 5 && uh < 5 ? kTxOf[m] : T_DCT;
            uint16_t* g[2] = { k.p[0], k.p[1] };
            float j = lam * (cost(uf, m) + (m >= M_V && m <= M_D67 && turned ? cost(t->cdf.angle[m - 1], turn + 3) : 0));
            if (m == M_CFL) {
                const int gu = au > 0 ? 2 : au < 0, gv = av > 0 ? 2 : av < 0;
                j += lam * cost(t->cdf.cfl_sign[0], gu * 3 + gv - 1);
                if (gu) j += lam * cost(t->cdf.cfl_alpha[(gu - 1) * 3 + gv], abs(au) - 1);
                if (gv) j += lam * cost(t->cdf.cfl_alpha[(gv - 1) * 3 + gu], abs(av) - 1);
            }
            int32_t l[2][1024];
            int     eo[2];
            for (int p = 0; p < 2; p++) {
                av1_guess(&eu[p], m, turn, ul, uh, bits, g[p]);
                if (m == M_CFL) add_shape(g[p], k.sh, p ? av : au, uw, uhh, bits);
                float one = 1e30f;
                try_tx(t, &k, 1 + p, ux, uy, ul, uh, g[p], tx, 0, &one, &eo[p]);
                memcpy(l[p], k.lev[0], sizeof l[p]);
                j += one;
            }
            if (j >= ub) continue;
            ub = j;
            b.uv = (uint8_t)m;
            b.duv = (int8_t)turn;
            b.au = (int8_t)au;
            b.av = (int8_t)av;
            for (int p = 0; p < 2; p++) {
                b.eob[1 + p] = (uint16_t)eo[p];
                memcpy(lv[p], l[p], sizeof l[p]);
                uint16_t* o = f->rec[1 + p].p + uy * f->rec[1 + p].stride + ux;
                for (int q = 0; q < uhh; q++) memcpy(o + q * f->rec[1 + p].stride, g[p] + q * 64, (size_t)uw * 2u);
            }
        }
        total += ub;
        const int tx = ul < 5 && uh < 5 ? kTxOf[b.uv] : T_DCT;
        const uint32_t ua = ss ? (lw4 && lh4 ? at : at & ~63u) >> 2 : at;
        for (int p = 1; p < 3; p++) {
            if (b.eob[p]) {
                rebuild(f, ul, uh, tx, lv[p - 1], f->rec[p].p + uy * f->rec[p].stride + ux, f->rec[p].stride);
                memcpy(t->coef[p] + ua, lv[p - 1], sizeof(int32_t) << ((ul > 5 ? 5 : ul) + (uh > 5 ? 5 : uh)));
            }
            settle(t, p, ux, uy, ul, uh, lv[p - 1], b.eob[p]);
        }
    }
    b.skip = !b.eob[0] && !b.eob[1] && !b.eob[2];
    const int sc = (r > t->y0 && mi[-f->mstride].skip) + (c > t->x0 && mi[-1].skip);
    total += lam * cost(t->cdf.skip[sc], b.skip);
    for (int j = 0; j < 1 << lh4 && r + j < f->mh; j++) for (int i = 0; i < 1 << lw4 && c + i < f->mw; i++) mi[j * f->mstride + i] = b;
    return total;
}

static void ctx_get(const Tile* t, int c, int r, int lg, Ctx* o) {
    for (int p = 0; p < 3; p++) {
        const int ss = p && t->f->f.half, n = (1 << lg) >> ss ? (1 << lg) >> ss : 1, x = c >> ss, y = (r >> ss) & (15 >> ss);
        memcpy(o->al[p], t->above[p][0] + x, (size_t)n); memcpy(o->ad[p], t->above[p][1] + x, (size_t)n);
        memcpy(o->ll[p], t->left[p][0] + y, (size_t)n);  memcpy(o->ld[p], t->left[p][1] + y, (size_t)n);
    }
}

static void ctx_set(Tile* t, int c, int r, int lg, const Ctx* o) {
    for (int p = 0; p < 3; p++) {
        const int ss = p && t->f->f.half, n = (1 << lg) >> ss ? (1 << lg) >> ss : 1, x = c >> ss, y = (r >> ss) & (15 >> ss);
        memcpy(t->above[p][0] + x, o->al[p], (size_t)n); memcpy(t->above[p][1] + x, o->ad[p], (size_t)n);
        memcpy(t->left[p][0] + y, o->ll[p], (size_t)n);  memcpy(t->left[p][1] + y, o->ld[p], (size_t)n);
    }
}

static void undo(Tile* t, int c, int r, int lg, const Ctx* in) {      /* ready to try the square again */
    ctx_set(t, c, r, lg, in);
    for (int p = 0; p < 3; p++) {
        const int ss = p && t->f->f.half, n = (1 << lg) >> ss, x = (c - t->sx) >> ss, y = (r - t->sy) >> ss;
        for (int j = 0; j < n; j++) memset(&t->done[p][y + 1 + j][x + 1], 0, (size_t)n);
    }
}

/* Keeps or brings back all that a choice of a square left; out: to the copy */
static void copy_all(Tile* t, int c, int r, int lg, uint32_t at, Save* s, bool out) {
    const Frame* f = t->f;
    const int n = 1 << lg;
    for (int p = 0; p < 3; p++) {
        const int ss = p && f->f.half, w = n * 4 >> ss, st = f->rec[p].stride;
        uint16_t* d = f->rec[p].p + (r * 4 >> ss) * st + (c * 4 >> ss);
        for (int y = 0; y < w; y++) { if (out) memcpy(s->px[p] + y * w, d + y * st, (size_t)w * 2u); else memcpy(d + y * st, s->px[p] + y * w, (size_t)w * 2u); }
        int32_t* k = t->coef[p] + (at >> (ss * 2));
        const size_t m = (size_t)(w * w) * 4u;
        if (out) memcpy(s->coef[p], k, m); else memcpy(k, s->coef[p], m);
    }
    for (int y = 0; y < n && r + y < f->mh; y++) {
        Leaf* m = &f->mi[(r + y) * f->mstride + c];
        const size_t w = (size_t)(c + n > f->mw ? f->mw - c : n) * sizeof(Leaf);
        if (out) memcpy(s->mi + y * n, m, w); else memcpy(m, s->mi + y * n, w);
    }
    if (out) ctx_get(t, c, r, lg, &s->out); else ctx_set(t, c, r, lg, &s->out);
}

static int part_ctx(const Tile* t, int c, int r, int lg) {
    const Frame* f = t->f;
    const Leaf*  m = &f->mi[r * f->mstride + c];
    const int a = r > t->y0 && m[-f->mstride].lw < lg, l = c > t->x0 && m[-1].lh < lg;
    return (lg - 1) * 4 + l * 2 + a;
}

static float try_square(Tile* t, int c, int r, int lg, uint32_t at) {
    const Frame* f = t->f;
    const int n = 1 << lg, h = n >> 1;
    if (c >= f->mw || r >= f->mh) return 0;
    Leaf* mi = &f->mi[r * f->mstride + c];
    const uint32_t q = (uint32_t)(n * n * 16) / 4u;
    const bool in = c + h < f->mw && r + h < f->mh && (lg < 4 || f->f.half);       /* no 64s with whole colour */
    float best = 1e30f;
    if (lg == 0) return try_block(t, c, r, 0, 0, at);
    Save* s = &t->save[lg];
    const uint16_t* pf = t->cdf.partition[part_ctx(t, c, r, lg)];
    float pc[4];
    for (int i = 0; i < 4; i++) pc[i] = f->lam * cost(pf, i);
    if (in) {
        ctx_get(t, c, r, lg, &s->in);
        best = try_block(t, c, r, lg, lg, at) + pc[P_NONE];
        if (mi->skip && lg < 4) return best;
        copy_all(t, c, r, lg, at, s, true);
        int   won = P_NONE;
        float j;
        if (lg < 4) for (int k = P_HORZ; k <= P_VERT; k++) {
            undo(t, c, r, lg, &s->in);
            j = pc[k] + try_block(t, c, r, lg - (k == P_VERT), lg - (k == P_HORZ), at);
            if (j < best) j += try_block(t, k == P_VERT ? c + h : c, k == P_HORZ ? r + h : r, lg - (k == P_VERT), lg - (k == P_HORZ), at + 2 * q);
            if (j < best) { best = j; won = k; copy_all(t, c, r, lg, at, s, true); }
        }
        undo(t, c, r, lg, &s->in);
        j = pc[P_SPLIT];
        for (int i = 0; i < 4 && j < best; i++) j += try_square(t, c + (i & 1) * h, r + (i >> 1) * h, lg - 1, at + (uint32_t)i * q);
        if (j < best) { best = j; won = P_SPLIT; }
        else copy_all(t, c, r, lg, at, s, false);
        if (won != P_SPLIT) {                      /* the marks of what is made, as whole */
            for (int p = 0; p < 3; p++) {
                const int ss = p && f->f.half, m = n >> ss, x = (c - t->sx) >> ss, y = (r - t->sy) >> ss;
                for (int k = 0; k < m; k++) memset(&t->done[p][y + 1 + k][x + 1], 1, (size_t)m);
            }
        }
        return best;
    }
    best = 0;
    for (int i = 0; i < 4; i++) best += try_square(t, c + (i & 1) * h, r + (i >> 1) * h, lg - 1, at + (uint32_t)i * q);
    return best;
}

/* ---------------------------------------------------------------- writing */

static void put_block(Tile* t, int c, int r) {
    const Frame* f = t->f;
    const Leaf*  b = &f->mi[r * f->mstride + c];
    Ec*   e = &t->ec;
    Cdf*  k = &t->cdf;
    const int ss = f->f.half, lw = b->lw + 2, lh = b->lh + 2;
    const bool colour = !ss || ((b->lw || (c & 1)) && (b->lh || (r & 1)));
    const bool turned = b->lw + b->lh >= 2 && (b->lw + b->lh >= 3 || (b->lw && b->lh));
    const bool up = r > t->y0, lf = c > t->x0;
    SYM(e, k->skip[(up && b[-f->mstride].skip) + (lf && b[-1].skip)], b->skip, 2);
    SYM(e, k->kf_y[(up ? kModeCtx[b[-f->mstride].y] : 0) * 5 + (lf ? kModeCtx[b[-1].y] : 0)], b->y, 13);
    if (turned && b->y >= M_V && b->y <= M_D67) SYM(e, k->angle[b->y - 1], b->dy + 3, 7);
    if (colour) {
        const bool cfl = lw <= 5 && lh <= 5;
        SYM(e, k->uv_mode[cfl * 13 + b->y], b->uv, cfl ? 14 : 13);
        if (b->uv == M_CFL) {
            const int gu = b->au > 0 ? 2 : b->au < 0, gv = b->av > 0 ? 2 : b->av < 0;
            SYM(e, k->cfl_sign[0], gu * 3 + gv - 1, 8);
            if (gu) SYM(e, k->cfl_alpha[(gu - 1) * 3 + gv], abs(b->au) - 1, 16);
            if (gv) SYM(e, k->cfl_alpha[(gv - 1) * 3 + gu], abs(b->av) - 1, 16);
        }
        if (turned && b->uv >= M_V && b->uv <= M_D67) SYM(e, k->angle[b->uv - 1], b->duv + 3, 7);
    }
    const int ux = (c >> ss) * 4, uy = (r >> ss) * 4;
    int ul = lw - ss, uh = lh - ss;
    if (ul < 2) ul = 2;
    if (uh < 2) uh = 2;
    if (b->skip) {
        keep_ctx(t, 0, c * 4, r * 4, lw, lh, 0, 0);
        if (colour) for (int p = 1; p < 3; p++) keep_ctx(t, p, ux, uy, ul, uh, 0, 0);
        return;
    }
    put_coefs(t, 0, c * 4, r * 4, lw, lh, t->coef[0] + b->coef, b->eob[0], tx_sym(b->tx), b->y);
    const uint32_t ua = ss ? (b->lw && b->lh ? b->coef : b->coef & ~63u) >> 2 : b->coef;
    if (colour) for (int p = 1; p < 3; p++) put_coefs(t, p, ux, uy, ul, uh, t->coef[p] + ua, b->eob[p], 0, 0);
}

static void put_square(Tile* t, int c, int r, int lg) {
    const Frame* f = t->f;
    const int n = 1 << lg, h = n >> 1;
    if (c >= f->mw || r >= f->mh) return;
    const Leaf* b = &f->mi[r * f->mstride + c];
    const bool down = r + h < f->mh, right = c + h < f->mw;
    if (lg == 0) { put_block(t, c, r); return; }
    /* how it is cut shows in the size of its first block */
    const int part = b->lw == lg ? (b->lh == lg ? P_NONE : P_HORZ) : b->lw == lg - 1 && b->lh == lg ? P_VERT : P_SPLIT;
    uint16_t* pf = t->cdf.partition[part_ctx(t, c, r, lg)];
    if (down && right) ec_sym(&t->ec, pf, part, lg == 1 ? 4 : 10, 11);
    else if (down || right) {                      /* cut across or in four: the sum of the cuts of each kind */
        static const uint8_t v[6] = { P_VERT, P_SPLIT, 4, 6, 7, 9 }, d[6] = { P_HORZ, P_SPLIT, 4, 5, 6, 8 };
        const uint8_t* w = right ? v : d;
        int sum = 0;
        for (int i = 0; i < (lg == 1 ? 2 : 6); i++) sum += (w[i] ? pf[w[i] - 1] : 32768) - pf[w[i]];
        ec_put(&t->ec, (unsigned)sum, 0, 0);       /* always in four */
    }
    if (part == P_NONE) put_block(t, c, r);
    else if (part == P_HORZ) { put_block(t, c, r); put_block(t, c, r + h); }
    else if (part == P_VERT) { put_block(t, c, r); put_block(t, c + h, r); }
    else for (int i = 0; i < 4; i++) put_square(t, c + (i & 1) * h, r + (i >> 1) * h, lg - 1);
}

static void clear_done(Tile* t) {
    for (int p = 0; p < 3; p++) {
        const int ss = p && t->f->f.half, n = 16 >> ss, w = (t->x1 - t->sx) >> ss, h = (t->y1 - t->sy) >> ss;
        memset(t->done[p], 0, sizeof t->done[p]);
        for (int x = -1; x <= n; x++) t->done[p][0][x + 1] = x < w;
        for (int y = 0; y < n; y++) t->done[p][y + 1][0] = y < h;
    }
}

static void tile_run(void* ctx, int i) {
    Frame* f = (Frame*)ctx;
    Tile*  t = &f->tile[i];
    Ctx    in[2];
    t->cdf = f->start;
    ec_start(&t->ec);
    for (int p = 0; p < 3; p++) for (int k = 0; k < 2; k++) memset(t->above[p][k], 0, (size_t)f->mw + 32u);
    for (t->sy = t->y0; t->sy < t->y1; t->sy += 16) {
        memset(t->left, 0, sizeof t->left);
        for (t->sx = t->x0; t->sx < t->x1; t->sx += 16) {
            costs(&t->cdf, t->cost);
            clear_done(t);
            ctx_get(t, t->sx, t->sy, 4, &in[0]);
            try_square(t, t->sx, t->sy, 4, 0);
            ctx_set(t, t->sx, t->sy, 4, &in[0]);
            put_square(t, t->sx, t->sy, 4);
        }
    }
    t->size = ec_end(&t->ec);
    t->ok = !t->ec.bad;
}

/* ---------------------------------------------------------------- headers */

int rata_av1_level(int w, int h, double fps) {
    static const struct { uint8_t idx; uint32_t area, w, h; double rate; } k[] = {
        { 0, 147456, 2048, 1152, 4423680 },        { 1, 278784, 2816, 1584, 8363520 },        { 4, 665856, 4352, 2448, 19975680 },
        { 5, 1065024, 5504, 3096, 31950720 },      { 8, 2359296, 6144, 3456, 70778880 },      { 9, 2359296, 6144, 3456, 141557760 },
        { 12, 8912896, 8192, 4352, 267386880 },    { 13, 8912896, 8192, 4352, 534773760 },    { 14, 8912896, 8192, 4352, 1069547520 },
        { 16, 35651584, 16384, 8704, 1069547520 }, { 17, 35651584, 16384, 8704, 2139095040 }, { 18, 35651584, 16384, 8704, 4278190080.0 } };
    const double a = (double)w * h;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (a <= k[i].area && (uint32_t)w <= k[i].w && (uint32_t)h <= k[i].h && a * fps <= k[i].rate) return k[i].idx;
    return 31;                                     /* without limits */
}

static void put_seq(Bw* b, const RataAv1Format* f, int level) {
    put(b, f->half ? 0 : 1, 3);
    put(b, 3, 2);                                  /* a still picture, short header */
    put(b, (uint32_t)level, 5);
    av1_put_size(b, f->w, f->h);
    put(b, 0, 3);                                  /* squares of 64, no filtered guesses */
    put(b, 0, 3);                                  /* no change of size, cdef or restoration */
    av1_put_colour(b, f->bits, f->half, f->prim, f->trc, f->matrix, f->full);
    put(b, 0, 1);                                  /* no grain */
    put(b, 1, 1);
    pad(b);
}

/* Tiles of about 512 x 256, at most 4096 wide */
static bool make_tiles(Frame* f) {
    const int sc = (f->mw + 15) >> 4, sr = (f->mh + 15) >> 4;
    int lc = log2_up(64, sc), lr = 0;
    while (lc < 6 && (sc >> (lc + 1)) >= 7) lc++;
    const int least = log2_up(2304, sc * sr) - lc;
    while (lr < 6 && ((sr >> (lr + 1)) >= 4 || lr < least)) lr++;
    const int tw = (sc + (1 << lc) - 1) >> lc, th = (sr + (1 << lr) - 1) >> lr;
    f->cols = (sc + tw - 1) / tw;
    f->rows = (sr + th - 1) / th;
    f->lcols = lc;
    f->lrows = lr;
    f->tile = (Tile*)calloc((size_t)(f->cols * f->rows), sizeof(Tile));
    if (!f->tile) return false;
    for (int i = 0; i < f->cols * f->rows; i++) {
        Tile* t = &f->tile[i];
        t->f = f;
        t->x0 = i % f->cols * tw * 16;
        t->y0 = i / f->cols * th * 16;
        t->x1 = t->x0 + tw * 16 < f->mw ? t->x0 + tw * 16 : f->mw;
        t->y1 = t->y0 + th * 16 < f->mh ? t->y0 + th * 16 : f->mh;
        t->cost = (Cost*)malloc(sizeof(Cost));
        t->save = (Save*)malloc(5 * sizeof(Save));
        bool ok = t->cost && t->save;
        for (int p = 0; p < 3; p++) {
            ok = (t->coef[p] = (int32_t*)malloc(4096 * 4)) != NULL && ok;
            for (int k = 0; k < 2; k++) ok = (t->above[p][k] = (uint8_t*)malloc((size_t)f->mw + 32u)) != NULL && ok;
        }
        if (!ok) return false;
    }
    return true;
}

static void put_frame(Bw* b, const Frame* f) {
    put(b, 0, 1);                                  /* probabilities learn */
    put(b, 0, 1);                                  /* no tools for drawn pictures */
    put(b, 0, 1);                                  /* shown at its own size */
    av1_put_tiles(b, f->mw, f->mh, f->lcols, f->lrows, 0);
    /* steps */
    put(b, (uint32_t)f->q, 8);
    put(b, 0, 1);
    put(b, 0, 2);
    put(b, 0, 1);
    put(b, 0, 1);                                  /* no segments */
    put(b, 0, 1);                                  /* the same step everywhere */
    /* edges of the blocks: softened by how coarse the steps are */
    int lf = f->f.bits > 8 ? (int)(((int64_t)f->qac * 20723 + 4060632 + (1 << 19)) >> 20) - 4 : (f->qac * 17563 - 421574 + (1 << 17)) >> 18;
    lf = lf < 0 ? 0 : lf > 63 ? 63 : lf;
    put(b, (uint32_t)lf, 6);
    put(b, (uint32_t)lf, 6);
    if (lf) { put(b, (uint32_t)lf, 6); put(b, (uint32_t)lf, 6); }
    put(b, 0, 3);
    put(b, 0, 1);
    put(b, 0, 1);                                  /* each block, one transform */
    put(b, 1, 1);                                  /* the short list of transforms */
}

/* ---------------------------------------------------------------- a picture */

static void frame_free(Frame* f) {
    for (int p = 0; p < 3; p++) { free(f->src[p].p); free(f->rec[p].p); }
    if (f->tile) for (int i = 0; i < f->cols * f->rows; i++) {
        Tile* t = &f->tile[i];
        for (int p = 0; p < 3; p++) { free(t->coef[p]); free(t->above[p][0]); free(t->above[p][1]); }
        free(t->cost);
        free(t->save);
        free(t->ec.buf);
    }
    free(f->tile);
    free(f->mi);
    free(f);
}

static bool plane_make(Plane* p, int w, int h) {
    p->w = (w + 63) & ~63;
    p->h = (h + 63) & ~63;
    p->stride = p->w + 64;
    p->p = (uint16_t*)malloc((size_t)p->stride * (size_t)(p->h + 1) * 2u);
    return p->p != NULL;
}

static void plane_load(Plane* p, const uint16_t* s, int w, int h) {
    for (int y = 0; y < p->h; y++) {
        uint16_t* d = p->p + y * p->stride;
        memcpy(d, s + (size_t)(y < h ? y : h - 1) * (size_t)w, (size_t)w * 2u);
        for (int x = w; x < p->w; x++) d[x] = d[w - 1];
    }
}

bool rata_av1_still(const RataAv1Format* fm, const uint16_t* const px[3], int q, uint8_t** out, size_t* nout, size_t* nseq) {
    *out = NULL;
    if (fm->w < 1 || fm->h < 1 || fm->w > 65536 || fm->h > 65536 || (fm->bits != 8 && fm->bits != 10)) return false;
    av1_prepare();
    Frame* f = (Frame*)calloc(1, sizeof(Frame));
    if (!f) return false;
    f->f = *fm;
    f->mw = (fm->w + 7) >> 3 << 1;
    f->mh = (fm->h + 7) >> 3 << 1;
    f->mstride = f->mw + 16;
    f->mi = (Leaf*)calloc((size_t)f->mstride * (size_t)(f->mh + 16), sizeof(Leaf));
    f->q = q < 1 ? 1 : q > 255 ? 255 : q;
    f->qdc = av1_dc_q(f->q, fm->bits);
    f->qac = av1_ac_q(f->q, fm->bits);
    f->lam = 0.11f * (float)f->qac * (float)f->qac / 64.0f;
    av1_cdf_start(&f->start, f->q);
    bool ok = f->mi != NULL;
    for (int p = 0; p < 3 && ok; p++) {
        const int ss = p && fm->half, w = (fm->w + ss) >> ss, h = (fm->h + ss) >> ss;
        ok = plane_make(&f->src[p], w, h) && plane_make(&f->rec[p], w, h);
        if (ok) plane_load(&f->src[p], px[p], w, h);
    }
    ok = ok && make_tiles(f);
    const int tiles = ok ? f->cols * f->rows : 0;
    Pool* pool = ok ? av1_pool_open(tiles < 64 ? tiles : 64) : NULL;
    ok = ok && pool;
    if (ok) av1_pool_run(pool, tile_run, f, tiles);
    av1_pool_close(pool);
    size_t all = 0;
    for (int i = 0; i < tiles; i++) { ok = ok && f->tile[i].ok; all += f->tile[i].size + 4u; }
    uint8_t* o = ok ? (uint8_t*)calloc(all + 512u, 1) : NULL;
    if (o) {
        Bw b = { o + 2, 128, 0, 0 };
        put_seq(&b, fm, rata_av1_level(fm->w, fm->h, 1));
        o[0] = 1 << 3 | 2;
        o[1] = (uint8_t)b.n;
        size_t at = b.n + 2;
        *nseq = at;
        o[at] = 6 << 3 | 2;
        uint8_t* body = o + at + 6;                /* the length in 5 bytes */
        Bw h = { body, 256, 0, 0 };
        put_frame(&h, f);
        pad(&h);
        if (tiles > 1) { put(&h, 0, 1); pad(&h); }
        size_t n = h.n;
        for (int i = 0; i < tiles; i++) {
            const Tile* t = &f->tile[i];
            if (i < tiles - 1) { const uint32_t v = (uint32_t)(t->size - 1); memcpy(body + n, &v, 4); n += 4; }
            for (size_t k = 0; k < t->size; k++) body[n + k] = (uint8_t)t->ec.buf[k];
            n += t->size;
        }
        leb(o + at + 1, n, 5);
        *out = o;
        *nout = at + 6 + n;
    }
    frame_free(f);
    return o != NULL;
}
