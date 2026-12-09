/* The heavy work of AV2 that is not as in AV1. Included twice by rata_av2.c: K(name) names each version, WIDE is 1 in the
   one for processors with AVX2. */

static inline void K(clip)(I8* x, int32_t top) {
    I8 g = *x > top - 1;
    *x = (*x & ~g) | (g & (top - 1));
    g = *x < -top;
    *x = (*x & ~g) | (g & -top);
}

/* A cosine transform back, in halves: whole numbers, so the order does not matter. Only the first have of t hold something */
static void K(cosine)(const I8* t, I8* o, int lg, int have) {
    static const I8 none;
    I8 e[32], d[16];
    const int n = 1 << lg;
    const I8 mid = have > n >> 1 ? t[n >> 1] : none;
    e[0] = (t[0] + mid) * 64;
    e[1] = (t[0] - mid) * 64;
    for (int l = 2; l <= lg; l++) {
        const int m = 1 << l, h = m >> 1, step = n >> l;
        const int8_t* k = l == 2 ? kAv2_dct4 : l == 3 ? kAv2_dct8 : l == 4 ? kAv2_dct16 : kAv2_dct32;
        for (int i = 0; i < h; i++) d[i] = none;
        for (int j = 1; j < m && j * step < have; j += 2) { const I8 v = t[j * step]; for (int i = 0; i < h; i++) d[i] += v * (int32_t)k[j * m + i]; }
        for (int i = 0; i < h; i++) { o[i] = e[i] + d[i]; o[m - 1 - i] = e[i] - d[i]; }
        if (l < lg) for (int i = 0; i < m; i++) e[i] = o[i];
    }
}

static inline void K(one)(I8* t, int lg, int kind, int have, int shift, int32_t top) {
    const int n = 1 << lg;
    const int32_t half = 1 << shift >> 1;
    I8 o[32];
    if (kind == W_ID) {
        const int s = lg == 2 ? 128 : lg == 3 ? 181 : lg == 4 ? 256 : 362;
        for (int i = 0; i < n; i++) { t[i] = (t[i] * s + half) >> shift; K(clip)(&t[i], top); }
        return;
    }
    if (kind == W_COS) K(cosine)(t, o, lg, have);
    else {
        const int8_t* k = kWave[kind - 1][lg - 2];
        for (int i = 0; i < n; i++) o[i] = t[0] * (int32_t)k[i];
        for (int j = 1; j < have; j++) for (int i = 0; i < n; i++) o[i] += t[j] * (int32_t)k[j * n + i];
    }
    for (int i = 0; i < n; i++) { t[i] = (o[i] + half) >> shift; K(clip)(&t[i], top); }
}

/* Turns 8 rows of 8 numbers of 32 bits into columns */
static inline void K(turn)(const int32_t* const* s, I8* d) {
#if WIDE
    __m256 a[8], b[8];
    for (int i = 0; i < 4; i++) {
        a[i]     = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps((const float*)s[i])), _mm_loadu_ps((const float*)s[i + 4]), 1);
        a[i + 4] = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps((const float*)s[i] + 4)), _mm_loadu_ps((const float*)s[i + 4] + 4), 1);
    }
    for (int k = 0; k < 8; k += 4) {
        b[0] = _mm256_unpacklo_ps(a[k], a[k + 1]);     b[1] = _mm256_unpackhi_ps(a[k], a[k + 1]);
        b[2] = _mm256_unpacklo_ps(a[k + 2], a[k + 3]); b[3] = _mm256_unpackhi_ps(a[k + 2], a[k + 3]);
        d[k]     = (I8)_mm256_shuffle_ps(b[0], b[2], 0x44); d[k + 1] = (I8)_mm256_shuffle_ps(b[0], b[2], 0xee);
        d[k + 2] = (I8)_mm256_shuffle_ps(b[1], b[3], 0x44); d[k + 3] = (I8)_mm256_shuffle_ps(b[1], b[3], 0xee);
    }
#else
    for (int y = 0; y < 8; y += 4) for (int x = 0; x < 8; x += 4) {
        __m128 a = _mm_loadu_ps((const float*)s[y] + x), b = _mm_loadu_ps((const float*)s[y + 1] + x), c = _mm_loadu_ps((const float*)s[y + 2] + x), e = _mm_loadu_ps((const float*)s[y + 3] + x);
        _MM_TRANSPOSE4_PS(a, b, c, e);
        _mm_storeu_ps((float*)&d[x] + y, a);
        _mm_storeu_ps((float*)&d[x + 1] + y, b);
        _mm_storeu_ps((float*)&d[x + 2] + y, c);
        _mm_storeu_ps((float*)&d[x + 3] + y, e);
    }
#endif
}

/* c: rows of min(w, 32) numbers, already multiplied by the step; adds the result to d. rows, cols: those that hold something */
static void K(inverse)(const int32_t* c, int lw, int lh, int type, int bits, uint16_t* d, int stride, int rows, int cols) {
    static const I8 none;
    const int cl = lw > 5 ? 5 : lw, ch = lh > 5 ? 5 : lh, w = 1 << cl, h = 1 << ch, most = (1 << bits) - 1;
    int rs, cs;
    shifts(lw, lh, &rs, &cs);
    I8 t[32], m[32][4];                            /* m[x][row / 8]: after the rows, rows in the lanes */
    const int32_t* s[8];
    if (rows > h) rows = h;
    if (cols > w) cols = w;
    for (int y = 0; y < rows; y += 8) {
        const int lanes = h - y < 8 ? h - y : 8;
        for (int x = 0; x < cols; x += 8) {
            if (w >= 8 && lanes == 8) {
                for (int i = 0; i < 8; i++) s[i] = c + (y + i) * w + x;
                K(turn)(s, &t[x]);
            } else for (int j = x; j < x + 8 && j < w; j++) { int32_t* p = (int32_t*)&t[j]; for (int i = 0; i < 8; i++) p[i] = i < lanes ? c[(y + i) * w + j] : 0; }
        }
        for (int x = cols; x < w; x++) t[x] = none;
        if ((lw ^ lh) & 1) for (int x = 0; x < cols; x++) t[x] = (t[x] * 2896 + 2048) >> 12;
        K(one)(t, cl, kWay[type][0], cols, rs, 1 << (bits + 7));
        for (int x = 0; x < w; x++) m[x][y >> 3] = t[x];
    }
    for (int x = 0; x < w; x += 8) {
        const int lanes = w - x < 8 ? w - x : 8;
        for (int y = 0; y < rows; y += 8) {
            I8 q[8];
            for (int i = 0; i < 8; i++) s[i] = i < lanes ? (const int32_t*)&m[x + i][y >> 3] : (const int32_t*)&none;
            K(turn)(s, q);
            memcpy(&t[y], q, sizeof(I8) * (size_t)(h < 8 ? h : 8));
        }
        for (int y = rows; y < h; y++) t[y] = none;
        K(one)(t, ch, kWay[type][1], rows, cs, 1 << bits);
        if (lw < 6 && lh < 6 && lanes == 8) for (int y = 0; y < h; y++) {
            __m128i* o = (__m128i*)(d + y * stride + x);
#if WIDE
            __m128i z = _mm_packs_epi32(_mm256_castsi256_si128((__m256i)t[y]), _mm256_extracti128_si256((__m256i)t[y], 1));
#else
            const __m128i* p = (const __m128i*)&t[y];
            __m128i z = _mm_packs_epi32(_mm_loadu_si128(p), _mm_loadu_si128(p + 1));
#endif
            z = _mm_adds_epi16(z, _mm_loadu_si128(o));
            _mm_storeu_si128(o, _mm_min_epi16(_mm_max_epi16(z, _mm_setzero_si128()), _mm_set1_epi16((short)most)));
        } else {                                   /* sides of 64 have each number twice */
            const int dx = lw > 5, dy = lh > 5;
            for (int y = 0; y < h << dy; y++) {
                const int32_t* p = (const int32_t*)&t[y >> dy];
                uint16_t* o = d + y * stride + (x << dx);
                for (int i = 0; i < lanes << dx; i++) { const int v = o[i] + p[i >> dx]; o[i] = (uint16_t)(v < 0 ? 0 : v > most ? most : v); }
            }
        }
    }
}

/* r: rows of 64, sides of up to 32. c: an orthonormal transform times 8 */
static void K(waves)(const int16_t* r, int lw, int lh, int type, float* c) {
    const int w = 1 << lw, h = 1 << lh;
    if (kWay[type][0] == W_ID) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) c[y * w + x] = (float)r[y * 64 + x] * 8.0f; return; }
    F8 m[32][4];                                   /* [y][x / 8] */
    const float *fv = fwave[kWay[type][1]][lh - 2][0], *fh = fwave[kWay[type][0]][lw - 2][1];
    for (int x = 0; x < w; x += 8) {
        F8 a[32];
        for (int y = 0; y < h; y++) {
            const int16_t* q = r + y * 64 + x;
            if (w < 8) a[y] = (F8){ q[0], q[1], q[2], q[3] };
            else a[y] = (F8){ q[0], q[1], q[2], q[3], q[4], q[5], q[6], q[7] };
        }
        for (int j = 0; j < h; j++) {
            F8 s = a[0] * fv[j * h];
            for (int y = 1; y < h; y++) s += a[y] * fv[j * h + y];
            m[j][x >> 3] = s;
        }
    }
    for (int j = 0; j < h; j++) {                  /* the matrix by columns: one number of the row at a time */
        const float* p = (const float*)m[j];
        F8 s[4] = { { 0 } };
        for (int x = 0; x < w; x++) for (int i = 0; i < (w + 7) >> 3; i++) { F8 k; memcpy(&k, fh + x * w + i * 8, 32); s[i] += k * p[x]; }
        for (int i = 0; i < w; i++) c[j * w + i] = ((const float*)s)[i] * 8.0f;
    }
}

/* q: the step times 8, for c / 8. Returns how many are not 0 */
static int K(quant)(const float* c, int n, int q, int shift, float round, int32_t top, int32_t* lev, int32_t* d) {
    const float iq = 8.0f / (float)q;
    int some = 0;
    for (int i = 0; i < n; i += 8) {
        F8 v;
        memcpy(&v, c + i, 32);
        const I8 neg = v < 0.0f;
        const F8 a = (F8)((I8)v & 0x7fffffff) * iq + round;
        const I8 l = __builtin_convertvector(a, I8), z = l != 0;
        I8 m = (((l * q) & 0xFFFFFF) + 4) >> 3 >> shift;
        const I8 g = m > top - 1;
        m = (m & ~g) | (g & (top - 1));
        const I8 ls = (l ^ neg) - neg, ms = (m ^ neg) - neg;
        memcpy(lev + i, &ls, 32);
        memcpy(d + i, &ms, 32);
#if WIDE
        some += __builtin_popcount((unsigned)_mm256_movemask_ps((__m256)z));
#else
        for (int k = 0; k < 8; k++) some -= ((const int32_t*)&z)[k];
#endif
    }
    return some;
}

/* ---------------------------------------------------------------- guesses */

/* m lines of n pixels along an edge, each a bit further; past its end r repeats the last one for long enough */
static void K(slide)(const uint16_t* r, int n, int m, int dx, int end, bool fine, int bits, uint16_t* d, int st) {
    const int top = (1 << bits) - 1;
    for (int i = 0; i < m; i++) {
        const int at = (i + 1) * dx, s = at >> 1 & 31;
        int b = at >> 6;
        if (b > end + 2) b = end + 2;
        const uint16_t* p = r + b;
        uint16_t* o = d + i * st;
        if (!s) memcpy(o, p, (size_t)n * 2u);
        else if (!fine) for (int j = 0; j < n; j++) o[j] = (uint16_t)((p[j] * (32 - s) + p[j + 1] * s + 16) >> 5);
        else {
            const int a = kAv2_turn[s * 4], c = kAv2_turn[s * 4 + 1], e = kAv2_turn[s * 4 + 2], f = kAv2_turn[s * 4 + 3];
            for (int j = 0; j < n; j++) { const int v = (p[j - 1] * a + p[j] * c + p[j + 1] * e + p[j + 2] * f + 64) >> 7; o[j] = (uint16_t)(v < 0 ? 0 : v > top ? top : v); }
        }
    }
}

/* The same between the two edges: each line starts further back, and only where r still has something is it made */
static void K(back)(const uint16_t* r, int n, int m, int dx, bool fine, int bits, uint16_t* d, int st) {
    const int top = (1 << bits) - 1;
    for (int i = 0; i < m; i++) {
        const int at = -(i + 1) * dx, s = at >> 1 & 31, b = at >> 6, from = -1 - b < 0 ? 0 : -1 - b;
        uint16_t* o = d + i * st;
        if (from >= n) continue;
        const uint16_t* p = r + b;
        if (!s) memcpy(o + from, p + from, (size_t)(n - from) * 2u);
        else if (!fine) for (int j = from; j < n; j++) o[j] = (uint16_t)((p[j] * (32 - s) + p[j + 1] * s + 16) >> 5);
        else {
            const int a = kAv2_turn[s * 4], c = kAv2_turn[s * 4 + 1], e = kAv2_turn[s * 4 + 2], f = kAv2_turn[s * 4 + 3];
            for (int j = from; j < n; j++) { const int v = (p[j - 1] * a + p[j] * c + p[j + 1] * e + p[j + 2] * f + 64) >> 7; o[j] = (uint16_t)(v < 0 ? 0 : v > top ? top : v); }
        }
    }
}

/* An edge with its n pixels softened, from s to d; both from -2, and d goes on with the last one */
static void K(soften)(const uint16_t* s, uint16_t* d, int corner, int n, int all, int more, int strength) {
    static const uint8_t k[4][3] = { { 16, 0, 0 }, { 8, 4, 0 }, { 6, 5, 0 }, { 4, 4, 2 } };
    uint16_t t[2 + 128 + 2];
    const int a = k[strength][0], b = k[strength][1], c = k[strength][2];
    memcpy(t + 2, s, (size_t)n * 2u);
    t[0] = t[1] = (uint16_t)corner;
    t[n + 2] = t[n + 3] = s[n - 1];
    for (int i = 0; i < n; i++) d[i] = (uint16_t)((t[i + 2] * a + (t[i + 1] + t[i + 3]) * b + (t[i + 4] + (i ? t[i] : corner)) * c + 8) >> 4);
    if (all > n) memcpy(d + n, s + n, (size_t)(all - n) * 2u);
    for (int i = all; i < all + more; i++) d[i] = d[all - 1];
    d[-1] = d[-2] = (uint16_t)corner;
}

static void K(guess)(const Rim* e, int mode, int turn, int lw, int lh, int bits, bool luma, uint16_t* d) {      /* d: rows of 64 */
    const int w = 1 << lw, h = 1 << lh;
    const uint16_t *a = e->a, *l = e->l;
    const bool both = lw + lh > 4;                 /* more than 4x4: each guess is mixed with the one of the other side */
    if (mode == M_DC || mode == M_CFL) {
        int s = 0, v;
        if (e->ha) for (int i = 0; i < w; i++) s += a[i];
        if (e->hl) for (int i = 0; i < h; i++) s += l[i];
        if (e->ha && e->hl) { v = about(s, w + h); if (v > (1 << bits) - 1) v = (1 << bits) - 1; }
        else v = e->ha ? (s + (w >> 1)) >> lw : e->hl ? (s + (h >> 1)) >> lh : 1 << (bits - 1);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) d[y * 64 + x] = (uint16_t)v;
        if (mode == M_DC && both) {                /* nearer to its edges */
            static const uint8_t k[5][16] = { { 96 }, { 86, 107 }, { 77, 90, 102, 115 }, { 71, 78, 86, 92, 100, 107, 114, 121 },
                { 68, 72, 76, 79, 83, 87, 90, 94, 98, 102, 106, 109, 113, 117, 121, 124 } };
            if (e->ha) for (int y = 0; y < h >> 2; y++) { const int s1 = k[lh - 2][y]; for (int x = w < h && e->hl ? w >> 2 : 0; x < w; x++) d[y * 64 + x] = (uint16_t)((a[x] * (128 - s1) + v * s1 + 64) >> 7); }
            if (e->hl) for (int y = w >= h && e->ha ? h >> 2 : 0; y < h; y++) for (int x = 0; x < w >> 2; x++) { const int s1 = k[lw - 2][x]; d[y * 64 + x] = (uint16_t)((l[y] * (128 - s1) + v * s1 + 64) >> 7); }
        }
    } else if (mode == M_PAETH) {
        const int c = a[-1];
        for (int y = 0; y < h; y++) {
            const int L = l[y], pa = L < c ? c - L : L - c;
            for (int x = 0; x < w; x++) {
                const int A = a[x], pl = A < c ? c - A : A - c, q = A + L - 2 * c, pc = q < 0 ? -q : q;
                d[y * 64 + x] = (uint16_t)(pl <= pa && pl <= pc ? L : pa <= pc ? A : c);
            }
        }
    } else if (mode >= M_SMOOTH) {
        const int tr = a[w], bl = l[h], sc = (lw + lh - 4 + 2) >> 2;
        int sx[64];
        for (int x = 0; x < w; x++) { const int k = (x << 1) >> sc; sx[x] = 32 >> (k < 6 ? k : 6); }
        for (int y = 0; y < h; y++) {
            const int k = (y << 1) >> sc, sy = 32 >> (k < 6 ? k : 6), L = l[y], down = h - 1 - y;
            uint16_t* o = d + y * 64;
            for (int x = 0; x < w; x++) {
                int p = tr + (((L - tr) * (w - 1 - x) + (w >> 1)) >> lw), q = bl + (((a[x] - bl) * down + (h >> 1)) >> lh);
                p += ((L - p) * sx[x] + 32) >> 6;
                q += ((a[x] - q) * sy + 32) >> 6;
                o[x] = (uint16_t)(mode == M_SMOOTH ? (p + q + 1) >> 1 : mode == M_SMOOTH_V ? q : p);
            }
        }
    } else {
        int ang = kAngle[mode] + 3 * turn;
        wide(mode, lw, lh, &ang);
        if (ang == 90) { for (int y = 0; y < h; y++) memcpy(d + y * 64, a, (size_t)w * 2u); return; }
        if (ang == 180) { for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) d[y * 64 + x] = l[y]; return; }
        uint16_t t[4096], s[2 + 64 + 2], ea[2 + 208], el[2 + 208];
        {
            const bool mid = ang > 90 && ang < 180;
            const int n = mid ? 0 : w + h, corner = (both || mid) && w + h >= 24 ? (l[0] * 5 + a[-1] * 6 + a[0] * 5 + 8) >> 4 : a[-1];
            int da = ang - 90, dl = ang - 180, sa = e->sa, sl = e->sl;
            if (both) { if (da > 90) da -= 180; if (dl < -90) dl += 180; } else sa = sl = sa | sl;
            /* more than 4x4: both edges whole; if not, each one only when its side is looked at */
            const int ga = both ? n - w : ang < 90 ? h : 0, gl = both ? n - h : ang > 180 ? w : 0;
            K(soften)(a, ea + 2, corner, (e->ha ? e->nw + (mid ? 0 : ga) : w), mid ? w : w + h, mid ? 2 : w + 8, e->ha ? strength(w + h, sa, da) : 0);
            K(soften)(l, el + 2, corner, (e->hl ? e->nh + (mid ? 0 : gl) : h), mid ? h : w + h, mid ? 2 : h + 8, e->hl ? strength(w + h, sl, dl) : 0);
            a = ea + 2;
            l = el + 2;
        }
        const bool mix = both && luma && !(turn & 1) && (ang < 90 || ang > 180);
        if (ang < 90 || mix) {
            K(slide)(a, w, h, kAv2_slope[ang < 90 ? ang : ang - 180], w + h - 1, luma, bits, d, 64);
            if (!mix) return;
        }
        if (ang > 180 || mix) {
            K(slide)(l, h, w, kAv2_slope[ang > 180 ? 270 - ang : 90 - ang], w + h - 1, luma, bits, t, 64);
            if (mix) {
                const uint8_t* k = fade[ang < 90 ? ang : 270 - ang];
                const int sx = w >> 5, sy = h >> 5;
                for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
                    const int s1 = ang < 90 ? k[(y >> sy) * 16 + (x >> sx)] : k[(x >> sx) * 16 + (y >> sy)], p = d[y * 64 + x], q = t[x * 64 + y];
                    d[y * 64 + x] = (uint16_t)(((ang < 90 ? p : q) * s1 + (ang < 90 ? q : p) * (128 - s1) + 64) >> 7);
                }
                return;
            }
        } else {                                     /* what is past the sides does not count here */
            memset(t, 0, (size_t)w * 128u);
            memcpy(s, l - 2, (size_t)(h + 2) * 2u);
            s[h + 2] = s[h + 3] = l[h - 1];
            K(back)(s + 2, h, w, kAv2_slope[ang - 90], luma, bits, t, 64);
        }
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) d[y * 64 + x] = t[x * 64 + y];
        if (ang < 180) {
            memcpy(s, a - 2, (size_t)(w + 2) * 2u);
            s[w + 2] = s[w + 3] = a[w - 1];
            K(back)(s + 2, w, h, kAv2_slope[180 - ang], luma, bits, d, 64);
        }
    }
}
