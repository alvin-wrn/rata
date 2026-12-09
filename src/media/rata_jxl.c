#include "media/rata_jxl.h"

#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- Bits, the lowest first ---------------------------------------------------------------- */

typedef struct Bw { uint8_t* p; size_t n, cap; uint64_t acc; int na; bool bad; } Bw;

static void bw_room(Bw* b, size_t more) {
    if (b->n + more + 16 <= b->cap) return;
    size_t   c = (b->cap ? b->cap * 2 : 4096) + more;
    uint8_t* p = (uint8_t*)realloc(b->p, c);
    if (!p) { b->bad = true; b->n = 0; return; }
    b->p = p;
    b->cap = c;
}
static void put(Bw* b, uint32_t v, int n) {              /* n <= 32 */
    b->acc |= (uint64_t)v << b->na;
    b->na  += n;
    if (b->na < 32) return;
    bw_room(b, 4);
    if (b->bad) { b->na = 0; b->acc = 0; return; }
    uint32_t w = (uint32_t)b->acc;
    memcpy(b->p + b->n, &w, 4);
    b->n   += 4;
    b->acc >>= 32;
    b->na  -= 32;
}
static void pad(Bw* b) {
    bw_room(b, 8);
    if (b->bad) return;
    while (b->na > 0) { b->p[b->n++] = (uint8_t)b->acc; b->acc >>= 8; b->na -= 8; }
    b->na  = 0;
    b->acc = 0;
}
static void put_bytes(Bw* b, const void* p, size_t n) {  /* after pad */
    bw_room(b, n);
    if (!b->bad && n) { memcpy(b->p + b->n, p, n); b->n += n; }
}
static int log2f_(uint32_t v) { int n = 0; while (v >>= 1) n++; return n; }            /* v > 0 */

/* ---- Numbers as tokens: below 16 as they are, then the power of two and its next two bits --- */

#define ALPHA_LOG 8
#define ALPHA     (1 << ALPHA_LOG)
#define SYMS      80              /* of them, for numbers below 2^20 */
#define COPY      224             /* from here on: how many values to repeat */
#define COPY_MIN  4

typedef struct Tok { uint16_t ctx; uint8_t sym, nb; uint32_t ex; } Tok;

static inline int tok_of(uint32_t v, uint32_t* ex, int* nb) {
    if (v < 16) { *ex = 0; *nb = 0; return (int)v; }
    int n = 31 - __builtin_clz(v);
    *nb = n - 2;
    *ex = v & ((1u << (n - 2)) - 1u);
    return 16 + ((n - 4) << 2) + (int)((v >> (n - 2)) & 3u);
}
static inline int tok_nb(int sym) { return sym < 16 ? 0 : 2 + ((sym - 16) >> 2); }
static inline uint32_t zigzag(int32_t v) { return ((uint32_t)v << 1) ^ (uint32_t)(v >> 31); }

/* ---- ANS ------------------------------------------------------------------------------------ */

#define ANS_LOG 12
#define ANS_TAB (1 << ANS_LOG)

typedef struct Ans { uint16_t f[ALPHA]; uint16_t start[ALPHA]; uint16_t slot[ANS_TAB]; } Ans;      /* slot[start[s] + k]: the state of the k-th s */

static void ans_normalise(const uint32_t* h, uint16_t* f) {
    uint64_t sum = 0;
    int used = 0, top = 0;
    for (int i = 0; i < ALPHA; i++) { sum += h[i]; used += h[i] != 0; if (h[i] > h[top]) top = i; }
    memset(f, 0, ALPHA * sizeof(f[0]));
    if (!sum) { f[0] = ANS_TAB; return; }
    if (used == 1) { f[top] = ANS_TAB; return; }
    int left = ANS_TAB;
    for (int i = 0; i < ALPHA; i++) {
        if (!h[i]) continue;
        int v = (int)((double)h[i] * ANS_TAB / (double)sum + 0.5);
        f[i] = (uint16_t)(v < 1 ? 1 : v > ANS_TAB - 1 ? ANS_TAB - 1 : v);
        left -= f[i];
    }
    while (left) {                                      /* each step where it changes the size least */
        int best = -1, d = left > 0 ? 1 : -1;
        double cost = 1e300;
        for (int i = 0; i < ALPHA; i++) {
            if (!f[i] || f[i] + d < 1) continue;
            double c = (double)h[i] * log((double)f[i] / (f[i] + d));
            if (c < cost) { cost = c; best = i; }
        }
        f[best] = (uint16_t)(f[best] + d);
        left -= d;
    }
}

static void ans_table(Ans* a) {
    const int entry = ANS_TAB >> ALPHA_LOG;
    int cut[ALPHA], right[ALPHA], off[ALPHA], under[ALPHA * 2], over[ALPHA], nu = 0, no = 0, n = ALPHA;
    uint32_t at = 0;
    for (int i = 0; i < ALPHA; i++) { a->start[i] = (uint16_t)(at < ANS_TAB ? at : 0); at += a->f[i]; }
    for (int i = 0; i < ALPHA; i++) {
        if (a->f[i] != ANS_TAB) continue;
        for (int k = 0; k < ANS_TAB; k++) a->slot[k] = (uint16_t)k;
        return;
    }
    while (n > 0 && !a->f[n - 1]) n--;
    for (int i = 0; i < ALPHA; i++) {
        cut[i] = a->f[i];
        right[i] = i;
        off[i] = 0;
        if (i < n && cut[i] > entry) over[no++] = i;
        else if (cut[i] < entry) under[nu++] = i;
    }
    while (no) {
        int o = over[--no], u = under[--nu];
        cut[o] -= entry - cut[u];
        right[u] = o;
        off[u] = cut[o];
        if (cut[o] < entry) under[nu++] = o;
        else if (cut[o] > entry) over[no++] = o;
    }
    for (int i = 0; i < ALPHA; i++) {
        if (cut[i] == entry) { right[i] = i; off[i] = 0; cut[i] = 0; }
        else off[i] -= cut[i];
        for (int p = 0; p < entry; p++) {
            int big = p >= cut[i], s = big ? right[i] : i, k = (big ? off[i] : 0) + p;
            a->slot[a->start[s] + k] = (uint16_t)(i * entry + p);
        }
    }
}

static void put_u8(Bw* b, int v) {
    if (!v) { put(b, 0, 1); return; }
    int n = log2f_((uint32_t)v);
    put(b, 1, 1);
    put(b, (uint32_t)n, 3);
    put(b, (uint32_t)(v - (1 << n)), n);
}

static void put_hist(Bw* b, const uint16_t* f) {
    static const uint8_t kLen[14] = { 5, 4, 4, 4, 4, 4, 3, 3, 3, 3, 3, 6, 7, 7 }, kSym[14] = { 17, 11, 15, 3, 9, 7, 4, 2, 5, 6, 0, 33, 1, 65 };
    int s[2] = { 0, 0 }, used = 0, n = 0;
    for (int i = 0; i < ALPHA; i++) if (f[i]) { if (used < 2) s[used] = i; used++; n = i + 1; }
    if (used <= 2) {
        put(b, 1, 1);
        put(b, (uint32_t)(used == 2), 1);
        put_u8(b, s[0]);
        if (used == 2) { put_u8(b, s[1]); put(b, f[s[0]], ANS_LOG); }
        return;
    }
    put(b, 0, 2);                                       /* not simple, not flat */
    put(b, 7, 3);                                       /* every count as exact as it is: 13 */
    put(b, 6, 3);
    if (n < 3) n = 3;
    put_u8(b, n - 3);
    int top = -1, at = 0;
    for (int i = 0; i < n; i++) {
        int c = f[i] ? log2f_(f[i]) + 1 : 0;
        put(b, kSym[c], kLen[c]);
        if (c > top) { top = c; at = i; }
    }
    for (int i = 0; i < n; i++) {
        if (i == at || f[i] < 2) continue;
        int c = log2f_(f[i]), r = 13 - ((ANS_LOG - c) >> 1);
        if (r > c) r = c;
        put(b, (uint32_t)(f[i] - (1 << c)) >> (c - r), r);
    }
}

static void put_cfg(Bw* b) { put(b, 4, 4); put(b, 2, 3); put(b, 0, 2); }       /* the tokens above */

/* The state, then for each token what the state needs and its own bits */
static bool put_tokens(Bw* b, const Tok* t, size_t n, const Ans* a, const uint8_t* map) {
    uint32_t* re = (uint32_t*)malloc((n ? n : 1) * 4u);
    if (!re) return false;
    uint32_t st = 0x13u << 16;
    for (size_t i = n; i-- > 0;) {
        const Ans* h = &a[map ? map[t[i].ctx] : 0];
        uint32_t   f = h->f[t[i].sym];
        re[i] = 0;
        if ((st >> (32 - ANS_LOG)) >= f) { re[i] = 0x10000u | (st & 0xFFFFu); st >>= 16; }
        st = ((st / f) << ANS_LOG) + h->slot[h->start[t[i].sym] + st % f];
    }
    put(b, st & 0xFFFFu, 16);
    put(b, st >> 16, 16);
    for (size_t i = 0; i < n; i++) {
        if (re[i]) put(b, re[i] & 0xFFFFu, 16);
        if (t[i].nb) put(b, t[i].ex, t[i].nb);
    }
    free(re);
    return true;
}

static Tok tok_make(uint32_t v, int ctx) {
    Tok t;
    int nb;
    t.sym = (uint8_t)tok_of(v, &t.ex, &nb);
    t.nb  = (uint8_t)nb;
    t.ctx = (uint16_t)ctx;
    return t;
}

/* Numbers that share one table, with the table before them */
static bool put_small(Bw* b, const Tok* t, size_t n) {
    uint32_t h[ALPHA] = { 0 };
    Ans* a = (Ans*)malloc(sizeof(Ans));
    if (!a) return false;
    for (size_t i = 0; i < n; i++) h[t[i].sym]++;
    ans_normalise(h, a->f);
    ans_table(a);
    put(b, 0, 1);                                       /* ANS */
    put(b, ALPHA_LOG - 5, 2);
    put_cfg(b);
    put_hist(b, a->f);
    bool ok = put_tokens(b, t, n, a, NULL);
    free(a);
    return ok;
}

/* Which table each context uses */
static bool put_map(Bw* b, const uint8_t* map, int n) {
    if (n < 2) return true;
    int top = 0;
    for (int i = 0; i < n; i++) if (map[i] > top) top = map[i];
    if (top < 8) {
        int bits = top ? log2f_((uint32_t)top) + 1 : 0;
        put(b, 1, 1);
        put(b, (uint32_t)bits, 2);
        for (int i = 0; i < n; i++) put(b, map[i], bits);
        return true;
    }
    Tok* t = (Tok*)malloc((size_t)n * sizeof(Tok));
    if (!t) return false;
    uint8_t mtf[256];
    for (int i = 0; i < 256; i++) mtf[i] = (uint8_t)i;
    for (int i = 0; i < n; i++) {
        int k = 0;
        while (mtf[k] != map[i]) k++;
        t[i] = tok_make((uint32_t)k, 0);
        memmove(mtf + 1, mtf, (size_t)k);
        mtf[0] = map[i];
    }
    put(b, 2, 3);                                       /* not simple, the latest first, no repeats */
    bool ok = put_small(b, t, (size_t)n);
    free(t);
    return ok;
}

/* ---- Work spread over the cores ------------------------------------------------------------ */

typedef struct Job { void (*fn)(void*, int); void* ctx; int n; volatile LONG next; } Job;

static DWORD WINAPI job_thread(LPVOID p) {
    Job* j = (Job*)p;
    for (int i; (i = (int)InterlockedIncrement(&j->next) - 1) < j->n;) j->fn(j->ctx, i);
    return 0;
}
static void spread(void (*fn)(void*, int), void* ctx, int n) {
    Job j = { fn, ctx, n, 0 };
    HANDLE t[63];
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    int k = 0, want = (int)si.dwNumberOfProcessors - 1;
    if (want > n - 1) want = n - 1;
    if (want > 63) want = 63;
    while (k < want && (t[k] = CreateThread(NULL, 0, job_thread, &j, 0, NULL)) != NULL) k++;
    job_thread(&j);
    if (k) WaitForMultipleObjects((DWORD)k, t, TRUE, INFINITE);
    for (int i = 0; i < k; i++) CloseHandle(t[i]);
}

/* ---- The predictor that learns from its errors --------------------------------------------- */

typedef struct Wp {
    int       w;
    int32_t*  err;                /* two rows of each */
    uint32_t* pe[4];
    int64_t   p[4], pred;
    int       cur, prev, cap;     /* cap: the widest there is room for */
} Wp;

static uint32_t g_div[64];        /* (1 << 24) / (i + 1) */

static bool wp_open(Wp* s, int w) {
    size_t n = (size_t)(w + 2) * 2u;
    memset(s, 0, sizeof(*s));
    s->w   = s->cap = w;
    s->err = (int32_t*)calloc(n * 5u, 4);
    for (int i = 0; i < 4; i++) s->pe[i] = (uint32_t*)(void*)(s->err + n * (size_t)(i + 1));
    return s->err != NULL;
}
static void wp_clear(Wp* s) { memset(s->err, 0, (size_t)(s->cap + 2) * 2u * 5u * 4u); }
static inline void wp_row(Wp* s, int y) { s->cur = y & 1 ? 0 : s->w + 2; s->prev = y & 1 ? s->w + 2 : 0; }

static inline int wp_predict(Wp* s, int x, int n_, int w_, int ne_, int* prop) {
    static const uint32_t kMax[4] = { 13, 12, 12, 12 };
    const int pn = s->prev + x, pne = x < s->w - 1 ? pn + 1 : pn, pnw = x > 0 ? pn - 1 : pn;
    uint32_t  wt[4], sum = 0;
    for (int i = 0; i < 4; i++) {
        uint32_t e  = s->pe[i][pn] + s->pe[i][pne] + s->pe[i][pnw];
        int      sh = 31 - __builtin_clz(e + 1) - 5;
        if (sh < 0) sh = 0;
        wt[i] = 4 + ((kMax[i] * g_div[e >> sh]) >> sh);
        sum  += wt[i];
    }
    const int64_t N = (int64_t)n_ * 8, W = (int64_t)w_ * 8, NE = (int64_t)ne_ * 8;
    const int64_t tW = x ? s->err[s->cur + x - 1] : 0, tN = s->err[pn], tNW = s->err[pnw], tNE = s->err[pne], sWN = tN + tW;
    int64_t p = tW;
    if (llabs(tN) > llabs(p)) p = tN;
    if (llabs(tNW) > llabs(p)) p = tNW;
    if (llabs(tNE) > llabs(p)) p = tNE;
    *prop = (int)p;
    s->p[0] = W + NE - N;
    s->p[1] = N - (((sWN + tNE) * 16) >> 5);
    s->p[2] = W - (((sWN + tNW) * 10) >> 5);
    s->p[3] = N - ((tNW * 7 + tN * 7 + tNE * 7) >> 5);
    int      lg = 31 - __builtin_clz(sum);
    uint32_t ws = 0;
    for (int i = 0; i < 4; i++) { wt[i] >>= lg - 4; ws += wt[i]; }
    int64_t v = (int64_t)(ws >> 1) - 1;
    for (int i = 0; i < 4; i++) v += s->p[i] * (int64_t)wt[i];
    v = (v * (int64_t)g_div[ws - 1]) >> 24;
    if (((tN ^ tW) | (tN ^ tNW)) <= 0) {
        int64_t hi = W > NE ? W : NE, lo = W < NE ? W : NE;
        if (N > hi) hi = N;
        if (N < lo) lo = N;
        v = v < lo ? lo : v > hi ? hi : v;
    }
    s->pred = v;
    return (int)((v + 3) >> 3);
}
static inline void wp_update(Wp* s, int x, int val) {
    const int64_t v = (int64_t)val * 8;
    s->err[s->cur + x] = (int32_t)(s->pred - v);
    for (int i = 0; i < 4; i++) {
        uint32_t e = (uint32_t)((llabs(s->p[i] - v) + 3) >> 3);
        s->pe[i][s->cur + x] = e;
        s->pe[i][s->prev + x + 1] += e;
    }
}

/* ---- Contexts: how wrong the predictor was around here ------------------------------------- */

#define PREDS 6
static const uint8_t kPred[PREDS] = { 6, 5, 4, 1, 2, 0 };     /* the one above, gradient, select, left, top, none */
#define SIDE  46
#define BINS  (2 * SIDE + 1)

static inline int bin_of(int p) {
    if (!p) return SIDE;
    uint32_t a = (uint32_t)(p < 0 ? -p : p);
    int n = 31 - __builtin_clz(a), k = n ? 2 * n + (int)((a >> (n - 1)) & 1u) - 1 : 0;        /* 1, 2, 3, 4, 6, 8, 12... */
    if (k > SIDE - 1) k = SIDE - 1;
    return p < 0 ? SIDE - 1 - k : SIDE + 1 + k;
}
/* The highest value in the bin */
static int bin_top(int b) {
    if (b == SIDE) return 0;
    int k = b > SIDE ? b - SIDE - 1 : SIDE - 1 - b, v[2];
    for (int i = 0; i < 2; i++) { int j = k + i + 1; v[i] = j < 2 ? 1 : j & 1 ? (3 << (j / 2)) / 2 : 1 << (j / 2); }
    return b > SIDE ? v[1] - 1 : -v[0];
}

typedef struct Hist { uint32_t n[PREDS][SYMS]; } Hist;

typedef struct Leaf { int from, to, pred; double cost; } Leaf;       /* bins */

#define SLOTS 4

typedef struct Dct Dct;

typedef struct Enc {
    const Dct* dct;               /* with loss: what there is besides the coefficients */
    int32_t*  ch[3];              /* after the colour transform */
    int       w, h, gx, gy, dim;
    int32_t*  pal;                /* few colours: ch[0] holds their numbers */
    int       colours;
    Hist*     hist;               /* [channel][bin] */
    CRITICAL_SECTION lock;
    uint8_t   ctx[SLOTS][BINS], pred[SLOTS][BINS];
    Ans*      ans;
    uint8_t   map[257];           /* table of each leaf, and of the distances */
    int       leaves;
    float*    bits;               /* [leaf][token]: what each costs without repeats */
    Tok**     tok;                /* per group */
    size_t*   ntok;
    uint32_t (*sum)[ALPHA];       /* [leaf], then the distances */
    bool      copies;
    Bw*       out;                /* one per group */
    volatile LONG bad;
} Enc;

static inline int select_(int W, int N, int NW) { int p = N + W - NW; return abs(p - W) < abs(p - N) ? W : N; }
static inline int gradient_(int W, int N, int NW) {
    int lo = W < N ? W : N, hi = W < N ? N : W;
    return NW >= hi ? lo : NW <= lo ? hi : N + W - NW;
}

/* One of the pictures of a stream. The last stream of an image in several groups holds its palette alone. */
typedef struct Ch { const int32_t* p; int stride, w, h, slot; } Ch;

/* With loss: the means of the blocks, then what is said of the blocks, one stream of each per 2048 x 2048 pixels */
struct Dct {
    int      nlf;
    int32_t* lf[3];               /* Y, X, B */
    int      bw, bh;              /* blocks */
    int32_t* cfl[2];              /* per 64 x 64 pixels: how much of Y is in X and in B */
    int      tw, th;
    int32_t* info;                /* per large group, 256 x 256 blocks: kind and fineness of each block, two rows */
    int32_t* sharp;
};

static int dct_chs(const Dct* d, int g, Ch* out) {
    const int s = g % d->nlf, lw = (d->bw + 255) / 256, x0 = s % lw * 256, y0 = s / lw * 256;
    const int w = d->bw - x0 < 256 ? d->bw - x0 : 256, h = d->bh - y0 < 256 ? d->bh - y0 : 256;
    if (g < d->nlf) {
        for (int c = 0; c < 3; c++) out[c] = (Ch){ d->lf[c] + (size_t)y0 * (size_t)d->bw + x0, d->bw, w, h, c };
        return 3;
    }
    for (int c = 0; c < 2; c++) out[c] = (Ch){ d->cfl[c] + (size_t)(y0 / 8) * (size_t)d->tw + x0 / 8, d->tw, (w + 7) / 8, (h + 7) / 8, 3 };
    out[2] = (Ch){ d->info + (size_t)s * 131072u, w * h, w * h, 2, 3 };
    out[3] = (Ch){ d->sharp + (size_t)y0 * (size_t)d->bw + x0, d->bw, w, h, 3 };
    return 4;
}

static int slots(const Enc* e) { return e->dct ? 4 : e->pal ? 2 : 3; }
static int streams(const Enc* e) { int n = e->gx * e->gy; if (e->dct) return 2 * e->dct->nlf; return n + (e->pal && n > 1 ? 1 : 0); }

/* widest: what "the row above" means to the decoder */
static int stream_chs(const Enc* e, int g, Ch* out, int* widest, size_t* px) {
    const int groups = e->gx * e->gy;
    int n = e->dct ? dct_chs(e->dct, g, out) : 0;
    if (e->pal && (groups == 1 || g == groups)) out[n++] = (Ch){ e->pal, e->colours, e->colours, 3, 0 };
    if (!e->dct && g < groups) {
        const int x0 = g % e->gx * e->dim, y0 = g / e->gx * e->dim;
        const int w = e->w - x0 < e->dim ? e->w - x0 : e->dim, h = e->h - y0 < e->dim ? e->h - y0 : e->dim;
        for (int c = 0; c < (e->pal ? 1 : 3); c++) out[n++] = (Ch){ e->ch[c] + (size_t)y0 * (size_t)e->w + x0, e->w, w, h, e->pal ? 1 : c };
    }
    *widest = 0;
    *px = 0;
    for (int i = 0; i < n; i++) { if (out[i].w > *widest) *widest = out[i].w; *px += (size_t)out[i].w * (size_t)out[i].h; }
    return n;
}

#define STREAM_LOOP(BODY) \
    for (int q = 0; q < nch; q++) { \
        const int gw = chs[q].w, gh = chs[q].h, c = chs[q].slot; \
        s.w = gw; \
        wp_clear(&s); \
        for (int y = 0; y < gh; y++) { \
            const int32_t* r = chs[q].p + (size_t)y * (size_t)chs[q].stride, *u = y ? r - chs[q].stride : NULL; \
            wp_row(&s, y); \
            for (int x = 0; x < gw; x++) { \
                const int W = x ? r[x - 1] : y ? u[x] : 0, N = y ? u[x] : W, NW = x && y ? u[x - 1] : W, NE = y && x + 1 < gw ? u[x + 1] : N; \
                int prop, pr[PREDS]; \
                pr[0] = wp_predict(&s, x, N, W, NE, &prop); \
                pr[1] = gradient_(W, N, NW); \
                pr[2] = select_(W, N, NW); \
                pr[3] = W; \
                pr[4] = N; \
                pr[5] = 0; \
                const int b = bin_of(prop), val = r[x]; \
                BODY \
                wp_update(&s, x, val); \
            } \
        } \
    }

static void group_count(void* ctx, int g) {
    Enc*   e = (Enc*)ctx;
    Wp     s;
    Ch     chs[4];
    int    wide;
    size_t px;
    const int nch = stream_chs(e, g, chs, &wide, &px);
    Hist*  h = (Hist*)calloc(SLOTS * BINS, sizeof(Hist));
    bool   ok = wp_open(&s, wide);
    if (h && ok) {
        STREAM_LOOP({
            Hist* hb = &h[c * BINS + b];
            uint32_t ex;
            int nb;
            for (int k = 0; k < PREDS; k++) hb->n[k][tok_of(zigzag(val - pr[k]), &ex, &nb)]++;
        })
        EnterCriticalSection(&e->lock);
        uint32_t *d = &e->hist[0].n[0][0], *q = &h[0].n[0][0];
        for (size_t i = 0; i < (size_t)SLOTS * BINS * PREDS * SYMS; i++) d[i] += q[i];
        LeaveCriticalSection(&e->lock);
    } else {
        InterlockedExchange(&e->bad, 1);
    }
    free(s.err);
    free(h);
}

/* ---- Repeats: text and flat areas say the same again and again ----------------------------- */

#define HASH 15

/* The tokens of t, with what came before told as a copy where that takes fewer bits. v: the numbers themselves */
static size_t find_copies(const Enc* e, const uint32_t* v, Tok* t, size_t n, int row, int wide, int deep, double* plain, double* packed) {
    int32_t* head = (int32_t*)malloc(((size_t)1 << HASH) * 4u);
    int32_t* next = (int32_t*)malloc(n * 4u);
    double*  acc  = (double*)malloc((n + 1) * 8u);           /* bits of all before */
    double   got = 0;
    size_t   o = 0, quiet = 0;
    if (!head || !next || !acc) { free(head); free(next); free(acc); return 0; }
    memset(head, 255, ((size_t)1 << HASH) * 4u);
    acc[0] = 0;
    for (size_t i = 0; i < n; i++) acc[i + 1] = acc[i] + e->bits[t[i].ctx * SYMS + t[i].sym];
    for (size_t i = 0; i < n;) {
        size_t best = 0, dist = 0, longest = 0;
        double gain = 0;
        if (i + COPY_MIN <= n) {
            uint32_t hs = (v[i] * 0x9E3779B1u ^ v[i + 1] * 0x85EBCA77u ^ v[i + 2] * 0xC2B2AE3Du ^ v[i + 3] * 0x27D4EB2Fu) >> (32 - HASH);
            int32_t  c = head[hs];
            for (int k = i < quiet ? deep : 0; k < deep; k++) {                /* the one before, the row above, then older ones */
                size_t d;
                if (k == 0)      d = 1;
                else if (k == 1) d = (size_t)row;
                else { if (c < 0) break; d = i - (size_t)c; c = next[c]; }
                if (d > i || d > (1u << 20) - 1u) continue;
                size_t len = 0, room = n - i;
                if (room > (1u << 19)) room = 1u << 19;
                if (best && (i + best >= n || v[i + best] != v[i + best - d])) continue;
                while (len < room && v[i + len] == v[i + len - d]) len++;
                if (len < COPY_MIN) continue;
                if (len > longest) longest = len;
                double s = acc[i + len] - acc[i], price = (d == 1 || d == (size_t)wide ? 8.0 : 10.0 + (31 - __builtin_clz((uint32_t)d))) + 0.5 * (31 - __builtin_clz((uint32_t)len));
                if (s - price > gain) { gain = s - price; best = len; dist = d; }
                if (len > 2000) break;
            }
            next[i] = head[hs];
            head[hs] = (int32_t)i;
        }
        if (!best) {
            if (longest > 64) quiet = i + longest - 32;             /* already nearly free */
            got += acc[i + 1] - acc[i];
            t[o++] = t[i++];
            continue;
        }
        int      ctx = t[i].ctx, nl;
        uint32_t l = (uint32_t)best - COPY_MIN, m = l < 16 ? l : 16u + (uint32_t)(nl = 31 - __builtin_clz(l)) - 4u;
        Tok      a;
        a.ctx = (uint16_t)ctx;
        a.sym = (uint8_t)(COPY + m);
        a.nb  = (uint8_t)(l < 16 ? 0 : m - 12);
        a.ex  = l < 16 ? 0 : l - (1u << (m - 12));
        for (size_t q = 1; q < best; q++) {
            if (i + q + COPY_MIN <= n && best < 256) {
                size_t j = i + q;
                uint32_t hs = (v[j] * 0x9E3779B1u ^ v[j + 1] * 0x85EBCA77u ^ v[j + 2] * 0xC2B2AE3Du ^ v[j + 3] * 0x27D4EB2Fu) >> (32 - HASH);
                next[j] = head[hs];
                head[hs] = (int32_t)j;
            } else if (i + q < n) next[i + q] = -1;
        }
        got += acc[i + best] - acc[i] - gain;
        i += best;
        t[o++] = a;                                       /* two for at least four */
        t[o++] = tok_make(dist == (size_t)wide ? 0u : dist == 1 ? 1u : (uint32_t)dist + 119u, e->leaves);
    }
    *plain  = acc[n];
    *packed = got;
    free(head);
    free(next);
    free(acc);
    return o;
}

static void group_tokens(void* ctx, int g) {
    Enc*      e = (Enc*)ctx;
    Wp        s;
    Ch        chs[4];
    int       wide;
    size_t    cap;
    const int nch = stream_chs(e, g, chs, &wide, &cap);
    Tok*      t = (Tok*)malloc(cap * sizeof(Tok));
    uint32_t* v = (uint32_t*)malloc(cap * 4u);
    bool      ok = wp_open(&s, wide);
    if (t && v && ok) {
        size_t n = 0, m;
        double a = 0, b = 0;
        STREAM_LOOP({ v[n] = zigzag(val - pr[e->pred[c][b]]); t[n] = tok_make(v[n], e->ctx[c][b]); n++; })
        Tok* z = (Tok*)malloc(n * sizeof(Tok));
        m = 0;
        if (z) {
            memcpy(z, t, n * sizeof(Tok));
            size_t some = !e->pal && n > 98304 ? 65536 : 0;              /* a photo has none: a look at a part tells */
            if (some) m = find_copies(e, v, z, some, chs[nch - 1].w, wide, 34, &a, &b);
            if (!some || (m && b < a * 0.985)) {
                memcpy(z, t, n * sizeof(Tok));
                m = find_copies(e, v, z, n, chs[nch - 1].w, wide, e->pal ? 258 : 34, &a, &b);
            } else m = 0;
        }
        if (m && b < a * 0.985) { free(t); t = z; n = m; }
        else                      free(z);
        e->tok[g]  = t;
        e->ntok[g] = n;
        EnterCriticalSection(&e->lock);
        for (size_t i = 0; i < n; i++) e->sum[t[i].ctx][t[i].sym]++;
        LeaveCriticalSection(&e->lock);
    } else {
        free(t);
        InterlockedExchange(&e->bad, 1);
    }
    free(v);
    free(s.err);
}

static void group_write(void* ctx, int g) {
    Enc* e = (Enc*)ctx;
    Bw*  b = &e->out[g];
    if (e->dct || (g < e->gx * e->gy && e->gx * e->gy > 1)) { put(b, 3, 2); put(b, 0, 2); }                /* the tree of the image, the usual predictor; no transforms */
    if (!put_tokens(b, e->tok[g], e->ntok[g], e->ans, e->map)) InterlockedExchange(&e->bad, 1);
    if (!e->dct) pad(b);
    if (b->bad) InterlockedExchange(&e->bad, 1);
}

/* Bits of the symbols of a set of bins with its best predictor, and of its table */
static double set_cost(const Hist* h, int from, int to, int* pred) {
    double best = 1e300;
    for (int k = 0; k < PREDS; k++) {
        uint32_t m[SYMS] = { 0 };
        uint64_t sum = 0;
        double   c = 0;
        for (int b = from; b <= to; b++) for (int i = 0; i < SYMS; i++) m[i] += h[b].n[k][i];
        for (int i = 0; i < SYMS; i++) sum += m[i];
        for (int i = 0; i < SYMS; i++) if (m[i]) c += m[i] * (log2((double)sum / m[i]) + tok_nb(i)) + 9;
        if (c < best) { best = c; *pred = k; }
    }
    return best + 20;
}

typedef struct Span { int c, a, b; } Span;               /* channel (-1: channels 0 to 1, -2: all, -3: palette or numbers,
                                                            -4: coarse picture or what is said of the blocks), leaves a to b */

/* Bins that behave alike share a leaf; the tree that leads to them */
static bool make_tree(Enc* e, Tok** out, size_t* nout, int* leaves, double* cost) {
    Leaf*  lf[SLOTS];
    int    n[SLOTS], total = 0;
    size_t nt = 0;
    Leaf*  all = (Leaf*)malloc(SLOTS * BINS * sizeof(Leaf));
    Span*  q   = (Span*)malloc(2 * SLOTS * BINS * sizeof(Span));
    Tok*   t   = (Tok*)malloc(2 * SLOTS * BINS * 5 * sizeof(Tok));
    if (!all || !q || !t) { free(all); free(q); free(t); return false; }
    for (int c = 0; c < slots(e); c++) {
        const Hist* h = e->hist + c * BINS;
        Leaf* l = lf[c] = all + c * BINS;
        int   k = 0;
        for (int b = 0; b < BINS; b++) {
            uint32_t any = 0;
            for (int i = 0; i < SYMS; i++) any |= h[b].n[0][i];
            if (!any && k) { l[k - 1].to = b; continue; }              /* nobody there */
            if (!any && b + 1 < BINS) { if (!k) { l[0].from = 0; } continue; }
            l[k].from = k ? l[k - 1].to + 1 : 0;
            l[k].to   = b;
            l[k].cost = set_cost(h, l[k].from, b, &l[k].pred);
            k++;
        }
        for (bool more = true; more && k > 1;) {
            int    at = -1, bp = 0;
            double gain = k > 60 ? -1e300 : 0, bc = 0;                  /* at most 60 of each */
            for (int i = 0; i + 1 < k; i++) {
                int    p;
                double cc = set_cost(h, l[i].from, l[i + 1].to, &p), g = l[i].cost + l[i + 1].cost - cc;
                if (g > gain) { gain = g; at = i; bp = p; bc = cc; }
            }
            more = at >= 0;
            if (more) {
                l[at].to = l[at + 1].to; l[at].pred = bp; l[at].cost = bc;
                memmove(l + at + 1, l + at + 2, (size_t)(k - at - 2) * sizeof(Leaf));
                k--;
            }
        }
        n[c] = k;
        total += k;
        for (int i = 0; i < k; i++) *cost += l[i].cost;
    }
    /* Level by level: what is greater goes first */
    size_t head = 0, tail = 0;
    int    id = 0;
    q[tail++] = (Span){ e->dct ? -4 : e->pal ? -3 : -2, 0, 0 };
    while (head < tail) {
        Span s = q[head++];
        if (s.c == -4) {                                                /* by stream */
            t[nt++] = tok_make(2, 1);
            t[nt++] = tok_make(zigzag(2 * e->dct->nlf), 0);
            q[tail++] = (Span){ 3, 0, n[3] - 1 };
            q[tail++] = (Span){ -2, 0, 0 };
        } else if (s.c < 0) {                                           /* by channel */
            t[nt++] = tok_make(s.c == -3 && e->gx * e->gy > 1 ? 2 : 1, 1);        /* or by stream: the palette is in the first */
            t[nt++] = tok_make(zigzag(s.c == -2 ? 1 : 0), 0);
            q[tail++] = s.c == -2 ? (Span){ 2, 0, n[2] - 1 } : (Span){ 1, 0, n[1] - 1 };
            q[tail++] = s.c == -2 ? (Span){ -1, 0, 0 } : (Span){ 0, 0, n[0] - 1 };
        } else if (s.a < s.b) {
            int m = (s.a + s.b) / 2;
            t[nt++] = tok_make(16, 1);                                  /* property 15 */
            t[nt++] = tok_make(zigzag(bin_top(lf[s.c][m].to)), 0);
            q[tail++] = (Span){ s.c, m + 1, s.b };
            q[tail++] = (Span){ s.c, s.a, m };
        } else {
            const Leaf* l = &lf[s.c][s.a];
            t[nt++] = tok_make(0, 1);
            t[nt++] = tok_make(kPred[l->pred], 2);
            t[nt++] = tok_make(0, 3);
            t[nt++] = tok_make(0, 4);
            t[nt++] = tok_make(0, 5);
            for (int b = l->from; b <= l->to; b++) { e->ctx[s.c][b] = (uint8_t)id; e->pred[s.c][b] = (uint8_t)l->pred; }
            id++;
        }
    }
    *leaves = total;
    *out    = t;
    *nout   = nt;
    free(all);
    free(q);
    return true;
}

/* ---- The file ------------------------------------------------------------------------------ */

static void put_size(Bw* b, uint32_t v) {                /* v - 1 in 9, 13, 18 or 30 bits */
    static const int k[4] = { 9, 13, 18, 30 };
    int s = 0;
    v--;
    while (s < 3 && v >> k[s]) s++;
    put(b, (uint32_t)s, 2);
    put(b, v, k[s]);
}

static void put_head(Bw* b, int w, int h, int bits, RataJxlColour col, bool xyb) {
    put(b, 0x0AFF, 16);
    put(b, 0, 1);
    put_size(b, (uint32_t)h);
    put(b, 0, 3);
    put_size(b, (uint32_t)w);
    put(b, 0, 1);                                        /* what it is, not the usual */
    const bool hdr = col == RATA_JXL_PQ;
    put(b, hdr, 1);
    if (hdr) put(b, 0, 6);                               /* upright, no other size, no preview, no animation */
    put(b, 0, 1);                                        /* whole numbers */
    if (bits == 8)       put(b, 0, 2);
    else if (bits == 10) put(b, 1, 2);
    else if (bits == 12) put(b, 2, 2);
    else { put(b, 3, 2); put(b, (uint32_t)(bits - 1), 6); }
    put(b, bits <= 12, 1);                               /* 16 bits are enough to decode it */
    put(b, 0, 2);                                        /* no other channels */
    put(b, xyb, 1);
    if (!hdr) put(b, 1, 1);                              /* sRGB */
    else {
        put(b, 0, 2);
        put(b, 0, 2);                                    /* RGB */
        put(b, 1, 2);                                    /* D65 */
        put(b, 2, 2); put(b, 7, 4);                      /* BT.2100 */
        put(b, 0, 1);
        put(b, 2, 2); put(b, 14, 4);                     /* PQ */
        put(b, 1, 2);                                    /* relative */
        put(b, 0, 1);                                    /* light: up to 10000 nits */
        put(b, 0x70E2, 16);
        put(b, 0, 16);
        put(b, 0, 1);
        put(b, 0, 16);
    }
    put(b, 0, 2);
    put(b, 1, 1);
    pad(b);
}

static void put_toc(Bw* b, const size_t* size, int n) {
    put(b, 0, 1);
    pad(b);
    for (int i = 0; i < n; i++) {
        uint32_t v = (uint32_t)size[i];
        if (v < 1024)         { put(b, 0, 2); put(b, v, 10); }
        else if (v < 17408)   { put(b, 1, 2); put(b, v - 1024, 14); }
        else if (v < 4211712) { put(b, 2, 2); put(b, v - 17408, 22); }
        else                  { put(b, 3, 2); put(b, v - 4211712, 30); }
    }
    pad(b);
}

/* In a box of its own, which says that it needs more than the simplest decoders have */
static bool finish(Bw* b, bool level10, uint8_t** out, size_t* n) {
    pad(b);
    if (b->bad || !b->p) { free(b->p); return false; }
    static const uint8_t kBox[] = { 0, 0, 0, 12, 'J', 'X', 'L', ' ', 13, 10, 0x87, 10, 0, 0, 0, 20, 'f', 't', 'y', 'p', 'j', 'x', 'l', ' ', 0, 0, 0, 0, 'j', 'x', 'l', ' ',
                                    0, 0, 0, 9, 'j', 'x', 'l', 'l', 10, 0, 0, 0, 0, 'j', 'x', 'l', 'c' };
    if (level10) {
        uint8_t* p = (uint8_t*)malloc(b->n + sizeof(kBox));
        if (!p) { free(b->p); return false; }
        memcpy(p, kBox, sizeof(kBox));
        memcpy(p + sizeof(kBox), b->p, b->n);
        free(b->p);
        b->p  = p;
        b->n += sizeof(kBox);
    }
    *out = b->p;
    *n   = b->n;
    return true;
}

/* Ways to take the likeness out of R, G and B */
static const struct { uint8_t sel, v, nv; } kColour[3] = { { 0, 0, 0 }, { 1, 0, 2 }, { 3, 21, 6 } };

typedef struct Cols { Enc* e; const uint16_t* rgb; int way; } Cols;

static void cols_rows(void* ctx, int k) {
    Cols* c = (Cols*)ctx;
    Enc*  e = c->e;
    const size_t w = (size_t)e->w, to = (size_t)((k + 1) * 64 < e->h ? (k + 1) * 64 : e->h) * w;
    for (size_t i = (size_t)k * 64u * w; i < to; i++) {
        const int r = c->rgb[i * 3], g = c->rgb[i * 3 + 1], b = c->rgb[i * 3 + 2];
        if (c->way == 0)      { int co = r - b, t = b + (co >> 1), cg = g - t; e->ch[0][i] = t + (cg >> 1); e->ch[1][i] = co; e->ch[2][i] = cg; }
        else if (c->way == 1) { e->ch[0][i] = r; e->ch[1][i] = g; e->ch[2][i] = b; }
        else                  { e->ch[0][i] = g; e->ch[1][i] = r - g; e->ch[2][i] = b - g; }
    }
}

static int by_light(const void* a, const void* b) {
    const uint64_t x = *(const uint64_t*)a, y = *(const uint64_t*)b;
    return x < y ? -1 : x > y;
}

/* The colours of the picture when they are few, from dark to light, and the number of each pixel */
static bool make_palette(Enc* e, const uint16_t* rgb, size_t px) {
    enum { TAB = 1 << 16, MOST = 1 << 14 };
    uint64_t* key = (uint64_t*)malloc(TAB * 8u);
    uint64_t* lst = (uint64_t*)malloc(MOST * 8u);
    int32_t*  num = (int32_t*)malloc(TAB * 4u);
    size_t    most = px / 32 < MOST ? px / 32 : MOST;
    int       n = 0;
    bool      ok = key && lst && num;
    if (ok) memset(key, 255, TAB * 8u);
    for (int pass = 0; ok && pass < 2; pass++) {
        uint64_t last = ~0ull;
        int32_t  ln = 0;
        for (size_t i = 0; i < px; i++) {
            const uint64_t k = (uint64_t)rgb[i * 3] << 32 | (uint64_t)rgb[i * 3 + 1] << 16 | rgb[i * 3 + 2];
            if (k != last) {
                uint32_t h = (uint32_t)((k * 0x9E3779B97F4A7C15ull) >> 48);
                while (key[h] != ~0ull && key[h] != k) h = (h + 1) & (TAB - 1);
                if (key[h] != k) {
                    if ((size_t)n >= most) { ok = false; break; }
                    key[h] = k;
                    lst[n++] = k;
                }
                last = k;
                ln = num[h];
            }
            if (pass) e->ch[0][i] = ln;
        }
        if (!ok || pass) break;
        for (int i = 0; i < n; i++) {                    /* sorted by light, with the colour below it */
            const uint64_t k = lst[i];
            lst[i] = ((2 * (k >> 32) + 5 * (k >> 16 & 0xFFFFu) + (k & 0xFFFFu)) >> 3) << 48 | k;
        }
        qsort(lst, (size_t)n, 8, by_light);
        e->pal = (int32_t*)malloc((size_t)n * 12u);
        if (!e->pal) { ok = false; break; }
        for (int i = 0; i < n; i++) {
            const uint64_t k = lst[i] & 0xFFFFFFFFFFFFull;
            uint32_t h = (uint32_t)((k * 0x9E3779B97F4A7C15ull) >> 48);
            while (key[h] != k) h = (h + 1) & (TAB - 1);
            num[h] = i;
            e->pal[i] = (int32_t)(k >> 32);
            e->pal[n + i] = (int32_t)(k >> 16 & 0xFFFFu);
            e->pal[2 * n + i] = (int32_t)(k & 0xFFFFu);
        }
    }
    e->colours = n;
    free(key);
    free(lst);
    free(num);
    if (!ok) { free(e->pal); e->pal = NULL; }
    return ok;
}

typedef struct Some { Enc* e; int step; } Some;
static void some_count(void* ctx, int i) { group_count(((Some*)ctx)->e, i * ((Some*)ctx)->step); }

/* The tokens of every stream and the tables for them, from what was counted */
static bool streams_ready(Enc* e) {
    for (int c = 0; c < slots(e); c++) for (int b = 0; b < BINS; b++)
        for (int i = 0; i < SYMS; i++) e->sum[e->ctx[c][b]][i] += e->hist[c * BINS + b].n[e->pred[c][b]][i];
    for (int l = 0; l < e->leaves; l++) {
        double n = 0;
        for (int i = 0; i < SYMS; i++) n += e->sum[l][i];
        for (int i = 0; i < SYMS; i++) e->bits[l * SYMS + i] = (float)((e->sum[l][i] ? log2(n / e->sum[l][i]) : 20.0) + tok_nb(i));
    }
    memset(e->sum, 0, 257 * sizeof(*e->sum));
    spread(group_tokens, e, streams(e));
    for (int i = 0; i < ALPHA; i++) e->copies = e->copies || e->sum[e->leaves][i];
    const int tabs = e->leaves + (e->copies ? 1 : 0);
    for (int i = 0; i < tabs; i++) { ans_normalise(e->sum[i], e->ans[i].f); ans_table(&e->ans[i]); e->map[i] = (uint8_t)i; }
    return !e->bad;
}

static bool put_tables(Enc* e, Bw* g, const Tok* tree, size_t nt) {
    const int tabs = e->leaves + (e->copies ? 1 : 0);
    if (!e->dct) put(g, 1, 1);                           /* usual weights for the coarse part, which there is not */
    put(g, 1, 1);                                        /* a tree for all */
    put(g, 0, 1);
    put(g, 1, 1); put(g, 0, 2);                          /* its six contexts are one */
    bool ok = put_small(g, tree, nt);
    put(g, e->copies, 1);
    if (e->copies) { put(g, 0, 2); put(g, 1, 2); put(g, 4, 4); put(g, 0, 3); put(g, 0, 3); }     /* from 224, at least 4; their numbers */
    ok = ok && put_map(g, e->map, tabs);
    put(g, 0, 1);                                        /* ANS */
    put(g, ALPHA_LOG - 5, 2);
    for (int i = 0; i < tabs; i++) put_cfg(g);
    for (int i = 0; i < tabs; i++) put_hist(g, e->ans[i].f);
    return ok;
}

bool rata_jxl_lossless(const uint16_t* rgb, int w, int h, int bits, RataJxlColour col, uint8_t** out, size_t* nout) {
    if (w < 1 || h < 1 || bits < 8 || bits > 16) return false;
    for (int i = 0; i < 64; i++) g_div[i] = (1u << 24) / (uint32_t)(i + 1);
    Enc e;
    memset(&e, 0, sizeof(e));
    e.w   = w;
    e.h   = h;
    const size_t px = (size_t)w * (size_t)h;
    int32_t*     buf = (int32_t*)malloc(px * 12u);
    Tok*         tree = NULL;
    size_t       nt = 0;
    int          way = 0;
    Bw           g = { 0 }, f = { 0 };
    if (buf) {
        for (int c = 0; c < 3; c++) e.ch[c] = buf + px * (size_t)c;
        make_palette(&e, rgb, px);
    }
    e.dim = e.pal ? 1024 : 512;                          /* what repeats, repeats further away */
    e.gx  = (w + e.dim - 1) / e.dim;
    e.gy  = (h + e.dim - 1) / e.dim;
    const int groups = e.gx * e.gy;
    e.hist = (Hist*)calloc(SLOTS * BINS, sizeof(Hist));
    e.out  = (Bw*)calloc((size_t)groups + 1, sizeof(Bw));
    e.tok  = (Tok**)calloc((size_t)groups + 1, sizeof(Tok*));
    e.ntok = (size_t*)calloc((size_t)groups + 1, sizeof(size_t));
    e.ans  = (Ans*)calloc(257, sizeof(Ans));
    e.bits = (float*)malloc(256 * SYMS * sizeof(float));
    e.sum  = (uint32_t(*)[ALPHA])calloc(257, sizeof(*e.sum));
    bool ok = buf && e.hist && e.out && e.tok && e.ntok && e.ans && e.bits && e.sum;
    InitializeCriticalSection(&e.lock);
    if (ok) {
        /* The colours that take fewer bits, tried on some groups */
        double best = 1e300;
        Some   so = { &e, groups > 8 ? groups / 8 : 1 };
        for (int k = 0; ok && !e.pal && k < 3; k++) {
            Cols   c = { &e, rgb, k };
            double cost = 0;
            memset(e.hist, 0, SLOTS * BINS * sizeof(Hist));
            spread(cols_rows, &c, (h + 63) / 64);
            spread(some_count, &so, (groups + so.step - 1) / so.step);
            free(tree);
            tree = NULL;
            ok = !e.bad && make_tree(&e, &tree, &nt, &e.leaves, &cost);
            if (cost < best) { best = cost; way = k; }
        }
        Cols c = { &e, rgb, way };
        if (!e.pal) spread(cols_rows, &c, (h + 63) / 64);
        memset(e.hist, 0, SLOTS * BINS * sizeof(Hist));
        if (ok) spread(group_count, &e, streams(&e));
        free(tree);
        tree = NULL;
        ok = ok && !e.bad && make_tree(&e, &tree, &nt, &e.leaves, &best) && e.leaves <= 250;
    }
    if (ok) ok = streams_ready(&e) && put_tables(&e, &g, tree, nt);
    if (ok) {
        put(&g, 3, 2);                                   /* that tree, the usual predictor */
        put(&g, 1, 2);                                   /* one transform: the colours, from the first channel */
        put(&g, e.pal ? 1 : 0, 2); put(&g, 0, 5);
        if (e.pal) {
            static const int kFrom[5] = { 0, 256, 1280, 5376, 1 << 30 }, kBits[4] = { 8, 10, 12, 16 };
            int k = 0;
            while (e.colours >= kFrom[k + 1]) k++;
            put(&g, 1, 2);                               /* of three channels */
            put(&g, (uint32_t)k, 2); put(&g, (uint32_t)(e.colours - kFrom[k]), kBits[k]);
            put(&g, 0, 2); put(&g, 0, 4);
        } else {
            put(&g, kColour[way].sel, 2); put(&g, kColour[way].v, kColour[way].nv);
        }
        if (groups == 1 || e.pal) {                      /* goes on in the same piece */
            e.out[groups == 1 ? 0 : groups] = g;
            memset(&g, 0, sizeof(g));
        } else {
            pad(&g);
        }
        spread(group_write, &e, streams(&e));
        if (groups > 1 && e.pal) { g = e.out[groups]; memset(&e.out[groups], 0, sizeof(Bw)); }
        ok = ok && !e.bad && !g.bad;
    }
    if (ok) {
        put_head(&f, w, h, bits, col, false);
        put(&f, 0, 1);                                   /* the frame: not the usual one */
        put(&f, 0, 2);
        put(&f, 1, 1);                                   /* without loss */
        put(&f, 0, 2);
        put(&f, 0, 1);
        put(&f, 0, 2);
        put(&f, e.pal ? 3 : 2, 2);                       /* groups of 1024 or 512 */
        put(&f, 0, 2);
        put(&f, 0, 1);
        put(&f, 0, 2);
        put(&f, 1, 1);                                   /* the last one */
        put(&f, 0, 2);
        put(&f, 0, 1); put(&f, 0, 1); put(&f, 0, 2); put(&f, 0, 2);       /* no filters */
        put(&f, 0, 2);
        if (groups == 1) {
            put_toc(&f, &e.out[0].n, 1);
            put_bytes(&f, e.out[0].p, e.out[0].n);
        } else {
            const int ld = e.dim * 8, lf = ((w + ld - 1) / ld) * ((h + ld - 1) / ld), n = 2 + lf + groups;
            size_t* size = (size_t*)calloc((size_t)n, sizeof(size_t));
            ok = size != NULL;
            if (ok) {
                size[0] = g.n;
                for (int i = 0; i < groups; i++) size[2 + lf + i] = e.out[i].n;
                put_toc(&f, size, n);
                put_bytes(&f, g.p, g.n);
                for (int i = 0; i < groups; i++) put_bytes(&f, e.out[i].p, e.out[i].n);
            }
            free(size);
        }
    }
    DeleteCriticalSection(&e.lock);
    for (int i = 0; i <= groups; i++) { if (e.out) free(e.out[i].p); if (e.tok) free(e.tok[i]); }
    free(e.out);
    free(e.tok);
    free(e.ntok);
    free(e.bits);
    free(e.pal);
    free(e.sum);
    free(e.hist);
    free(e.ans);
    free(g.p);
    free(tree);
    free(buf);
    if (!ok) { free(f.p); return false; }
    return finish(&f, bits > 12, out, nout);
}

/* ---- With loss: perceptual colours (XYB), 8 x 8 cosine transforms --------------------------- */

#define AC_CTX   495                /* contexts of each kind of block */
#define AC_KINDS 3                  /* Y, X, B */
#define AC_ALL   (AC_CTX * AC_KINDS)
#define AC_TABS  96
#define CFL      84.0f

typedef struct Lossy {
    Dct             d;
    Enc             e;
    const uint16_t* rgb;
    const float*    lin;            /* signal to light */
    int             w, h, bw, bh, gx, gy;
    bool            hdr;
    float*          px[3];          /* X, Y, B; bw * 8 wide */
    float           wt[3][64];      /* fineness of each coefficient */
    float           base;           /* fineness of a block of 32 */
    float           dc;             /* ...of the means */
    uint8_t*        q;              /* fineness of each block */
    float*          act;
    float           act_mean;
    Tok**           tok;            /* per group of 256 x 256 */
    size_t*         ntok;
    uint32_t      (*cnt)[SYMS];
    uint8_t         map[AC_ALL];
    int             tabs;
    Ans*            ans;
    Bw*             out;
    volatile LONG   bad;
    CRITICAL_SECTION lock;
} Lossy;

static const uint8_t kZig[64] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28,
                                  35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63 };
static const uint8_t kFreq[64] = { 0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 15, 16, 16, 17, 17, 18, 18, 19, 19, 20, 20, 21, 21, 22, 22,
                                   23, 23, 23, 23, 24, 24, 24, 24, 25, 25, 25, 25, 26, 26, 26, 26, 27, 27, 27, 27, 28, 28, 28, 28, 29, 29, 29, 29, 30, 30, 30, 30 };
static const uint8_t kLeft[64] = { 0, 0, 31, 62, 62, 93, 93, 93, 93, 123, 123, 123, 123, 152, 152, 152, 152, 152, 152, 152, 152, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180, 180,
                                   180, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206, 206 };

static void weights(float wt[3][64]) {
    static const float kB[3][6] = { { 3150, 0, -0.4f, -0.4f, -0.4f, -2 }, { 560, 0, -0.3f, -0.3f, -0.3f, -0.3f }, { 512, -2, -1, 0, -1, -2 } };
    for (int c = 0; c < 3; c++) {
        float b[7];
        b[0] = kB[c][0];
        for (int i = 1; i < 6; i++) b[i] = b[i - 1] * (kB[c][i] > 0 ? 1 + kB[c][i] : 1 / (1 - kB[c][i]));
        b[6] = b[5];
        for (int i = 0; i < 64; i++) {
            float s = 5.0f / (1.41421356f + 1e-6f) / 7.0f, dx = (float)(i & 7) * s, dy = (float)(i >> 3) * s, r = sqrtf(dx * dx + dy * dy);
            int   k = (int)r;
            wt[c][i] = b[k] * powf(b[k + 1] / b[k], r - (float)k);
        }
    }
}

/* Signal to X, Y, B; what is outside the picture repeats its edge */
static void xyb_rows(void* ctx, int k) {
    Lossy* l = (Lossy*)ctx;
    const int   W = l->bw * 8;
    const float bias = 0.0037930732552754493f, cb = cbrtf(bias);
    for (int y = k * 8; y < k * 8 + 8; y++) {
        const uint16_t* s = l->rgb + (size_t)(y < l->h ? y : l->h - 1) * (size_t)l->w * 3u;
        float *X = l->px[0] + (size_t)y * (size_t)W, *Y = l->px[1] + (size_t)y * (size_t)W, *B = l->px[2] + (size_t)y * (size_t)W;
        for (int x = 0; x < W; x++) {
            if (x >= l->w) { X[x] = X[x - 1]; Y[x] = Y[x - 1]; B[x] = B[x - 1]; continue; }
            float r = l->lin[s[x * 3]], g = l->lin[s[x * 3 + 1]], b = l->lin[s[x * 3 + 2]];
            if (l->hdr) {                                  /* BT.2020 to the BT.709 that XYB is told from */
                float a = 1.660491f * r - 0.587641f * g - 0.072850f * b, c = -0.124550f * r + 1.132900f * g - 0.008349f * b;
                b = -0.018151f * r - 0.100579f * g + 1.118730f * b;
                r = a;
                g = c;
            }
            float L = 0.30f * r + 0.622f * g + 0.078f * b + bias, M = 0.23f * r + 0.692f * g + 0.078f * b + bias;
            float S = 0.24342268924547819f * r + 0.20476744424496821f * g + 0.55180986650955360f * b + bias;
            L = cbrtf(L > 0 ? L : 0) - cb;
            M = cbrtf(M > 0 ? M : 0) - cb;
            X[x] = 0.5f * (L - M);
            Y[x] = 0.5f * (L + M);
            B[x] = cbrtf(S > 0 ? S : 0) - cb;
        }
    }
}

static float g_cos[8][8];           /* [frequency][place], for a mean of 1 at frequency 0 */

/* The frequency across goes down, as the format has it */
static void dct8(const float* s, int stride, float* o) {
    float t[64];
    for (int y = 0; y < 8; y++) {                          /* rows: t[frequency across][y] */
        const float* p = s + (size_t)y * (size_t)stride;
        const float a[4] = { p[0] + p[7], p[1] + p[6], p[2] + p[5], p[3] + p[4] }, b[4] = { p[0] - p[7], p[1] - p[6], p[2] - p[5], p[3] - p[4] };
        for (int u = 0; u < 8; u++) {
            const float* q = u & 1 ? b : a;
            t[u * 8 + y] = q[0] * g_cos[u][0] + q[1] * g_cos[u][1] + q[2] * g_cos[u][2] + q[3] * g_cos[u][3];
        }
    }
    for (int u = 0; u < 8; u++) {
        const float* p = t + u * 8;
        const float a[4] = { p[0] + p[7], p[1] + p[6], p[2] + p[5], p[3] + p[4] }, b[4] = { p[0] - p[7], p[1] - p[6], p[2] - p[5], p[3] - p[4] };
        for (int v = 0; v < 8; v++) {
            const float* q = v & 1 ? b : a;
            o[u * 8 + v] = q[0] * g_cos[v][0] + q[1] * g_cos[v][1] + q[2] * g_cos[v][2] + q[3] * g_cos[v][3];
        }
    }
}

/* How busy each block is: where there is much, an error is seen less */
static void act_rows(void* ctx, int by) {
    Lossy* l = (Lossy*)ctx;
    const int W = l->bw * 8;
    double sum = 0;
    for (int bx = 0; bx < l->bw; bx++) {
        const float* p = l->px[1] + (size_t)by * 8u * (size_t)W + bx * 8;
        float lo = 1e9f;                                   /* of its quietest quarter: an edge on flat ground hides nothing beside it */
        for (int q = 0; q < 4; q++) {
            float a = 0;
            for (int y = 0; y < 4; y++) for (int x = 0; x < 4; x++) {
                const float* s = p + (q >> 1) * 4 * W + (q & 1) * 4 + y * W + x;
                const int dx = bx * 8 + (q & 1) * 4 + x + 1 < W ? 1 : -1, dy = by * 8 + (q >> 1) * 4 + y + 1 < l->bh * 8 ? W : -W;
                a += fabsf(s[0] - s[dx]) + fabsf(s[0] - s[dy]);
            }
            if (a < lo) lo = a;
        }
        l->act[(size_t)by * (size_t)l->bw + bx] = lo / 32.0f;
        sum += lo / 32.0f;
    }
    (void)sum;
}
static void fine_rows(void* ctx, int by) {
    Lossy* l = (Lossy*)ctx;
    for (int bx = 0; bx < l->bw; bx++) {
        float a = 0, n = 0;
        for (int y = by - 1; y <= by + 1; y++) for (int x = bx - 1; x <= bx + 1; x++) {
            if (x < 0 || y < 0 || x >= l->bw || y >= l->bh) continue;
            float k = x == bx && y == by ? 4.0f : 1.0f;
            a += k * l->act[(size_t)y * (size_t)l->bw + x];
            n += k;
        }
        float f = 32.0f * powf((0.0040f + 0.0032f) / (0.0040f + a / n), 0.38f);
        f = f < 14 ? 14 : f > 52 ? 52 : f;
        l->q[(size_t)by * (size_t)l->bw + bx] = (uint8_t)lroundf(f);
    }
}

static inline float unq(int c, int q) {                    /* what the decoder makes of a number */
    static const float kOne[3] = { 1 - 0.05465007330715401f, 1 - 0.07005449891748593f, 1 - 0.049935103337343655f };
    return q == 0 ? 0 : q == 1 ? kOne[c] : q == -1 ? -kOne[c] : (float)q - 0.145f / (float)q;
}

static void dct_group(void* ctx, int g) {
    Lossy*    l = (Lossy*)ctx;
    const int W = l->bw * 8, x0 = g % l->gx * 32, y0 = g / l->gx * 32;
    const int w = l->bw - x0 < 32 ? l->bw - x0 : 32, h = l->bh - y0 < 32 ? l->bh - y0 : 32;
    float*    co = (float*)malloc((size_t)(w * h) * 3u * 64u * sizeof(float));
    Tok*      t  = (Tok*)malloc((size_t)(w * h) * 3u * 64u * sizeof(Tok));
    size_t    n  = 0;
    uint32_t (*cnt)[SYMS] = (uint32_t(*)[SYMS])calloc(AC_ALL, sizeof(*cnt));
    if (!co || !t || !cnt) { free(co); free(t); free(cnt); InterlockedExchange(&l->bad, 1); return; }
    for (int by = 0; by < h; by++) for (int bx = 0; bx < w; bx++)
        for (int c = 0; c < 3; c++) dct8(l->px[c] + (size_t)(y0 + by) * 8u * (size_t)W + (x0 + bx) * 8, W, co + ((size_t)(by * w + bx) * 3u + (size_t)c) * 64u);
    /* How much of Y there is in X and in B, per 64 x 64 pixels */
    for (int ty = 0; ty < h; ty += 8) for (int tx = 0; tx < w; tx += 8) {
        double yy[2] = { 1e-9, 1e-9 }, xy[2] = { 0, 0 };
        for (int by = ty; by < ty + 8 && by < h; by++) for (int bx = tx; bx < tx + 8 && bx < w; bx++) {
            const float* p = co + (size_t)(by * w + bx) * 192u;
            for (int k = 1; k < 64; k++) {
                const float wx = l->wt[0][k], wb = l->wt[2][k], Y = p[64 + k];
                yy[0] += Y * Y * wx * wx;  xy[0] += Y * p[k] * wx * wx;
                yy[1] += Y * Y * wb * wb;  xy[1] += Y * (p[128 + k] - Y) * wb * wb;
            }
        }
        const size_t at = (size_t)((y0 + ty) / 8) * (size_t)l->d.tw + (size_t)((x0 + tx) / 8);
        for (int c = 0; c < 2; c++) {
            long v = lround(xy[c] / yy[c] * CFL);
            l->d.cfl[c][at] = (int32_t)(v < -127 ? -127 : v > 127 ? 127 : v);
        }
    }
    uint8_t* nz = (uint8_t*)calloc(3, 32 * 33);            /* how many are not 0, with a row above */
    if (!nz) { free(co); free(t); free(cnt); InterlockedExchange(&l->bad, 1); return; }
    for (int by = 0; by < h; by++) for (int bx = 0; bx < w; bx++) {
        const size_t at = (size_t)(y0 + by) * (size_t)l->bw + (size_t)(x0 + bx), ta = (size_t)((y0 + by) / 8) * (size_t)l->d.tw + (size_t)((x0 + bx) / 8);
        const float  f = l->base * (float)l->q[at] / 32.0f, k2 = (float)l->d.cfl[0][ta] / CFL, k3 = 1.0f + (float)l->d.cfl[1][ta] / CFL;
        float*       p = co + (size_t)(by * w + bx) * 192u;
        float        rec[64];
        int          q[3][64];
        /* Means */
        static const float kDc[3] = { 4096, 512, 256 };
        const int32_t qy = (int32_t)lroundf(p[64] * kDc[1] * l->dc);
        l->d.lf[0][at] = qy;
        l->d.lf[1][at] = (int32_t)lroundf(p[0] * kDc[0] * l->dc);
        l->d.lf[2][at] = (int32_t)lroundf((p[128] - (float)qy / (kDc[1] * l->dc)) * kDc[2] * l->dc);
        for (int i = 0; i < 3; i++) {
            const int    c  = i == 0 ? 1 : i == 1 ? 0 : 2;
            const float* v  = p + c * 64;
            int          nn = 0, last = 0;
            for (int k = 1; k < 64; k++) {
                const int   z = kZig[k];
                const float s = l->wt[c][z] * f, r = (v[z] - (c == 0 ? rec[z] * k2 : c == 2 ? rec[z] * k3 : 0)) * s, a = fabsf(r);
                const float dead = c != 1 ? 0.64f : k < 10 ? 0.56f : k < 28 ? 0.60f : 0.65f;
                int         m = a < dead ? 0 : a < 1.5f ? 1 : (int)(a + 0.46f);
                q[c][k] = r < 0 ? -m : m;
                if (m) { nn++; last = k; }
                if (c == 1) rec[z] = unq(1, q[c][k]) / s;
            }
            uint8_t* row = nz + (size_t)c * 32u * 33u + (size_t)(by + 1) * 32u + bx;
            const int top = row[-32], lf = bx ? row[-1] : 0;
            const int guess = !bx ? (by ? top : 32) : !by ? lf : (top + lf + 1) / 2, kind = i;
            *row = (uint8_t)nn;
            const int nc = (guess < 8 ? guess : 4 + (guess > 64 ? 64 : guess) / 2) * AC_KINDS + kind;
            t[n] = tok_make((uint32_t)nn, nc);
            cnt[nc][t[n++].sym]++;
            (void)last;
            int left = nn, prev = nn > 4 ? 0 : 1;
            for (int k = 1; k < 64 && left; k++) {
                const int cc = 37 * AC_KINDS + 458 * kind + (kLeft[left] + kFreq[k]) * 2 + prev;
                t[n] = tok_make(zigzag(q[c][k]), cc);
                cnt[cc][t[n++].sym]++;
                prev = q[c][k] != 0;
                left -= prev;
            }
        }
    }
    l->tok[g]  = t;
    l->ntok[g] = n;
    EnterCriticalSection(&l->lock);
    for (int i = 0; i < AC_ALL; i++) for (int k = 0; k < SYMS; k++) l->cnt[i][k] += cnt[i][k];
    LeaveCriticalSection(&l->lock);
    free(nz);
    free(co);
    free(cnt);
}

/* Contexts that behave alike share a table */
static double hist_bits(const uint32_t* h) {
    double n = 0, s = 0;
    for (int i = 0; i < SYMS; i++) if (h[i]) { n += h[i]; s -= h[i] * log2((double)h[i]); }
    return n > 0 ? s + n * log2(n) : 0;
}
static double far_from(const uint32_t* a, double ab, const uint32_t* b, double bb) {
    uint32_t m[SYMS];
    for (int i = 0; i < SYMS; i++) m[i] = a[i] + b[i];
    return hist_bits(m) - ab - bb;
}
static bool ac_tables(Lossy* l, uint32_t (*sum)[SYMS]) {
    double* own  = (double*)malloc(AC_ALL * sizeof(double));
    double* dist = (double*)malloc(AC_ALL * sizeof(double));
    int*    of   = (int*)malloc(AC_ALL * sizeof(int));
    if (!own || !dist || !of) { free(own); free(dist); free(of); return false; }
    int seed = 0;
    uint64_t most = 0;
    for (int i = 0; i < AC_ALL; i++) {
        uint64_t n = 0;
        for (int k = 0; k < SYMS; k++) n += l->cnt[i][k];
        own[i]  = hist_bits(l->cnt[i]);
        of[i]   = n ? 0 : -1;
        dist[i] = n ? 1e300 : -1;
        if (n > most) { most = n; seed = i; }
    }
    int    n = 0;
    double bits[AC_TABS];
    for (; n < AC_TABS; n++) {                             /* each new one, the furthest from all there are */
        memcpy(sum[n], l->cnt[seed], sizeof(sum[n]));
        bits[n] = own[seed];
        double top = 0;
        int    at = -1;
        for (int i = 0; i < AC_ALL; i++) {
            if (of[i] < 0) continue;
            double d = far_from(l->cnt[i], own[i], sum[n], bits[n]);
            if (d < dist[i]) { dist[i] = d; of[i] = n; }
            if (dist[i] > top) { top = dist[i]; at = i; }
        }
        if (top < 100 || at < 0) { n++; break; }
        seed = at;
    }
    for (int it = 0; it < 2; it++) {
        memset(sum, 0, (size_t)n * sizeof(*sum));
        for (int i = 0; i < AC_ALL; i++) if (of[i] >= 0) for (int k = 0; k < SYMS; k++) sum[of[i]][k] += l->cnt[i][k];
        for (int j = 0; j < n; j++) bits[j] = hist_bits(sum[j]);
        for (int i = 0; it == 0 && i < AC_ALL; i++) {
            if (of[i] < 0) continue;
            double best = 1e300;
            for (int j = 0; j < n; j++) { double d = far_from(l->cnt[i], own[i], sum[j], bits[j]); if (d < best) { best = d; of[i] = j; } }
        }
    }
    /* Numbered as they appear, without those nobody uses */
    int     no[AC_TABS], k = 0;
    uint32_t (*tmp)[SYMS] = (uint32_t(*)[SYMS])malloc((size_t)n * sizeof(*tmp));
    if (tmp) {
        memcpy(tmp, sum, (size_t)n * sizeof(*tmp));
        for (int j = 0; j < n; j++) no[j] = -1;
        uint8_t last = 0;
        for (int i = 0; i < AC_ALL; i++) {
            if (of[i] >= 0) {
                if (no[of[i]] < 0) { memcpy(sum[k], tmp[of[i]], sizeof(sum[k])); no[of[i]] = k++; }
                last = (uint8_t)no[of[i]];
            }
            l->map[i] = last;
        }
        l->tabs = k ? k : 1;
    }
    bool ok = tmp != NULL;
    free(tmp);
    free(own);
    free(dist);
    free(of);
    return ok;
}

static void dct_write(void* ctx, int g) {
    Lossy* l = (Lossy*)ctx;
    Bw*    b = &l->out[g];
    if (!put_tokens(b, l->tok[g], l->ntok[g], l->ans, l->map) || b->bad) InterlockedExchange(&l->bad, 1);
}

/* Bits of one after those of another */
static void put_bw(Bw* b, const Bw* s) {
    size_t i = 0;
    for (; i + 4 <= s->n; i += 4) { uint32_t v; memcpy(&v, s->p + i, 4); put(b, v, 32); }
    for (; i < s->n; i++) put(b, s->p[i], 8);
    if (s->na) put(b, (uint32_t)(s->acc & ((1ull << s->na) - 1u)), s->na);
}

static void put_u32(Bw* b, uint32_t v, const uint32_t from[4], const int bits[4]) {
    int k = 3;
    while (k > 0 && v < from[k]) k--;
    put(b, (uint32_t)k, 2);
    put(b, v - from[k], bits[k]);
}

bool rata_jxl_lossy(const uint16_t* rgb, int w, int h, int bits, RataJxlColour col, int quality, uint8_t** out, size_t* nout) {
    if (w < 1 || h < 1 || bits < 8 || bits > 16) return false;
    if (quality < 1) quality = 1;
    if (quality > 99) quality = 99;
    for (int i = 0; i < 64; i++) g_div[i] = (1u << 24) / (uint32_t)(i + 1);
    for (int u = 0; u < 8; u++) for (int x = 0; x < 8; x++) g_cos[u][x] = (float)(cos((2 * x + 1) * u * 3.14159265358979323846 / 16) * (u ? 1.41421356237309505 : 1.0) / 8.0);
    Lossy* l = (Lossy*)calloc(1, sizeof(Lossy));
    if (!l) return false;
    Enc* e = &l->e;
    l->rgb = rgb;
    l->w = w; l->h = h;
    l->bw = (w + 7) / 8; l->bh = (h + 7) / 8;
    l->gx = (w + 255) / 256; l->gy = (h + 255) / 256;
    l->hdr = col == RATA_JXL_PQ;
    const int    groups = l->gx * l->gy, nlf = ((w + 2047) / 2048) * ((h + 2047) / 2048);
    const size_t px = (size_t)l->bw * (size_t)l->bh * 64u, bl = px / 64u;
    weights(l->wt);
    /* 1: the first difference that is seen; more: further away from the picture */
    const float away = quality >= 30 ? 0.1f + (float)(100 - quality) * 0.09f : 53.0f / 3000.0f * (float)(quality * quality) - 23.0f / 20.0f * (float)quality + 25.0f;
    uint32_t scale = (uint32_t)lroundf(0.79f / away * 65536.0f / 32.0f);
    if (scale < 1) scale = 1;
    if (scale > 32768) scale = 32768;
    l->base = (float)scale * 32.0f / 65536.0f;
    float dcf = 1.12f / (away < 2.9f ? away * 0.5f + 0.5f * powf(away, 0.8f) : 2.9f * powf(away / 2.9f, 0.57f));
    uint32_t qdc = (uint32_t)lroundf(dcf * 65536.0f / (float)scale);
    if (qdc < 1) qdc = 1;
    if (qdc > 65536) qdc = 65536;
    l->dc = (float)scale * (float)qdc / 65536.0f;

    float* lin = (float*)malloc(65536 * sizeof(float));
    float* buf = (float*)malloc(px * 3u * sizeof(float));
    Dct*   d = &l->d;
    d->nlf = nlf;
    d->bw = l->bw; d->bh = l->bh;
    d->tw = (l->bw + 7) / 8; d->th = (l->bh + 7) / 8;
    int32_t* lf  = (int32_t*)calloc(bl * 4u, 4);
    int32_t* cfl = (int32_t*)calloc((size_t)d->tw * (size_t)d->th * 2u, 4);
    d->info = (int32_t*)calloc((size_t)nlf * 131072u, 4);
    l->q    = (uint8_t*)malloc(bl);
    l->act  = (float*)malloc(bl * sizeof(float));
    l->tok  = (Tok**)calloc((size_t)groups, sizeof(Tok*));
    l->ntok = (size_t*)calloc((size_t)groups, sizeof(size_t));
    l->out  = (Bw*)calloc((size_t)groups, sizeof(Bw));
    l->cnt  = (uint32_t(*)[SYMS])calloc(AC_ALL, sizeof(*l->cnt));
    l->ans  = (Ans*)calloc(AC_TABS, sizeof(Ans));
    uint32_t (*sum)[SYMS] = (uint32_t(*)[SYMS])calloc(AC_TABS, sizeof(*sum));
    e->hist = (Hist*)calloc(SLOTS * BINS, sizeof(Hist));
    e->out  = (Bw*)calloc((size_t)nlf * 2u, sizeof(Bw));
    e->tok  = (Tok**)calloc((size_t)nlf * 2u, sizeof(Tok*));
    e->ntok = (size_t*)calloc((size_t)nlf * 2u, sizeof(size_t));
    e->ans  = (Ans*)calloc(257, sizeof(Ans));
    e->bits = (float*)malloc(256 * SYMS * sizeof(float));
    e->sum  = (uint32_t(*)[ALPHA])calloc(257, sizeof(*e->sum));
    e->gx = e->gy = 1;
    e->dct = d;
    bool   ok = lin && buf && lf && cfl && d->info && l->q && l->act && l->tok && l->ntok && l->out && l->cnt && l->ans && sum && e->hist && e->out && e->tok && e->ntok && e->ans && e->bits && e->sum;
    Tok*   tree = NULL;
    size_t nt = 0;
    double cost = 0;
    Bw     g = { 0 }, a = { 0 }, f = { 0 };
    InitializeCriticalSection(&l->lock);
    InitializeCriticalSection(&e->lock);
    if (ok) {
        for (int i = 0; i < 65536; i++) {
            const double v = i / 65535.0;
            if (l->hdr) {                                  /* 1 = 255 nits */
                double p = pow(v, 1.0 / 78.84375), k = p - 0.8359375;
                lin[i] = (float)(10000.0 / 255.0 * pow((k > 0 ? k : 0) / (18.8515625 - 18.6875 * p), 1.0 / 0.1593017578125));
            } else lin[i] = (float)(v <= 0.04045 ? v / 12.92 : pow((v + 0.055) / 1.055, 2.4));
        }
        l->lin = lin;
        for (int c = 0; c < 3; c++) { l->px[c] = buf + px * (size_t)c; d->lf[c] = lf + bl * (size_t)c; }
        d->sharp  = lf + bl * 3u;
        d->cfl[0] = cfl;
        d->cfl[1] = cfl + (size_t)d->tw * (size_t)d->th;
        spread(xyb_rows, l, l->bh);
        spread(act_rows, l, l->bh);
        spread(fine_rows, l, l->bh);
        spread(dct_group, l, groups);
        for (int s = 0; s < nlf; s++) {                    /* all blocks are 8 x 8: kind 0 */
            const int lw = (l->bw + 255) / 256, x0 = s % lw * 256, y0 = s / lw * 256;
            const int bw = l->bw - x0 < 256 ? l->bw - x0 : 256, bh = l->bh - y0 < 256 ? l->bh - y0 : 256;
            int32_t* p = d->info + (size_t)s * 131072u + (size_t)(bw * bh);
            for (int y = 0; y < bh; y++) for (int x = 0; x < bw; x++) *p++ = l->q[(size_t)(y0 + y) * (size_t)l->bw + (size_t)(x0 + x)] - 1;
        }
        for (size_t i = 0; i < bl; i++) d->sharp[i] = 4;
        ok = !l->bad && ac_tables(l, sum);
    }
    if (ok) {
        for (int i = 0; i < l->tabs; i++) {
            uint32_t m[ALPHA] = { 0 };
            memcpy(m, sum[i], sizeof(sum[i]));
            ans_normalise(m, l->ans[i].f);
            ans_table(&l->ans[i]);
        }
        spread(dct_write, l, groups);
        spread(group_count, e, streams(e));
        ok = !l->bad && !e->bad && make_tree(e, &tree, &nt, &e->leaves, &cost) && e->leaves <= 250 && streams_ready(e);
    }
    if (ok) {
        /* For all */
        static const uint32_t kS[4] = { 1, 2049, 4097, 8193 }, kQ[4] = { 16, 1, 1, 1 };
        static const int      kSb[4] = { 11, 11, 12, 16 };
        (void)kQ;
        put(&g, 1, 1);                                     /* usual weights of the means */
        put_u32(&g, scale, kS, kSb);
        if (qdc == 16)       put(&g, 0, 2);
        else if (qdc <= 32)  { put(&g, 1, 2); put(&g, qdc - 1, 5); }
        else if (qdc <= 256) { put(&g, 2, 2); put(&g, qdc - 1, 8); }
        else                 { put(&g, 3, 2); put(&g, qdc - 1, 16); }
        put(&g, 0, 1);                                     /* contexts by channel alone */
        put(&g, 0, 16);
        uint8_t km[39];
        for (int i = 0; i < 39; i++) km[i] = (uint8_t)(i / 13);
        ok = put_map(&g, km, 39);
        put(&g, 1, 1);                                     /* usual share of Y in the others */
        ok = ok && put_tables(e, &g, tree, nt);
        /* For the coefficients */
        put(&a, 1, 1);                                     /* usual weights */
        int pb = 0;
        while ((1 << pb) < groups) pb++;
        put(&a, 0, pb);                                    /* one set of tables */
        put(&a, 2, 2);                                     /* usual order */
        put(&a, 0, 1);
        ok = ok && put_map(&a, l->map, AC_ALL);
        put(&a, 0, 1);
        put(&a, ALPHA_LOG - 5, 2);
        for (int i = 0; i < l->tabs; i++) put_cfg(&a);
        for (int i = 0; i < l->tabs; i++) put_hist(&a, l->ans[i].f);
    }
    Bw* lg = (Bw*)calloc((size_t)nlf, sizeof(Bw));
    if (ok && lg) {
        spread(group_write, e, streams(e));
        for (int s = 0; s < nlf; s++) {
            const int lw = (l->bw + 255) / 256, x0 = s % lw * 256, y0 = s / lw * 256;
            const int n = (l->bw - x0 < 256 ? l->bw - x0 : 256) * (l->bh - y0 < 256 ? l->bh - y0 : 256);
            int nb = 0;
            while ((1 << nb) < n) nb++;
            put(&lg[s], 0, 2);                             /* no finer than that */
            put_bw(&lg[s], &e->out[s]);
            put(&lg[s], (uint32_t)(n - 1), nb);
            put_bw(&lg[s], &e->out[nlf + s]);
            ok = ok && !lg[s].bad;
        }
        put_head(&f, w, h, bits, col, true);
        put(&f, 0, 1);
        put(&f, 0, 2);
        put(&f, 0, 1);                                     /* with loss */
        put(&f, 0, 2);
        put(&f, 0, 2);
        put(&f, 2, 3); put(&f, 2, 3);                      /* X and B as the tables say */
        put(&f, 0, 2);
        put(&f, 0, 1);
        put(&f, 0, 2);
        put(&f, 1, 1);
        put(&f, 0, 2);
        put(&f, 0, 1);                                     /* filters: the one that keeps edges, once, where it is coarse */
        put(&f, 0, 1);
        const bool epf = away > 1.2f;
        put(&f, epf, 2);
        if (epf) put(&f, 0, 3);
        put(&f, 0, 2);
        put(&f, 0, 2);
        if (groups == 1) {
            put_bw(&g, &lg[0]);
            put_bw(&g, &a);
            put_bw(&g, &l->out[0]);
            pad(&g);
            put_toc(&f, &g.n, 1);
            put_bytes(&f, g.p, g.n);
        } else {
            const int n = 2 + nlf + groups;
            size_t* size = (size_t*)calloc((size_t)n, sizeof(size_t));
            ok = ok && size;
            if (ok) {
                pad(&g);
                pad(&a);
                size[0] = g.n;
                size[1 + nlf] = a.n;
                for (int i = 0; i < nlf; i++) { pad(&lg[i]); size[1 + i] = lg[i].n; }
                for (int i = 0; i < groups; i++) { pad(&l->out[i]); size[2 + nlf + i] = l->out[i].n; }
                put_toc(&f, size, n);
                put_bytes(&f, g.p, g.n);
                for (int i = 0; i < nlf; i++) put_bytes(&f, lg[i].p, lg[i].n);
                put_bytes(&f, a.p, a.n);
                for (int i = 0; i < groups; i++) put_bytes(&f, l->out[i].p, l->out[i].n);
            }
            free(size);
        }
        ok = ok && !g.bad && !a.bad && !e->bad;
    } else ok = false;
    DeleteCriticalSection(&l->lock);
    DeleteCriticalSection(&e->lock);
    for (int i = 0; i < groups; i++) { if (l->tok) free(l->tok[i]); if (l->out) free(l->out[i].p); }
    for (int i = 0; i < nlf * 2; i++) { if (e->tok) free(e->tok[i]); if (e->out) free(e->out[i].p); }
    for (int i = 0; lg && i < nlf; i++) free(lg[i].p);
    void* all[] = { lin, buf, lf, cfl, d->info, l->q, l->act, l->tok, l->ntok, l->out, l->cnt, l->ans, sum, e->hist, e->out, e->tok, e->ntok, e->ans, e->bits, e->sum, lg, tree, g.p, a.p, l };
    for (size_t i = 0; i < sizeof(all) / sizeof(all[0]); i++) free(all[i]);
    if (!ok) { free(f.p); return false; }
    return finish(&f, false, out, nout);
}
