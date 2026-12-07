/* Lossless WebP (VP8L): the picture is coded twice, as it is and with each pixel predicted from its
   neighbours, as copies of earlier pixels (LZ77), recent colors (color cache) and single pixels, all
   with prefix codes. The smaller one is written. */

#include "media/rata_webp.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CACHE_BITS  10
#define CACHE_SIZE  (1 << CACHE_BITS)
#define WINDOW      (1 << 20)               /* positions remembered; a copy reaches WINDOW - 120 back */
#define HASH_BITS   20
#define MAX_LEN     4096
#define MAX_TRIES   16
#define GREEN_SYMS  (256 + 24 + CACHE_SIZE)
#define DIST_SYMS   40
#define MODE_BITS   5                       /* one way to predict for each 32 x 32 pixels */

/* ---- Bits ---------------------------------------------------------------------------------- */

typedef struct Bits { uint8_t* b; size_t n, cap; uint64_t acc; int na; bool bad; } Bits;

static void put(Bits* o, uint32_t v, int n)
{
    o->acc |= (uint64_t)v << o->na;
    o->na += n;
    while (o->na >= 8) {
        if (o->n == o->cap) {
            size_t   cap = o->cap * 2u + 65536u;
            uint8_t* p = (uint8_t*)realloc(o->b, cap);
            if (!p) { o->bad = true; o->na = 0; o->acc = 0; return; }
            o->b = p;
            o->cap = cap;
        }
        o->b[o->n++] = (uint8_t)o->acc;
        o->acc >>= 8;
        o->na -= 8;
    }
}

/* ---- Prefix codes -------------------------------------------------------------------------- */

typedef struct Code { int n; uint32_t hist[GREEN_SYMS]; uint8_t len[GREEN_SYMS]; uint16_t code[GREEN_SYMS]; } Code;

typedef struct Leaf { uint64_t w; int sym; } Leaf;

static int by_weight(const void* a, const void* b)
{
    const Leaf *x = (const Leaf*)a, *y = (const Leaf*)b;
    return x->w != y->w ? (x->w < y->w ? -1 : 1) : x->sym - y->sym;
}

/* Lengths of at most limit bits. One symbol alone gets length 1 here and takes no bits when coded. */
static void code_lengths(const uint32_t* hist, int n, int limit, uint8_t* len)
{
    static const int kMaxNodes = 2 * GREEN_SYMS;
    memset(len, 0, (size_t)n);
    Leaf*     lf     = (Leaf*)malloc((size_t)n * sizeof(Leaf));
    uint64_t* weight = (uint64_t*)malloc((size_t)kMaxNodes * sizeof(uint64_t));
    int*      parent = (int*)malloc((size_t)kMaxNodes * sizeof(int));
    uint8_t*  depth  = (uint8_t*)malloc((size_t)kMaxNodes);
    for (uint64_t least = 1; lf && weight && parent && depth; least *= 2) {
        int m = 0;
        for (int i = 0; i < n; ++i) if (hist[i]) { lf[m].w = hist[i] > least ? hist[i] : least; lf[m++].sym = i; }
        if (m == 0) break;
        if (m == 1) { len[lf[0].sym] = 1; break; }
        qsort(lf, (size_t)m, sizeof(Leaf), by_weight);
        for (int i = 0; i < m; ++i) weight[i] = lf[i].w;
        int a = 0, b = m, top = m;                              /* the two rows to take the lightest from */
        for (; top < 2 * m - 1; ++top) {
            int p[2];
            for (int k = 0; k < 2; ++k) p[k] = (b >= top || (a < m && weight[a] <= weight[b])) ? a++ : b++;
            weight[top] = weight[p[0]] + weight[p[1]];
            parent[p[0]] = parent[p[1]] = top;
        }
        int deepest = 0;
        depth[top - 1] = 0;
        for (int i = top - 2; i >= 0; --i) {
            depth[i] = (uint8_t)(depth[parent[i]] + 1);
            if (i < m && depth[i] > deepest) deepest = depth[i];
        }
        if (deepest > limit) continue;                          /* rare symbols count for more, and again */
        for (int i = 0; i < m; ++i) len[lf[i].sym] = depth[i];
        break;
    }
    free(lf); free(weight); free(parent); free(depth);
}

/* Canonical codes, already turned round for a writer that starts with the lowest bit */
static void code_words(const uint8_t* len, int n, uint16_t* code)
{
    uint32_t count[17] = { 0 }, next[17] = { 0 };
    for (int i = 0; i < n; ++i) count[len[i]]++;
    count[0] = 0;
    for (int l = 1; l <= 15; ++l) next[l + 1] = (next[l] + count[l]) << 1;
    for (int i = 0; i < n; ++i) {
        uint32_t c = len[i] ? next[len[i]]++ : 0u, r = 0;
        for (int k = 0; k < len[i]; ++k) r |= ((c >> k) & 1u) << (len[i] - 1 - k);
        code[i] = (uint16_t)r;
    }
}

static void write_code(Bits* o, Code* c)
{
    int used = 0, sym[2] = { 0, 0 };
    for (int i = 0; i < c->n; ++i) if (c->len[i]) { if (used < 2) sym[used] = i; used++; }
    if (used == 0 || (used <= 2 && sym[0] < 256 && sym[1] < 256)) {
        put(o, 1, 1);
        put(o, used == 2, 1);
        if (sym[0] > 1) { put(o, 1, 1); put(o, (uint32_t)sym[0], 8); }
        else            { put(o, 0, 1); put(o, (uint32_t)sym[0], 1); }
        if (used == 2) put(o, (uint32_t)sym[1], 8);
    } else {
        /* The lengths, runs of them joined: 16 repeats the last one, 17 and 18 are zeros */
        static const uint8_t kOrder[19] = { 17, 18, 0, 1, 2, 3, 4, 5, 16, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15 };
        uint8_t  tok[GREEN_SYMS], ext[GREEN_SYMS], ll[19];
        uint16_t lc[19];
        uint32_t h[19] = { 0 };
        int nt = 0, prev = 8;
        for (int i = 0; i < c->n;) {
            int v = c->len[i], run = 1;
            while (i + run < c->n && c->len[i + run] == v) ++run;
            i += run;
            if (v && v != prev) { tok[nt] = (uint8_t)v; ext[nt++] = 0; prev = v; --run; }
            while (run > 0) {
                int t = v, k = 1, e = 0;
                if (v == 0 && run >= 11)     { t = 18; k = run > 138 ? 138 : run; e = k - 11; }
                else if (v == 0 && run >= 3) { t = 17; k = run > 10 ? 10 : run;   e = k - 3; }
                else if (v && run >= 3)      { t = 16; k = run > 6 ? 6 : run;     e = k - 3; }
                tok[nt] = (uint8_t)t; ext[nt++] = (uint8_t)e;
                run -= k;
            }
        }
        for (int i = 0; i < nt; ++i) h[tok[i]]++;
        code_lengths(h, 19, 7, ll);
        code_words(ll, 19, lc);
        int nl = 19, kinds = 0;
        while (nl > 4 && ll[kOrder[nl - 1]] == 0) --nl;
        for (int i = 0; i < 19; ++i) kinds += ll[i] != 0;
        put(o, 0, 1);
        put(o, (uint32_t)(nl - 4), 4);
        for (int i = 0; i < nl; ++i) put(o, ll[kOrder[i]], 3);
        put(o, 0, 1);                                           /* the lengths of the whole alphabet follow */
        for (int i = 0; i < nt; ++i) {
            if (kinds > 1) put(o, lc[tok[i]], ll[tok[i]]);
            if (tok[i] >= 16) put(o, ext[i], tok[i] == 16 ? 2 : tok[i] == 17 ? 3 : 7);
        }
    }
    if (used == 1) { memset(c->len, 0, (size_t)c->n); memset(c->code, 0, (size_t)c->n * sizeof(c->code[0])); }
}

/* ---- Copies, recent colors, single pixels -------------------------------------------------- */

typedef struct Token { uint32_t v; int32_t len; } Token;        /* len 0: pixel v; -1: cache entry v; else a copy, v its distance code */

typedef struct Coded {
    Token* t;
    size_t n, cap;
    Code   c[5];                                                /* green + lengths + cache, red, blue, alpha, distance */
    bool   cache, bad;
} Coded;

static void add_token(Coded* k, uint32_t v, int32_t len)
{
    if (k->n == k->cap) {
        size_t cap = k->cap * 2u + 65536u;
        Token* p = (Token*)realloc(k->t, cap * sizeof(Token));
        if (!p) { k->bad = true; return; }
        k->t = p;
        k->cap = cap;
    }
    k->t[k->n].v = v;
    k->t[k->n++].len = len;
}

/* Lengths and distances (v >= 1): a symbol for the size, then extra bits */
static int size_symbol(uint32_t v, int* n_extra, uint32_t* extra)
{
    uint32_t d = v - 1u;
    *n_extra = 0;
    *extra = 0;
    if (d < 4u) return (int)d;
    int hb = 31 - __builtin_clz(d);
    *n_extra = hb - 1;
    *extra = d & ((1u << (hb - 1)) - 1u);
    return 2 * hb + (int)((d >> (hb - 1)) & 1u);
}

/* The places near a pixel that have a short distance code, nearest first: x to the left, y up */
static const int8_t kNear[120][2] = {
    { 0, 1 }, { 1, 0 }, { 1, 1 }, { -1, 1 }, { 0, 2 }, { 2, 0 }, { 1, 2 }, { -1, 2 }, { 2, 1 }, { -2, 1 },
    { 2, 2 }, { -2, 2 }, { 0, 3 }, { 3, 0 }, { 1, 3 }, { -1, 3 }, { 3, 1 }, { -3, 1 }, { 2, 3 }, { -2, 3 },
    { 3, 2 }, { -3, 2 }, { 0, 4 }, { 4, 0 }, { 1, 4 }, { -1, 4 }, { 4, 1 }, { -4, 1 }, { 3, 3 }, { -3, 3 },
    { 2, 4 }, { -2, 4 }, { 4, 2 }, { -4, 2 }, { 0, 5 }, { 3, 4 }, { -3, 4 }, { 4, 3 }, { -4, 3 }, { 5, 0 },
    { 1, 5 }, { -1, 5 }, { 5, 1 }, { -5, 1 }, { 2, 5 }, { -2, 5 }, { 5, 2 }, { -5, 2 }, { 4, 4 }, { -4, 4 },
    { 3, 5 }, { -3, 5 }, { 5, 3 }, { -5, 3 }, { 0, 6 }, { 6, 0 }, { 1, 6 }, { -1, 6 }, { 6, 1 }, { -6, 1 },
    { 2, 6 }, { -2, 6 }, { 6, 2 }, { -6, 2 }, { 4, 5 }, { -4, 5 }, { 5, 4 }, { -5, 4 }, { 3, 6 }, { -3, 6 },
    { 6, 3 }, { -6, 3 }, { 0, 7 }, { 7, 0 }, { 1, 7 }, { -1, 7 }, { 5, 5 }, { -5, 5 }, { 7, 1 }, { -7, 1 },
    { 4, 6 }, { -4, 6 }, { 6, 4 }, { -6, 4 }, { 2, 7 }, { -2, 7 }, { 7, 2 }, { -7, 2 }, { 3, 7 }, { -3, 7 },
    { 7, 3 }, { -7, 3 }, { 5, 6 }, { -5, 6 }, { 6, 5 }, { -6, 5 }, { 8, 0 }, { 4, 7 }, { -4, 7 }, { 7, 4 },
    { -7, 4 }, { 8, 1 }, { 8, 2 }, { 6, 6 }, { -6, 6 }, { 8, 3 }, { 5, 7 }, { -5, 7 }, { 7, 5 }, { -7, 5 },
    { 8, 4 }, { 6, 7 }, { -6, 7 }, { 7, 6 }, { -7, 6 }, { 8, 5 }, { 7, 7 }, { -7, 7 }, { 8, 6 }, { 8, 7 }
};

typedef struct Near { uint8_t code[8][17]; } Near;              /* [y][8 + x]: the code, 0 none */

static uint32_t distance_code(const Near* nr, uint32_t dist, uint32_t w)
{
    uint32_t y = dist / w, x = dist % w;
    if (y < 8u && x <= 8u && nr->code[y][8 + x])                         return nr->code[y][8 + x];
    if (y < 7u && w - x <= 8u && w > 16u && nr->code[y + 1][8 - (w - x)]) return nr->code[y + 1][8 - (w - x)];
    return dist + 120u;
}

static inline uint32_t cache_slot(uint32_t argb) { return (0x1E35A7BDu * argb) >> (32 - CACHE_BITS); }
static inline uint32_t pair_hash(const uint32_t* p) { return (p[0] * 0x9E3779B1u ^ p[1] * 0x85EBCA77u) * 0xC2B2AE3Du >> (32 - HASH_BITS); }

static size_t match(const uint32_t* px, size_t n, size_t a, size_t b, size_t cap)
{
    size_t k = 0, most = n - a < cap ? n - a : cap;
    while (k < most && px[a + k] == px[b + k]) ++k;
    return k;
}

static void coded_free(Coded* k) { free(k->t); memset(k, 0, sizeof(*k)); }

static bool encode(Coded* k, const uint32_t* px, int w, int h, bool cache)
{
    const size_t n = (size_t)w * (size_t)h;
    memset(k, 0, sizeof(*k));
    k->cache = cache;
    k->c[0].n = 256 + 24 + (cache ? CACHE_SIZE : 0);
    k->c[1].n = k->c[2].n = k->c[3].n = 256;
    k->c[4].n = DIST_SYMS;

    int32_t*  head = (int32_t*)malloc(sizeof(int32_t) << HASH_BITS);
    int32_t*  prev = (int32_t*)malloc(sizeof(int32_t) * WINDOW);
    uint32_t* cc   = (uint32_t*)calloc(CACHE_SIZE, sizeof(uint32_t));
    if (!head || !prev || !cc) { free(head); free(prev); free(cc); return false; }
    memset(head, 0xFF, sizeof(int32_t) << HASH_BITS);
    Near nr;
    memset(&nr, 0, sizeof(nr));
    for (int i = 0; i < 120; ++i) nr.code[kNear[i][1]][8 + kNear[i][0]] = (uint8_t)(i + 1);

    size_t have_len = 0, have_dist = 0;                         /* what the pixel before already found here */
    bool   have = false;
    int    dry = 0;                                             /* pixels since the last copy: noise is not searched as hard */
    for (size_t i = 0; i < n && !k->bad;) {
        size_t len = 0, dist = 0;
        for (int look = 0; look < 2; ++look) {
            /* look 0: the best copy for i; 1: would waiting one pixel give a longer one? */
            size_t p = i + (size_t)look, bl = 0, bd = 0;
            if (look == 0 && have) { len = have_len; dist = have_dist; have = false; if (len < 3 || len >= 64) break; continue; }
            if (look == 1 && (len < 3 || len >= 64)) break;
            if (p + 2 < n) {
                if (p >= (size_t)w && w < WINDOW - 120) { bl = match(px, n, p, p - (size_t)w, MAX_LEN); bd = (size_t)w; }
                if (p >= 1 && bl < MAX_LEN) { size_t l = match(px, n, p, p - 1, MAX_LEN); if (l > bl) { bl = l; bd = 1; } }
                uint32_t hs = pair_hash(px + p);
                int32_t  q  = head[hs];
                for (int t = 0, most = dry < 64 ? MAX_TRIES : dry < 512 ? 4 : 2; t < most && q >= 0 && (size_t)q < p && p - (size_t)q <= WINDOW - 120 && bl < 256; ++t) {
                    if (p + bl < n && px[(size_t)q + bl] == px[p + bl]) {
                        size_t l = match(px, n, p, (size_t)q, MAX_LEN);
                        if (l > bl) { bl = l; bd = p - (size_t)q; }
                    }
                    int32_t older = prev[(size_t)q & (WINDOW - 1)];
                    if (older >= q) break;
                    q = older;
                }
            }
            if (look == 0) { len = bl; dist = bd; }
            else if (bl > len + 1) { have = true; have_len = bl; have_dist = bd; }
        }
        size_t step = 1;
        if (len >= 3 && !have) {
            step = len;
            dry = 0;
            add_token(k, distance_code(&nr, (uint32_t)dist, (uint32_t)w), (int32_t)len);
        } else {
            uint32_t v = px[i], s = cache_slot(v);
            ++dry;
            if (cache && cc[s] == v) add_token(k, s, -1);
            else                     add_token(k, v, 0);
        }
        for (size_t e = i + step; i < e; ++i) {
            if (cache) cc[cache_slot(px[i])] = px[i];
            if (i + 1 < n) {
                uint32_t hs = pair_hash(px + i);
                prev[i & (WINDOW - 1)] = head[hs];
                head[hs] = (int32_t)i;
            }
        }
    }
    free(head); free(prev); free(cc);
    if (k->bad) return false;

    for (size_t i = 0; i < k->n; ++i) {
        const Token* t = &k->t[i];
        int ne; uint32_t ex;
        if (t->len > 0) {
            k->c[0].hist[256 + size_symbol((uint32_t)t->len, &ne, &ex)]++;
            k->c[4].hist[size_symbol(t->v, &ne, &ex)]++;
        } else if (t->len < 0) {
            k->c[0].hist[280 + t->v]++;
        } else {
            k->c[0].hist[(t->v >> 8) & 255u]++;
            k->c[1].hist[(t->v >> 16) & 255u]++;
            k->c[2].hist[t->v & 255u]++;
            k->c[3].hist[t->v >> 24]++;
        }
    }
    for (int i = 0; i < 5; ++i) {
        code_lengths(k->c[i].hist, k->c[i].n, 15, k->c[i].len);
        code_words(k->c[i].len, k->c[i].n, k->c[i].code);
    }
    return true;
}

/* whole: the picture itself, not the small one that says how it is predicted */
static void write_coded(Bits* o, Coded* k, bool whole)
{
    put(o, k->cache, 1);
    if (k->cache) put(o, CACHE_BITS, 4);
    if (whole) put(o, 0, 1);                                     /* the same codes everywhere */
    for (int i = 0; i < 5; ++i) write_code(o, &k->c[i]);
    for (size_t i = 0; i < k->n && !o->bad; ++i) {
        const Token* t = &k->t[i];
        const Code*  g = &k->c[0];
        int ne; uint32_t ex;
        if (t->len > 0) {
            int s = 256 + size_symbol((uint32_t)t->len, &ne, &ex);
            put(o, g->code[s], g->len[s]);
            put(o, ex, ne);
            s = size_symbol(t->v, &ne, &ex);
            put(o, k->c[4].code[s], k->c[4].len[s]);
            put(o, ex, ne);
        } else if (t->len < 0) {
            put(o, g->code[280 + t->v], g->len[280 + t->v]);
        } else {
            uint32_t a = (t->v >> 8) & 255u, r = (t->v >> 16) & 255u, b = t->v & 255u, al = t->v >> 24;
            put(o, g->code[a], g->len[a]);
            put(o, k->c[1].code[r], k->c[1].len[r]);
            put(o, k->c[2].code[b], k->c[2].len[b]);
            put(o, k->c[3].code[al], k->c[3].len[al]);
        }
    }
}

/* ---- Prediction ---------------------------------------------------------------------------- */

static inline uint32_t avg2(uint32_t a, uint32_t b) { return (((a ^ b) & 0xFEFEFEFEu) >> 1) + (a & b); }
static inline int ch(uint32_t v, int s) { return (int)((v >> s) & 255u); }
static inline uint32_t clip8(int v) { return v < 0 ? 0u : v > 255 ? 255u : (uint32_t)v; }
static inline uint32_t sub_px(uint32_t a, uint32_t b)
{
    return ((0x00FF00FFu + (a & 0xFF00FF00u) - (b & 0xFF00FF00u)) & 0xFF00FF00u) |
           ((0xFF00FF00u + (a & 0x00FF00FFu) - (b & 0x00FF00FFu)) & 0x00FF00FFu);
}

static uint32_t predict(int mode, uint32_t L, const uint32_t* up)
{
    const uint32_t T = up[0], TR = up[1], TL = up[-1];
    switch (mode) {
    case 0:  return 0xFF000000u;
    case 1:  return L;
    case 2:  return T;
    case 3:  return TR;
    case 4:  return TL;
    case 5:  return avg2(avg2(L, TR), T);
    case 6:  return avg2(L, TL);
    case 7:  return avg2(L, T);
    case 8:  return avg2(TL, T);
    case 9:  return avg2(T, TR);
    case 10: return avg2(avg2(L, TL), avg2(T, TR));
    case 11: {
        int pl = 0, pt = 0;
        for (int s = 0; s < 32; s += 8) { pl += abs(ch(T, s) - ch(TL, s)); pt += abs(ch(L, s) - ch(TL, s)); }
        return pl < pt ? L : T;
    }
    case 12: {
        uint32_t v = 0;
        for (int s = 0; s < 32; s += 8) v |= clip8(ch(L, s) + ch(T, s) - ch(TL, s)) << s;
        return v;
    }
    default: {
        uint32_t m = avg2(L, T), v = 0;
        for (int s = 0; s < 32; s += 8) v |= clip8(ch(m, s) + (ch(m, s) - ch(TL, s)) / 2) << s;
        return v;
    }
    }
}

/* What the difference costs, roughly: none is nearly free */
static inline uint32_t diff_cost(uint32_t d)
{
    if (!d) return 0;
    uint32_t c = 12;
    for (int s = 0; s < 24; s += 8) c += (uint32_t)abs((int8_t)(d >> s));
    return c;
}

typedef struct Choose { const uint32_t* px; uint32_t* mode; int w, h, mw; volatile LONG next; } Choose;

/* The best way to predict each block, a row of blocks at a time, by as many threads as call it */
static DWORD WINAPI choose_modes(void* arg)
{
    static const int kTry[] = { 1, 2, 11, 12, 13, 4, 3, 7, 5, 10 };
    Choose*         c  = (Choose*)arg;
    const uint32_t* px = c->px;
    const int       B  = 1 << MODE_BITS, w = c->w, h = c->h;
    for (int by; (by = (int)(InterlockedIncrement(&c->next) - 1) * B) < h;) {
        for (int bx = 0; bx < w; bx += B) {
            int best = 1, x1 = bx + B < w ? bx + B : w, y1 = by + B < h ? by + B : h;
            uint32_t least = UINT32_MAX;
            for (size_t t = 0; t < sizeof(kTry) / sizeof(kTry[0]) && least; ++t) {
                uint32_t cost = 0;
                for (int y = by ? by : 1; y < y1 && cost < least; ++y) {
                    const uint32_t* row = px + (size_t)y * (size_t)w;
                    for (int x = bx ? bx : 1; x < x1; ++x) cost += diff_cost(sub_px(row[x], predict(kTry[t], row[x - 1], row + x - w)));
                }
                if (cost < least) { least = cost; best = kTry[t]; }
            }
            c->mode[(size_t)(by >> MODE_BITS) * (size_t)c->mw + (size_t)(bx >> MODE_BITS)] = 0xFF000000u | ((uint32_t)best << 8);
        }
    }
    return 0;
}

/* Puts the difference to the prediction in px; mode: what each block used, in the green of a pixel */
static void predict_all(uint32_t* px, int w, int h, uint32_t* mode, int mw)
{
    Choose      c = { px, mode, w, h, mw, 0 };
    HANDLE      th[15];
    int         n = 0;
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    while (n < 15 && n + 1 < (int)si.dwNumberOfProcessors && (th[n] = CreateThread(NULL, 0, choose_modes, &c, 0, NULL)) != NULL) ++n;
    choose_modes(&c);
    for (int i = 0; i < n; ++i) { WaitForSingleObject(th[i], INFINITE); CloseHandle(th[i]); }
    /* From the end: what a pixel is predicted from comes before it and is still whole */
    for (int y = h - 1; y >= 0; --y) {
        uint32_t*       row = px + (size_t)y * (size_t)w;
        const uint32_t* m   = mode + (size_t)(y >> MODE_BITS) * (size_t)mw;
        for (int x = w - 1; x >= 0; --x) {
            uint32_t p = !x && !y ? 0xFF000000u : !y ? row[x - 1] : !x ? row[x - w]
                       : predict((int)((m[x >> MODE_BITS] >> 8) & 255u), row[x - 1], row + x - w);
            row[x] = sub_px(row[x], p);
        }
    }
}

/* ---- File ---------------------------------------------------------------------------------- */

static void write_head(Bits* o, int w, int h)
{
    put(o, 0x2F, 8);
    put(o, (uint32_t)(w - 1), 14);
    put(o, (uint32_t)(h - 1), 14);
    put(o, 0, 1);                                               /* no transparency */
    put(o, 0, 3);
}

static bool save(const wchar_t* path, Bits* o)
{
    put(o, 0, 7);                                               /* the last bits */
    if (o->bad || o->n > 0xFFFFFF00u) return false;
    uint32_t n = (uint32_t)o->n, pad = n & 1u, riff = 4u + 8u + n + pad;
    uint8_t  hd[20] = { 'R', 'I', 'F', 'F', 0, 0, 0, 0, 'W', 'E', 'B', 'P', 'V', 'P', '8', 'L' };
    for (int i = 0; i < 4; ++i) { hd[4 + i] = (uint8_t)(riff >> (8 * i)); hd[16 + i] = (uint8_t)(n >> (8 * i)); }
    FILE* f = _wfopen(path, L"wb");
    if (!f) return false;
    bool ok = fwrite(hd, 1, 20, f) == 20 && fwrite(o->b, 1, n, f) == n && (!pad || fputc(0, f) == 0);
    ok = fclose(f) == 0 && ok;
    if (!ok) DeleteFileW(path);
    return ok;
}

bool rata_webp_write(const wchar_t* path, const uint32_t* px, int w, int h)
{
    if (!px || w < 1 || h < 1 || w > RATA_WEBP_MAX_SIDE || h > RATA_WEBP_MAX_SIDE) return false;
    const size_t n = (size_t)w * (size_t)h;
    const int    mw = (w + (1 << MODE_BITS) - 1) >> MODE_BITS, mh = (h + (1 << MODE_BITS) - 1) >> MODE_BITS;
    uint32_t* a    = (uint32_t*)malloc(n * 4u);
    uint32_t* mode = (uint32_t*)malloc((size_t)mw * (size_t)mh * 4u);
    Coded*    k    = (Coded*)calloc(1, sizeof(Coded));
    Bits      o[2];
    memset(o, 0, sizeof(o));
    bool ok = a && mode && k;
    /* As it is */
    if (ok) {
        for (size_t i = 0; i < n; ++i) a[i] = px[i] | 0xFF000000u;
        ok = encode(k, a, w, h, true);
        write_head(&o[0], w, h);
        put(&o[0], 0, 1);
        if (ok) write_coded(&o[0], k, true);
        coded_free(k);
    }
    /* Red and blue less green, then predicted */
    if (ok) {
        for (size_t i = 0; i < n; ++i) {
            uint32_t g = (a[i] >> 8) & 255u;
            a[i] = (a[i] & 0xFF00FF00u) | (((a[i] & 0x00FF00FFu) + 0x01000100u - (g << 16 | g)) & 0x00FF00FFu);
        }
        predict_all(a, w, h, mode, mw);
        write_head(&o[1], w, h);
        put(&o[1], 1, 1); put(&o[1], 2, 2);
        put(&o[1], 1, 1); put(&o[1], 0, 2); put(&o[1], MODE_BITS - 2, 3);
        ok = encode(k, mode, mw, mh, false);
        if (ok) write_coded(&o[1], k, false);
        coded_free(k);
        put(&o[1], 0, 1);
        ok = ok && encode(k, a, w, h, true);
        if (ok) write_coded(&o[1], k, true);
        coded_free(k);
    }
    free(a); free(mode); free(k);
    ok = ok && !o[0].bad && !o[1].bad && save(path, &o[o[1].n < o[0].n]);
    free(o[0].b); free(o[1].b);
    return ok;
}
