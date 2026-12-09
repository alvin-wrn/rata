#include "media/rata_hdr.h"

#include <emmintrin.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

static volatile float g_white = RATA_HDR_WHITE_STD, g_peak = RATA_HDR_PEAK_STD, g_gamma = 1.2f;

void rata_hdr_set(float white, float peak) {
    white = white >= 40.0f && white <= 1000.0f ? roundf(white) : RATA_HDR_WHITE_STD;
    peak  = peak >= 400.0f && peak <= 10000.0f ? roundf(peak) : RATA_HDR_PEAK_STD;
    if (peak < white * 1.5f) peak = white * 1.5f;
    g_white = white;
    g_peak  = peak;
    g_gamma = 1.2f * powf(1.111f, log2f(peak / 1000.0f));
}
float rata_hdr_white(void) { return g_white; }
float rata_hdr_peak(void) { return g_peak; }
float rata_hdr_hlg_gamma(void) { return g_gamma; }

float rata_half_to_float(uint16_t h) {
    uint32_t s = (uint32_t)(h & 0x8000u) << 16, e = (h >> 10) & 31u, m = h & 1023u;
    float f;
    if (e == 0) {
        f = (float)m * (1.0f / 16777216.0f);
        return s ? -f : f;
    }
    uint32_t v = s | (e == 31 ? 0x7F800000u : (e + 112u) << 23) | m << 13;
    memcpy(&f, &v, 4);
    return f;
}

uint16_t rata_float_to_half(float f) {
    uint32_t v;
    memcpy(&v, &f, 4);
    uint32_t s = (v >> 16) & 0x8000u;
    float a = fabsf(f);
    if (a != a) return (uint16_t)(s | 0x7E00u);
    if (a >= 65520.0f) return (uint16_t)(s | 0x7BFFu);                  /* largest finite one */
    if (a < 1.0f / 16384.0f) return (uint16_t)(s | (uint32_t)lrintf(a * 16777216.0f));
    v &= 0x7FFFFFFFu;
    uint32_t r = v - (112u << 23), m = r & 0x1FFFu;
    r >>= 13;
    if (m > 0x1000u || (m == 0x1000u && (r & 1u))) r++;
    return (uint16_t)(s | r);
}

float rata_srgb_to_linear(float v) {
    float a = fabsf(v);
    a = a <= 0.04045f ? a / 12.92f : powf((a + 0.055f) / 1.055f, 2.4f);
    return v < 0.0f ? -a : a;
}
float rata_linear_to_srgb(float v) {
    float a = fabsf(v);
    a = a <= 0.0031308f ? a * 12.92f : 1.055f * powf(a, 1.0f / 2.4f) - 0.055f;
    return v < 0.0f ? -a : a;
}
float rata_pq_from_nits(float n) {
    float p = powf(n > 0.0f ? n / 10000.0f : 0.0f, 0.1593017578125f);
    return powf((0.8359375f + 18.8515625f * p) / (1.0f + 18.6875f * p), 78.84375f);
}
float rata_pq_to_nits(float v) {
    float p = powf(v > 0.0f ? v : 0.0f, 1.0f / 78.84375f), n = p - 0.8359375f;
    return n <= 0.0f ? 0.0f : 10000.0f * powf(n / (18.8515625f - 18.6875f * p), 1.0f / 0.1593017578125f);
}

static void mat(const float m[9], const float in[3], float out[3]) {
    float r = in[0], g = in[1], b = in[2];
    for (int i = 0; i < 3; i++) out[i] = m[i * 3] * r + m[i * 3 + 1] * g + m[i * 3 + 2] * b;
}
void rata_709_to_2020(const float in[3], float out[3]) {
    static const float m[9] = { 0.627403896f, 0.329283038f, 0.043313066f, 0.069097289f, 0.919540395f, 0.011362316f, 0.016391439f, 0.088013308f, 0.895595253f };
    mat(m, in, out);
}
void rata_2020_to_709(const float in[3], float out[3]) {
    static const float m[9] = { 1.660491002f, -0.587641139f, -0.072849863f, -0.124550475f, 1.132899897f, -0.008349422f, -0.018150763f, -0.100578898f, 1.118729661f };
    mat(m, in, out);
}

#define LUM2020(c) (0.2627f * (c)[0] + 0.6780f * (c)[1] + 0.0593f * (c)[2])
#define HLG_A 0.17883277f
#define HLG_B 0.28466892f
#define HLG_C 0.55991073f

void rata_hlg_to_nits(const float v[3], float nits[3]) {
    float s[3];
    for (int i = 0; i < 3; i++) {
        float x = v[i] > 0.0f ? v[i] : 0.0f;
        s[i] = x <= 0.5f ? x * x / 3.0f : (expf((x - HLG_C) / HLG_A) + HLG_B) / 12.0f;
    }
    float y = LUM2020(s), k = y > 0.0f ? RATA_HDR_PEAK * powf(y, g_gamma - 1.0f) : 0.0f;
    for (int i = 0; i < 3; i++) nits[i] = s[i] * k;
}
void rata_hlg_from_nits(const float nits[3], float v[3]) {
    float s[3];
    for (int i = 0; i < 3; i++) s[i] = nits[i] > 0.0f ? nits[i] / RATA_HDR_PEAK : 0.0f;
    float y = LUM2020(s), k = y > 0.0f ? powf(y, (1.0f - g_gamma) / g_gamma) : 0.0f;
    for (int i = 0; i < 3; i++) {
        float x = s[i] * k;
        x = x <= 1.0f / 12.0f ? sqrtf(3.0f * x) : HLG_A * logf(12.0f * x - HLG_B) + HLG_C;
        v[i] = x > 1.0f ? 1.0f : x;
    }
}

void rata_tone_map(const float light[3], float srgb[3]) {
    const float k = 0.85f, p = (RATA_HDR_PEAK / RATA_HDR_WHITE - k) / (1.0f - k);
    float c[3] = { light[0], light[1], light[2] };
    float m = c[0] > c[1] ? c[0] : c[1];
    if (c[2] > m) m = c[2];
    if (m > k) {
        float t = (m - k) / (1.0f - k), y = k + (1.0f - k) * t * (1.0f + t / (p * p)) / (1.0f + t);
        y = (y < 1.0f ? y : 1.0f) / m;
        for (int i = 0; i < 3; i++) c[i] *= y;
    }
    rata_2020_to_709(c, c);
    float lo = c[0] < c[1] ? c[0] : c[1], y = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    if (c[2] < lo) lo = c[2];
    if (lo < 0.0f && y > 0.0f) for (int i = 0; i < 3; i++) c[i] = y + (c[i] - y) * y / (y - lo);
    for (int i = 0; i < 3; i++) srgb[i] = rata_linear_to_srgb(c[i] < 0.0f ? 0.0f : c[i] > 1.0f ? 1.0f : c[i]);
}

void rata_hdr_from_srgb(const float v[3], float out[3]) {
    float c[3];
    for (int i = 0; i < 3; i++) c[i] = rata_srgb_to_linear(v[i]);
    rata_709_to_2020(c, c);
    for (int i = 0; i < 3; i++) out[i] = rata_linear_to_srgb(c[i]);
}

/* ---- whole pictures ---- */

#define TAB_N 49        /* colours per side */
#define TAB_L 4096      /* levels: the colours lie closer where what comes out changes faster */

static void tab_color(RataHdrMap map, const float v[3], float o[3]) {
    float n[3];
    if (map == RATA_HDR_MAP_PQ || map == RATA_HDR_MAP_HLG) {
        if (map == RATA_HDR_MAP_HLG) rata_hlg_to_nits(v, n);
        else for (int i = 0; i < 3; i++) n[i] = rata_pq_to_nits(v[i]);
        for (int i = 0; i < 3; i++) n[i] /= RATA_HDR_WHITE;
        rata_tone_map(n, o);
    } else {
        for (int i = 0; i < 3; i++) n[i] = rata_srgb_to_linear(v[i]) * RATA_HDR_WHITE;
        rata_709_to_2020(n, n);
        if (map == RATA_HDR_MAP_TO_HLG) rata_hlg_from_nits(n, o);
        else for (int i = 0; i < 3; i++) o[i] = rata_pq_from_nits(n[i]);
    }
}

bool rata_hdr_tab(RataHdrTab* t, RataHdrMap map) {
    if (t->v && t->map == map && t->white == g_white && t->peak == g_peak) return true;
    if (!t->v) t->v = (float*)malloc(sizeof(float) * (TAB_L + 4u * TAB_N * TAB_N * TAB_N));
    if (!t->v) return false;
    t->map   = map;
    t->white = g_white;
    t->peak  = g_peak;
    float at[TAB_N], *o = t->v + TAB_L, top = 1.0f;
    for (int i = TAB_L - 1; i >= 0; i--) {
        const float x = (float)i / (TAB_L - 1), v[3] = { x, x, x };
        float g[3];
        tab_color(map, v, g);
        g[0] = 0.6f * g[1] + 0.4f * x;
        if (i == TAB_L - 1) top = g[0];
        t->v[i] = g[0] / top * (float)(TAB_N - 1) * 0.999999f;
    }
    for (int i = 0, k = 0; i < TAB_N; i++) {
        while (k < TAB_L - 2 && t->v[k + 1] < (float)i) k++;
        const float f = ((float)i - t->v[k]) / (t->v[k + 1] - t->v[k]);
        at[i] = i == TAB_N - 1 ? 1.0f : ((float)k + (f < 0.0f ? 0.0f : f)) / (TAB_L - 1);
    }
    for (int r = 0; r < TAB_N; r++) {
        for (int g = 0; g < TAB_N; g++) {
            for (int b = 0; b < TAB_N; b++, o += 4) {
                const float v[3] = { at[r], at[g], at[b] };
                tab_color(map, v, o);
                o[3] = 1.0f;
            }
        }
    }
    return true;
}

void rata_hdr_tab_free(RataHdrTab* t) {
    free(t->v);
    memset(t, 0, sizeof(*t));
}

/* c: R, G and B, 0 to 1. Between the four colours of a tetrahedron: greys lie on its edge, so they stay grey */
static inline __m128 look(const float* v, __m128 c) {
    enum { B = 4, G = 4 * TAB_N, R = 4 * TAB_N * TAB_N };
    __m128i i = _mm_cvtps_epi32(_mm_mul_ps(_mm_min_ps(_mm_max_ps(c, _mm_setzero_ps()), _mm_set1_ps(1.0f)), _mm_set1_ps((float)(TAB_L - 1))));
    float r = v[_mm_cvtsi128_si32(i)], g = v[_mm_cvtsi128_si32(_mm_shuffle_epi32(i, 1))], b = v[_mm_cvtsi128_si32(_mm_shuffle_epi32(i, 2))];
    const int ir = (int)r, ig = (int)g, ib = (int)b;
    const float* p = v + TAB_L + ir * R + ig * G + ib * B;
    r -= (float)ir;
    g -= (float)ig;
    b -= (float)ib;
    float hi, mid, lo;
    int   x, y;
    if (r >= g) {
        if (g >= b)      { hi = r; mid = g; lo = b; x = R; y = R + G; }
        else if (r >= b) { hi = r; mid = b; lo = g; x = R; y = R + B; }
        else             { hi = b; mid = r; lo = g; x = B; y = B + R; }
    } else {
        if (r >= b)      { hi = g; mid = r; lo = b; x = G; y = G + R; }
        else if (g >= b) { hi = g; mid = b; lo = r; x = G; y = G + B; }
        else             { hi = b; mid = g; lo = r; x = B; y = B + G; }
    }
    return _mm_add_ps(_mm_add_ps(_mm_mul_ps(_mm_loadu_ps(p), _mm_set1_ps(1.0f - hi)), _mm_mul_ps(_mm_loadu_ps(p + x), _mm_set1_ps(hi - mid))),
                      _mm_add_ps(_mm_mul_ps(_mm_loadu_ps(p + y), _mm_set1_ps(mid - lo)), _mm_mul_ps(_mm_loadu_ps(p + R + G + B), _mm_set1_ps(lo))));
}

static inline uint32_t to_bgra(__m128 c, uint32_t a) {      /* R, G, B, 1 */
    __m128i i = _mm_cvtps_epi32(_mm_mul_ps(_mm_shuffle_ps(c, c, _MM_SHUFFLE(3, 0, 1, 2)), _mm_set1_ps(255.0f)));
    i = _mm_packs_epi32(i, i);
    return ((uint32_t)_mm_cvtsi128_si32(_mm_packus_epi16(i, i)) & 0xFFFFFFu) | a << 24;
}

void rata_hdr_p010_bgra(const RataHdrTab* t, const uint16_t* p010, int w, int h, bool full, int small, uint8_t* bgra) {
    const int      cw = w / 2, ch = (h + 1) / 2;
    const uint16_t* uv = p010 + (size_t)w * (size_t)h;
    const float ky = 1.0f / (64.0f * (full ? 1023.0f : 876.0f)), kc = 1.0f / (64.0f * (full ? 1023.0f : 896.0f)), y0 = full ? 0.0f : 4096.0f;
    const __m128 ku = _mm_setr_ps(0.0f, -0.164553f, 1.8814f, 0.0f), kv = _mm_setr_ps(1.4746f, -0.571353f, 0.0f, 0.0f);
    const int ow = small ? cw / small : w, oh = small ? h / (2 * small) : h;
    uint32_t* d = (uint32_t*)(void*)bgra;
#define YUV(py, pu, pv) to_bgra(look(t->v, _mm_add_ps(_mm_set1_ps(((py) - y0) * ky), _mm_add_ps(_mm_mul_ps(_mm_set1_ps(((pu) - 32768.0f) * kc), ku), _mm_mul_ps(_mm_set1_ps(((pv) - 32768.0f) * kc), kv)))), 255u)
    for (int r = 0; r < oh; r++, d += ow) {
        if (small) {
            const uint16_t *a = p010 + (size_t)(2 * r * small) * (size_t)w, *b = a + w, *c = uv + (size_t)(r * small) * (size_t)w;
            const int s = 2 * small;
            for (int x = 0; x < ow; x++) d[x] = YUV(0.25f * (float)(a[s * x] + a[s * x + 1] + b[s * x] + b[s * x + 1]), (float)c[s * x], (float)c[s * x + 1]);
            continue;
        }
        int n = r >> 1, f = (r & 1) ? n + 1 : n - 1;       /* a chroma row lies between two rows of luma */
        f = f < 0 ? 0 : f > ch - 1 ? ch - 1 : f;
        const uint16_t *y = p010 + (size_t)r * (size_t)w, *a = uv + (size_t)n * (size_t)w, *b = uv + (size_t)f * (size_t)w;
        float u = 0.75f * (float)a[0] + 0.25f * (float)b[0], v = 0.75f * (float)a[1] + 0.25f * (float)b[1];
        for (int x = 0; x < cw; x++) {
            const int nx = x + 1 < cw ? x + 1 : x;
            const float u1 = 0.75f * (float)a[2 * nx] + 0.25f * (float)b[2 * nx], v1 = 0.75f * (float)a[2 * nx + 1] + 0.25f * (float)b[2 * nx + 1];
            d[2 * x]     = YUV((float)y[2 * x], u, v);
            d[2 * x + 1] = YUV((float)y[2 * x + 1], 0.5f * (u + u1), 0.5f * (v + v1));
            u = u1;
            v = v1;
        }
    }
#undef YUV
}

void rata_hdr_pq16_bgra(const RataHdrTab* t, const uint16_t* s, int w, int h, uint8_t* bgra) {
    uint32_t* d = (uint32_t*)(void*)bgra;
    const __m128 k = _mm_set1_ps(1.0f / 65535.0f);
    for (size_t i = 0, n = (size_t)w * (size_t)h; i < n; i++, s += 4)
        d[i] = to_bgra(look(t->v, _mm_mul_ps(_mm_setr_ps((float)s[0], (float)s[1], (float)s[2], 0.0f), k)), (s[3] * 255u + 32767u) / 65535u);
}

void rata_hdr_bgra_p010(const RataHdrTab* t, const uint8_t* bgra, int w, int h, uint16_t* out) {
    const float kr = t ? 0.2627f : 0.2126f, kb = t ? 0.0593f : 0.0722f, kg = 1.0f - kr - kb;
    uint16_t* uv = out + (size_t)w * (size_t)h;
    float* row = (float*)malloc(sizeof(float) * 4u * (size_t)w);      /* the signal of both rows of a pair, added up */
    if (!row) return;
    const __m128 k = _mm_set1_ps(1.0f / 255.0f);
    for (int y = 0; y < h; y++) {
        const uint8_t* s = bgra + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; x++, s += 4) {
            float c[4];
            __m128 v = _mm_mul_ps(_mm_setr_ps((float)s[2], (float)s[1], (float)s[0], 0.0f), k);
            if (t) v = look(t->v, v);
            _mm_storeu_ps(c, v);
            *out++ = (uint16_t)((int)(64.5f + 876.0f * (kr * c[0] + kg * c[1] + kb * c[2])) << 6);
            _mm_storeu_ps(row + 4 * x, (y & 1) ? _mm_add_ps(_mm_loadu_ps(row + 4 * x), v) : v);
        }
        if (!(y & 1)) continue;
        for (int x = 0; x < w; x += 2) {
            const float *b = row + 4 * x, *a = x ? b - 4 : b, *c = b + 4;
            float p[3];
            for (int i = 0; i < 3; i++) p[i] = 0.125f * (a[i] + 2.0f * b[i] + c[i]);
            const float l = kr * p[0] + kg * p[1] + kb * p[2];
            int u = (int)(512.5f + 896.0f * (p[2] - l) / (2.0f * (1.0f - kb))), v = (int)(512.5f + 896.0f * (p[0] - l) / (2.0f * (1.0f - kr)));
            *uv++ = (uint16_t)((u > 1023 ? 1023 : u) << 6);
            *uv++ = (uint16_t)((v > 1023 ? 1023 : v) << 6);
        }
    }
    free(row);
}

void rata_hdr_bgra_f16(const uint8_t* bgra, int w, int h, bool hdr, uint16_t* out) {
    uint16_t half[256];
    float    lin[256];
    for (int i = 0; i < 256; i++) { half[i] = rata_float_to_half((float)i / 255.0f); lin[i] = rata_srgb_to_linear((float)i / 255.0f); }
    for (size_t i = 0, n = (size_t)w * (size_t)h; i < n; i++, bgra += 4, out += 4) {
        if (hdr) {
            float c[3] = { lin[bgra[2]], lin[bgra[1]], lin[bgra[0]] };
            rata_709_to_2020(c, c);
            for (int k = 0; k < 3; k++) out[k] = rata_float_to_half(rata_linear_to_srgb(c[k]));
        } else {
            out[0] = half[bgra[2]]; out[1] = half[bgra[1]]; out[2] = half[bgra[0]];
        }
        out[3] = 0x3C00u;
    }
}

void rata_hdr_light(const uint16_t* p010, int w, int h, float* highest, float* average) {
    float nits[1024];
    for (int i = 0; i < 1024; i++) nits[i] = rata_pq_to_nits((float)i / 1023.0f);
    const uint16_t* uv = p010 + (size_t)w * (size_t)h;
    const float ky = 1023.0f / 876.0f, kc = 1023.0f / 896.0f;
    int    top = 0;
    double sum = 0.0;
    size_t n = 0;
    for (int y = 0; y + 1 < h; y += 4) {
        const uint16_t *a = p010 + (size_t)y * (size_t)w, *b = a + w, *c = uv + (size_t)(y / 2) * (size_t)w;
        float row = 0.0f;
        for (int x = 0; x + 1 < w; x += 4, n += 4) {
            const float cb = ((float)(c[x] >> 6) - 512.0f) * kc, cr = ((float)(c[x + 1] >> 6) - 512.0f) * kc;
            const float r = 1.4746f * cr, g = -0.16455f * cb - 0.57135f * cr, d = 1.8814f * cb;
            const float up = (r > g ? (r > d ? r : d) : (g > d ? g : d)) + 0.5f;
            const uint16_t l[4] = { a[x], a[x + 1], b[x], b[x + 1] };
            for (int i = 0; i < 4; i++) {
                const float v = ((float)(l[i] >> 6) - 64.0f) * ky + up;
                const int   k = v < 0.0f ? 0 : v > 1023.0f ? 1023 : (int)v;
                if (k > top) top = k;
                row += nits[k];
            }
        }
        sum += row;
    }
    *highest = nits[top];
    *average = n ? (float)(sum / (double)n) : 0.0f;
}
