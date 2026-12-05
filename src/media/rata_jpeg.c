#include "media/rata_jpeg.h"

#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* ---- standard tables (ITU T.81 Annex K) ---- */

static const uint8_t kNatural[64] = {
    0,  1,  8,  16, 9,  2,  3,  10, 17, 24, 32, 25, 18, 11, 4,  5,  12, 19, 26, 33, 40, 48,
    41, 34, 27, 20, 13, 6,  7,  14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23,
    30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63
};

static const uint8_t kQLum[64] = {
    16, 11, 10, 16, 24,  40,  51,  61,  12, 12, 14, 19, 26,  58,  60,  55,
    14, 13, 16, 24, 40,  57,  69,  56,  14, 17, 22, 29, 51,  87,  80,  62,
    18, 22, 37, 56, 68,  109, 103, 77,  24, 35, 55, 64, 81,  104, 113, 92,
    49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99
};
static const uint8_t kQChr[64] = {
    17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99,
    24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
    99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99
};

static const uint8_t kDcLumBits[16] = { 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 };
static const uint8_t kDcChrBits[16] = { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 };
static const uint8_t kDcVals[12]    = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 };
static const uint8_t kAcLumBits[16] = { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d };
static const uint8_t kAcLumVals[162] = {
    0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07,
    0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0,
    0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28,
    0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49,
    0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
    0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89,
    0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7,
    0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
    0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2,
    0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa
};
static const uint8_t kAcChrBits[16] = { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77 };
static const uint8_t kAcChrVals[162] = {
    0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71,
    0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0,
    0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26,
    0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
    0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68,
    0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
    0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5,
    0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3,
    0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda,
    0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8,
    0xf9, 0xfa
};

typedef struct Huff { uint16_t code[256]; uint8_t len[256]; } Huff;

static void huff_build(Huff* h, const uint8_t bits[16], const uint8_t* vals) {
    memset(h, 0, sizeof(*h));
    unsigned code = 0;
    int k = 0;
    for (int l = 1; l <= 16; ++l) {
        for (int i = 0; i < bits[l - 1]; ++i, ++k) {
            h->code[vals[k]] = (uint16_t)code++;
            h->len[vals[k]]  = (uint8_t)l;
        }
        code <<= 1;
    }
}

/* ---- bit writer (one per MCU row) ---- */

typedef struct Row {
    uint8_t* buf;
    size_t   len, cap;
    uint32_t acc;
    int      nb;
    bool     fail;
} Row;

static inline void row_byte(Row* r, uint8_t b) {
    if (r->len + 2 > r->cap) {
        size_t nc = r->cap ? r->cap * 2 : 65536;
        uint8_t* nbuf = (uint8_t*)realloc(r->buf, nc);
        if (!nbuf) { r->fail = true; return; }
        r->buf = nbuf;
        r->cap = nc;
    }
    r->buf[r->len++] = b;
    if (b == 0xFF) r->buf[r->len++] = 0;                 /* byte stuffing */
}
static inline void row_bits(Row* r, uint32_t code, int len) {
    r->acc = (r->acc << len) | (code & ((1u << len) - 1u));
    r->nb += len;
    while (r->nb >= 8) {
        r->nb -= 8;
        row_byte(r, (uint8_t)(r->acc >> r->nb));
    }
}
static inline void row_flush(Row* r) {
    if (r->nb > 0) row_bits(r, 0x7F, 8 - r->nb);         /* pad with ones */
    r->acc = 0;
    r->nb = 0;
}

/* ---- encoder ---- */

typedef struct Worker {
    struct RataJpegEnc* e;
    HANDLE th, go, done;
    float* ws;            /* conversion scratch */
} Worker;

struct RataJpegEnc {
    int w, h, sub, hs, vs, mcu_w, mcu_h, mx, my;
    float fdt[2][64];     /* 1 / (q * aan scale), natural order */
    uint8_t q[2][64];
    Huff dc[2], ac[2];
    Row* rows;
    /* frame being encoded */
    const uint8_t *src0, *src1;
    int stride0, stride1;
    bool bgra;
    volatile LONG next_row;
    int nworkers, nalloc;
    Worker* wk;
    volatile LONG quit;
    float* main_ws;
    int32_t lut[9][256];  /* NV12 BT.709 limited -> BT.601 full, 16.16 */
    uint8_t* out;
    size_t out_cap;
};

static void fdct(float* d) {
    for (int p = 0; p < 2; ++p) {
        int step = p ? 8 : 1, adv = p ? 1 : 8;
        for (int i = 0; i < 8; ++i) {
            float* v = d + i * adv;
            float t0 = v[0] + v[7 * step], t7 = v[0] - v[7 * step];
            float t1 = v[step] + v[6 * step], t6 = v[step] - v[6 * step];
            float t2 = v[2 * step] + v[5 * step], t5 = v[2 * step] - v[5 * step];
            float t3 = v[3 * step] + v[4 * step], t4 = v[3 * step] - v[4 * step];
            float t10 = t0 + t3, t13 = t0 - t3, t11 = t1 + t2, t12 = t1 - t2;
            v[0] = t10 + t11;
            v[4 * step] = t10 - t11;
            float z1 = (t12 + t13) * 0.707106781f;
            v[2 * step] = t13 + z1;
            v[6 * step] = t13 - z1;
            t10 = t4 + t5;
            t11 = t5 + t6;
            t12 = t6 + t7;
            float z5 = (t10 - t12) * 0.382683433f;
            float z2 = 0.541196100f * t10 + z5;
            float z4 = 1.306562965f * t12 + z5;
            float z3 = t11 * 0.707106781f;
            float z11 = t7 + z3, z13 = t7 - z3;
            v[5 * step] = z13 + z2;
            v[3 * step] = z13 - z2;
            v[step] = z11 + z4;
            v[7 * step] = z11 - z4;
        }
    }
}

static inline int bitlen(int v) {
    unsigned a = (unsigned)(v < 0 ? -v : v);
    int n = 0;
    while (a) { ++n; a >>= 1; }
    return n;
}

static void encode_block(RataJpegEnc* e, Row* r, float* blk, int t, int* dcp) {
    fdct(blk);
    int z[64];
    const float* f = e->fdt[t];
    for (int i = 0; i < 64; ++i) {
        int n = kNatural[i];
        z[i] = (int)floorf(blk[n] * f[n] + 0.5f);
    }
    int diff = z[0] - *dcp;
    *dcp = z[0];
    int s = bitlen(diff);
    row_bits(r, e->dc[t].code[s], e->dc[t].len[s]);
    if (s) row_bits(r, (uint32_t)(diff < 0 ? diff - 1 : diff), s);
    int run = 0;
    for (int i = 1; i < 64; ++i) {
        int v = z[i];
        if (!v) { ++run; continue; }
        while (run > 15) { row_bits(r, e->ac[t].code[0xF0], e->ac[t].len[0xF0]); run -= 16; }
        int sz = bitlen(v);
        int sym = (run << 4) | sz;
        row_bits(r, e->ac[t].code[sym], e->ac[t].len[sym]);
        row_bits(r, (uint32_t)(v < 0 ? v - 1 : v), sz);
        run = 0;
    }
    if (run) row_bits(r, e->ac[t].code[0], e->ac[t].len[0]);
}

/* Converts the pixels of MCU row my into planar Y / Cb / Cr floats (level shifted), padded
   to whole MCUs by edge replication. ws: Y (mcu_h x pw) then Cb, Cr (ch x pcw). */
static void convert_row(RataJpegEnc* e, int my, float* ws) {
    int pw = e->mx * e->mcu_w, ph = e->mcu_h;
    int pcw = pw / e->hs, pch = ph / e->vs;
    float* Y = ws;
    float* Cb = Y + pw * ph;
    float* Cr = Cb + pcw * pch;
    int y0 = my * e->mcu_h;
    if (!e->bgra) {
        const int32_t(*L)[256] = e->lut;
        int cwid = (e->w + 1) / 2, chgt = (e->h + 1) / 2;
        for (int j = 0; j < ph; ++j) {
            int sy = y0 + j < e->h ? y0 + j : e->h - 1;
            const uint8_t* yr = e->src0 + (size_t)sy * (size_t)e->stride0;
            int cy = sy / 2 < chgt ? sy / 2 : chgt - 1;
            const uint8_t* uvr = e->src1 + (size_t)cy * (size_t)e->stride1;
            float* yo = Y + j * pw;
            for (int x = 0; x < pw; ++x) {
                int sx = x < e->w ? x : e->w - 1;
                int cx = sx / 2 < cwid ? sx / 2 : cwid - 1;
                int u = uvr[cx * 2], v = uvr[cx * 2 + 1];
                int32_t yy = L[0][yr[sx]] + L[1][u] + L[2][v];
                yo[x] = (float)yy * (1.0f / 65536.0f) - 128.0f;
            }
        }
        for (int j = 0; j < pch; ++j) {
            /* chroma sample row: 4:2:0 maps 1:1 onto NV12 rows, the others repeat rows */
            int sy = (y0 / e->vs) + j;
            int cy = (e->vs == 2) ? sy : sy / 2;
            if (cy >= chgt) cy = chgt - 1;
            const uint8_t* uvr = e->src1 + (size_t)cy * (size_t)e->stride1;
            int ly = cy * 2 < e->h ? cy * 2 : e->h - 1;
            const uint8_t* yr = e->src0 + (size_t)ly * (size_t)e->stride0;
            for (int x = 0; x < pcw; ++x) {
                int cx = (e->hs == 2) ? x : x / 2;
                if (cx >= cwid) cx = cwid - 1;
                int u = uvr[cx * 2], v = uvr[cx * 2 + 1];
                int lx = cx * 2 < e->w ? cx * 2 : e->w - 1;
                int yv = yr[lx];
                int32_t cb = L[3][yv] + L[4][u] + L[5][v];
                int32_t cr = L[6][yv] + L[7][u] + L[8][v];
                Cb[j * pcw + x] = (float)cb * (1.0f / 65536.0f) - 128.0f;
                Cr[j * pcw + x] = (float)cr * (1.0f / 65536.0f) - 128.0f;
            }
        }
    } else {
        /* full resolution first (chroma kept in the Cb / Cr area at full size when 4:4:4,
           otherwise averaged over the subsampling box) */
        for (int j = 0; j < pch; ++j)
            for (int x = 0; x < pcw; ++x) { Cb[j * pcw + x] = 0; Cr[j * pcw + x] = 0; }
        float inv = 1.0f / (float)(e->hs * e->vs);
        for (int j = 0; j < ph; ++j) {
            int sy = y0 + j < e->h ? y0 + j : e->h - 1;
            const uint8_t* rr = e->src0 + (size_t)sy * (size_t)e->stride0;
            float* yo = Y + j * pw;
            float* cbo = Cb + (j / e->vs) * pcw;
            float* cro = Cr + (j / e->vs) * pcw;
            for (int x = 0; x < pw; ++x) {
                int sx = x < e->w ? x : e->w - 1;
                float b = rr[sx * 4], g = rr[sx * 4 + 1], rd = rr[sx * 4 + 2];
                yo[x] = 0.299f * rd + 0.587f * g + 0.114f * b - 128.0f;
                cbo[x / e->hs] += (-0.168736f * rd - 0.331264f * g + 0.5f * b) * inv;
                cro[x / e->hs] += (0.5f * rd - 0.418688f * g - 0.081312f * b) * inv;
            }
        }
    }
}

static void encode_row(RataJpegEnc* e, int my, float* ws) {
    Row* r = &e->rows[my];
    r->len = 0;
    r->acc = 0;
    r->nb = 0;
    r->fail = false;
    convert_row(e, my, ws);
    int pw = e->mx * e->mcu_w, ph = e->mcu_h;
    int pcw = pw / e->hs, pch = ph / e->vs;
    float* Y = ws;
    float* Cb = Y + pw * ph;
    float* Cr = Cb + pcw * pch;
    int dc[3] = { 0, 0, 0 };
    float blk[64];
    for (int mx = 0; mx < e->mx; ++mx) {
        for (int by = 0; by < e->vs; ++by)
            for (int bx = 0; bx < e->hs; ++bx) {
                const float* s = Y + (by * 8) * pw + mx * e->mcu_w + bx * 8;
                for (int j = 0; j < 8; ++j) memcpy(blk + j * 8, s + j * pw, 8 * sizeof(float));
                encode_block(e, r, blk, 0, &dc[0]);
            }
        for (int c = 0; c < 2; ++c) {
            const float* s = (c ? Cr : Cb) + mx * 8;
            for (int j = 0; j < 8; ++j) memcpy(blk + j * 8, s + j * pcw, 8 * sizeof(float));
            encode_block(e, r, blk, 1, &dc[1 + c]);
        }
    }
    row_flush(r);
}

static void run_rows(RataJpegEnc* e, float* ws) {
    for (;;) {
        LONG i = InterlockedIncrement(&e->next_row) - 1;
        if (i >= e->my) break;
        encode_row(e, (int)i, ws);
    }
}

static DWORD WINAPI worker_main(LPVOID p) {
    Worker* w = (Worker*)p;
    for (;;) {
        WaitForSingleObject(w->go, INFINITE);
        if (w->e->quit) break;
        run_rows(w->e, w->ws);
        SetEvent(w->done);
    }
    return 0;
}

static size_t ws_floats(const RataJpegEnc* e) {
    size_t pw = (size_t)e->mx * (size_t)e->mcu_w, ph = (size_t)e->mcu_h;
    return pw * ph + 2u * (pw / (size_t)e->hs) * (ph / (size_t)e->vs);
}

static void build_lut(RataJpegEnc* e) {
    /* normalized BT.709 limited YCbCr -> RGB -> BT.601 full YCbCr (linear, so one 3x3) */
    const double kr7 = 0.2126, kb7 = 0.0722, kg7 = 1.0 - kr7 - kb7;
    double toRGB[3][3] = {
        { 1.0, 0.0, 2.0 * (1.0 - kr7) },
        { 1.0, -2.0 * (1.0 - kb7) * kb7 / kg7, -2.0 * (1.0 - kr7) * kr7 / kg7 },
        { 1.0, 2.0 * (1.0 - kb7), 0.0 },
    };
    const double kr6 = 0.299, kb6 = 0.114, kg6 = 1.0 - kr6 - kb6;
    double toYCC[3][3] = {
        { kr6, kg6, kb6 },
        { -kr6 / (2.0 * (1.0 - kb6)), -kg6 / (2.0 * (1.0 - kb6)), 0.5 },
        { 0.5, -kg6 / (2.0 * (1.0 - kr6)), -kb6 / (2.0 * (1.0 - kr6)) },
    };
    double m[3][3];
    for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j) {
            m[i][j] = 0;
            for (int k = 0; k < 3; ++k) m[i][j] += toYCC[i][k] * toRGB[k][j];
        }
    for (int v = 0; v < 256; ++v) {
        double yn = (v - 16) / 219.0, cn = (v - 128) / 224.0;
        double in[3] = { yn, cn, cn };
        for (int o = 0; o < 3; ++o)
            for (int c = 0; c < 3; ++c) {
                double x = m[o][c] * in[c] * 255.0;
                if (c == 0 && o > 0) x += 128.0;          /* chroma offset carried by the Y term */
                e->lut[o * 3 + c][v] = (int32_t)lrint(x * 65536.0);
            }
    }
}

RataJpegEnc* rata_jpeg_create(int w, int h, int quality, RataJpegSub sub, int threads) {
    if (w < 1 || h < 1 || w > 65535 || h > 65535) return NULL;
    RataJpegEnc* e = (RataJpegEnc*)calloc(1, sizeof(*e));
    if (!e) return NULL;
    e->w = w;
    e->h = h;
    e->sub = (sub >= 0 && sub < RATA_JPEG_SUB_COUNT) ? sub : RATA_JPEG_420;
    e->hs = e->sub == RATA_JPEG_444 ? 1 : 2;
    e->vs = e->sub == RATA_JPEG_420 ? 2 : 1;
    e->mcu_w = 8 * e->hs;
    e->mcu_h = 8 * e->vs;
    e->mx = (w + e->mcu_w - 1) / e->mcu_w;
    e->my = (h + e->mcu_h - 1) / e->mcu_h;
    if (quality < 1) quality = 1;
    if (quality > 100) quality = 100;
    int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
    static const double aan[8] = { 1.0, 1.387039845, 1.306562965, 1.175875602, 1.0, 0.785694958, 0.541196100, 0.275899379 };
    for (int t = 0; t < 2; ++t)
        for (int i = 0; i < 64; ++i) {
            int q = ((t ? kQChr[i] : kQLum[i]) * scale + 50) / 100;
            if (q < 1) q = 1;
            if (q > 255) q = 255;
            e->q[t][i] = (uint8_t)q;
            e->fdt[t][i] = (float)(1.0 / ((double)q * aan[i / 8] * aan[i % 8] * 8.0));
        }
    huff_build(&e->dc[0], kDcLumBits, kDcVals);
    huff_build(&e->dc[1], kDcChrBits, kDcVals);
    huff_build(&e->ac[0], kAcLumBits, kAcLumVals);
    huff_build(&e->ac[1], kAcChrBits, kAcChrVals);
    build_lut(e);
    e->rows = (Row*)calloc((size_t)e->my, sizeof(Row));
    e->main_ws = (float*)malloc(ws_floats(e) * sizeof(float));
    if (!e->rows || !e->main_ws) { rata_jpeg_destroy(e); return NULL; }
    if (threads <= 0) {
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        threads = (int)si.dwNumberOfProcessors;
    }
    if (threads > 16) threads = 16;
    if (threads > e->my) threads = e->my;
    e->nworkers = threads - 1;
    if (e->nworkers > 0) {
        e->wk = (Worker*)calloc((size_t)e->nworkers, sizeof(Worker));
        if (!e->wk) e->nworkers = 0;
        e->nalloc = e->nworkers;
        for (int i = 0; i < e->nworkers; ++i) {
            Worker* k = &e->wk[i];
            k->e = e;
            k->ws = (float*)malloc(ws_floats(e) * sizeof(float));
            k->go = CreateEventW(NULL, FALSE, FALSE, NULL);
            k->done = CreateEventW(NULL, FALSE, FALSE, NULL);
            if (k->ws && k->go && k->done) k->th = CreateThread(NULL, 0, worker_main, k, 0, NULL);
            if (!k->th) { e->nworkers = i; break; }
        }
    }
    return e;
}

void rata_jpeg_destroy(RataJpegEnc* e) {
    if (!e) return;
    e->quit = 1;
    if (e->wk) {
        for (int i = 0; i < e->nworkers; ++i) SetEvent(e->wk[i].go);
        for (int i = 0; i < e->nworkers; ++i)
            if (e->wk[i].th) { WaitForSingleObject(e->wk[i].th, INFINITE); CloseHandle(e->wk[i].th); }
        /* the worker that failed to start may still hold its events / scratch */
        for (int i = 0; i < e->nalloc; ++i) {
            Worker* k = &e->wk[i];
            if (k->go) CloseHandle(k->go);
            if (k->done) CloseHandle(k->done);
            free(k->ws);
        }
        free(e->wk);
    }
    if (e->rows) {
        for (int i = 0; i < e->my; ++i) free(e->rows[i].buf);
        free(e->rows);
    }
    free(e->main_ws);
    free(e->out);
    free(e);
}

static size_t hdr_size(void) { return 2 + 18 + (2 + 2 * 65) + 19 + (2 + 4 * 17 + 12 + 12 + 162 + 162) + 6 + 14 + 2; }

static uint8_t* put16(uint8_t* p, unsigned v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; return p + 2; }

static size_t assemble(RataJpegEnc* e, const uint8_t** out) {
    size_t total = hdr_size() + 2;
    for (int i = 0; i < e->my; ++i) {
        if (e->rows[i].fail) return 0;
        total += e->rows[i].len + 2;
    }
    if (total > e->out_cap) {
        uint8_t* nb = (uint8_t*)realloc(e->out, total);
        if (!nb) return 0;
        e->out = nb;
        e->out_cap = total;
    }
    uint8_t* p = e->out;
    *p++ = 0xFF; *p++ = 0xD8;                                     /* SOI */
    *p++ = 0xFF; *p++ = 0xE0; p = put16(p, 16);                   /* APP0 JFIF 1.01, aspect 1:1 */
    memcpy(p, "JFIF\0", 5); p += 5;
    *p++ = 1; *p++ = 1; *p++ = 0; p = put16(p, 1); p = put16(p, 1); *p++ = 0; *p++ = 0;
    *p++ = 0xFF; *p++ = 0xDB; p = put16(p, 2 + 2 * 65);           /* DQT */
    for (int t = 0; t < 2; ++t) {
        *p++ = (uint8_t)t;
        for (int i = 0; i < 64; ++i) *p++ = e->q[t][kNatural[i]];
    }
    *p++ = 0xFF; *p++ = 0xC0; p = put16(p, 17);                   /* SOF0 */
    *p++ = 8; p = put16(p, (unsigned)e->h); p = put16(p, (unsigned)e->w); *p++ = 3;
    *p++ = 1; *p++ = (uint8_t)((e->hs << 4) | e->vs); *p++ = 0;
    *p++ = 2; *p++ = 0x11; *p++ = 1;
    *p++ = 3; *p++ = 0x11; *p++ = 1;
    *p++ = 0xFF; *p++ = 0xC4; p = put16(p, 2 + 4 * 17 + 12 + 12 + 162 + 162);   /* DHT */
    const uint8_t* bits[4] = { kDcLumBits, kAcLumBits, kDcChrBits, kAcChrBits };
    const uint8_t* vals[4] = { kDcVals, kAcLumVals, kDcVals, kAcChrVals };
    const uint8_t cls[4] = { 0x00, 0x10, 0x01, 0x11 };
    const int nv[4] = { 12, 162, 12, 162 };
    for (int t = 0; t < 4; ++t) {
        *p++ = cls[t];
        memcpy(p, bits[t], 16); p += 16;
        memcpy(p, vals[t], (size_t)nv[t]); p += nv[t];
    }
    *p++ = 0xFF; *p++ = 0xDD; p = put16(p, 4); p = put16(p, (unsigned)e->mx);   /* DRI: one row */
    *p++ = 0xFF; *p++ = 0xDA; p = put16(p, 12); *p++ = 3;        /* SOS */
    *p++ = 1; *p++ = 0x00; *p++ = 2; *p++ = 0x11; *p++ = 3; *p++ = 0x11;
    *p++ = 0; *p++ = 63; *p++ = 0;
    for (int i = 0; i < e->my; ++i) {
        memcpy(p, e->rows[i].buf, e->rows[i].len);
        p += e->rows[i].len;
        if (i + 1 < e->my) { *p++ = 0xFF; *p++ = (uint8_t)(0xD0 + (i & 7)); }   /* RSTn */
    }
    *p++ = 0xFF; *p++ = 0xD9;                                     /* EOI */
    *out = e->out;
    return (size_t)(p - e->out);
}

static size_t encode(RataJpegEnc* e, const uint8_t** out) {
    e->next_row = 0;
    for (int i = 0; i < e->nworkers; ++i) SetEvent(e->wk[i].go);
    run_rows(e, e->main_ws);
    for (int i = 0; i < e->nworkers; ++i) WaitForSingleObject(e->wk[i].done, INFINITE);
    return assemble(e, out);
}

size_t rata_jpeg_encode_nv12(RataJpegEnc* e, const uint8_t* y, int y_stride, const uint8_t* uv, int uv_stride,
                             const uint8_t** out) {
    if (!e || !y || !uv || !out) return 0;
    e->src0 = y;
    e->src1 = uv;
    e->stride0 = y_stride;
    e->stride1 = uv_stride;
    e->bgra = false;
    return encode(e, out);
}

size_t rata_jpeg_encode_bgra(RataJpegEnc* e, const uint8_t* bgra, int stride, const uint8_t** out) {
    if (!e || !bgra || !out) return 0;
    e->src0 = bgra;
    e->src1 = NULL;
    e->stride0 = stride;
    e->bgra = true;
    return encode(e, out);
}
