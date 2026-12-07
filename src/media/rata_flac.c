#include "media/rata_flac.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---- MD5 (RFC 1321) ---- */

typedef struct Md5 { uint32_t s[4]; uint64_t n; uint8_t b[64]; } Md5;

static const uint32_t kMd5K[64] = {
    0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
    0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
    0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
    0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
    0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
    0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
    0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
    0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391
};
static const uint8_t kMd5R[64] = { 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
                                   5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20, 5, 9,  14, 20,
                                   4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
                                   6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21 };

static void md5_init(Md5* m) {
    m->s[0] = 0x67452301; m->s[1] = 0xefcdab89; m->s[2] = 0x98badcfe; m->s[3] = 0x10325476;
    m->n = 0;
}
static void md5_block(Md5* m, const uint8_t* p) {
    uint32_t w[16];
    for (int i = 0; i < 16; ++i)
        w[i] = (uint32_t)p[i * 4] | ((uint32_t)p[i * 4 + 1] << 8) | ((uint32_t)p[i * 4 + 2] << 16) | ((uint32_t)p[i * 4 + 3] << 24);
    uint32_t a = m->s[0], b = m->s[1], c = m->s[2], d = m->s[3];
    for (int i = 0; i < 64; ++i) {
        uint32_t f;
        int g;
        if (i < 16)      { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) & 15; }
        else if (i < 48) { f = b ^ c ^ d;          g = (3 * i + 5) & 15; }
        else             { f = c ^ (b | ~d);       g = (7 * i) & 15; }
        uint32_t t = d;
        d = c;
        c = b;
        uint32_t x = a + f + kMd5K[i] + w[g];
        b = b + ((x << kMd5R[i]) | (x >> (32 - kMd5R[i])));
        a = t;
    }
    m->s[0] += a; m->s[1] += b; m->s[2] += c; m->s[3] += d;
}
static void md5_update(Md5* m, const uint8_t* p, size_t n) {
    size_t have = (size_t)(m->n & 63);
    m->n += n;
    if (have) {
        size_t k = 64 - have;
        if (k > n) k = n;
        memcpy(m->b + have, p, k);
        p += k;
        n -= k;
        if (have + k < 64) return;
        md5_block(m, m->b);
    }
    while (n >= 64) { md5_block(m, p); p += 64; n -= 64; }
    memcpy(m->b, p, n);
}
static void md5_final(Md5* m, uint8_t out[16]) {
    uint64_t bits = m->n * 8;
    uint8_t pad = 0x80, z = 0;
    md5_update(m, &pad, 1);
    while ((m->n & 63) != 56) md5_update(m, &z, 1);
    uint8_t l[8];
    for (int i = 0; i < 8; ++i) l[i] = (uint8_t)(bits >> (8 * i));
    md5_update(m, l, 8);
    for (int i = 0; i < 4; ++i)
        for (int j = 0; j < 4; ++j) out[i * 4 + j] = (uint8_t)(m->s[i] >> (8 * j));
}

/* ---- CRCs ---- */

static uint8_t crc8(const uint8_t* p, size_t n) {
    uint8_t c = 0;
    while (n--) {
        c ^= *p++;
        for (int i = 0; i < 8; ++i) c = (uint8_t)((c & 0x80) ? (c << 1) ^ 0x07 : c << 1);
    }
    return c;
}
static uint16_t crc16(const uint8_t* p, size_t n) {
    uint16_t c = 0;
    while (n--) {
        c ^= (uint16_t)(*p++ << 8);
        for (int i = 0; i < 8; ++i) c = (uint16_t)((c & 0x8000) ? (c << 1) ^ 0x8005 : c << 1);
    }
    return c;
}

/* ---- big-endian bit writer ---- */

typedef struct BW { uint8_t* buf; size_t len, cap; uint64_t acc; int nb; bool fail; } BW;

static void bw_byte(BW* w, uint8_t b) {
    if (w->len == w->cap) {
        size_t nc = w->cap ? w->cap * 2 : 65536;
        uint8_t* nbuf = (uint8_t*)realloc(w->buf, nc);
        if (!nbuf) { w->fail = true; return; }
        w->buf = nbuf;
        w->cap = nc;
    }
    w->buf[w->len++] = b;
}
static inline void bw_put(BW* w, uint32_t v, int n) {   /* n <= 32 */
    if (n <= 0) return;
    w->acc = (w->acc << n) | (n == 32 ? v : (v & ((1u << n) - 1u)));
    w->nb += n;
    while (w->nb >= 8) { w->nb -= 8; bw_byte(w, (uint8_t)(w->acc >> w->nb)); }
}
static inline void bw_signed(BW* w, int32_t v, int n) { bw_put(w, (uint32_t)v, n); }
static void bw_align(BW* w) { if (w->nb) bw_put(w, 0, 8 - w->nb); }

/* ---- encoder ---- */

#define MAXORD 32
#define MAXPO  8

RataFlacParams rata_flac_level(int level) {
    static const RataFlacParams t[9] = {
        { 1152, 0,  0, 3, false, false },
        { 1152, 0,  0, 3, true,  false },
        { 1152, 0,  0, 4, true,  false },
        { 4096, 6,  0, 4, false, false },
        { 4096, 8,  0, 4, true,  false },
        { 4096, 8,  0, 5, true,  false },
        { 4096, 8,  0, 6, true,  false },
        { 4096, 12, 0, 6, true,  false },
        { 4096, 12, 0, 6, true,  true  },
    };
    if (level < 0) level = 0;
    if (level > 8) level = 8;
    return t[level];
}

typedef struct Sub {
    int      type;          /* 0 constant, 1 verbatim, 2 fixed, 3 lpc */
    int      order, shift, prec;
    int32_t  qlp[MAXORD];
    int      po, method;
    uint8_t  k[1 << MAXPO];
    uint64_t bits;
    int32_t* res;           /* residual, indexes order..n-1 */
} Sub;

#define SEEK_MAX  1024             /* room in the seek table: when full, every other point goes */
#define SEEK_SECS 5u               /* first spacing of the points; doubles each time it is full */

typedef struct SeekPoint { uint64_t sample, off; uint16_t n; } SeekPoint;

struct RataFlacWriter {
    RataMFile      f;
    RataPcmConv    conv;
    RataFlacParams p;
    uint32_t       rate;
    int            ch, bps;
    int            fill;         /* samples buffered in the current block */
    int32_t*       in;           /* interleaved quantization scratch */
    size_t         in_cap;
    int32_t*       blk[RATA_PCM_MAX_CH + 2];  /* + side and mid */
    int32_t*       res[8];       /* residual scratch: two per candidate */
    double*        win;
    double*        wdata;
    uint64_t       frames, frame_no;
    uint32_t       min_fs, max_fs;
    Md5            md5;
    BW             bw;
    uint64_t       seek_at, audio_at;   /* seek points in the header, first frame */
    SeekPoint      seek[SEEK_MAX];
    int            nseek;
    uint64_t       seek_gap;            /* samples between points */
    uint64_t       done;                /* samples in finished frames */
    uint64_t       ck_at, ck_done;      /* last refresh: everything up to here is in the file */
};

static void tukey(double* w, int n) {
    double a = 0.5;
    int edge = (int)(a * (n - 1) / 2.0);
    for (int i = 0; i < n; ++i) {
        if (i < edge && edge > 0)
            w[i] = 0.5 * (1.0 - cos(3.14159265358979323846 * i / edge));
        else if (i > n - 1 - edge && edge > 0)
            w[i] = 0.5 * (1.0 - cos(3.14159265358979323846 * (n - 1 - i) / edge));
        else
            w[i] = 1.0;
    }
}

static inline uint32_t zz(int32_t r) { return r >= 0 ? (uint32_t)r << 1 : ((uint32_t)(-(r + 1)) << 1) | 1u; }

/* Chooses the Rice partition order and parameters; returns the residual's estimated bits */
static uint64_t rice_plan(const int32_t* res, int n, int order, int max_po, Sub* s) {
    int po_hi = 0;
    while (po_hi < max_po && (n % (2 << po_hi)) == 0 && (n >> (po_hi + 1)) > order) ++po_hi;
    uint64_t sums[1 << MAXPO];
    int parts = 1 << po_hi, psz = n >> po_hi;
    for (int p = 0, i = order; p < parts; ++p) {
        uint64_t acc = 0;
        int end = (p + 1) * psz;
        for (; i < end; ++i) acc += zz(res[i]);
        sums[p] = acc;
    }
    uint64_t best = UINT64_MAX;
    for (int po = po_hi; po >= 0; --po) {
        int np = 1 << po, sz = n >> po;
        uint64_t total = 2 + 4;
        uint8_t kk[1 << MAXPO];
        int method = 0;
        for (int p = 0; p < np; ++p) {
            int cnt = sz - (p == 0 ? order : 0);
            uint64_t sum = sums[p];
            uint64_t bb = UINT64_MAX;
            int bk = 0;
            for (int k = 0; k <= 30; ++k) {
                uint64_t c = (uint64_t)cnt * (uint64_t)(k + 1) + (sum >> k);
                if (c < bb) { bb = c; bk = k; }
                if ((sum >> k) == 0) break;
            }
            kk[p] = (uint8_t)bk;
            if (bk > 14) method = 1;
            total += bb;
        }
        total += (uint64_t)np * (method ? 5u : 4u);
        if (total < best) {
            best = total;
            s->po = po;
            s->method = method;
            memcpy(s->k, kk, (size_t)np);
        }
        for (int p = 0; p < np / 2; ++p) sums[p] = sums[2 * p] + sums[2 * p + 1];   /* merge for po - 1 */
    }
    return best;
}

static bool fits(const int32_t* r, int from, int n) {
    for (int i = from; i < n; ++i)
        if (r[i] > (1 << 30) || r[i] < -(1 << 30)) return false;
    return true;
}

static void fixed_residual(const int32_t* x, int n, int o, int32_t* r) {
    for (int i = o; i < n; ++i) {
        int64_t v;
        switch (o) {
            case 0: v = x[i]; break;
            case 1: v = (int64_t)x[i] - x[i - 1]; break;
            case 2: v = (int64_t)x[i] - 2 * (int64_t)x[i - 1] + x[i - 2]; break;
            case 3: v = (int64_t)x[i] - 3 * (int64_t)x[i - 1] + 3 * (int64_t)x[i - 2] - x[i - 3]; break;
            default: v = (int64_t)x[i] - 4 * (int64_t)x[i - 1] + 6 * (int64_t)x[i - 2] - 4 * (int64_t)x[i - 3] + x[i - 4]; break;
        }
        r[i] = v > INT32_MAX ? INT32_MAX : (v < INT32_MIN ? INT32_MIN : (int32_t)v);
    }
}

static int auto_prec(int n, int bps) {
    int p = n <= 192 ? 7 : n <= 384 ? 8 : n <= 576 ? 9 : n <= 1152 ? 10 : n <= 2304 ? 11 : n <= 4608 ? 12 : 13;
    if (bps > 16) p += 2;
    return p > 15 ? 15 : p;
}

static bool quantize_lpc(const double* lp, int order, int prec, int32_t* q, int* shift) {
    double cmax = 0;
    for (int i = 0; i < order; ++i) if (fabs(lp[i]) > cmax) cmax = fabs(lp[i]);
    if (cmax <= 0) return false;
    int l2;
    frexp(cmax, &l2);
    --l2;
    int pr = prec - 1;
    int qmax = (1 << pr) - 1, qmin = -(1 << pr);
    int sh = pr - l2 - 1;
    if (sh > 15) sh = 15;
    if (sh < 0) return false;
    double err = 0;
    for (int i = 0; i < order; ++i) {
        err += lp[i] * (double)(1 << sh);
        long v = lround(err);
        if (v > qmax) v = qmax;
        if (v < qmin) v = qmin;
        err -= (double)v;
        q[i] = (int32_t)v;
    }
    *shift = sh;
    return true;
}

static void lpc_residual(const int32_t* x, int n, const int32_t* q, int order, int shift, int32_t* r) {
    for (int i = order; i < n; ++i) {
        int64_t s = 0;
        for (int j = 0; j < order; ++j) s += (int64_t)q[j] * x[i - j - 1];
        int64_t v = (int64_t)x[i] - (s >> shift);
        r[i] = v > INT32_MAX ? INT32_MAX : (v < INT32_MIN ? INT32_MIN : (int32_t)v);
    }
}

/* Best subframe for one channel; s->res points at r0 or r1 */
static void choose_sub(RataFlacWriter* w, const int32_t* x, int n, int bps, Sub* s, int32_t* r0, int32_t* r1) {
    bool same = true;
    for (int i = 1; i < n && same; ++i) same = x[i] == x[0];
    memset(s, 0, sizeof(*s));
    if (same) { s->type = 0; s->bits = 8 + (uint64_t)bps; return; }
    s->type = 1;
    s->bits = 8 + (uint64_t)n * (uint64_t)bps;
    int max_po = w->p.max_part_order;

    /* FIXED: order by smallest absolute residual sum, then Rice-planned */
    uint64_t sabs[5] = { 0, 0, 0, 0, 0 };
    for (int i = 4; i < n; ++i) {
        int64_t e0 = x[i], e1 = e0 - x[i - 1], e2 = e1 - ((int64_t)x[i - 1] - x[i - 2]);
        int64_t e3 = e2 - (((int64_t)x[i - 1] - x[i - 2]) - ((int64_t)x[i - 2] - x[i - 3]));
        int64_t e4 = e3 - ((((int64_t)x[i - 1] - x[i - 2]) - ((int64_t)x[i - 2] - x[i - 3])) -
                           (((int64_t)x[i - 2] - x[i - 3]) - ((int64_t)x[i - 3] - x[i - 4])));
        sabs[0] += (uint64_t)(e0 < 0 ? -e0 : e0);
        sabs[1] += (uint64_t)(e1 < 0 ? -e1 : e1);
        sabs[2] += (uint64_t)(e2 < 0 ? -e2 : e2);
        sabs[3] += (uint64_t)(e3 < 0 ? -e3 : e3);
        sabs[4] += (uint64_t)(e4 < 0 ? -e4 : e4);
    }
    int fo = 0;
    for (int o = 1; o <= 4; ++o) if (sabs[o] < sabs[fo]) fo = o;
    if (n <= fo) fo = 0;
    fixed_residual(x, n, fo, r0);
    Sub t;
    memset(&t, 0, sizeof(t));
    if (fits(r0, fo, n)) {
        t.type = 2;
        t.order = fo;
        t.bits = 8 + (uint64_t)fo * (uint64_t)bps + rice_plan(r0, n, fo, max_po, &t);
        t.res = r0;
        if (t.bits < s->bits) *s = t;
    }

    /* LPC */
    int maxo = w->p.max_lpc_order;
    if (maxo > MAXORD) maxo = MAXORD;
    if (maxo >= n) maxo = n - 1;
    if (maxo < 1) return;
    double* d = w->wdata;
    for (int i = 0; i < n; ++i) d[i] = (double)x[i] * w->win[i];
    double ac[MAXORD + 1];
    for (int l = 0; l <= maxo; ++l) {
        double a = 0;
        for (int i = l; i < n; ++i) a += d[i] * d[i - l];
        ac[l] = a;
    }
    if (ac[0] <= 0) return;
    ac[0] *= 1.0 + 1e-10;   /* tiny white-noise floor keeps the recursion stable */
    double lp[MAXORD][MAXORD];
    double errs[MAXORD], lpc[MAXORD], err = ac[0];
    int got = 0;
    for (int i = 0; i < maxo; ++i) {
        double r = -ac[i + 1];
        for (int j = 0; j < i; ++j) r -= lpc[j] * ac[i - j];
        r /= err;
        lpc[i] = r;
        int j;
        for (j = 0; j < (i >> 1); ++j) {
            double tmp = lpc[j];
            lpc[j] += r * lpc[i - 1 - j];
            lpc[i - 1 - j] += r * tmp;
        }
        if (i & 1) lpc[j] += lpc[j] * r;
        err *= (1.0 - r * r);
        for (j = 0; j <= i; ++j) lp[i][j] = -lpc[j];
        errs[i] = err;
        got = i + 1;
        if (err <= 0) break;
    }
    int prec = w->p.qlp_precision > 0 ? w->p.qlp_precision : auto_prec(n, bps);
    if (prec > 15) prec = 15;
    if (prec < 5) prec = 5;
    int cand[MAXORD], nc = 0;
    if (w->p.exhaustive) {
        for (int o = 1; o <= got; ++o) cand[nc++] = o;
    } else {
        double es = 0.5 / (double)n, bestb = 1e300;
        int bo = 1;
        for (int o = 1; o <= got; ++o) {
            double bpr = errs[o - 1] > 0 ? 0.5 * log2(es * errs[o - 1]) : 0.0;
            if (bpr < 0) bpr = 0;
            double b = bpr * (double)(n - o) + (double)o * (double)(prec + bps);
            if (b < bestb) { bestb = b; bo = o; }
        }
        cand[nc++] = bo;
    }
    int32_t* bufs[2] = { r1, r0 };
    int cur = 0;
    for (int c = 0; c < nc; ++c) {
        int o = cand[c];
        memset(&t, 0, sizeof(t));
        if (!quantize_lpc(lp[o - 1], o, prec, t.qlp, &t.shift)) continue;
        int32_t* r = bufs[cur];
        if (s->res == r) { cur ^= 1; r = bufs[cur]; }
        lpc_residual(x, n, t.qlp, o, t.shift, r);
        if (!fits(r, o, n)) continue;
        t.type = 3;
        t.order = o;
        t.prec = prec;
        t.res = r;
        t.bits = 8 + (uint64_t)o * (uint64_t)bps + 4 + 5 + (uint64_t)o * (uint64_t)prec + rice_plan(r, n, o, max_po, &t);
        if (t.bits < s->bits) { *s = t; cur ^= 1; }
    }
}

static void write_sub(BW* bw, const int32_t* x, int n, int bps, const Sub* s) {
    switch (s->type) {
        case 0:
            bw_put(bw, 0x00, 8);
            bw_signed(bw, x[0], bps);
            return;
        case 1:
            bw_put(bw, 0x02, 8);
            for (int i = 0; i < n; ++i) bw_signed(bw, x[i], bps);
            return;
        case 2:
            bw_put(bw, (uint32_t)((0x08 | s->order) << 1), 8);
            break;
        default:
            bw_put(bw, (uint32_t)((0x20 | (s->order - 1)) << 1), 8);
            break;
    }
    for (int i = 0; i < s->order; ++i) bw_signed(bw, x[i], bps);
    if (s->type == 3) {
        bw_put(bw, (uint32_t)(s->prec - 1), 4);
        bw_signed(bw, s->shift, 5);
        for (int i = 0; i < s->order; ++i) bw_signed(bw, s->qlp[i], s->prec);
    }
    bw_put(bw, (uint32_t)s->method, 2);
    bw_put(bw, (uint32_t)s->po, 4);
    int np = 1 << s->po, sz = n >> s->po, kb = s->method ? 5 : 4;
    for (int p = 0, i = s->order; p < np; ++p) {
        int k = s->k[p];
        bw_put(bw, (uint32_t)k, kb);
        int end = (p + 1) * sz;
        for (; i < end; ++i) {
            uint32_t u = zz(s->res[i]);
            uint32_t q = u >> k;
            while (q >= 32) { bw_put(bw, 0, 32); q -= 32; }
            bw_put(bw, 1, (int)q + 1);
            if (k) bw_put(bw, u & ((1u << k) - 1u), k);
        }
    }
}

static int bs_code(int n, int* extra_bits) {
    *extra_bits = 0;
    if (n == 192) return 1;
    for (int c = 2; c <= 5; ++c) if (n == (576 << (c - 2))) return c;
    for (int c = 8; c <= 15; ++c) if (n == (256 << (c - 8))) return c;
    if (n <= 256) { *extra_bits = 8; return 6; }
    *extra_bits = 16;
    return 7;
}
static int sr_code(uint32_t r) {
    switch (r) {
        case 88200: return 1;  case 176400: return 2; case 192000: return 3; case 8000: return 4;
        case 16000: return 5;  case 22050: return 6;  case 24000: return 7;  case 32000: return 8;
        case 44100: return 9;  case 48000: return 10; case 96000: return 11; default: return 0;
    }
}
static int ss_code(int bps) {
    switch (bps) { case 8: return 1; case 12: return 2; case 16: return 4; case 20: return 5; case 24: return 6; default: return 0; }
}

static void write_header(RataFlacWriter* w, int n, int assign) {
    uint8_t h[16];
    size_t k = 0;
    int xbits = 0, code = bs_code(n, &xbits);
    h[k++] = 0xFF;
    h[k++] = 0xF8;                                   /* sync, fixed blocking */
    h[k++] = (uint8_t)((code << 4) | sr_code(w->rate));
    h[k++] = (uint8_t)((assign << 4) | (ss_code(w->bps) << 1));
    uint64_t fn = w->frame_no;                       /* UTF-8 style frame number */
    if (fn < 0x80) {
        h[k++] = (uint8_t)fn;
    } else {
        int nb = fn < 0x800 ? 2 : fn < 0x10000 ? 3 : fn < 0x200000 ? 4 : fn < 0x4000000 ? 5 : 6;
        h[k++] = (uint8_t)((0xFF00 >> nb) | (fn >> (6 * (nb - 1))));
        for (int i = nb - 2; i >= 0; --i) h[k++] = (uint8_t)(0x80 | ((fn >> (6 * i)) & 0x3F));
    }
    if (xbits == 8) h[k++] = (uint8_t)(n - 1);
    if (xbits == 16) { h[k++] = (uint8_t)((n - 1) >> 8); h[k++] = (uint8_t)(n - 1); }
    h[k] = crc8(h, k);
    ++k;
    for (size_t i = 0; i < k; ++i) bw_put(&w->bw, h[i], 8);
}

static bool encode_frame(RataFlacWriter* w, int n) {
    BW* bw = &w->bw;
    bw->len = 0;
    bw->acc = 0;
    bw->nb = 0;
    int ch = w->ch, bps = w->bps;
    if (ch == 2 && w->p.stereo) {
        int32_t *L = w->blk[0], *R = w->blk[1], *S = w->blk[2], *M = w->blk[3];
        for (int i = 0; i < n; ++i) {
            S[i] = L[i] - R[i];
            M[i] = (int32_t)(((int64_t)L[i] + R[i]) >> 1);
        }
        Sub c[4];      /* left, right, side, mid: each with its own residual buffers */
        choose_sub(w, L, n, bps, &c[0], w->res[0], w->res[1]);
        choose_sub(w, R, n, bps, &c[1], w->res[2], w->res[3]);
        choose_sub(w, S, n, bps + 1, &c[2], w->res[4], w->res[5]);
        choose_sub(w, M, n, bps, &c[3], w->res[6], w->res[7]);
        /* assignment 1 = L/R, 8 = left/side, 9 = side/right, 10 = mid/side */
        uint64_t cost[4] = { c[0].bits + c[1].bits, c[0].bits + c[2].bits, c[2].bits + c[1].bits, c[3].bits + c[2].bits };
        static const int asg[4] = { 1, 8, 9, 10 };
        static const int first[4] = { 0, 0, 2, 3 }, second[4] = { 1, 2, 1, 2 };
        int best = 0;
        for (int i = 1; i < 4; ++i) if (cost[i] < cost[best]) best = i;
        write_header(w, n, asg[best]);
        int a = first[best], b = second[best];
        write_sub(bw, w->blk[a], n, a == 2 ? bps + 1 : bps, &c[a]);
        write_sub(bw, w->blk[b], n, b == 2 ? bps + 1 : bps, &c[b]);
    } else {
        write_header(w, n, ch - 1);
        for (int c = 0; c < ch; ++c) {
            Sub s;
            choose_sub(w, w->blk[c], n, bps, &s, w->res[0], w->res[1]);
            write_sub(bw, w->blk[c], n, bps, &s);
        }
    }
    bw_align(bw);
    uint16_t crc = crc16(bw->buf, bw->len);
    bw_put(bw, crc >> 8, 8);
    bw_put(bw, crc & 0xFF, 8);
    if (bw->fail) return false;
    uint32_t fs = (uint32_t)bw->len;
    if (!w->min_fs || fs < w->min_fs) w->min_fs = fs;
    if (fs > w->max_fs) w->max_fs = fs;
    ++w->frame_no;
    if (!w->nseek || w->done >= w->seek[w->nseek - 1].sample + w->seek_gap) {
        if (w->nseek == SEEK_MAX) {
            for (int i = 0; i < SEEK_MAX / 2; ++i) w->seek[i] = w->seek[2 * i];
            w->nseek = SEEK_MAX / 2;
            w->seek_gap *= 2;
        }
        if (!w->nseek || w->done >= w->seek[w->nseek - 1].sample + w->seek_gap) {
            SeekPoint* sp = &w->seek[w->nseek++];
            sp->sample = w->done;
            sp->off    = rata_mf_tell(&w->f) - w->audio_at;
            sp->n      = (uint16_t)n;
        }
    }
    w->done += (uint64_t)n;
    return rata_mf_write(&w->f, bw->buf, bw->len);
}

static void put_be64(uint8_t* o, uint64_t v) { for (int i = 0; i < 8; ++i) o[i] = (uint8_t)(v >> (56 - 8 * i)); }

static bool write_seektable(RataFlacWriter* w) {
    static const size_t len = 18u * SEEK_MAX;
    uint8_t* b = (uint8_t*)malloc(len);
    if (!b) return false;
    for (int i = 0; i < SEEK_MAX; ++i) {
        uint8_t* o = b + 18 * i;
        bool on = i < w->nseek;
        put_be64(o, on ? w->seek[i].sample : UINT64_MAX);      /* all ones: unused point */
        put_be64(o + 8, on ? w->seek[i].off : 0u);
        o[16] = on ? (uint8_t)(w->seek[i].n >> 8) : 0;
        o[17] = on ? (uint8_t)w->seek[i].n : 0;
    }
    bool ok = rata_mf_patch(&w->f, w->seek_at, b, len);
    free(b);
    return ok;
}

static void streaminfo(const RataFlacWriter* w, uint8_t* o, const uint8_t md5[16], uint64_t samples) {
    int bs = w->p.block_size;
    o[0] = (uint8_t)(bs >> 8); o[1] = (uint8_t)bs;
    o[2] = (uint8_t)(bs >> 8); o[3] = (uint8_t)bs;
    o[4] = (uint8_t)(w->min_fs >> 16); o[5] = (uint8_t)(w->min_fs >> 8); o[6] = (uint8_t)w->min_fs;
    o[7] = (uint8_t)(w->max_fs >> 16); o[8] = (uint8_t)(w->max_fs >> 8); o[9] = (uint8_t)w->max_fs;
    uint64_t v = ((uint64_t)w->rate << 44) | ((uint64_t)(w->ch - 1) << 41) | ((uint64_t)(w->bps - 1) << 36) |
                 (samples > 0xFFFFFFFFFull ? 0u : samples);   /* 0 = unknown */
    put_be64(o + 10, v);
    memcpy(o + 18, md5, 16);
}

RataFlacWriter* rata_flac_open(const wchar_t* path, uint32_t rate, int channels, int bits, const RataFlacParams* p,
                               RataDither dither, const RataMediaInfo* info) {
    if (channels < 1 || channels > RATA_PCM_MAX_CH || rate < 1 || rate > 655350 || !ss_code(bits)) return NULL;
    RataFlacWriter* w = (RataFlacWriter*)calloc(1, sizeof(*w));
    if (!w) return NULL;
    w->p = p ? *p : rata_flac_level(5);
    if (w->p.block_size < 16) w->p.block_size = 16;
    if (w->p.block_size > 65535) w->p.block_size = 65535;
    if (w->p.max_part_order < 0) w->p.max_part_order = 0;
    if (w->p.max_part_order > MAXPO) w->p.max_part_order = MAXPO;
    if (w->p.max_lpc_order < 0) w->p.max_lpc_order = 0;
    if (w->p.max_lpc_order > MAXORD) w->p.max_lpc_order = MAXORD;
    w->rate = rate;
    w->ch = channels;
    w->bps = bits;
    rata_pcm_conv_init(&w->conv, RATA_PCM_S32, dither, channels);
    w->conv.dither = bits < 32 ? dither : RATA_DITHER_OFF;
    size_t n = (size_t)w->p.block_size;
    bool ok = true;
    for (int c = 0; c < channels + 2; ++c) ok = ok && (w->blk[c] = (int32_t*)malloc(n * sizeof(int32_t))) != NULL;
    for (int k = 0; k < 8; ++k) ok = ok && (w->res[k] = (int32_t*)malloc(n * sizeof(int32_t))) != NULL;
    ok = ok && (w->win = (double*)malloc(n * sizeof(double))) != NULL;
    ok = ok && (w->wdata = (double*)malloc(n * sizeof(double))) != NULL;
    if (!ok || !rata_mf_open(&w->f, path)) {
        for (int c = 0; c < channels + 2; ++c) free(w->blk[c]);
        for (int k = 0; k < 8; ++k) free(w->res[k]);
        free(w->win);
        free(w->wdata);
        free(w);
        return NULL;
    }
    tukey(w->win, (int)n);
    md5_init(&w->md5);
    rata_mf_write(&w->f, "fLaC", 4);
    uint8_t si[38] = { 0x00, 0, 0, 34 };
    rata_mf_write(&w->f, si, 38);                             /* STREAMINFO, patched at close */
    uint32_t sl = 18u * SEEK_MAX;
    uint8_t sh[4] = { 0x03, (uint8_t)(sl >> 16), (uint8_t)(sl >> 8), (uint8_t)sl };
    rata_mf_write(&w->f, sh, 4);
    w->seek_at  = rata_mf_tell(&w->f);
    w->seek_gap = (uint64_t)rate * SEEK_SECS;
    uint8_t none[18];
    memset(none, 0xFF, 8);
    memset(none + 8, 0, 10);
    for (int i = 0; i < SEEK_MAX; ++i) rata_mf_write(&w->f, none, 18);
    static const char vendor[] = "RATA";
    char     tag[2][600];
    int      nt = 0;
    if (info && info->title && info->title[0]) snprintf(tag[nt++], sizeof(tag[0]), "TITLE=%.500s", info->title);
    if (info) snprintf(tag[nt++], sizeof(tag[0]), "DATE=%04u-%02u-%02u", (unsigned)info->start.wYear, (unsigned)info->start.wMonth, (unsigned)info->start.wDay);
    uint32_t vl = (uint32_t)(sizeof(vendor) - 1), cl = 4 + vl + 4;
    for (int i = 0; i < nt; ++i) cl += 4 + (uint32_t)strlen(tag[i]);
    uint8_t vc[4] = { 0x04, (uint8_t)(cl >> 16), (uint8_t)(cl >> 8), (uint8_t)cl };
    rata_mf_write(&w->f, vc, 4);
    rata_mf_le32(&w->f, vl);
    rata_mf_write(&w->f, vendor, vl);
    rata_mf_le32(&w->f, (uint32_t)nt);
    for (int i = 0; i < nt; ++i) {
        rata_mf_le32(&w->f, (uint32_t)strlen(tag[i]));
        rata_mf_write(&w->f, tag[i], strlen(tag[i]));
    }
    uint32_t pad = 8192;                                      /* room for tags added later */
    uint8_t ph[4] = { 0x81, (uint8_t)(pad >> 16), (uint8_t)(pad >> 8), (uint8_t)pad };
    rata_mf_write(&w->f, ph, 4);
    uint8_t zero[1024] = { 0 };
    for (uint32_t i = 0; i < pad; i += 1024) rata_mf_write(&w->f, zero, 1024);
    w->audio_at = w->ck_at = rata_mf_tell(&w->f);
    return w;
}

static bool flush_block(RataFlacWriter* w) {
    if (!w->fill) return true;
    bool ok = encode_frame(w, w->fill);
    w->fill = 0;
    return ok;
}

bool rata_flac_write(RataFlacWriter* w, const float* in, size_t frames) {
    if (!w) return false;
    size_t need = frames * (size_t)w->ch;
    if (w->in_cap < need) {
        free(w->in);
        w->in = (int32_t*)malloc(need * sizeof(int32_t));
        w->in_cap = w->in ? need : 0;
        if (!w->in) return false;
    }
    rata_pcm_quantize(&w->conv, in, frames, w->bps, w->in);
    int nbytes = (w->bps + 7) / 8;
    uint8_t tmp[RATA_PCM_MAX_CH * 4 * 64];
    size_t ti = 0;
    bool ok = true;
    for (size_t i = 0; i < frames; ++i) {
        for (int c = 0; c < w->ch; ++c) {
            int32_t v = w->in[i * (size_t)w->ch + (size_t)c];
            w->blk[c][w->fill] = v;
            for (int b = 0; b < nbytes; ++b) tmp[ti++] = (uint8_t)((uint32_t)v >> (8 * b));
        }
        if (ti + (size_t)(w->ch * 4) > sizeof(tmp)) { md5_update(&w->md5, tmp, ti); ti = 0; }
        if (++w->fill == w->p.block_size) ok = flush_block(w) && ok;
    }
    md5_update(&w->md5, tmp, ti);
    w->frames += frames;
    return ok && !w->f.failed;
}

uint64_t rata_flac_frames(const RataFlacWriter* w) { return w ? w->frames : 0; }
uint64_t rata_flac_size(const RataFlacWriter* w) { return w ? rata_mf_tell(&w->f) : 0; }

bool rata_flac_refresh(RataFlacWriter* w) {
    if (!w || !rata_mf_flush(&w->f)) return false;
    static const uint8_t unknown[16] = { 0 };
    uint8_t si[34];
    w->ck_at   = rata_mf_tell(&w->f);
    w->ck_done = w->done;
    streaminfo(w, si, unknown, w->done);
    return rata_mf_patch(&w->f, 8, si, 34) && write_seektable(w);
}

bool rata_flac_close(RataFlacWriter* w) {
    if (!w) return false;
    bool ok = flush_block(w);
    ok = rata_mf_flush(&w->f) && ok;
    uint8_t md5[16], si[34];
    md5_final(&w->md5, md5);
    if (w->f.failed) {
        /* Disk full: back to the last refresh, where the file ends with a whole frame */
        rata_mf_rewind(&w->f, w->ck_at);
        w->frames = w->done = w->ck_done;
        while (w->nseek && w->seek[w->nseek - 1].sample >= w->done) w->nseek--;
        memset(md5, 0, sizeof(md5));
    }
    streaminfo(w, si, md5, w->frames);
    rata_mf_patch(&w->f, 8, si, 34);
    write_seektable(w);
    ok = rata_mf_close(&w->f) && ok;
    for (int c = 0; c < w->ch + 2; ++c) free(w->blk[c]);
    for (int k = 0; k < 8; ++k) free(w->res[k]);
    free(w->win);
    free(w->wdata);
    free(w->in);
    free(w->bw.buf);
    free(w);
    return ok;
}
