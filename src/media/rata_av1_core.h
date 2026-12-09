#ifndef RATA_AV1_CORE_H
#define RATA_AV1_CORE_H

/* What the AV1 encoders share: only for rata_av1*.c */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* ---------------------------------------------------------------- bits of the headers */

typedef struct Bw { uint8_t* p; size_t cap, n; int bit; } Bw;            /* first bit at the top; p zeroed */

static inline void put(Bw* b, uint32_t v, int n) {
    while (n-- > 0) {
        if (b->n < b->cap && (v >> n & 1u)) b->p[b->n] |= (uint8_t)(0x80 >> b->bit);
        if (++b->bit == 8) { b->bit = 0; b->n++; }
    }
}
static inline void pad(Bw* b) { if (b->bit) { b->bit = 0; b->n++; } }

/* ---------------------------------------------------------------- arithmetic coder */

typedef struct Ec { uint32_t low, rng; int cnt; uint16_t* buf; size_t n, cap; bool bad; } Ec;

void   ec_room(Ec* e);
size_t ec_end(Ec* e);                           /* the bytes end up in the low half of buf */
static inline void ec_start(Ec* e) { e->low = 0; e->rng = 0x8000; e->cnt = -9; e->n = 0; }

/* fl, fh: what is left of 32768 before and after the symbol; left: the symbols after it */
static inline void ec_put(Ec* e, unsigned fl, unsigned fh, int left) {
    uint32_t l = e->low, r = e->rng;
    const uint32_t v = ((r >> 8) * (fh >> 6) >> 1) + 4u * (uint32_t)left;
    if (fl < 32768u) {
        const uint32_t u = ((r >> 8) * (fl >> 6) >> 1) + 4u * (uint32_t)(left + 1);
        l += r - u;
        r = u - v;
    } else r -= v;
    const int d = 15 - (31 - __builtin_clz(r));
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
    e->rng = r << d;
    e->cnt = s;
}

static inline void ec_bits(Ec* e, uint32_t v, int n) {
    while (n-- > 0) { if (v >> n & 1u) ec_put(e, 16384, 0, 0); else ec_put(e, 32768, 16384, 1); }
}

/* n: the symbols the row has; w: its width in numbers */
static inline void ec_sym(Ec* e, uint16_t* f, int s, int n, int w) {
    ec_put(e, s ? f[s - 1] : 32768u, f[s], n - 1 - s);
    uint16_t* cnt = &f[w - 1];
    const int rate = 3 + (*cnt > 15) + (*cnt > 31) + (n > 3 ? 2 : 1);
    for (int i = 0; i < n - 1; i++) {
        if (i < s) f[i] = (uint16_t)(f[i] + ((32768 - f[i]) >> rate));
        else f[i] = (uint16_t)(f[i] - (f[i] >> rate));
    }
    if (*cnt < 32) ++*cnt;
}
#define SYM(e, row, s, n) ec_sym(e, row, s, n, (int)(sizeof(row) / 2))

/* ---------------------------------------------------------------- probabilities */

/* name, rows, numbers of a row, 1 if it has a set for each of 4 ranges of q */
#define CDFS(X) \
    X(skip, 3, 1, 0)        X(partition, 20, 9, 0)  X(kf_y, 25, 12, 0)      X(uv_mode, 26, 13, 0)   X(angle, 8, 6, 0) \
    X(cfl_sign, 1, 7, 0)    X(cfl_alpha, 6, 15, 0)  X(intra_tx, 104, 6, 0)  X(inter_tx, 12, 15, 0)  X(y_mode, 4, 12, 0) \
    X(intra_inter, 4, 1, 0) X(newmv, 6, 1, 0)       X(zeromv, 2, 1, 0)      X(refmv, 6, 1, 0)       X(drl, 3, 1, 0) \
    X(single_ref, 18, 1, 0) X(mv_joint, 1, 3, 0) \
    X(txb_skip, 65, 1, 1)   X(eob_extra, 90, 1, 1)  X(dc_sign, 6, 1, 1)     X(eob16, 4, 4, 1)       X(eob32, 4, 5, 1) \
    X(eob64, 4, 6, 1)       X(eob128, 4, 7, 1)      X(eob256, 4, 8, 1)      X(eob512, 4, 9, 1)      X(eob1024, 4, 10, 1) \
    X(base_eob, 40, 2, 1)   X(base, 420, 3, 1)      X(br, 210, 3, 1)

typedef struct MvCdf { uint16_t sign[3], cls[12], class0[3], bits[10][3], class0_fr[2][5], fr[5]; } MvCdf;     /* of one direction */

typedef struct Cdf {                           /* a row: the numbers, a 0 and how many times it was used */
#define X(name, rows, cols, q) uint16_t name[rows][cols + 2];
    CDFS(X)
#undef X
    MvCdf mv[2];
} Cdf;

void av1_cdf_start(Cdf* c, int q);
void av1_cdf_rest(Cdf* c);                     /* what it learned stays, the counts start again */

extern float av1_bits[4097];                   /* what a probability of 32768, / 8, costs */
static inline float cost(const uint16_t* f, int s) { return av1_bits[((s ? f[s - 1] : 32768) - f[s] + 4) >> 3]; }

/* ---------------------------------------------------------------- transforms and other heavy work */

enum { T_DCT = 0, T_ADST_DCT, T_DCT_ADST, T_ADST, T_ID = 9 };            /* down the columns, along the rows */

typedef struct Kern {                          /* for this processor */
    /* r: the difference, rows of 64. c: the numbers with the step of q (an orthonormal transform times 8), the first 32 x 32 */
    void  (*forward)(const int16_t* r, int lw, int lh, int type, float* c);
    /* c: numbers already multiplied by q; adds the result to what is in d. rows: those that hold something */
    void  (*inverse)(const int32_t* c, int lw, int lh, int type, int bits, uint16_t* d, int stride, int rows);
    float (*hard)(const int16_t* r, int lw, int lh);        /* how hard a difference is to write: the sum of its Walsh transforms */
    void  (*minus)(const uint16_t* s, int st, const uint16_t* p, int pt, int w, int h, int16_t* r);        /* r: rows of 64 */
    int   (*sad)(const uint16_t* a, int sa, const uint16_t* b, int sb, int w, int h);       /* w: 8 or more */
    /* Quantises n numbers: lev, and lev * q >> shift in d; returns how many are not 0 */
    int   (*quant)(const float* c, int n, int qdc, int qac, int shift, float round, int32_t top, int32_t* lev, int32_t* d);
    /* By 8x8s of a difference: the largest sum of squares, and the sum of the squares of their sums */
    void  (*spread)(const int16_t* r, int w, int h, int* most, int64_t* sums);
    /* A block moved by a fraction of 1/16; both directions always round as every decoder does */
    void  (*move)(const uint16_t* s, int st, int fx, int fy, int w, int h, int bits, uint16_t* d, int dt);
} Kern;
extern Kern av1_kern;

void av1_prepare(void);                        /* first of all; any thread */

/* ---------------------------------------------------------------- order of the numbers */

typedef struct Scan { uint16_t pos[1024]; uint16_t at[1024]; uint8_t off[1024]; uint8_t mag[1024]; } Scan;  /* at: in the padded square */
extern Scan av1_scan[4][4];                    /* [log2 w - 2][log2 h - 2] */

static inline int lg2(uint32_t v) { return 31 - __builtin_clz(v); }
static inline int size_ctx(int lw, int lh) { const int a = lw < lh ? lw : lh, b = lw > lh ? lw : lh; return (a - 2 + b - 2 + 1) >> 1; }
static inline int eob_class(int eob) { return eob < 2 ? eob : lg2((uint32_t)(eob - 1)) + 2; }       /* 1, 2, 3-4, 5-8... */

/* Writes the numbers of a transform, from "there is something": eob > 0. sign: context of the first. Leaves the size and the
   sign of the first for the neighbours */
void av1_put_coefs(Ec* e, Cdf* f, bool colour, int lw, int lh, const int32_t* lev, int eob, int sign, int* level, int* dc);

/* ---------------------------------------------------------------- guesses from the neighbours */

enum { M_DC = 0, M_V, M_H, M_D45, M_D135, M_D113, M_D157, M_D203, M_D67, M_SMOOTH, M_SMOOTH_V, M_SMOOTH_H, M_PAETH, M_CFL };
enum { P_NONE = 0, P_HORZ, P_VERT, P_SPLIT };

typedef struct Edge { uint16_t b[2][16 + 128 + 16]; uint16_t *a, *l; bool ha, hl; } Edge;      /* above and left, from -1 */

void av1_guess(const Edge* e, int mode, int turn, int lw, int lh, int bits, uint16_t* d);       /* d: rows of 64 */

/* ---------------------------------------------------------------- headers and cores */

static inline int log2_up(int unit, int n) { int k = 0; while (unit << k < n) k++; return k; }
static inline void leb(uint8_t* d, size_t v, int n) { for (int i = 0; i < n; i++) { d[i] = (uint8_t)((v & 127u) | (i < n - 1 ? 128u : 0)); v >>= 7; } }

int  av1_dc_q(int q, int bits);
int  av1_ac_q(int q, int bits);
void av1_put_colour(Bw* b, int bits, bool half, int prim, int trc, int matrix, bool full);
void av1_put_size(Bw* b, int w, int h);
/* lc, lr: log2 of the tiles across and down */
void av1_put_tiles(Bw* b, int mw, int mh, int lc, int lr, int learn);

typedef struct Pool Pool;                      /* threads that wait for work */
Pool* av1_pool_open(int threads);              /* 0: one for each whole core */
int   av1_pool_threads(const Pool* p);
void  av1_pool_run(Pool* p, void (*fn)(void*, int), void* ctx, int n);       /* the caller works too; one at a time */
void  av1_pool_close(Pool* p);

#endif
