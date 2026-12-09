/* The heavy work of the AV1 encoders. Included twice by rata_av1_core.c: K(name) names each version, WIDE is 1 in
   the one for processors with AVX2. */

static inline void K(hold)(I8* v, int32_t top) {
    I8 x = *v, g = x > top - 1;
    x = (x & ~g) | (g & (top - 1));
    g = x < -top;
    *v = (x & ~g) | (g & -top);
}

/* Back: whole numbers exactly as every decoder does it; t[n], 8 rows or columns at a time */
static void K(inv1)(I8* t, int lg, int kind, int32_t top) {
    I8 c[64];
    const int n = 1 << lg;
    if (kind == K_ID) {
        for (int i = 0; i < n; i++) t[i] = lg == 2 ? (t[i] * 5793 + 2048) >> 12 : lg == 3 ? t[i] * 2 : lg == 4 ? (t[i] * 11586 + 2048) >> 12 : t[i] * 4;
        return;
    }
    if (kind == K_ADST && lg == 2) {
        const I8 a = t[0], b = t[1], d = t[2], e = t[3], s = b * S3;
        const I8 p = a * S1 + d * S4 + e * S2, q = a * S2 - d * S1 - e * S4;
        t[0] = (p + s + 2048) >> 12;
        t[1] = (q + s + 2048) >> 12;
        t[2] = ((a - d + e) * S3 + 2048) >> 12;
        t[3] = (p + q - s + 2048) >> 12;
        return;
    }
    const Prog* p = kind == K_DCT ? &g_dct[lg] : &g_adst[lg];
    for (int i = 0; i < n; i++) c[i] = t[p->in[i]];
    for (int k = 0; k < p->ops; k++) {
        const Op* o = &p->op[k];
        const I8 a = c[o->a], b = c[o->b];
        if (o->mul) {
            c[o->a] = (a * o->m[0] + b * o->m[1] + 2048) >> 12;
            c[o->b] = (a * o->m[2] + b * o->m[3] + 2048) >> 12;
        } else {
            c[o->a] = a + b;
            c[o->b] = a - b;
            K(hold)(&c[o->a], top);
            K(hold)(&c[o->b], top);
        }
    }
    for (int i = 0; i < n; i++) t[i] = p->neg[i] ? -c[p->out[i]] : c[p->out[i]];
}

static void K(fwd1)(F8* t, int lg, int kind) {
    F8 c[64];
    const int n = 1 << lg;
    if (kind == K_ID) {
        const float k = lg == 2 ? 1.41421356f : lg == 3 ? 2.0f : lg == 4 ? 2.82842712f : 4.0f;
        for (int i = 0; i < n; i++) t[i] *= k;
        return;
    }
    if (kind == K_ADST && lg == 2) {
        const float s1 = S1 / 4096.0f, s2 = S2 / 4096.0f, s3 = S3 / 4096.0f, s4 = S4 / 4096.0f;
        const F8 a = t[0], b = t[1], d = t[2], e = t[3];
        t[0] = a * s1 + b * s2 + d * s3 + e * s4;
        t[1] = (a + b - e) * s3;
        t[2] = a * s4 - b * s1 - d * s3 + e * s2;
        t[3] = a * s2 - b * s4 + d * s3 - e * s1;
        return;
    }
    const Prog* p = kind == K_DCT ? &g_dct[lg] : &g_adst[lg];
    for (int i = 0; i < n; i++) c[p->out[i]] = p->neg[i] ? -t[i] : t[i];
    for (int k = p->ops; k-- > 0;) {
        const Op* o = &p->op[k];
        const F8 a = c[o->a], b = c[o->b];
        if (o->mul) {
            c[o->a] = a * o->f[0] + b * o->f[2];
            c[o->b] = a * o->f[1] + b * o->f[3];
        } else { c[o->a] = a + b; c[o->b] = a - b; }
    }
    for (int i = 0; i < n; i++) t[p->in[i]] = c[i];
}

/* Turns 8 rows of 8 numbers of 32 bits into columns */
static inline void K(turn)(const float* const* s, F8* d) {
#if WIDE
    __m256 a[8], b[8];
    for (int i = 0; i < 4; i++) {
        a[i]     = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps(s[i])), _mm_loadu_ps(s[i + 4]), 1);
        a[i + 4] = _mm256_insertf128_ps(_mm256_castps128_ps256(_mm_loadu_ps(s[i] + 4)), _mm_loadu_ps(s[i + 4] + 4), 1);
    }
    for (int k = 0; k < 8; k += 4) {
        b[0] = _mm256_unpacklo_ps(a[k], a[k + 1]);     b[1] = _mm256_unpackhi_ps(a[k], a[k + 1]);
        b[2] = _mm256_unpacklo_ps(a[k + 2], a[k + 3]); b[3] = _mm256_unpackhi_ps(a[k + 2], a[k + 3]);
        d[k]     = (F8)_mm256_shuffle_ps(b[0], b[2], 0x44); d[k + 1] = (F8)_mm256_shuffle_ps(b[0], b[2], 0xee);
        d[k + 2] = (F8)_mm256_shuffle_ps(b[1], b[3], 0x44); d[k + 3] = (F8)_mm256_shuffle_ps(b[1], b[3], 0xee);
    }
#else
    for (int y = 0; y < 8; y += 4) for (int x = 0; x < 8; x += 4) {
        __m128 a = _mm_loadu_ps(s[y] + x), b = _mm_loadu_ps(s[y + 1] + x), c = _mm_loadu_ps(s[y + 2] + x), e = _mm_loadu_ps(s[y + 3] + x);
        _MM_TRANSPOSE4_PS(a, b, c, e);
        _mm_storeu_ps((float*)&d[x] + y, a);
        _mm_storeu_ps((float*)&d[x + 1] + y, b);
        _mm_storeu_ps((float*)&d[x + 2] + y, c);
        _mm_storeu_ps((float*)&d[x + 3] + y, e);
    }
#endif
}

static void K(forward)(const int16_t* r, int lw, int lh, int type, float* c) {
    const int w = 1 << lw, h = 1 << lh, cw = w > 32 ? 32 : w, ch = h > 32 ? 32 : h;
    F8 a[64], m[64][8];                            /* m[column / 8...]: after the columns, by rows of 8 */
    const float k = 8.0f / (sqrtf((float)(w * h)) * 0.5f);
    const float* s[8];
    F8 t[8];
    for (int x = 0; x < w; x += 8) {
        for (int y = 0; y < h; y++) {
            const int16_t* q = r + y * 64 + x;
            if (w < 8) a[y] = (F8){ q[0], q[1], q[2], q[3] };
            else {
#if WIDE
                a[y] = (F8)_mm256_cvtepi32_ps(_mm256_cvtepi16_epi32(_mm_loadu_si128((const __m128i*)q)));
#else
                const __m128i v = _mm_loadu_si128((const __m128i*)q);
                _mm_storeu_ps((float*)&a[y], _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpacklo_epi16(v, v), 16)));
                _mm_storeu_ps((float*)&a[y] + 4, _mm_cvtepi32_ps(_mm_srai_epi32(_mm_unpackhi_epi16(v, v), 16)));
#endif
            }
        }
        K(fwd1)(a, lh, kind_v(type));
        for (int y = h; y < 8; y++) a[y] = (F8){ 0 };
        for (int y = 0; y < ch; y += 8) {          /* 8 columns by 8 rows, turned */
            for (int i = 0; i < 8; i++) s[i] = (const float*)&a[y + i];
            K(turn)(s, t);
            for (int i = 0; i < 8; i++) m[x + i][y >> 3] = t[i];
        }
    }
    for (int y = 0; y < ch; y += 8) {
        for (int x = 0; x < w; x++) a[x] = m[x][y >> 3];
        K(fwd1)(a, lw, kind_h(type));
        for (int x = w; x < 8; x++) a[x] = (F8){ 0 };
        for (int x = 0; x < cw; x += 8) {
            for (int i = 0; i < 8; i++) s[i] = (const float*)&a[x + i];
            K(turn)(s, t);
            for (int i = 0; i < 8 && y + i < ch; i++) { const F8 v = t[i] * k; memcpy(c + (y + i) * cw + x, &v, w < 8 ? 16 : 32); }
        }
    }
}

static void K(inverse)(const int32_t* c, int lw, int lh, int type, int bits, uint16_t* d, int stride, int rows) {
    const int w = 1 << lw, h = 1 << lh, cw = w > 32 ? 32 : w, ch = h > 32 ? 32 : h, sh = row_shift(lw, lh);
    const int32_t rtop = 1 << (bits + 7), ctop = 1 << ((bits + 6 > 16 ? bits + 6 : 16) - 1), most = (1 << bits) - 1;
    static const I8 none;
    I8 t[64], m[64][8];                            /* m[x][row / 8]: after the rows, rows in the lanes */
    const float* s[8];
    F8 q[8];
    if (rows > ch) rows = ch;
    for (int y = 0; y < rows; y += 8) {
        const int lanes = ch - y < 8 ? ch - y : 8;
        for (int x = 0; x < cw; x += 8) {
            if (w >= 8 && lanes == 8) {
                for (int i = 0; i < 8; i++) s[i] = (const float*)(c + (y + i) * cw + x);
                K(turn)(s, q);
                memcpy(&t[x], q, sizeof q);
            } else for (int j = x; j < x + 8 && j < cw; j++) { int32_t* p = (int32_t*)&t[j]; for (int i = 0; i < 8; i++) p[i] = i < lanes ? c[(y + i) * cw + j] : 0; }
        }
        for (int x = cw; x < w; x++) t[x] = none;
        if (abs(lw - lh) == 1) for (int x = 0; x < cw; x++) { K(hold)(&t[x], rtop); t[x] = (t[x] * 2896 + 2048) >> 12; }
        for (int x = 0; x < cw; x++) K(hold)(&t[x], rtop);
        K(inv1)(t, lw, kind_h(type), rtop);
        for (int x = 0; x < w; x++) {
            I8 v = sh ? (t[x] + (1 << sh >> 1)) >> sh : t[x];
            K(hold)(&v, ctop);
            m[x][y >> 3] = v;
        }
    }
    const int have = (rows + 7) & ~7;
    for (int x = w; x < 8; x++) for (int y = 0; y < have; y += 8) m[x][y >> 3] = none;
    for (int x = 0; x < w; x += 8) {
        const int lanes = w - x < 8 ? w - x : 8;
        for (int y = 0; y < have; y += 8) {
            for (int i = 0; i < 8; i++) s[i] = (const float*)&m[x + i][y >> 3];
            K(turn)(s, q);
            memcpy(&t[y], q, sizeof q);
        }
        for (int y = have; y < h; y++) t[y] = none;
        K(inv1)(t, lh, kind_v(type), ctop);
        for (int y = 0; y < h; y++) {
            uint16_t* o = d + y * stride + x;
            if (lanes == 8) {
#if WIDE
                const __m256i v = _mm256_srai_epi32(_mm256_add_epi32((__m256i)t[y], _mm256_set1_epi32(8)), 4);
                __m128i z = _mm_packs_epi32(_mm256_castsi256_si128(v), _mm256_extracti128_si256(v, 1));
#else
                const __m128i e = _mm_set1_epi32(8), *p = (const __m128i*)&t[y];
                __m128i z = _mm_packs_epi32(_mm_srai_epi32(_mm_add_epi32(_mm_loadu_si128(p), e), 4), _mm_srai_epi32(_mm_add_epi32(_mm_loadu_si128(p + 1), e), 4));
#endif
                z = _mm_adds_epi16(z, _mm_loadu_si128((const __m128i*)o));
                z = _mm_min_epi16(_mm_max_epi16(z, _mm_setzero_si128()), _mm_set1_epi16((short)most));
                _mm_storeu_si128((__m128i*)o, z);
            } else {
                const int32_t* p = (const int32_t*)&t[y];
                for (int i = 0; i < lanes; i++) { const int v = o[i] + ((p[i] + 8) >> 4); o[i] = (uint16_t)(v < 0 ? 0 : v > most ? most : v); }
            }
        }
    }
}

static inline int K(sum32)(__m128i v) {
    v = _mm_add_epi32(v, _mm_shuffle_epi32(v, 0x4e));
    return _mm_cvtsi128_si32(_mm_add_epi32(v, _mm_shuffle_epi32(v, 0xb1)));
}
static inline __m128i K(abs16)(__m128i v) { return _mm_max_epi16(v, _mm_sub_epi16(_mm_setzero_si128(), v)); }

#define WALSH(a, b) do { const __m128i q_ = a; a = _mm_add_epi16(q_, b); b = _mm_sub_epi16(q_, b); } while (0)

static float K(hard)(const int16_t* r, int lw, int lh) {
    const int w = 1 << lw, h = 1 << lh;
    int64_t sum = 0;
    if (lw == 2 || lh == 2) {                      /* by 4x4s */
        for (int y = 0; y < h; y += 4) for (int x = 0; x < w; x += 4) {
            int m[16], s = 0;
            for (int j = 0; j < 4; j++) {
                const int16_t* q = r + (y + j) * 64 + x;
                const int a = q[0] + q[2], b = q[1] + q[3], c = q[0] - q[2], d = q[1] - q[3];
                m[j * 4] = a + b; m[j * 4 + 1] = a - b; m[j * 4 + 2] = c + d; m[j * 4 + 3] = c - d;
            }
            for (int i = 0; i < 4; i++) {
                const int a = m[i] + m[8 + i], b = m[4 + i] + m[12 + i], c = m[i] - m[8 + i], d = m[4 + i] - m[12 + i];
                s += abs(a + b) + abs(a - b) + abs(c + d) + abs(c - d);
            }
            sum += s >> 1;
        }
        return (float)sum;
    }
    for (int y = 0; y < h; y += 8) for (int x = 0; x < w; x += 8) {       /* 8x8s: up to 1023 * 64 / 2 fits in 16 bits halved once */
        __m128i v[8], t[8];
        for (int j = 0; j < 8; j++) v[j] = _mm_loadu_si128((const __m128i*)(r + (y + j) * 64 + x));
        for (int pass = 0; pass < 2; pass++) {
            WALSH(v[0], v[4]); WALSH(v[1], v[5]); WALSH(v[2], v[6]); WALSH(v[3], v[7]);
            WALSH(v[0], v[2]); WALSH(v[1], v[3]); WALSH(v[4], v[6]); WALSH(v[5], v[7]);
            if (pass) break;                       /* the last step at the end: |a + b| + |a - b| = 2 max(|a|, |b|) */
            WALSH(v[0], v[1]); WALSH(v[2], v[3]); WALSH(v[4], v[5]); WALSH(v[6], v[7]);
            for (int j = 0; j < 4; j++) { t[j * 2] = _mm_unpacklo_epi16(v[j], v[j + 4]); t[j * 2 + 1] = _mm_unpackhi_epi16(v[j], v[j + 4]); }
            for (int j = 0; j < 4; j++) { v[j * 2] = _mm_unpacklo_epi16(t[j], t[j + 4]); v[j * 2 + 1] = _mm_unpackhi_epi16(t[j], t[j + 4]); }
            for (int j = 0; j < 4; j++) { t[j * 2] = _mm_unpacklo_epi16(v[j], v[j + 4]); t[j * 2 + 1] = _mm_unpackhi_epi16(v[j], v[j + 4]); }
            for (int j = 0; j < 8; j++) v[j] = t[j];
        }
        const __m128i one = _mm_set1_epi16(1);
        __m128i s = _mm_setzero_si128();
        for (int j = 0; j < 8; j += 2) s = _mm_add_epi32(s, _mm_madd_epi16(_mm_max_epi16(K(abs16)(v[j]), K(abs16)(v[j + 1])), one));
        sum += (K(sum32)(s) + 1) >> 1;
    }
    return (float)sum;
}

static void K(minus)(const uint16_t* s, int st, const uint16_t* p, int pt, int w, int h, int16_t* r) {
    for (int y = 0; y < h; y++, s += st, p += pt, r += 64) {
        if (w < 8) { for (int x = 0; x < w; x++) r[x] = (int16_t)(s[x] - p[x]); continue; }
        for (int x = 0; x < w; x += 8) _mm_storeu_si128((__m128i*)(r + x), _mm_sub_epi16(_mm_loadu_si128((const __m128i*)(s + x)), _mm_loadu_si128((const __m128i*)(p + x))));
    }
}

static int K(sad)(const uint16_t* a, int sa, const uint16_t* b, int sb, int w, int h) {
    __m128i s = _mm_setzero_si128();
    const __m128i one = _mm_set1_epi16(1);
#if WIDE
    if (w >= 16) {
        __m256i t = _mm256_setzero_si256();
        const __m256i o = _mm256_set1_epi16(1);
        for (int y = 0; y < h; y++, a += sa, b += sb) for (int x = 0; x < w; x += 16)
            t = _mm256_add_epi32(t, _mm256_madd_epi16(_mm256_abs_epi16(_mm256_sub_epi16(_mm256_loadu_si256((const __m256i*)(a + x)), _mm256_loadu_si256((const __m256i*)(b + x)))), o));
        return K(sum32)(_mm_add_epi32(_mm256_castsi256_si128(t), _mm256_extracti128_si256(t, 1)));
    }
#endif
    for (int y = 0; y < h; y++, a += sa, b += sb) for (int x = 0; x < w; x += 8)
        s = _mm_add_epi32(s, _mm_madd_epi16(K(abs16)(_mm_sub_epi16(_mm_loadu_si128((const __m128i*)(a + x)), _mm_loadu_si128((const __m128i*)(b + x)))), one));
    return K(sum32)(s);
}

static void K(spread)(const int16_t* r, int w, int h, int* most, int64_t* sums) {
    const __m128i one = _mm_set1_epi16(1);
    int     m = 0;
    int64_t t = 0;
    for (int y = 0; y < h; y += 8) for (int x = 0; x < w; x += 8) {
        __m128i q = _mm_setzero_si128(), s = q;
        for (int j = 0; j < 8; j++) {
            const __m128i v = _mm_loadu_si128((const __m128i*)(r + (y + j) * 64 + x));
            q = _mm_add_epi32(q, _mm_madd_epi16(v, v));
            s = _mm_add_epi32(s, _mm_madd_epi16(v, one));
        }
        const int e = K(sum32)(q), a = K(sum32)(s);
        if (e > m) m = e;
        t += (int64_t)a * a;
    }
    *most = m;
    *sums = t;
}

static int K(quant)(const float* c, int n, int qdc, int qac, int shift, float round, int32_t top, int32_t* lev, int32_t* d) {
    const float ia = 1.0f / (float)qac;
    int some = 0;
    for (int i = 0; i < n; i += 8) {
        F8 v;
        memcpy(&v, c + i, 32);
        const I8 neg = v < 0.0f;
        const F8 a = (F8)((I8)v & 0x7fffffff) * ia + round;
        const I8 l = __builtin_convertvector(a, I8);
        I8 m = (l * qac) >> shift;
        K(hold)(&m, top);
        const I8 ls = (l ^ neg) - neg, ms = (m ^ neg) - neg;
        memcpy(lev + i, &ls, 32);
        memcpy(d + i, &ms, 32);
        const I8 z = l != 0;
#if WIDE
        some += __builtin_popcount((unsigned)_mm256_movemask_ps((__m256)z));
#else
        for (int k = 0; k < 8; k++) some -= ((const int32_t*)&z)[k];
#endif
    }
    const float a = c[0] < 0 ? -c[0] : c[0];       /* the first has its own step */
    const int   l = (int)(a / (float)qdc + round), was = lev[0] != 0;
    int64_t m = ((int64_t)l * qdc) >> shift;
    if (m > top - 1) m = top - 1;
    lev[0] = c[0] < 0 ? -l : l;
    d[0] = c[0] < 0 ? -(int32_t)m : (int32_t)m;
    return some - was + (l != 0);
}

static void K(move)(const uint16_t* s, int st, int fx, int fy, int w, int h, int bits, uint16_t* d, int dt) {
    if (!fx && !fy) { for (int y = 0; y < h; y++) memcpy(d + y * dt, s + y * st, (size_t)w * 2u); return; }
    int16_t tmp[(64 + 7) * 64] __attribute__((aligned(32)));
    const int8_t *kx = kTaps[w <= 4][fx], *ky = kTaps[h <= 4][fy];
    const int rows = fy ? h + 7 : h, top = (1 << bits) - 1;
    const uint16_t* p = fy ? s - 3 * st : s;
    const __m128i r3 = _mm_set1_epi32(4), most = _mm_set1_epi16((short)top), none = _mm_setzero_si128();
#define PAIR(k, i) _mm_set1_epi32((int)((uint32_t)(uint16_t)(k)[i] | (uint32_t)(uint16_t)(k)[(i) + 1] << 16))
#if WIDE
    if (w >= 16) {                                 /* the same 16 at a time; the first and the last of the 8 are always 0 */
#define PAIR2(k, i) _mm256_broadcastd_epi32(_mm_cvtsi32_si128((int)((uint32_t)(uint16_t)(k)[i] | (uint32_t)(uint16_t)(k)[(i) + 1] << 16)))
#define SIX(a, sh, rd) _mm256_packs_epi32( \
            _mm256_srai_epi32(_mm256_add_epi32(_mm256_add_epi32(_mm256_madd_epi16(_mm256_unpacklo_epi16(a[0], a[1]), c0), _mm256_madd_epi16(_mm256_unpacklo_epi16(a[2], a[3]), c1)), \
                                               _mm256_add_epi32(_mm256_madd_epi16(_mm256_unpacklo_epi16(a[4], a[5]), c2), rd)), sh), \
            _mm256_srai_epi32(_mm256_add_epi32(_mm256_add_epi32(_mm256_madd_epi16(_mm256_unpackhi_epi16(a[0], a[1]), c0), _mm256_madd_epi16(_mm256_unpackhi_epi16(a[2], a[3]), c1)), \
                                               _mm256_add_epi32(_mm256_madd_epi16(_mm256_unpackhi_epi16(a[4], a[5]), c2), rd)), sh))
        const __m256i top2 = _mm256_set1_epi16((short)top), no = _mm256_setzero_si256();
        if (fx) {
            const __m256i c0 = PAIR2(kx, 1), c1 = PAIR2(kx, 3), c2 = PAIR2(kx, 5), rd = _mm256_set1_epi32(4);
            for (int y = 0; y < rows; y++, p += st) for (int x = 0; x < w; x += 16) {
                __m256i a[6];
                for (int i = 0; i < 6; i++) a[i] = _mm256_loadu_si256((const __m256i*)(p + x + i - 2));
                _mm256_storeu_si256((__m256i*)(tmp + y * 64 + x), SIX(a, 3, rd));
            }
        } else for (int y = 0; y < rows; y++, p += st) for (int x = 0; x < w; x += 16)
            _mm256_storeu_si256((__m256i*)(tmp + y * 64 + x), _mm256_slli_epi16(_mm256_loadu_si256((const __m256i*)(p + x)), 4));
        if (fy) {
            const __m256i c0 = PAIR2(ky, 1), c1 = PAIR2(ky, 3), c2 = PAIR2(ky, 5), rd = _mm256_set1_epi32(1 << 10);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x += 16) {
                __m256i a[6];
                for (int i = 0; i < 6; i++) a[i] = _mm256_loadu_si256((const __m256i*)(tmp + (y + i + 1) * 64 + x));
                _mm256_storeu_si256((__m256i*)(d + y * dt + x), _mm256_min_epi16(_mm256_max_epi16(SIX(a, 11, rd), no), top2));
            }
        } else {
            const __m256i rd = _mm256_set1_epi16(8);
            for (int y = 0; y < h; y++) for (int x = 0; x < w; x += 16)
                _mm256_storeu_si256((__m256i*)(d + y * dt + x), _mm256_min_epi16(_mm256_max_epi16(_mm256_srai_epi16(_mm256_add_epi16(_mm256_loadu_si256((const __m256i*)(tmp + y * 64 + x)), rd), 4), no), top2));
        }
#undef SIX
#undef PAIR2
        return;
    }
#endif
    if (fx) {
        const __m128i c0 = PAIR(kx, 0), c1 = PAIR(kx, 2), c2 = PAIR(kx, 4), c3 = PAIR(kx, 6);
        for (int y = 0; y < rows; y++, p += st) {
            for (int x = 0; x < w; x += 8) {
                __m128i a[8], lo, hi;
                for (int i = 0; i < 8; i++) a[i] = _mm_loadu_si128((const __m128i*)(p + x + i - 3));
                lo = _mm_add_epi32(_mm_add_epi32(_mm_madd_epi16(_mm_unpacklo_epi16(a[0], a[1]), c0), _mm_madd_epi16(_mm_unpacklo_epi16(a[2], a[3]), c1)),
                                   _mm_add_epi32(_mm_madd_epi16(_mm_unpacklo_epi16(a[4], a[5]), c2), _mm_madd_epi16(_mm_unpacklo_epi16(a[6], a[7]), c3)));
                hi = _mm_add_epi32(_mm_add_epi32(_mm_madd_epi16(_mm_unpackhi_epi16(a[0], a[1]), c0), _mm_madd_epi16(_mm_unpackhi_epi16(a[2], a[3]), c1)),
                                   _mm_add_epi32(_mm_madd_epi16(_mm_unpackhi_epi16(a[4], a[5]), c2), _mm_madd_epi16(_mm_unpackhi_epi16(a[6], a[7]), c3)));
                _mm_store_si128((__m128i*)(tmp + y * 64 + x), _mm_packs_epi32(_mm_srai_epi32(_mm_add_epi32(lo, r3), 3), _mm_srai_epi32(_mm_add_epi32(hi, r3), 3)));
            }
        }
    } else for (int y = 0; y < rows; y++, p += st) for (int x = 0; x < w; x += 8)
        _mm_store_si128((__m128i*)(tmp + y * 64 + x), _mm_slli_epi16(_mm_loadu_si128((const __m128i*)(p + x)), 4));
    if (fy) {
        const __m128i c0 = PAIR(ky, 0), c1 = PAIR(ky, 2), c2 = PAIR(ky, 4), c3 = PAIR(ky, 6), r = _mm_set1_epi32(1 << 10);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x += 8) {
            const __m128i* q = (const __m128i*)(tmp + y * 64 + x);
            __m128i a[8], lo, hi;
            for (int i = 0; i < 8; i++) a[i] = q[i * 8];
            lo = _mm_add_epi32(_mm_add_epi32(_mm_madd_epi16(_mm_unpacklo_epi16(a[0], a[1]), c0), _mm_madd_epi16(_mm_unpacklo_epi16(a[2], a[3]), c1)),
                               _mm_add_epi32(_mm_madd_epi16(_mm_unpacklo_epi16(a[4], a[5]), c2), _mm_madd_epi16(_mm_unpacklo_epi16(a[6], a[7]), c3)));
            hi = _mm_add_epi32(_mm_add_epi32(_mm_madd_epi16(_mm_unpackhi_epi16(a[0], a[1]), c0), _mm_madd_epi16(_mm_unpackhi_epi16(a[2], a[3]), c1)),
                               _mm_add_epi32(_mm_madd_epi16(_mm_unpackhi_epi16(a[4], a[5]), c2), _mm_madd_epi16(_mm_unpackhi_epi16(a[6], a[7]), c3)));
            const __m128i v = _mm_min_epi16(_mm_max_epi16(_mm_packs_epi32(_mm_srai_epi32(_mm_add_epi32(lo, r), 11), _mm_srai_epi32(_mm_add_epi32(hi, r), 11)), none), most);
            if (w < 8) _mm_storel_epi64((__m128i*)(d + y * dt), v); else _mm_storeu_si128((__m128i*)(d + y * dt + x), v);
        }
    } else {
        const __m128i r = _mm_set1_epi16(8);
        for (int y = 0; y < h; y++) for (int x = 0; x < w; x += 8) {
            const __m128i v = _mm_min_epi16(_mm_max_epi16(_mm_srai_epi16(_mm_add_epi16(_mm_load_si128((const __m128i*)(tmp + y * 64 + x)), r), 4), none), most);
            if (w < 8) _mm_storel_epi64((__m128i*)(d + y * dt), v); else _mm_storeu_si128((__m128i*)(d + y * dt + x), v);
        }
    }
#undef PAIR
}
#undef WALSH
