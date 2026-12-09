#include "media/rata_av1_core.h"
#include "media/rata_av1_tab.h"

#include <windows.h>
#include <immintrin.h>
#include <math.h>
#include <stdlib.h>

/* ---------------------------------------------------------------- arithmetic coder */

void ec_room(Ec* e) {
    if (e->n + 8 <= e->cap) return;
    const size_t cap = e->cap ? e->cap * 2 : 1 << 16;
    uint16_t* p = (uint16_t*)realloc(e->buf, cap * 2u);
    if (!p) { e->bad = true; e->n = 0; return; }
    e->buf = p;
    e->cap = cap;
}

size_t ec_end(Ec* e) {
    int c = e->cnt, s = 10 + c;
    const uint32_t m = 0x3fff;
    uint32_t v = ((e->low + m) & ~m) | (m + 1u);
    ec_room(e);
    if (e->bad) return 0;
    if (s > 0) {
        uint32_t k = (1u << (c + 16)) - 1u;
        do {
            e->buf[e->n++] = (uint16_t)(v >> (c + 16));
            v &= k;
            s -= 8;
            c -= 8;
            k >>= 8;
        } while (s > 0);
    }
    uint32_t carry = 0;
    for (size_t i = e->n; i-- > 0;) { carry += e->buf[i]; e->buf[i] = (uint16_t)(carry & 255u); carry >>= 8; }
    return e->n;
}

/* ---------------------------------------------------------------- probabilities */

static void cdf_load(uint16_t* d, const uint16_t* s, int rows, int cols) {
    for (int r = 0; r < rows; r++, d += cols + 2, s += cols) {
        memcpy(d, s, (size_t)cols * 2u);
        d[cols] = d[cols + 1] = 0;
    }
}

void av1_cdf_start(Cdf* c, int q) {
    const int set = q <= 20 ? 0 : q <= 60 ? 1 : q <= 120 ? 2 : 3;
#define X(name, rows, cols, per) cdf_load((uint16_t*)((char*)c + offsetof(Cdf, name)), kAv1_##name + (per ? set * (rows) * (cols) : 0), rows, cols);
    CDFS(X)
#undef X
    static const uint16_t sign = 16384, class0_fr[6] = { 16384, 8192, 6144, 20480, 11520, 8640 }, fr[3] = { 24576, 15360, 11520 };
    for (int i = 0; i < 2; i++) {
        MvCdf* m = &c->mv[i];
        cdf_load(m->sign, &sign, 1, 1);
        cdf_load(m->cls, kAv1_mv_class, 1, 10);
        cdf_load(m->class0, kAv1_mv_class0, 1, 1);
        cdf_load(m->bits[0], kAv1_mv_bits, 10, 1);
        cdf_load(m->class0_fr[0], class0_fr, 2, 3);
        cdf_load(m->fr, fr, 1, 3);
    }
}

void av1_cdf_rest(Cdf* c) {
#define X(name, rows, cols, per) for (int i = 0; i < (rows); i++) c->name[i][(cols) + 1] = 0;
    CDFS(X)
#undef X
    for (int i = 0; i < 2; i++) {
        MvCdf* m = &c->mv[i];
        m->sign[2] = m->cls[11] = m->class0[2] = m->fr[4] = m->class0_fr[0][4] = m->class0_fr[1][4] = 0;
        for (int k = 0; k < 10; k++) m->bits[k][2] = 0;
    }
}

/* ---------------------------------------------------------------- transforms */

typedef int32_t I8 __attribute__((vector_size(32)));
typedef float   F8 __attribute__((vector_size(32)));

/* A transform as steps of two numbers; backwards and turned round it is the forward one */
typedef struct Op { uint8_t a, b, mul; int16_t m[4]; float f[4]; } Op;       /* a' = m0 a + m1 b, b' = m2 a + m3 b */
typedef struct Prog { int n, ops; uint8_t in[64], out[64]; int8_t neg[64]; Op op[640]; } Prog;

static Prog g_dct[7], g_adst[5];                 /* by log2 of the length */

static int cos128(int a) { return (int)lround(4096.0 * cos(a * 3.14159265358979323846 / 128.0)); }

static void op_b(Prog* p, int a, int b, int ang, int flip) {
    const int c = cos128(ang), s = cos128(ang - 64);
    Op* o = &p->op[p->ops++];
    o->a = (uint8_t)a; o->b = (uint8_t)b; o->mul = 1;
    const int m[4] = { c, -s, s, c };
    for (int i = 0; i < 4; i++) { o->m[i] = (int16_t)m[flip ? i ^ 2 : i]; o->f[i] = (float)o->m[i] / 4096.0f; }
}

static void op_h(Prog* p, int a, int b, int flip) {
    Op* o = &p->op[p->ops++];
    if (flip) { const int t = a; a = b; b = t; }
    o->a = (uint8_t)a; o->b = (uint8_t)b; o->mul = 0;
    o->m[0] = o->m[1] = o->m[2] = 1;
    o->m[3] = -1;
}

static int brev(int n, int x) { int r = 0; for (int i = 0; i < n; i++) r |= (x >> i & 1) << (n - 1 - i); return r; }

static void make_dct(Prog* p, int n) {
    p->n = 1 << n;
    for (int i = 0; i < p->n; i++) { p->in[i] = (uint8_t)brev(n, i); p->out[i] = (uint8_t)i; p->neg[i] = 0; }
    int i, j;
    if (n == 6) for (i = 0; i < 16; i++) op_b(p, 32 + i, 63 - i, 63 - 4 * brev(4, i), 0);
    if (n >= 5) for (i = 0; i < 8; i++) op_b(p, 16 + i, 31 - i, 6 + (brev(3, 7 - i) << 3), 0);
    if (n == 6) for (i = 0; i < 16; i++) op_h(p, 32 + i * 2, 33 + i * 2, i & 1);
    if (n >= 4) for (i = 0; i < 4; i++) op_b(p, 8 + i, 15 - i, 12 + (brev(2, 3 - i) << 4), 0);
    if (n >= 5) for (i = 0; i < 8; i++) op_h(p, 16 + 2 * i, 17 + 2 * i, i & 1);
    if (n == 6) for (i = 0; i < 4; i++) for (j = 0; j < 2; j++) op_b(p, 62 - i * 4 - j, 33 + i * 4 + j, 60 - 16 * brev(2, i) + 64 * j, 1);
    if (n >= 3) for (i = 0; i < 2; i++) op_b(p, 4 + i, 7 - i, 56 - 32 * i, 0);
    if (n >= 4) for (i = 0; i < 4; i++) op_h(p, 8 + 2 * i, 9 + 2 * i, i & 1);
    if (n >= 5) for (i = 0; i < 2; i++) for (j = 0; j < 2; j++) op_b(p, 30 - 4 * i - j, 17 + 4 * i + j, 24 + (j << 6) + ((1 - i) << 5), 1);
    if (n == 6) for (i = 0; i < 8; i++) for (j = 0; j < 2; j++) op_h(p, 32 + i * 4 + j, 35 + i * 4 - j, i & 1);
    for (i = 0; i < 2; i++) op_b(p, 2 * i, 2 * i + 1, 32 + 16 * i, 1 - i);
    if (n >= 3) for (i = 0; i < 2; i++) op_h(p, 4 + 2 * i, 5 + 2 * i, i);
    if (n >= 4) for (i = 0; i < 2; i++) op_b(p, 14 - i, 9 + i, 48 + 64 * i, 1);
    if (n >= 5) for (i = 0; i < 4; i++) for (j = 0; j < 2; j++) op_h(p, 16 + 4 * i + j, 19 + 4 * i - j, i & 1);
    if (n == 6) for (i = 0; i < 2; i++) for (j = 0; j < 4; j++) op_b(p, 61 - i * 8 - j, 34 + i * 8 + j, 56 - i * 32 + (j >> 1) * 64, 1);
    for (i = 0; i < 2; i++) op_h(p, i, 3 - i, 0);
    if (n >= 3) op_b(p, 6, 5, 32, 1);
    if (n >= 4) for (i = 0; i < 2; i++) for (j = 0; j < 2; j++) op_h(p, 8 + 4 * i + j, 11 + 4 * i - j, i);
    if (n >= 5) for (i = 0; i < 4; i++) op_b(p, 29 - i, 18 + i, 48 + (i >> 1) * 64, 1);
    if (n == 6) for (i = 0; i < 4; i++) for (j = 0; j < 4; j++) op_h(p, 32 + 8 * i + j, 39 + 8 * i - j, i & 1);
    if (n >= 3) for (i = 0; i < 4; i++) op_h(p, i, 7 - i, 0);
    if (n >= 4) for (i = 0; i < 2; i++) op_b(p, 13 - i, 10 + i, 32, 1);
    if (n >= 5) for (i = 0; i < 2; i++) for (j = 0; j < 4; j++) op_h(p, 16 + 8 * i + j, 23 + 8 * i - j, i);
    if (n == 6) for (i = 0; i < 8; i++) op_b(p, 59 - i, 36 + i, i < 4 ? 48 : 112, 1);
    if (n >= 4) for (i = 0; i < 8; i++) op_h(p, i, 15 - i, 0);
    if (n >= 5) for (i = 0; i < 4; i++) op_b(p, 27 - i, 20 + i, 32, 1);
    if (n == 6) for (i = 0; i < 8; i++) { op_h(p, 32 + i, 47 - i, 0); op_h(p, 48 + i, 63 - i, 1); }
    if (n >= 5) for (i = 0; i < 16; i++) op_h(p, i, 31 - i, 0);
    if (n == 6) for (i = 0; i < 8; i++) op_b(p, 55 - i, 40 + i, 32, 1);
    if (n == 6) for (i = 0; i < 32; i++) op_h(p, i, 63 - i, 0);
}

static void make_adst(Prog* p, int n) {            /* n 3 or 4; the one of 4 is written out below */
    static const int8_t k8[8] = { 0, -4, 6, -2, 3, -7, 5, -1 }, k16[16] = { 0, -8, 12, -4, 6, -14, 10, -2, 3, -11, 15, -7, 5, -13, 9, -1 };
    int i, j;
    p->n = 1 << n;
    for (i = 0; i < p->n; i++) {
        const int o = n == 3 ? k8[i] : k16[i];
        p->in[i] = (uint8_t)(i & 1 ? i - 1 : p->n - 1 - i);
        p->out[i] = (uint8_t)abs(o);
        p->neg[i] = o < 0;
    }
    if (n == 3) {
        for (i = 0; i < 4; i++) op_b(p, 2 * i, 2 * i + 1, 60 - 16 * i, 1);
        for (i = 0; i < 4; i++) op_h(p, i, 4 + i, 0);
        for (i = 0; i < 2; i++) op_b(p, 4 + 3 * i, 5 + i, 48 - 32 * i, 1);
        for (i = 0; i < 2; i++) for (j = 0; j < 2; j++) op_h(p, 4 * j + i, 2 + 4 * j + i, 0);
        for (i = 0; i < 2; i++) op_b(p, 2 + 4 * i, 3 + 4 * i, 32, 1);
        return;
    }
    for (i = 0; i < 8; i++) op_b(p, 2 * i, 2 * i + 1, 62 - 8 * i, 1);
    for (i = 0; i < 8; i++) op_h(p, i, 8 + i, 0);
    for (i = 0; i < 2; i++) { op_b(p, 8 + 2 * i, 9 + 2 * i, 56 - 32 * i, 1); op_b(p, 13 + 2 * i, 12 + 2 * i, 8 + 32 * i, 1); }
    for (i = 0; i < 4; i++) for (j = 0; j < 2; j++) op_h(p, 8 * j + i, 4 + 8 * j + i, 0);
    for (j = 0; j < 2; j++) { op_b(p, 4 + 8 * j, 5 + 8 * j, 48, 1); op_b(p, 7 + 8 * j, 6 + 8 * j, 16, 1); }
    for (i = 0; i < 2; i++) for (j = 0; j < 4; j++) op_h(p, 4 * j + i, 2 + 4 * j + i, 0);
    for (i = 0; i < 4; i++) op_b(p, 2 + 4 * i, 3 + 4 * i, 32, 1);
}

enum { K_DCT = 0, K_ADST, K_ID };                  /* one direction */
enum { S1 = 1321, S2 = 2482, S3 = 3344, S4 = 3803 };

static int kind_v(int t) { return t == T_ID ? K_ID : t == T_ADST_DCT || t == T_ADST ? K_ADST : K_DCT; }
static int kind_h(int t) { return t == T_ID ? K_ID : t == T_DCT_ADST || t == T_ADST ? K_ADST : K_DCT; }

static int row_shift(int lw, int lh) {
    const int s = lw + lh;                        /* 4x4 4x8: 0; 8x8 4x16 8x16 16x32 32x64: 1; the rest 2 */
    if (lw == lh) return lw == 2 ? 0 : lw == 3 ? 1 : 2;
    if (abs(lw - lh) == 1) return s == 5 ? 0 : 1;
    return s == 6 ? 1 : 2;
}

/* Between two pixels, by sixteenths; the second set for blocks of 4 */
static const int8_t kTaps[2][16][8] = {
    { { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 2, -6, 126, 8, -2, 0, 0 }, { 0, 2, -10, 122, 18, -4, 0, 0 }, { 0, 2, -12, 116, 28, -8, 2, 0 },
      { 0, 2, -14, 110, 38, -10, 2, 0 }, { 0, 2, -14, 102, 48, -12, 2, 0 }, { 0, 2, -16, 94, 58, -12, 2, 0 }, { 0, 2, -14, 84, 66, -12, 2, 0 },
      { 0, 2, -14, 76, 76, -14, 2, 0 }, { 0, 2, -12, 66, 84, -14, 2, 0 }, { 0, 2, -12, 58, 94, -16, 2, 0 }, { 0, 2, -12, 48, 102, -14, 2, 0 },
      { 0, 2, -10, 38, 110, -14, 2, 0 }, { 0, 2, -8, 28, 116, -12, 2, 0 }, { 0, 0, -4, 18, 122, -10, 2, 0 }, { 0, 0, -2, 8, 126, -6, 2, 0 } },
    { { 0, 0, 0, 0, 0, 0, 0, 0 }, { 0, 0, -4, 126, 8, -2, 0, 0 }, { 0, 0, -8, 122, 18, -4, 0, 0 }, { 0, 0, -10, 116, 28, -6, 0, 0 },
      { 0, 0, -12, 110, 38, -8, 0, 0 }, { 0, 0, -12, 102, 48, -10, 0, 0 }, { 0, 0, -14, 94, 58, -10, 0, 0 }, { 0, 0, -12, 84, 66, -10, 0, 0 },
      { 0, 0, -12, 76, 76, -12, 0, 0 }, { 0, 0, -10, 66, 84, -12, 0, 0 }, { 0, 0, -10, 58, 94, -14, 0, 0 }, { 0, 0, -10, 48, 102, -12, 0, 0 },
      { 0, 0, -8, 38, 110, -12, 0, 0 }, { 0, 0, -6, 28, 116, -10, 0, 0 }, { 0, 0, -4, 18, 122, -8, 0, 0 }, { 0, 0, -2, 8, 126, -4, 0, 0 } }
};

#define WIDE 0
#define K(n) n##_
#include "media/rata_av1_kern.inc"
#undef WIDE
#undef K
#pragma GCC push_options
#pragma GCC target("avx2")
#define WIDE 1
#define K(n) n##_wide
#include "media/rata_av1_kern.inc"
#undef WIDE
#undef K
#pragma GCC pop_options

Kern av1_kern;

/* ---------------------------------------------------------------- order of the numbers */

Scan av1_scan[4][4];

static void make_scan(Scan* s, int lw, int lh) {
    const int w = 1 << lw, h = 1 << lh;
    int n = 0;
    for (int d = 0; d < w + h - 1; d++) {
        /* squares go up and down by turns; the others always the same way */
        const bool up = w == h ? (d & 1) != 0 : w < h;
        for (int k = 0; k <= d; k++) {
            const int y = up ? k : d - k, x = d - y;
            if (x >= w || y >= h) continue;
            const int o = x + y == 0 ? 0 : w < h && y < 2 ? 11 : w > h && x < 2 ? 16 : x + y < 2 ? 1 : x + y < 4 ? 6 : 21;
            s->pos[n] = (uint16_t)(y * w + x);
            s->at[n] = (uint16_t)(y * (w + 4) + x);
            s->off[n] = (uint8_t)o;
            s->mag[n++] = (uint8_t)(x + y == 0 ? 0 : x < 2 && y < 2 ? 7 : 14);
        }
    }
}

float av1_bits[4097];
static LONG g_ready;

void av1_prepare(void) {
    if (InterlockedCompareExchange(&g_ready, 1, 0) != 0) { while (g_ready != 2) Sleep(0); return; }
    for (int n = 2; n <= 6; n++) make_dct(&g_dct[n], n);
    for (int n = 3; n <= 4; n++) make_adst(&g_adst[n], n);
    for (int a = 0; a < 4; a++) for (int b = 0; b < 4; b++) if (abs(a - b) < 3) make_scan(&av1_scan[a][b], a + 2, b + 2);
    for (int i = 0; i <= 4096; i++) av1_bits[i] = (float)(12.0 - log2(i ? i : 0.5));
    const bool wide = __builtin_cpu_supports("avx2");
#define W(n) av1_kern.n = wide ? n##_wide : n##_;
    W(forward) W(inverse) W(hard) W(minus) W(sad) W(spread) W(quant) W(move)
#undef W
    MemoryBarrier();
    g_ready = 2;
}

/* ---------------------------------------------------------------- the numbers of a block */

void av1_put_coefs(Ec* e, Cdf* f, bool colour, int lw, int lh, const int32_t* lev, int eob, int sign, int* level, int* dc) {
    const int sc = size_ctx(lw, lh), pt = colour, cw = lw > 5 ? 5 : lw, ch = lh > 5 ? 5 : lh, S = (1 << cw) + 4;
    const Scan* s = &av1_scan[cw - 2][ch - 2];
    const int cl = eob_class(eob);
    switch (cw + ch - 4) {
        case 0: SYM(e, f->eob16[pt * 2], cl - 1, 5); break;
        case 1: SYM(e, f->eob32[pt * 2], cl - 1, 6); break;
        case 2: SYM(e, f->eob64[pt * 2], cl - 1, 7); break;
        case 3: SYM(e, f->eob128[pt * 2], cl - 1, 8); break;
        case 4: SYM(e, f->eob256[pt * 2], cl - 1, 9); break;
        case 5: SYM(e, f->eob512[pt * 2], cl - 1, 10); break;
        default: SYM(e, f->eob1024[pt * 2], cl - 1, 11); break;
    }
    if (cl >= 3) {
        const int es = cl - 3, rest = eob - (1 << (cl - 2)) - 1;
        SYM(e, f->eob_extra[(sc * 2 + pt) * 9 + es], rest >> es & 1, 2);
        ec_bits(e, (uint32_t)rest & ((1u << es) - 1u), es);
    }
    uint8_t m[36 * 36 + 8];
    const int n = 1 << (cw + ch), q1 = n >> 3, q2 = n >> 2, bc = sc < 3 ? sc : 3;
    memset(m, 0, (size_t)(((1 << ch) + 4) * S));
    for (int i = eob - 1; i >= 0; i--) {
        const int v = abs(lev[s->pos[i]]);
        uint8_t*  b = m + s->at[i];
        if (i == eob - 1) SYM(e, f->base_eob[(sc * 2 + pt) * 4 + (i == 0 ? 0 : i <= q1 ? 1 : i <= q2 ? 2 : 3)], (v < 3 ? v : 3) - 1, 3);
        else {
            int bx = (b[1] < 3 ? b[1] : 3) + (b[S] < 3 ? b[S] : 3) + (b[S + 1] < 3 ? b[S + 1] : 3) + (b[2] < 3 ? b[2] : 3) + (b[2 * S] < 3 ? b[2 * S] : 3);
            bx = (bx + 1) >> 1;
            SYM(e, f->base[(sc * 2 + pt) * 42 + (i ? (bx > 4 ? 4 : bx) + s->off[i] : 0)], v < 3 ? v : 3, 4);
        }
        if (v > 2) {
            int rx = (b[1] + b[S] + b[S + 1] + 1) >> 1;
            uint16_t (*row)[5] = &f->br[(bc * 2 + pt) * 21 + (rx > 6 ? 6 : rx) + s->mag[i]];
            for (int k = 0, left = v - 3; k < 4; k++, left -= 3) { SYM(e, *row, left > 3 ? 3 : left, 4); if (left < 3) break; }
        }
        b[0] = (uint8_t)(v > 15 ? 15 : v);
    }
    int sum = 0, first = 0;
    for (int i = 0; i < eob; i++) {
        const int l = lev[s->pos[i]], v = abs(l);
        if (!v) continue;
        if (i == 0) { SYM(e, f->dc_sign[pt * 3 + sign], l < 0, 2); first = l < 0 ? 1 : 2; }
        else ec_bits(e, l < 0, 1);
        if (v > 14) {
            const uint32_t g = (uint32_t)(v - 14);
            const int len = lg2(g);
            ec_bits(e, 0, len);
            ec_bits(e, g, len + 1);
        }
        sum += v > 63 ? 63 : v;
    }
    *level = sum > 63 ? 63 : sum;
    *dc = first;
}

/* ---------------------------------------------------------------- guesses from the neighbours */

static const int16_t  kAngle[9] = { 0, 90, 180, 45, 135, 113, 157, 203, 67 };

static int slope(int a) {                          /* of an angle of 3 to 87 */
    static const uint8_t k[27] = { 3, 6, 9, 14, 17, 20, 23, 26, 29, 32, 36, 39, 42, 45, 48, 51, 54, 58, 61, 64, 67, 70, 73, 76, 81, 84, 87 };
    static const uint16_t v[27] = { 1023, 547, 372, 273, 215, 178, 151, 132, 116, 102, 90, 80, 71, 64, 57, 51, 45, 40, 35, 31, 27, 23, 19, 15, 11, 7, 3 };
    for (int i = 0; i < 27; i++) if (k[i] == a) return v[i];
    return 64;
}

static const uint8_t kSmooth[60] = {               /* 4, 8, 16, 32 */
    255, 149, 85, 64, 255, 197, 146, 105, 73, 50, 37, 32, 255, 225, 196, 170, 145, 123, 102, 84, 68, 54, 43, 33, 26, 20, 17, 16,
    255, 240, 225, 210, 196, 182, 169, 157, 145, 133, 122, 111, 101, 92, 83, 74, 66, 59, 52, 45, 39, 34, 29, 25, 21, 17, 14, 12, 10, 9, 8, 8 };
static const uint8_t kSmooth64[64] = {
    255, 248, 240, 233, 225, 218, 210, 203, 196, 189, 182, 176, 169, 163, 156, 150, 144, 138, 133, 127, 121, 116, 111, 106, 101, 96, 91, 86, 82, 77, 73, 69,
    65, 61, 57, 54, 50, 47, 44, 41, 38, 35, 32, 29, 27, 25, 22, 20, 18, 16, 15, 13, 12, 10, 9, 8, 7, 6, 6, 5, 5, 4, 4, 4 };
static const uint8_t* smooth_w(int lg) { return lg == 6 ? kSmooth64 : kSmooth + (lg == 2 ? 0 : lg == 3 ? 4 : lg == 4 ? 12 : 28); }

void av1_guess(const Edge* e, int mode, int turn, int lw, int lh, int bits, uint16_t* d) {
    const int w = 1 << lw, h = 1 << lh;
    const uint16_t *a = e->a, *l = e->l;
    if (mode == M_DC || mode == M_CFL) {
        int s = 0, n = 0;
        if (e->ha || (!e->ha && !e->hl)) { for (int i = 0; i < w; i++) s += a[i]; n += w; }
        if (e->hl) { for (int i = 0; i < h; i++) s += l[i]; n += h; }
        const uint16_t v = (uint16_t)(!e->ha && !e->hl ? 1 << (bits - 1) : (s + (n >> 1)) / n);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) d[y * 64 + x] = v;
    } else if (mode == M_PAETH) {
        const int c = a[-1];
        for (int y = 0; y < h; y++) {
            const int L = l[y];
            for (int x = 0; x < w; x++) {
                const int A = a[x], pl = abs(A - c), pa = abs(L - c), pc = abs(A + L - 2 * c);
                d[y * 64 + x] = (uint16_t)(pl <= pa && pl <= pc ? L : pa <= pc ? A : c);
            }
        }
    } else if (mode >= M_SMOOTH) {
        const uint8_t *wv = smooth_w(lh), *wh = smooth_w(lw);
        const int bl = l[h - 1], tr = a[w - 1];
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
            const int v = wv[y] * a[x] + (256 - wv[y]) * bl, k = wh[x] * l[y] + (256 - wh[x]) * tr;
            d[y * 64 + x] = (uint16_t)(mode == M_SMOOTH ? (v + k + 256) >> 9 : ((mode == M_SMOOTH_V ? v : k) + 128) >> 8);
        }
    } else {
        const int ang = kAngle[mode] + 3 * turn;
        if (ang == 90) { for (int y = 0; y < h; y++) memcpy(d + y * 64, a, (size_t)w * 2u); }
        else if (ang == 180) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) d[y * 64 + x] = l[y]; }
        else if (ang < 90) {
            const int dx = slope(ang), m = w + h - 1;
            for (int y = 0; y < h; y++) {
                const int i = (y + 1) * dx, s = i >> 1 & 31;
                int b = i >> 6;
                for (int x = 0; x < w; x++, b++) d[y * 64 + x] = b < m ? (uint16_t)((a[b] * (32 - s) + a[b + 1] * s + 16) >> 5) : a[m];
            }
        } else if (ang > 180) {
            const int dy = slope(270 - ang), m = w + h - 1;
            for (int x = 0; x < w; x++) {
                const int i = (x + 1) * dy, s = i >> 1 & 31;
                int b = i >> 6;
                for (int y = 0; y < h; y++, b++) d[y * 64 + x] = b < m ? (uint16_t)((l[b] * (32 - s) + l[b + 1] * s + 16) >> 5) : l[m];
            }
        } else {
            const int dx = slope(180 - ang), dy = slope(ang - 90);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
                int i = x * 64 - (y + 1) * dx, b = i >> 6, s;
                const uint16_t* r = a;
                if (b < -1) { i = y * 64 - (x + 1) * dy; b = i >> 6; r = l; }
                s = i >> 1 & 31;
                d[y * 64 + x] = (uint16_t)((r[b] * (32 - s) + r[b + 1] * s + 16) >> 5);
            }
        }
    }
}

/* ---------------------------------------------------------------- headers */

int av1_dc_q(int q, int bits) { return bits > 8 ? kAv1_dc10[q] : kAv1_dc8[q]; }
int av1_ac_q(int q, int bits) { return bits > 8 ? kAv1_ac10[q] : kAv1_ac8[q]; }

void av1_put_colour(Bw* b, int bits, bool half, int prim, int trc, int matrix, bool full) {
    put(b, bits > 8, 1);
    if (half) put(b, 0, 1);
    put(b, 1, 1);
    put(b, (uint32_t)prim, 8);
    put(b, (uint32_t)trc, 8);
    put(b, (uint32_t)matrix, 8);
    put(b, full, 1);
    if (half) put(b, 1, 2);                        /* colour beside the first pixel of each two, between the rows */
    put(b, 0, 1);
}

static int bits_for(int v) { int n = 1; while (v >> n) n++; return n; }

void av1_put_size(Bw* b, int w, int h) {
    const int wb = bits_for(w - 1), hb = bits_for(h - 1);
    put(b, (uint32_t)(wb - 1), 4);
    put(b, (uint32_t)(hb - 1), 4);
    put(b, (uint32_t)(w - 1), wb);
    put(b, (uint32_t)(h - 1), hb);
}

void av1_put_tiles(Bw* b, int mw, int mh, int lc, int lr, int learn) {
    const int sc = (mw + 15) >> 4, sr = (mh + 15) >> 4;
    const int minc = log2_up(64, sc), maxc = log2_up(1, sc < 64 ? sc : 64), maxr = log2_up(1, sr < 64 ? sr : 64);
    int least = log2_up(2304, sc * sr);
    if (least < minc) least = minc;
    put(b, 1, 1);
    for (int i = minc; i < lc; i++) put(b, 1, 1);
    if (lc < maxc) put(b, 0, 1);
    for (int i = least - lc > 0 ? least - lc : 0; i < lr; i++) put(b, 1, 1);
    if (lr < maxr) put(b, 0, 1);
    if (lc + lr) { put(b, (uint32_t)learn, lc + lr); put(b, 3, 2); }
}

/* ---------------------------------------------------------------- all the cores */

struct Pool {
    HANDLE go, done, t[63];
    int    n;
    void (*fn)(void*, int);
    void*  ctx;
    int    jobs;
    volatile LONG next, busy;
    bool   end;
};

static void pool_work(Pool* p) { for (int i; (i = (int)InterlockedIncrement(&p->next) - 1) < p->jobs;) p->fn(p->ctx, i); }

static DWORD WINAPI pool_thread(LPVOID arg) {
    Pool* p = (Pool*)arg;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);      /* who makes the frames goes first */
    for (;;) {
        WaitForSingleObject(p->go, INFINITE);
        if (p->end) return 0;
        pool_work(p);
        if (InterlockedDecrement(&p->busy) == 0) SetEvent(p->done);
    }
}

Pool* av1_pool_open(int threads) {
    Pool* p = (Pool*)calloc(1, sizeof(Pool));
    if (!p) return NULL;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int n = (int)si.dwNumberOfProcessors - 1;
    if (threads <= 0 && n > 3) n = (n + 1) / 2 - 1;             /* the second half of each core adds little and takes from the others */
    if (threads > 0 && n > threads - 1) n = threads - 1;
    if (n > 63) n = 63;
    p->go = CreateSemaphoreW(NULL, 0, 64, NULL);
    p->done = CreateEventW(NULL, FALSE, FALSE, NULL);
    if (p->go && p->done) while (p->n < n && (p->t[p->n] = CreateThread(NULL, 0, pool_thread, p, 0, NULL)) != NULL) p->n++;
    return p;
}

int av1_pool_threads(const Pool* p) { return p->n + 1; }

void av1_pool_run(Pool* p, void (*fn)(void*, int), void* ctx, int n) {
    int k = n - 1 < p->n ? n - 1 : p->n;
    p->fn = fn;
    p->ctx = ctx;
    p->jobs = n;
    p->next = 0;
    if (k > 0) { p->busy = k; ReleaseSemaphore(p->go, k, NULL); }
    pool_work(p);
    if (k > 0) WaitForSingleObject(p->done, INFINITE);
}

void av1_pool_close(Pool* p) {
    if (!p) return;
    p->end = true;
    if (p->n) ReleaseSemaphore(p->go, p->n, NULL);
    for (int i = 0; i < p->n; i++) { WaitForSingleObject(p->t[i], INFINITE); CloseHandle(p->t[i]); }
    if (p->go) CloseHandle(p->go);
    if (p->done) CloseHandle(p->done);
    free(p);
}
