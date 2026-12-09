#include "media/rata_deflate.h"

#include <stdlib.h>
#include <string.h>

#define WIN      32768
#define HBITS    15
#define HSIZE    (1 << HBITS)
#define TOKENS   32768            /* a block at most */
#define CHAIN    128              /* earlier places looked at */
#define GOOD     8                /* with a match this long, only a quarter of them */
#define LAZY     32               /* a match this long is taken without looking one byte further */
#define NICE     192              /* long enough: no more looking */
#define MAXLEN   258

typedef struct Out { uint8_t* p; size_t n; uint64_t b; int k; } Out;

static void put(Out* o, uint32_t v, int n) {
    o->b |= (uint64_t)v << o->k;
    o->k += n;
    while (o->k >= 8) { o->p[o->n++] = (uint8_t)o->b; o->b >>= 8; o->k -= 8; }
}
static void put_align(Out* o) { if (o->k) put(o, 0, 8 - o->k); }

typedef struct Deflate {
    int32_t  head[HSIZE], prev[WIN];
    uint16_t len[TOKENS];         /* 0: a byte (in dist), else the length of a match */
    uint16_t dist[TOKENS];
    uint32_t fl[286], fd[30];
} Deflate;

static const uint16_t kLenBase[29] = { 3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258 };
static const uint8_t  kLenBits[29] = { 0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0 };
static const uint16_t kDistBase[30] = { 1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577 };

static int top_bit(uint32_t v) { int n = 0; while (v >>= 1) n++; return n; }

static int len_code(int len) {
    if (len == MAXLEN) return 28;
    int l = len - 3;
    if (l < 8) return l;
    int b = top_bit((uint32_t)l) - 2;
    return b * 4 + 4 + ((l >> b) & 3);
}
static int dist_code(int dist) {
    int d = dist - 1;
    if (d < 4) return d;
    int b = top_bit((uint32_t)d) - 1;
    return b * 2 + 2 + ((d >> b) & 1);
}
static int dist_bits(int c) { return c < 4 ? 0 : c / 2 - 1; }

/* ---- Huffman codes ------------------------------------------------------------------------ */

typedef struct Sym { uint32_t f; uint16_t s; } Sym;

static int by_freq(const void* a, const void* b) {
    const Sym *x = (const Sym*)a, *y = (const Sym*)b;
    return x->f != y->f ? (x->f < y->f ? -1 : 1) : (int)x->s - (int)y->s;
}

/* Lengths of at most `most` bits; at least two symbols get a code, as decoders expect */
static void code_lengths(const uint32_t* freq, int n, int most, uint8_t* len) {
    Sym      a[286];
    uint32_t f[572];
    uint16_t up[572];
    int      m = 0;
    memset(len, 0, (size_t)n);
    for (int i = 0; i < n; i++) if (freq[i]) { a[m].f = freq[i]; a[m++].s = (uint16_t)i; }
    for (int i = 0; m < 2; i++) if (!freq[i]) { a[m].f = 1; a[m++].s = (uint16_t)i; }
    qsort(a, (size_t)m, sizeof(a[0]), by_freq);
    for (int i = 0; i < m; i++) f[i] = a[i].f;
    int leaf = 0, node = m;                          /* both queues are in order of frequency */
    for (int t = m; t < 2 * m - 1; t++) {
        uint32_t s = 0;
        for (int k = 0; k < 2; k++) {
            int c = (node >= t || (leaf < m && f[leaf] <= f[node])) ? leaf++ : node++;
            s += f[c];
            up[c] = (uint16_t)t;
        }
        f[t] = s;
    }
    int cnt[64] = { 0 };
    uint8_t d[572];
    d[2 * m - 2] = 0;
    for (int t = 2 * m - 3; t >= 0; t--) {
        d[t] = (uint8_t)(d[up[t]] + 1 > 63 ? 63 : d[up[t]] + 1);
        if (t < m) cnt[d[t] < most ? d[t] : most]++;
    }
    uint32_t k = 0;                                  /* what got shortened takes too much room */
    for (int i = 1; i <= most; i++) k += (uint32_t)cnt[i] << (most - i);
    while (k > (1u << most)) {
        int i = most - 1;
        while (!cnt[i]) i--;
        cnt[i]--; cnt[i + 1] += 2; cnt[most]--;
        k--;
    }
    int t = 0;                                       /* the rarest get the longest */
    for (int i = most; i >= 1; i--) for (int c = cnt[i]; c > 0; c--) len[a[t++].s] = (uint8_t)i;
}

static void make_codes(const uint8_t* len, int n, uint16_t* code) {
    int cnt[16] = { 0 }, next[16] = { 0 }, c = 0;
    for (int i = 0; i < n; i++) cnt[len[i]]++;
    cnt[0] = 0;
    for (int i = 1; i < 16; i++) { c = (c + cnt[i - 1]) << 1; next[i] = c; }
    for (int i = 0; i < n; i++) {
        if (!len[i]) { code[i] = 0; continue; }
        int v = next[len[i]]++, r = 0;
        for (int b = 0; b < len[i]; b++) r |= ((v >> b) & 1) << (len[i] - 1 - b);
        code[i] = (uint16_t)r;
    }
}

/* ---- Blocks ------------------------------------------------------------------------------- */

static void block(Deflate* z, Out* o, const uint8_t* src, size_t n, int tokens, bool last) {
    uint8_t  ll[286 + 30], cl[19];
    uint8_t* dl = ll + 286;
    uint16_t lc[286], dc[30], cc[19];
    z->fl[256] = 1;
    code_lengths(z->fl, 286, 15, ll);
    code_lengths(z->fd, 30, 15, dl);
    int nl = 286, nd = 30;
    while (nl > 257 && !ll[nl - 1]) nl--;
    while (nd > 1 && !dl[nd - 1]) nd--;

    /* The lengths themselves: runs, then a third code */
    uint8_t  all[316], rs[316], rx[316];
    uint32_t fc[19] = { 0 };
    int      na = nl + nd, nr = 0;
    memcpy(all, ll, (size_t)nl);
    memcpy(all + nl, dl, (size_t)nd);
    for (int i = 0; i < na;) {
        int run = 1;
        while (i + run < na && all[i + run] == all[i]) run++;
        if (!all[i]) {
            if (run > 138) run = 138;
            if (run >= 3) { rs[nr] = run > 10 ? 18 : 17; rx[nr] = (uint8_t)(run - (run > 10 ? 11 : 3)); }
            else          { run = 1; rs[nr] = 0; rx[nr] = 0; }
        } else if (i > 0 && all[i - 1] == all[i] && run >= 3) {
            if (run > 6) run = 6;
            rs[nr] = 16; rx[nr] = (uint8_t)(run - 3);
        } else {
            run = 1; rs[nr] = all[i]; rx[nr] = 0;
        }
        fc[rs[nr++]]++;
        i += run;
    }
    static const uint8_t kOrder[19] = { 16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15 };
    code_lengths(fc, 19, 7, cl);
    int nc = 19;
    while (nc > 4 && !cl[kOrder[nc - 1]]) nc--;

    uint64_t bits = 3u + 14u + (uint64_t)nc * 3u;
    for (int i = 0; i < 19; i++) bits += (uint64_t)fc[i] * (cl[i] + (i == 16 ? 2u : i == 17 ? 3u : i == 18 ? 7u : 0u));
    for (int i = 0; i < 286; i++) bits += (uint64_t)z->fl[i] * (ll[i] + (i > 264 && i < 285 ? (uint32_t)kLenBits[i - 257] : 0u));
    for (int i = 0; i < 30; i++)  bits += (uint64_t)z->fd[i] * (dl[i] + (uint32_t)dist_bits(i));

    if (bits >= (uint64_t)(n + 5u * (n / 65535u + 1u)) * 8u) {          /* does not shrink: as it is */
        do {
            uint32_t k = n > 65535u ? 65535u : (uint32_t)n;
            put(o, last && k == n, 3);
            put_align(o);
            put(o, k, 16);
            put(o, ~k & 0xFFFFu, 16);
            memcpy(o->p + o->n, src, k);
            o->n += k;
            src += k;
            n -= k;
        } while (n);
    } else {
        make_codes(ll, 286, lc);
        make_codes(dl, 30, dc);
        make_codes(cl, 19, cc);
        put(o, (last ? 1u : 0u) | 4u, 3);
        put(o, (uint32_t)(nl - 257) | (uint32_t)(nd - 1) << 5 | (uint32_t)(nc - 4) << 10, 14);
        for (int i = 0; i < nc; i++) put(o, cl[kOrder[i]], 3);
        for (int i = 0; i < nr; i++) {
            put(o, cc[rs[i]], cl[rs[i]]);
            if (rs[i] >= 16) put(o, rx[i], rs[i] == 16 ? 2 : rs[i] == 17 ? 3 : 7);
        }
        for (int i = 0; i < tokens; i++) {
            int l = z->len[i], d = z->dist[i];
            if (!l) { put(o, lc[d], ll[d]); continue; }
            int c = len_code(l), e = dist_code(d);
            put(o, lc[257 + c] | (uint32_t)(l - kLenBase[c]) << ll[257 + c], ll[257 + c] + kLenBits[c]);
            put(o, dc[e], dl[e]);
            put(o, (uint32_t)(d - kDistBase[e]), dist_bits(e));
        }
        put(o, lc[256], ll[256]);
    }
    memset(z->fl, 0, sizeof(z->fl));
    memset(z->fd, 0, sizeof(z->fd));
}

/* ---- Matches ------------------------------------------------------------------------------ */

static uint32_t hash3(const uint8_t* p) { return (((uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16) * 2654435761u) >> (32 - HBITS); }

static int match_len(const uint8_t* a, const uint8_t* b, int most) {
    int n = 0;
    while (n + 8 <= most) {
        uint64_t x, y;
        memcpy(&x, a + n, 8);
        memcpy(&y, b + n, 8);
        x ^= y;
        if (x) return n + (__builtin_ctzll(x) >> 3);
        n += 8;
    }
    while (n < most && a[n] == b[n]) n++;
    return n;
}

static void add(Deflate* z, const uint8_t* b, int32_t at) {
    uint32_t h = hash3(b + at);
    z->prev[at & (WIN - 1)] = z->head[h];
    z->head[h] = at;
}

/* Longest earlier match of the bytes at `at` that is longer than best (which is added to the table) */
static int find(Deflate* z, const uint8_t* b, int32_t at, int32_t end, int best, int* dist) {
    int most = end - at > MAXLEN ? MAXLEN : end - at;
    if (most < 3) return 0;
    int32_t c = z->head[hash3(b + at)];
    int     left = best >= GOOD ? CHAIN / 4 : CHAIN, got = 0;
    if (best < 2) best = 2;
    for (; c >= 0 && at - c <= WIN && left > 0; left--) {
        if (best < most && b[c + best] == b[at + best] && b[c] == b[at]) {
            int l = match_len(b + c, b + at, most);
            if (l > best && !(l == 3 && at - c > 4096)) {          /* three bytes far away cost more than they save */
                best = got = l;
                *dist = at - c;
                if (l >= NICE || l == most) break;
            }
        }
        int32_t p = z->prev[c & (WIN - 1)];
        if (p >= c) break;
        c = p;
    }
    return got;
}

size_t rata_deflate_bound(size_t n) { return n + (n / TOKENS + 2u) * 12u + 32u; }

size_t rata_deflate(const uint8_t* src, size_t n, size_t before, bool last, uint8_t* out) {
    Deflate* z = (Deflate*)malloc(sizeof(Deflate));
    if (!z) return 0;
    if (before > WIN) before = WIN;
    const uint8_t* b = src - before;
    const int32_t  end = (int32_t)(before + n);
    memset(z->head, 0xFF, sizeof(z->head));
    memset(z->prev, 0xFF, sizeof(z->prev));
    memset(z->fl, 0, sizeof(z->fl));
    memset(z->fd, 0, sizeof(z->fd));
    for (int32_t i = 0; i < (int32_t)before; i++) if (i + 3 <= end) add(z, b, i);

    Out     o = { out, 0, 0, 0 };
    int     tk = 0;
    int32_t from = (int32_t)before, at = from;
    int     len = 0, dist = 0;                        /* match found at `at` while looking ahead */
    bool    known = false;
    while (at < end) {
        if (!known) len = find(z, b, at, end, 0, &dist);
        known = false;
        if (at + 3 <= end) add(z, b, at);
        if (len >= 3 && len < LAZY && at + 1 < end) {
            int d2 = 0, l2 = find(z, b, at + 1, end, len, &d2);
            if (l2 > len) {                            /* a byte now and the longer one next */
                z->len[tk] = 0; z->dist[tk++] = b[at]; z->fl[b[at]]++;
                at++;
                len = l2; dist = d2; known = true;
                goto full;
            }
        }
        if (len >= 3) {
            z->len[tk] = (uint16_t)len; z->dist[tk++] = (uint16_t)dist;
            z->fl[257 + len_code(len)]++;
            z->fd[dist_code(dist)]++;
            for (int32_t i = at + 1; i < at + len; i++) if (i + 3 <= end) add(z, b, i);
            at += len;
        } else {
            z->len[tk] = 0; z->dist[tk++] = b[at]; z->fl[b[at]]++;
            at++;
        }
full:
        if (tk == TOKENS) {
            block(z, &o, b + from, (size_t)(at - from), tk, last && at == end);
            from = at;
            tk = 0;
        }
    }
    if (tk || (last && (n == 0 || from < end))) block(z, &o, b + from, (size_t)(at - from), tk, last);
    if (!last) {                                       /* an empty stored block ends on a byte */
        put(&o, 0, 3);
        put_align(&o);
        put(&o, 0xFFFF0000u, 32);
    }
    put_align(&o);
    free(z);
    return o.n;
}

/* ---- Checksums ---------------------------------------------------------------------------- */

uint32_t rata_adler32(uint32_t a, const uint8_t* p, size_t n) {
    uint32_t x = a & 0xFFFFu, y = a >> 16;
    while (n) {
        size_t k = n > 5552u ? 5552u : n;
        n -= k;
        while (k--) { x += *p++; y += x; }
        x %= 65521u;
        y %= 65521u;
    }
    return y << 16 | x;
}

uint32_t rata_crc32(uint32_t c, const uint8_t* p, size_t n) {
    uint32_t t[16];                                    /* four bits at a time: nothing shared to set up */
    for (uint32_t i = 0; i < 16; i++) {
        uint32_t v = i;
        for (int k = 0; k < 4; k++) v = (v >> 1) ^ ((v & 1u) ? 0xEDB88320u : 0u);
        t[i] = v;
    }
    c = ~c;
    while (n--) {
        c ^= *p++;
        c = (c >> 4) ^ t[c & 15u];
        c = (c >> 4) ^ t[c & 15u];
    }
    return ~c;
}
