#include "video/rata_vfx.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"
#include "audio/rata_eq.h"

#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ---------------------------------------------------------------------------------------------
   Helpers
   --------------------------------------------------------------------------------------------- */

static inline float clamp01(float x) { return x < 0.0f ? 0.0f : (x > 1.0f ? 1.0f : x); }
static inline float clampf(float x, float a, float b) { return x < a ? a : (x > b ? b : x); }
static inline float smooth(float e0, float e1, float x) {
    if (e1 - e0 < 1e-6f) return x < e0 ? 0.0f : 1.0f;
    float t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}
static inline uint8_t u8f(float x) {
    int i = (int)(x * 255.0f + 0.5f);
    return (uint8_t)(i < 0 ? 0 : (i > 255 ? 255 : i));
}
static float srgb2lin(float x) { return x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f); }
static float lin2srgb(float x) {
    if (x <= 0.0f) return 0.0f;
    return x <= 0.0031308f ? 12.92f * x : 1.055f * powf(x, 1.0f / 2.4f) - 0.055f;
}
static inline float luma709(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }
/* HSV hue 0..1 (red 0, green 1/3, blue 2/3), saturation and value */
static inline float hsv_hue(float r, float g, float b, float* s, float* v) {
    float mx = fmaxf(r, fmaxf(g, b)), mn = fminf(r, fminf(g, b)), d = mx - mn;
    if (s) *s = (mx > 1e-6f) ? d / mx : 0.0f;
    if (v) *v = mx;
    if (d < 1e-6f) return 0.0f;
    float h;
    if (mx == r)      h = (g - b) / d + (g < b ? 6.0f : 0.0f);
    else if (mx == g) h = (b - r) / d + 2.0f;
    else              h = (r - g) / d + 4.0f;
    return h * (1.0f / 6.0f);
}
static inline uint32_t hash3(uint32_t x, uint32_t y, uint32_t z) {
    uint32_t h = x * 0x8da6b343u ^ y * 0xd8163841u ^ z * 0xcb1ab31fu;
    h ^= h >> 13; h *= 0x85ebca6bu; h ^= h >> 16;
    return h;
}
/* Triangular noise -1..1 */
static inline float tri_noise(uint32_t h) {
    return (float)(h & 0xFFFFu) * (1.0f / 65535.0f) + (float)(h >> 16) * (1.0f / 65535.0f) - 1.0f;
}

uint32_t rata_vfx_frame_now(void) {
    return (uint32_t)(GetTickCount64() / 40ull);
}

/* Scratch planes per thread (preview and every encoder run on their own threads) */
static __thread uint8_t* t_buf[4];
static __thread size_t   t_cap[4];

static uint8_t* scratch(int i, size_t n) {
    if (t_cap[i] < n) {
        free(t_buf[i]);
        t_buf[i] = (uint8_t*)malloc(n);
        t_cap[i] = t_buf[i] ? n : 0;
    }
    return t_buf[i];
}

void rata_vfx_thread_cleanup(void) {
    for (int i = 0; i < 4; ++i) { free(t_buf[i]); t_buf[i] = NULL; t_cap[i] = 0; }
}

/* ---------------------------------------------------------------------------------------------
   Preparation
   --------------------------------------------------------------------------------------------- */

bool rata_vfx_is_table(int vproc_type) {
    return rata_fx_def_video(vproc_type) != NULL && !rata_vproc_is_analyzer(vproc_type);
}

bool rata_vfx_chain_has_table(const RataVideoFx* fx, int n) {
    for (int i = 0; i < n; ++i) if (rata_vfx_is_table((int)fx[i].type)) return true;
    return false;
}

static float curve_at(const RataEqCurve* c, float x) {
    float span = c->x_max - c->x_min;
    float xn = (span > 1e-6f) ? (x - c->x_min) / span : 0.0f;
    return rata_eq_eval(c, clamp01(xn));
}

/* Per-channel tone stage of Color for channel ch (0 R, 1 G, 2 B), input i / 255 */
static void color_stage_a(const float* v, const RataFxSettings* s, int ch, uint8_t out[256]) {
    float t = v[RATA_VCC_TEMP] * 0.01f, m = v[RATA_VCC_TINT] * 0.01f;
    float wb[3] = { 1.0f + 0.25f * t, 1.0f - 0.25f * m, 1.0f - 0.25f * t };
    float wn = luma709(wb[0], wb[1], wb[2]);
    float k_lin = powf(2.0f, v[RATA_VCC_EXPOSURE]) * (wb[ch] > 0.0f ? wb[ch] : 0.0f) / (wn > 1e-3f ? wn : 1e-3f);
    float bi = v[RATA_VCC_BLACK_IN], wi = v[RATA_VCC_WHITE_IN];
    if (wi < bi + 0.01f) wi = bi + 0.01f;
    float piv = v[RATA_VCC_PIVOT], k_con = 1.0f + v[RATA_VCC_CONTRAST] * 0.01f;
    float sh = v[RATA_VCC_SHADOWS] * 0.01f, hl = v[RATA_VCC_HIGHLIGHTS] * 0.01f;
    float lift = 0.25f * (v[RATA_VCC_LIFT] + v[RATA_VCC_LIFT_R + ch]);
    float gain = powf(2.0f, v[RATA_VCC_GAIN] + v[RATA_VCC_GAIN_R + ch]);
    float gexp = powf(2.0f, -(v[RATA_VCC_GAMMA] + v[RATA_VCC_GAMMA_R + ch]));
    float off  = 0.25f * (v[RATA_VCC_OFFSET] + v[RATA_VCC_OFFSET_R + ch]);
    float bo = v[RATA_VCC_BLACK_OUT], wo = v[RATA_VCC_WHITE_OUT];
    const RataEqCurve* c_all = &s->curve[RATA_VCC_C_RGB];
    const RataEqCurve* c_ch  = &s->curve[RATA_VCC_C_R + ch];
    bool use_all = !rata_fx_curve_is_default(c_all, RATA_FXC_TONE);
    bool use_ch  = !rata_fx_curve_is_default(c_ch, RATA_FXC_TONE);
    for (int i = 0; i < 256; ++i) {
        float x = (float)i / 255.0f;
        x = lin2srgb(srgb2lin(x) * k_lin);
        x = (x - bi) / (wi - bi);
        x = piv + (x - piv) * k_con;
        float xc = clamp01(x);
        x += sh * 1.4f * xc * (1.0f - xc) * (1.0f - xc);
        x += hl * 1.4f * xc * xc * (1.0f - xc);
        x = gain * (x + lift * (1.0f - x));
        x = powf(x > 0.0f ? x : 0.0f, gexp) + off;
        x = bo + x * (wo - bo);
        x = clamp01(x);
        if (use_all) x = clamp01(curve_at(c_all, x));
        if (use_ch)  x = clamp01(curve_at(c_ch, x));
        out[i] = u8f(x);
    }
}

static void pct_row(const RataEqCurve* c, bool hue, uint8_t out[256]) {
    for (int i = 0; i < 256; ++i) {
        float x = (float)i / 255.0f * (hue ? 360.0f : 1.0f);
        float y = clampf(curve_at(c, x) * 0.01f, -2.0f, 2.0f);   /* fraction, -2 .. 2 */
        int q = (int)floorf((y * 0.25f + 0.5f) * 255.0f + 0.5f);
        out[i] = (uint8_t)(q < 0 ? 0 : (q > 255 ? 255 : q));
    }
}

static bool params_neutral(const RataFxDef* def, const float* v, int skip) {
    for (int i = 0; i < def->n_params; ++i) {
        if (i == skip) continue;
        if (fabsf(v[i] - def->params[i].def) > 1e-4f) return false;
    }
    return true;
}

bool rata_vfx_prepare(RataVideoFx* fx, const RataNode* nd) {
    const RataFxDef* def = rata_fx_def_video(nd->proc_type);
    if (!def || !nd->fx.on) return false;
    const RataFxSettings* s = &nd->fx;
    for (int i = 0; i < def->n_params && i < RATA_FX_MAX_PARAMS; ++i) fx->v[i] = s->val[i];
    const float* v = fx->v;
    int mix_idx = -1;
    for (int i = 0; i < def->n_params; ++i) if (strcmp(def->params[i].key, "mix") == 0) mix_idx = i;
    if (mix_idx >= 0 && v[mix_idx] <= 0.001f) return false;

    switch (nd->proc_type) {
    case RATA_VPROC_COLOR: {
        bool curves_neutral = true;
        for (int c = 0; c < def->n_curves; ++c) {
            if (!rata_fx_curve_is_default(&s->curve[c], def->curves[c].kind)) curves_neutral = false;
        }
        if (curves_neutral && params_neutral(def, v, mix_idx)) return false;
        for (int ch = 0; ch < 3; ++ch) color_stage_a(v, s, ch, fx->tab[RATA_VFX_TAB_R + ch]);
        pct_row(&s->curve[RATA_VCC_C_HUE_SAT], true, fx->tab[RATA_VFX_TAB_HUE_SAT]);
        pct_row(&s->curve[RATA_VCC_C_HUE_HUE], true, fx->tab[RATA_VFX_TAB_HUE_HUE]);
        pct_row(&s->curve[RATA_VCC_C_LUMA_SAT], false, fx->tab[RATA_VFX_TAB_LUMA_SAT]);
        return true;
    }
    case RATA_VPROC_DETAIL:
        return v[RATA_VDT_DENOISE] > 0.01f || v[RATA_VDT_BLUR] > 0.01f ||
               fabsf(v[RATA_VDT_CLARITY]) > 0.01f || v[RATA_VDT_SHARPEN] > 0.01f;
    case RATA_VPROC_KEYER:
        return true;
    case RATA_VPROC_STYLIZE:
        return fabsf(v[RATA_VST_VIGNETTE]) > 0.01f || v[RATA_VST_GLOW] > 0.01f || fabsf(v[RATA_VST_CA]) > 0.01f ||
               v[RATA_VST_GRAIN] > 0.01f || v[RATA_VST_POSTERIZE] < 255.5f || v[RATA_VST_PIXELATE] > 1.5f ||
               v[RATA_VST_SCANLINES] > 0.01f;
    case RATA_VPROC_TRANSFORM:
        return !params_neutral(def, v, -1);
    default:
        return false;
    }
}

/* ---------------------------------------------------------------------------------------------
   Separable building blocks (BGRA, in place through scratch planes)
   --------------------------------------------------------------------------------------------- */

/* Box radii of a 3-pass box blur that approximates a Gaussian of sigma */
static void gauss_boxes(float sigma, int r[3]) {
    if (sigma < 0.3f) { r[0] = r[1] = r[2] = 0; return; }
    float wi = sqrtf(12.0f * sigma * sigma / 3.0f + 1.0f);
    int wl = (int)floorf(wi);
    if ((wl & 1) == 0) wl--;
    if (wl < 1) wl = 1;
    int wu = wl + 2;
    float mf = (12.0f * sigma * sigma - 3.0f * (float)(wl * wl) - 12.0f * (float)wl - 9.0f) / (-4.0f * (float)wl - 4.0f);
    int m = (int)roundf(mf);
    for (int i = 0; i < 3; ++i) r[i] = ((i < m ? wl : wu) - 1) / 2;
}

/* One box pass along a line of n pixels (step in bytes between pixels); mask: bit c = channel c */
static void box_line(const uint8_t* in, uint8_t* out, int n, int step, int r, unsigned mask) {
    if (r <= 0) { for (int i = 0; i < n; ++i) memcpy(out + (size_t)i * step, in + (size_t)i * step, 4); return; }
    int win = 2 * r + 1;
    for (int c = 0; c < 4; ++c) {
        if (!(mask & (1u << c))) {
            for (int i = 0; i < n; ++i) out[(size_t)i * step + c] = in[(size_t)i * step + c];
            continue;
        }
        int acc = 0;
        for (int k = -r; k <= r; ++k) {
            int j = k < 0 ? 0 : (k >= n ? n - 1 : k);
            acc += in[(size_t)j * step + c];
        }
        for (int i = 0; i < n; ++i) {
            out[(size_t)i * step + c] = (uint8_t)((acc + win / 2) / win);
            int a = i + r + 1, b = i - r;
            a = a >= n ? n - 1 : a;
            b = b < 0 ? 0 : b;
            acc += in[(size_t)a * step + c] - in[(size_t)b * step + c];
        }
    }
}

/* Exact Gaussian along a line (small sigma, where three boxes are too coarse) */
static void gauss_line(const uint8_t* in, uint8_t* out, int n, int step, const float* k, int r, unsigned mask) {
    for (int i = 0; i < n; ++i) {
        for (int c = 0; c < 4; ++c) {
            if (!(mask & (1u << c))) { out[(size_t)i * step + c] = in[(size_t)i * step + c]; continue; }
            float acc = 0.0f;
            for (int o = -r; o <= r; ++o) {
                int j = i + o;
                j = j < 0 ? 0 : (j >= n ? n - 1 : j);
                acc += k[o + r] * (float)in[(size_t)j * step + c];
            }
            out[(size_t)i * step + c] = (uint8_t)(acc + 0.5f);
        }
    }
}

static int gauss_kernel(float sigma, float* k) {
    int r = (int)ceilf(3.0f * sigma);
    if (r > 8) r = 8;
    float s = 0.0f;
    for (int o = -r; o <= r; ++o) { k[o + r] = expf(-(float)(o * o) / (2.0f * sigma * sigma)); s += k[o + r]; }
    for (int o = -r; o <= r; ++o) k[o + r] /= s;
    return r;
}

/* Gaussian blur with separate horizontal / vertical sigma, src -> dst (may be equal):
   exact kernel below sigma 2.5, three box passes above */
static void blur2d(const uint8_t* src, uint8_t* dst, int w, int h, int stride, float sx, float sy, unsigned mask) {
    size_t rowb = (size_t)stride * 4u;
    uint8_t* t = scratch(3, (size_t)stride * h * 4u);
    uint8_t* line = scratch(2, (size_t)(w > h ? w : h) * 4u);
    if (!t || !line) return;
    if (src != dst) for (int y = 0; y < h; ++y) memcpy(dst + y * rowb, src + y * rowb, (size_t)w * 4u);
    int rx[3], ry[3];
    gauss_boxes(sx, rx);
    gauss_boxes(sy, ry);
    float kern[17];
    if (sx >= 0.3f && sx < 2.5f) {
        int r = gauss_kernel(sx, kern);
        for (int y = 0; y < h; ++y) {
            memcpy(line, dst + y * rowb, (size_t)w * 4u);
            gauss_line(line, dst + y * rowb, w, 4, kern, r, mask);
        }
        rx[0] = rx[1] = rx[2] = 0;
    }
    if (sy >= 0.3f && sy < 2.5f) {
        int r = gauss_kernel(sy, kern);
        for (int y = 0; y < h; ++y) memcpy(t + y * rowb, dst + y * rowb, (size_t)w * 4u);
        for (int x = 0; x < w; ++x) gauss_line(t + (size_t)x * 4u, dst + (size_t)x * 4u, h, (int)rowb, kern, r, mask);
        ry[0] = ry[1] = ry[2] = 0;
    }
    for (int p = 0; p < 3; ++p) {
        if (rx[p] > 0) {
            for (int y = 0; y < h; ++y) {
                memcpy(line, dst + y * rowb, (size_t)w * 4u);
                box_line(line, dst + y * rowb, w, 4, rx[p], mask);
            }
        }
        if (ry[p] > 0) {
            for (int y = 0; y < h; ++y) memcpy(t + y * rowb, dst + y * rowb, (size_t)w * 4u);
            for (int x = 0; x < w; ++x) box_line(t + (size_t)x * 4u, dst + (size_t)x * 4u, h, (int)rowb, ry[p], mask);
        }
    }
}

/* Running min / max of the alpha channel over 2r+1 pixels (van Herk / Gil-Werman) */
static void minmax_line(const uint8_t* in, uint8_t* out, int n, int step, int r, bool is_max, uint8_t* g, uint8_t* hb) {
    int k = 2 * r + 1, len = n + 2 * r;
    for (int i = 0; i < len; ++i) {
        int j = i - r;
        j = j < 0 ? 0 : (j >= n ? n - 1 : j);
        g[i] = in[(size_t)j * step + 3];
    }
    memcpy(hb, g, (size_t)len);
    for (int i = 1; i < len; ++i) {
        if (i % k) g[i] = is_max ? (g[i] > g[i - 1] ? g[i] : g[i - 1]) : (g[i] < g[i - 1] ? g[i] : g[i - 1]);
    }
    for (int i = len - 2; i >= 0; --i) {
        if ((i + 1) % k) hb[i] = is_max ? (hb[i] > hb[i + 1] ? hb[i] : hb[i + 1]) : (hb[i] < hb[i + 1] ? hb[i] : hb[i + 1]);
    }
    for (int i = 0; i < n; ++i) {
        uint8_t a = g[i + 2 * r], b = hb[i];
        out[(size_t)i * step + 3] = is_max ? (a > b ? a : b) : (a < b ? a : b);
    }
}

static void minmax2d(uint8_t* px, int w, int h, int stride, int r, bool is_max) {
    if (r <= 0) return;
    size_t rowb = (size_t)stride * 4u;
    int n = w > h ? w : h;
    uint8_t* g  = scratch(0, (size_t)n + 2u * (size_t)r);
    uint8_t* hb = scratch(1, (size_t)n + 2u * (size_t)r);
    uint8_t* t  = scratch(3, (size_t)stride * h * 4u);
    if (!g || !hb || !t) return;
    for (int y = 0; y < h; ++y) memcpy(t + y * rowb, px + y * rowb, (size_t)w * 4u);
    for (int y = 0; y < h; ++y) minmax_line(t + y * rowb, px + y * rowb, w, 4, r, is_max, g, hb);
    for (int y = 0; y < h; ++y) memcpy(t + y * rowb, px + y * rowb, (size_t)w * 4u);
    for (int x = 0; x < w; ++x) minmax_line(t + (size_t)x * 4u, px + (size_t)x * 4u, h, (int)rowb, r, is_max, g, hb);
}

/* Edge-preserving smoothing along lines (one direction per call) */
static void bilateral_line(const uint8_t* in, uint8_t* out, int n, int step, int r, const float* ws, const float* wr, float k) {
    for (int i = 0; i < n; ++i) {
        const uint8_t* c = in + (size_t)i * step;
        float acc[3] = { 0, 0, 0 }, wsum = 0.0f;
        for (int o = -r; o <= r; ++o) {
            int j = i + o;
            j = j < 0 ? 0 : (j >= n ? n - 1 : j);
            const uint8_t* q = in + (size_t)j * step;
            int d0 = abs((int)q[0] - c[0]), d1 = abs((int)q[1] - c[1]), d2 = abs((int)q[2] - c[2]);
            int d = d0 > d1 ? d0 : d1;
            d = d > d2 ? d : d2;
            float wgt = ws[o + r] * wr[d];
            acc[0] += wgt * q[0]; acc[1] += wgt * q[1]; acc[2] += wgt * q[2];
            wsum += wgt;
        }
        uint8_t* p = out + (size_t)i * step;
        for (int ch = 0; ch < 3; ++ch) {
            float f = acc[ch] / wsum;
            float y = (float)c[ch] + k * (f - (float)c[ch]);
            p[ch] = (uint8_t)clampf(y + 0.5f, 0.0f, 255.0f);
        }
        p[3] = c[3];
    }
}

static void bilateral2d(uint8_t* px, int w, int h, int stride, int r, float sigma_r, float k) {
    if (r < 1) return;
    if (r > 16) r = 16;
    float ws[33], wr[256];
    float ss = 0.5f * (float)r + 0.5f;
    for (int o = -r; o <= r; ++o) ws[o + r] = expf(-(float)(o * o) / (2.0f * ss * ss));
    for (int d = 0; d < 256; ++d) wr[d] = expf(-(float)(d * d) / (2.0f * sigma_r * sigma_r));
    size_t rowb = (size_t)stride * 4u;
    uint8_t* t = scratch(3, (size_t)stride * h * 4u);
    if (!t) return;
    for (int y = 0; y < h; ++y) memcpy(t + y * rowb, px + y * rowb, (size_t)w * 4u);
    for (int y = 0; y < h; ++y) bilateral_line(t + y * rowb, px + y * rowb, w, 4, r, ws, wr, k);
    for (int y = 0; y < h; ++y) memcpy(t + y * rowb, px + y * rowb, (size_t)w * 4u);
    for (int x = 0; x < w; ++x) bilateral_line(t + (size_t)x * 4u, px + (size_t)x * 4u, h, (int)rowb, r, ws, wr, k);
}

/* Bilinear sample with clamped edges, out in 0..1 */
static inline void sample_bl(const uint8_t* px, int w, int h, int stride, float x, float y, float out[4]) {
    x -= 0.5f; y -= 0.5f;
    x = clampf(x, 0.0f, (float)(w - 1));
    y = clampf(y, 0.0f, (float)(h - 1));
    int x0 = (int)x, y0 = (int)y;
    int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    float fx = x - (float)x0, fy = y - (float)y0;
    const uint8_t* a = px + ((size_t)y0 * stride + x0) * 4u;
    const uint8_t* b = px + ((size_t)y0 * stride + x1) * 4u;
    const uint8_t* c = px + ((size_t)y1 * stride + x0) * 4u;
    const uint8_t* d = px + ((size_t)y1 * stride + x1) * 4u;
    for (int i = 0; i < 4; ++i) {
        float t0 = (float)a[i] + fx * ((float)b[i] - (float)a[i]);
        float t1 = (float)c[i] + fx * ((float)d[i] - (float)c[i]);
        out[i] = (t0 + fy * (t1 - t0)) * (1.0f / 255.0f);
    }
}

static void copy_area(uint8_t* dst, const uint8_t* src, int w, int h, int stride) {
    for (int y = 0; y < h; ++y) memcpy(dst + (size_t)y * stride * 4u, src + (size_t)y * stride * 4u, (size_t)w * 4u);
}

static void mix_back(uint8_t* px, const uint8_t* orig, int w, int h, int stride, float m) {
    if (m >= 0.9999f || !orig) return;
    int k = (int)(m * 256.0f + 0.5f);
    for (int y = 0; y < h; ++y) {
        uint8_t* p = px + (size_t)y * stride * 4u;
        const uint8_t* o = orig + (size_t)y * stride * 4u;
        for (int i = 0; i < w * 4; ++i) p[i] = (uint8_t)(o[i] + (((int)p[i] - (int)o[i]) * k >> 8));
    }
}

/* ---------------------------------------------------------------------------------------------
   Processors
   --------------------------------------------------------------------------------------------- */

static void run_color(const RataVideoFx* fx, uint8_t* px, int w, int h, int stride) {
    const float* v = fx->v;
    const uint8_t* tr = fx->tab[RATA_VFX_TAB_R];
    const uint8_t* tg = fx->tab[RATA_VFX_TAB_G];
    const uint8_t* tb = fx->tab[RATA_VFX_TAB_B];
    const uint8_t* ths = fx->tab[RATA_VFX_TAB_HUE_SAT];
    const uint8_t* thh = fx->tab[RATA_VFX_TAB_HUE_HUE];
    const uint8_t* tls = fx->tab[RATA_VFX_TAB_LUMA_SAT];
    bool hue_curves = false, luma_curve = false;
    for (int i = 0; i < 256; ++i) {
        if (ths[i] != 128 || thh[i] != 128) hue_curves = true;
        if (tls[i] != 128) luma_curve = true;
    }
    float sat = 1.0f + v[RATA_VCC_SAT] * 0.01f, vib = v[RATA_VCC_VIBRANCE] * 0.01f;
    float rot = v[RATA_VCC_HUE];
    bool limited = v[RATA_VCC_RANGE] >= 0.5f;
    float mix = clamp01(v[RATA_VCC_MIX] * 0.01f);
    bool stage_b = hue_curves || luma_curve || fabsf(sat - 1.0f) > 1e-4f || fabsf(vib) > 1e-4f || fabsf(rot) > 1e-3f || limited;

    /* Hue rotation matrices: one, or one per hue bin when the hue-vs-hue curve is drawn */
    static __thread float mats[256][9];
    float m0[9];
    for (int bin = 0; bin < (hue_curves ? 256 : 1); ++bin) {
        float ang = (rot + (hue_curves ? rata_vfx_tab_pct(thh[bin]) * 180.0f : 0.0f)) * (float)M_PI / 180.0f;
        float cs = cosf(ang), sn = sinf(ang);
        float* m = hue_curves ? mats[bin] : m0;
        m[0] = 0.213f + cs * 0.787f - sn * 0.213f; m[1] = 0.715f - cs * 0.715f - sn * 0.715f; m[2] = 0.072f - cs * 0.072f + sn * 0.928f;
        m[3] = 0.213f - cs * 0.213f + sn * 0.143f; m[4] = 0.715f + cs * 0.285f + sn * 0.140f; m[5] = 0.072f - cs * 0.072f - sn * 0.283f;
        m[6] = 0.213f - cs * 0.213f - sn * 0.787f; m[7] = 0.715f - cs * 0.715f + sn * 0.715f; m[8] = 0.072f + cs * 0.928f + sn * 0.072f;
    }
    int km = (int)(mix * 256.0f + 0.5f);

    for (int y = 0; y < h; ++y) {
        uint8_t* p = px + (size_t)y * stride * 4u;
        for (int x = 0; x < w; ++x, p += 4) {
            uint8_t ob = p[0], og = p[1], or_ = p[2];
            float r = tr[or_] * (1.0f / 255.0f), g = tg[og] * (1.0f / 255.0f), b = tb[ob] * (1.0f / 255.0f);
            if (stage_b) {
                float sf = sat;
                const float* m = m0;
                if (hue_curves || fabsf(vib) > 1e-4f) {
                    float hs, hv;
                    float hh = hsv_hue(r, g, b, &hs, &hv);
                    int bin = (int)(hh * 255.0f + 0.5f) & 255;
                    if (hue_curves) { sf *= 1.0f + rata_vfx_tab_pct(ths[bin]) * hs; m = mats[bin]; }
                    if (fabsf(vib) > 1e-4f) sf *= 1.0f + vib * (1.0f - hs);
                }
                float Y = luma709(r, g, b);
                if (luma_curve) sf *= 1.0f + rata_vfx_tab_pct(tls[(int)(clamp01(Y) * 255.0f + 0.5f)]);
                if (sf < 0.0f) sf = 0.0f;
                float r2 = m[0] * r + m[1] * g + m[2] * b;
                float g2 = m[3] * r + m[4] * g + m[5] * b;
                float b2 = m[6] * r + m[7] * g + m[8] * b;
                float Y2 = luma709(r2, g2, b2);
                r = Y2 + (r2 - Y2) * sf; g = Y2 + (g2 - Y2) * sf; b = Y2 + (b2 - Y2) * sf;
                if (limited) {
                    r = 16.0f / 255.0f + clamp01(r) * (219.0f / 255.0f);
                    g = 16.0f / 255.0f + clamp01(g) * (219.0f / 255.0f);
                    b = 16.0f / 255.0f + clamp01(b) * (219.0f / 255.0f);
                }
            }
            uint8_t nb = u8f(b), ng = u8f(g), nr = u8f(r);
            if (km < 256) {
                nb = (uint8_t)(ob + (((int)nb - ob) * km >> 8));
                ng = (uint8_t)(og + (((int)ng - og) * km >> 8));
                nr = (uint8_t)(or_ + (((int)nr - or_) * km >> 8));
            }
            p[0] = nb; p[1] = ng; p[2] = nr;
        }
    }
}

static void run_detail(const RataVideoFx* fx, uint8_t* px, int w, int h, int stride, float sc) {
    const float* v = fx->v;
    float mix = clamp01(v[RATA_VDT_MIX] * 0.01f);
    size_t n = (size_t)stride * h * 4u;
    uint8_t* orig = NULL;
    if (mix < 0.9999f) { orig = scratch(1, n); if (orig) copy_area(orig, px, w, h, stride); }

    if (v[RATA_VDT_DENOISE] > 0.01f) {
        int r = (int)roundf(v[RATA_VDT_DN_RADIUS] * sc);
        if (r < 1) r = 1;
        bilateral2d(px, w, h, stride, r, fmaxf(1.0f, v[RATA_VDT_DN_THRESH] * 0.01f * 255.0f), clamp01(v[RATA_VDT_DENOISE] * 0.01f));
    }
    if (v[RATA_VDT_BLUR] > 0.01f) {
        float s = 0.5f * v[RATA_VDT_BLUR] * sc, a = clampf(v[RATA_VDT_BLUR_ASPECT] * 0.01f, -1.0f, 1.0f);
        blur2d(px, px, w, h, stride, s * (1.0f + a), s * (1.0f - a), 0xFu);
    }
    uint8_t* aux = NULL;
    if (fabsf(v[RATA_VDT_CLARITY]) > 0.01f) {
        aux = scratch(0, n);
        if (aux) {
            float s = 0.5f * v[RATA_VDT_CL_RADIUS] * sc;
            blur2d(px, aux, w, h, stride, s, s, 0x7u);
            float amt = v[RATA_VDT_CLARITY] * 0.01f;
            for (int y = 0; y < h; ++y) {
                uint8_t* p = px + (size_t)y * stride * 4u;
                const uint8_t* a = aux + (size_t)y * stride * 4u;
                for (int x = 0; x < w; ++x, p += 4, a += 4) {
                    float Y = luma709(p[2], p[1], p[0]) * (1.0f / 255.0f);
                    float wgt = 1.0f - (2.0f * Y - 1.0f) * (2.0f * Y - 1.0f);
                    float k = amt * wgt;
                    if (k < -1.0f) k = -1.0f;
                    for (int c = 0; c < 3; ++c) p[c] = (uint8_t)clampf((float)p[c] + k * ((float)p[c] - (float)a[c]) + 0.5f, 0.0f, 255.0f);
                }
            }
        }
    }
    if (v[RATA_VDT_SHARPEN] > 0.01f) {
        aux = scratch(0, n);
        if (aux) {
            float s = v[RATA_VDT_SH_RADIUS] * sc;
            blur2d(px, aux, w, h, stride, s, s, 0x7u);
            float amt = v[RATA_VDT_SHARPEN] * 0.01f, th = v[RATA_VDT_SH_THRESH];
            for (int y = 0; y < h; ++y) {
                uint8_t* p = px + (size_t)y * stride * 4u;
                const uint8_t* a = aux + (size_t)y * stride * 4u;
                for (int x = 0; x < w; ++x, p += 4, a += 4) {
                    for (int c = 0; c < 3; ++c) {
                        float d = (float)p[c] - (float)a[c];
                        float ad = fabsf(d) - th;
                        if (ad <= 0.0f) continue;
                        p[c] = (uint8_t)clampf((float)p[c] + amt * (d > 0.0f ? ad : -ad) + 0.5f, 0.0f, 255.0f);
                    }
                }
            }
        }
    }
    mix_back(px, orig, w, h, stride, mix);
}

/* Key hue vector (chroma direction, zero luma) of a hue in degrees */
static void key_chroma_dir(float hue_deg, float d[3]) {
    float h6 = fmodf(hue_deg / 60.0f, 6.0f);
    if (h6 < 0.0f) h6 += 6.0f;
    float xx = 1.0f - fabsf(fmodf(h6, 2.0f) - 1.0f);
    float r = 0, g = 0, b = 0;
    int s = (int)h6;
    if (s == 0) { r = 1; g = xx; } else if (s == 1) { r = xx; g = 1; } else if (s == 2) { g = 1; b = xx; }
    else if (s == 3) { g = xx; b = 1; } else if (s == 4) { r = xx; b = 1; } else { r = 1; b = xx; }
    float Y = luma709(r, g, b);
    d[0] = r - Y; d[1] = g - Y; d[2] = b - Y;
    float l = sqrtf(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]);
    if (l > 1e-6f) { d[0] /= l; d[1] /= l; d[2] /= l; }
}

static inline float hue_dist_deg(float a, float b) {
    float d = fabsf(a - b);
    d = fmodf(d, 360.0f);
    return d > 180.0f ? 360.0f - d : d;
}

static void run_keyer(const RataVideoFx* fx, uint8_t* px, int w, int h, int stride, float sc) {
    const float* v = fx->v;
    bool chroma = v[RATA_VKY_MODE] < 0.5f;
    float kh = v[RATA_VKY_KEY_HUE], smin = v[RATA_VKY_KEY_SAT] * 0.01f;
    float tol = v[RATA_VKY_TOLERANCE], soft = v[RATA_VKY_SOFTNESS];
    float ll = v[RATA_VKY_LUMA_LOW] * 0.01f, lh = v[RATA_VKY_LUMA_HIGH] * 0.01f, ls = v[RATA_VKY_LUMA_SOFT] * 0.01f;

    /* Raw matte into alpha (rgb untouched) */
    for (int y = 0; y < h; ++y) {
        uint8_t* p = px + (size_t)y * stride * 4u;
        for (int x = 0; x < w; ++x, p += 4) {
            float r = p[2] * (1.0f / 255.0f), g = p[1] * (1.0f / 255.0f), b = p[0] * (1.0f / 255.0f);
            float Y = luma709(r, g, b);
            float lt = smooth(ll - ls, ll, Y) * (1.0f - smooth(lh, lh + ls, Y));
            float a;
            if (chroma) {
                float s, vv;
                float hd = hue_dist_deg(hsv_hue(r, g, b, &s, &vv) * 360.0f, kh);
                float keyed = (1.0f - smooth(tol, tol + soft, hd)) * smooth(smin - 0.08f, smin + 0.08f, s) * lt;
                a = 1.0f - keyed;
            } else {
                a = lt;
            }
            p[3] = u8f(a * (p[3] * (1.0f / 255.0f)));
        }
    }
    int ch = (int)roundf(fabsf(v[RATA_VKY_CHOKE]) * sc);
    if (ch > 0) minmax2d(px, w, h, stride, ch, v[RATA_VKY_CHOKE] < 0.0f);
    float fe = 0.5f * v[RATA_VKY_FEATHER] * sc;
    if (fe > 0.3f) blur2d(px, px, w, h, stride, fe, fe, 0x8u);

    float gexp = 1.0f / clampf(v[RATA_VKY_MATTE_GAMMA], 0.05f, 20.0f);
    bool inv = v[RATA_VKY_INVERT] >= 0.5f;
    float sp = chroma ? v[RATA_VKY_SPILL] * 0.01f : 0.0f, sr = v[RATA_VKY_SPILL_RANGE];
    int view = (int)lroundf(v[RATA_VKY_VIEW]);
    bool bg_col = v[RATA_VKY_BG] >= 0.5f;
    float bgc[3] = { v[RATA_VKY_BG_R] / 255.0f, v[RATA_VKY_BG_G] / 255.0f, v[RATA_VKY_BG_B] / 255.0f };
    float mix = clamp01(v[RATA_VKY_MIX] * 0.01f);
    float kd[3];
    key_chroma_dir(kh, kd);
    for (int y = 0; y < h; ++y) {
        uint8_t* p = px + (size_t)y * stride * 4u;
        for (int x = 0; x < w; ++x, p += 4) {
            float r = p[2] * (1.0f / 255.0f), g = p[1] * (1.0f / 255.0f), b = p[0] * (1.0f / 255.0f);
            float a = powf(p[3] * (1.0f / 255.0f), gexp);
            if (inv) a = 1.0f - a;
            float o[3] = { r, g, b }, c[3] = { r, g, b };
            if (sp > 0.0f) {
                float s, vv;
                float hd = hue_dist_deg(hsv_hue(r, g, b, &s, &vv) * 360.0f, kh);
                float hw = 1.0f - smooth(0.5f * sr, sr, hd);
                float Y = luma709(r, g, b);
                float pc[3] = { r - Y, g - Y, b - Y };
                float amt = pc[0] * kd[0] + pc[1] * kd[1] + pc[2] * kd[2];
                if (amt > 0.0f) for (int i = 0; i < 3; ++i) c[i] -= sp * hw * amt * kd[i];
            }
            float outa = a;
            if (view == RATA_VKY_VIEW_MATTE)       { c[0] = c[1] = c[2] = a; outa = 1.0f; }
            else if (view == RATA_VKY_VIEW_SOURCE) { c[0] = o[0]; c[1] = o[1]; c[2] = o[2]; outa = 1.0f; }
            else if (bg_col)                       { for (int i = 0; i < 3; ++i) c[i] = bgc[i] + (c[i] - bgc[i]) * a; outa = 1.0f; }
            for (int i = 0; i < 3; ++i) c[i] = o[i] + mix * (c[i] - o[i]);
            outa = 1.0f + mix * (outa - 1.0f);
            p[0] = u8f(c[2]); p[1] = u8f(c[1]); p[2] = u8f(c[0]); p[3] = u8f(outa);
        }
    }
}

static void run_stylize(const RataVideoFx* fx, uint8_t* px, int w, int h, int stride, float sc, uint32_t frame) {
    const float* v = fx->v;
    size_t n = (size_t)stride * h * 4u;
    float mix = clamp01(v[RATA_VST_MIX] * 0.01f);
    uint8_t* orig = NULL;
    if (mix < 0.9999f) { orig = scratch(1, n); if (orig) copy_area(orig, px, w, h, stride); }

    /* Resampling: pixelate and chromatic aberration read a copy */
    int blk = (int)roundf(v[RATA_VST_PIXELATE] * sc);
    float ca = v[RATA_VST_CA] * sc;
    if (blk >= 2 || fabsf(ca) > 0.05f) {
        uint8_t* cp = scratch(0, n);
        if (cp) {
            copy_area(cp, px, w, h, stride);
            float cx = 0.5f * (float)w, cy = 0.5f * (float)h, hd = sqrtf(cx * cx + cy * cy);
            float inv_blk = 1.0f / (float)(blk >= 2 ? blk : 1);
            for (int y = 0; y < h; ++y) {
                uint8_t* p = px + (size_t)y * stride * 4u;
                for (int x = 0; x < w; ++x, p += 4) {
                    float fx_ = (float)x + 0.5f, fy_ = (float)y + 0.5f;
                    if (blk >= 2) {   /* multiply by the inverse: same result as the GPU */
                        fx_ = (floorf(((float)x + 0.5f) * inv_blk) + 0.5f) * (float)blk;
                        fy_ = (floorf(((float)y + 0.5f) * inv_blk) + 0.5f) * (float)blk;
                    }
                    float s[4];
                    if (fabsf(ca) > 0.05f) {
                        float k = ca / hd, dx = fx_ - cx, dy = fy_ - cy, t[4];
                        sample_bl(cp, w, h, stride, cx + dx * (1.0f + k), cy + dy * (1.0f + k), t);   s[2] = t[2];
                        sample_bl(cp, w, h, stride, fx_, fy_, t);                                    s[1] = t[1]; s[3] = t[3];
                        sample_bl(cp, w, h, stride, cx + dx * (1.0f - k), cy + dy * (1.0f - k), t);   s[0] = t[0];
                    } else {
                        sample_bl(cp, w, h, stride, fx_, fy_, s);
                    }
                    p[0] = u8f(s[0]); p[1] = u8f(s[1]); p[2] = u8f(s[2]); p[3] = u8f(s[3]);
                }
            }
        }
    }

    /* Glow: bright parts, blurred, screened on top */
    uint8_t* gl = NULL;
    float glow = v[RATA_VST_GLOW] * 0.01f;
    if (glow > 0.0001f) {
        gl = scratch(0, n);
        if (gl) {
            float th = clampf(v[RATA_VST_GLOW_THRESH] * 0.01f, 0.0f, 0.99f);
            for (int y = 0; y < h; ++y) {
                const uint8_t* p = px + (size_t)y * stride * 4u;
                uint8_t* q = gl + (size_t)y * stride * 4u;
                for (int x = 0; x < w * 4; x += 4) {
                    for (int c = 0; c < 3; ++c) q[x + c] = u8f(fmaxf(0.0f, (p[x + c] * (1.0f / 255.0f) - th) / (1.0f - th)));
                    q[x + 3] = 255;
                }
            }
            float s = 0.5f * v[RATA_VST_GLOW_RADIUS] * sc;
            blur2d(gl, gl, w, h, stride, s, s, 0x7u);
        }
    }

    float vig = v[RATA_VST_VIGNETTE] * 0.01f;
    float vsize = 0.3f + 1.2f * clamp01(v[RATA_VST_VIG_SIZE] * 0.01f);
    float vfeat = 0.05f + 1.2f * clamp01(v[RATA_VST_VIG_FEATHER] * 0.01f);
    float vround = clampf(v[RATA_VST_VIG_ROUND] * 0.01f, -1.0f, 1.0f);
    float vp = 2.0f + (vround < 0.0f ? -vround * 6.0f : 0.0f);
    float vasp = 1.0f + (vround > 0.0f ? vround * ((float)h / (float)w - 1.0f) : 0.0f);
    float grain = v[RATA_VST_GRAIN] * 0.01f, gcol = clamp01(v[RATA_VST_GRAIN_COLOR] * 0.01f);
    float ginv = 1.0f / fmaxf(1.0f, v[RATA_VST_GRAIN_SIZE] * sc);
    uint32_t gz = (v[RATA_VST_GRAIN_ANIM] >= 0.5f) ? frame : 0u;
    float lev = v[RATA_VST_POSTERIZE];
    bool post = lev < 255.5f;
    float scan = clamp01(v[RATA_VST_SCANLINES] * 0.01f), sps = fmaxf(1.0f, v[RATA_VST_SCAN_SPACING] * sc);

    for (int y = 0; y < h; ++y) {
        uint8_t* p = px + (size_t)y * stride * 4u;
        const uint8_t* q = gl ? gl + (size_t)y * stride * 4u : NULL;
        float ny = ((float)y + 0.5f) / (0.5f * (float)h) - 1.0f;
        float sl = (scan > 0.0f) ? 1.0f - scan * 0.5f * (1.0f - cosf(2.0f * (float)M_PI * ((float)y + 0.5f) / sps)) : 1.0f;
        for (int x = 0; x < w; ++x, p += 4) {
            float c[3] = { p[2] * (1.0f / 255.0f), p[1] * (1.0f / 255.0f), p[0] * (1.0f / 255.0f) };
            if (q) {
                for (int i = 0; i < 3; ++i) c[i] = 1.0f - (1.0f - c[i]) * (1.0f - clamp01(glow * q[x * 4 + 2 - i] * (1.0f / 255.0f)));
            }
            if (fabsf(vig) > 0.0001f) {
                float nx = ((float)x + 0.5f) / (0.5f * (float)w) - 1.0f;
                float d = powf(powf(fabsf(nx), vp) + powf(fabsf(ny * vasp), vp), 1.0f / vp);
                float t = smooth(vsize, vsize + vfeat, d);
                for (int i = 0; i < 3; ++i) c[i] = (vig > 0.0f) ? c[i] * (1.0f - vig * t) : c[i] + (1.0f - c[i]) * (-vig) * t;
            }
            if (grain > 0.0001f) {
                uint32_t gx = (uint32_t)(((float)x + 0.5f) * ginv), gy = (uint32_t)(((float)y + 0.5f) * ginv);
                float Y = luma709(c[0], c[1], c[2]);
                float wgt = 0.35f + 2.6f * Y * (1.0f - Y);
                float nl = tri_noise(hash3(gx, gy, gz * 4u));
                for (int i = 0; i < 3; ++i) {
                    float nc = tri_noise(hash3(gx, gy, gz * 4u + 1u + (uint32_t)i));
                    c[i] += grain * 0.25f * wgt * ((1.0f - gcol) * nl + gcol * nc);
                }
            }
            if (post) {
                float L = lev - 1.0f;
                for (int i = 0; i < 3; ++i) c[i] = floorf(clamp01(c[i]) * L + 0.5f) / L;
            }
            p[0] = u8f(c[2] * sl); p[1] = u8f(c[1] * sl); p[2] = u8f(c[0] * sl);
        }
    }
    mix_back(px, orig, w, h, stride, mix);
}

void rata_vfx_transform_matrix(const RataVideoFx* fx, float aspect, float m[4], float t[2]) {
    const float* v = fx->v;
    float z = v[RATA_VTR_ZOOM] * 0.01f;
    float sx = fmaxf(1e-3f, z * v[RATA_VTR_ZOOM_X] * 0.01f), sy = fmaxf(1e-3f, z * v[RATA_VTR_ZOOM_Y] * 0.01f);
    if (v[RATA_VTR_FLIP_H] >= 0.5f) sx = -sx;
    if (v[RATA_VTR_FLIP_V] >= 0.5f) sy = -sy;
    float kx = tanf(v[RATA_VTR_SKEW_X] * (float)M_PI / 180.0f), ky = tanf(v[RATA_VTR_SKEW_Y] * (float)M_PI / 180.0f);
    float a = v[RATA_VTR_ROTATE] * (float)M_PI / 180.0f, cs = cosf(a), sn = sinf(a);
    /* forward F = R * K * S */
    float k00 = sx, k01 = kx * sy, k10 = ky * sx, k11 = sy;
    float f00 = cs * k00 - sn * k10, f01 = cs * k01 - sn * k11;
    float f10 = sn * k00 + cs * k10, f11 = sn * k01 + cs * k11;
    float det = f00 * f11 - f01 * f10;
    if (fabsf(det) < 1e-8f) det = (det < 0.0f) ? -1e-8f : 1e-8f;
    m[0] = f11 / det; m[1] = -f01 / det; m[2] = -f10 / det; m[3] = f00 / det;
    /* 100 % moves by the whole width / height (2 * aspect and 2 half-heights); positive y moves up */
    t[0] = v[RATA_VTR_PAN_X] * 0.02f * aspect;
    t[1] = -v[RATA_VTR_PAN_Y] * 0.02f;
}

static inline float edge_coord(float c, float n, int mode, bool* outside) {
    if (c >= 0.0f && c < n) return c;
    switch (mode) {
    case RATA_VTR_EDGE_CLAMP: return clampf(c, 0.0f, n - 0.001f);
    case RATA_VTR_EDGE_WRAP: { float r = fmodf(c, n); return r < 0.0f ? r + n : r; }
    case RATA_VTR_EDGE_MIRROR: {
        float p = fmodf(c, 2.0f * n);
        if (p < 0.0f) p += 2.0f * n;
        return p < n ? p : 2.0f * n - p - 0.001f;
    }
    default: *outside = true; return 0.0f;
    }
}

static void run_transform(const RataVideoFx* fx, uint8_t* px, int w, int h, int stride) {
    size_t n = (size_t)stride * h * 4u;
    uint8_t* cp = scratch(0, n);
    if (!cp) return;
    copy_area(cp, px, w, h, stride);
    float aspect = (float)w / (float)h, m[4], t[2];
    rata_vfx_transform_matrix(fx, aspect, m, t);
    int mode = (int)lroundf(fx->v[RATA_VTR_EDGE]);
    float hh = 0.5f * (float)h, hw = 0.5f * (float)w;
    for (int y = 0; y < h; ++y) {
        uint8_t* p = px + (size_t)y * stride * 4u;
        float Y = ((float)y + 0.5f - hh) / hh - t[1];
        for (int x = 0; x < w; ++x, p += 4) {
            float X = ((float)x + 0.5f - hw) / hh - t[0];
            float u = (m[0] * X + m[1] * Y) * hh + hw, vv = (m[2] * X + m[3] * Y) * hh + hh;
            bool outside = false;
            u = edge_coord(u, (float)w, mode, &outside);
            vv = edge_coord(vv, (float)h, mode, &outside);
            if (outside) {
                p[0] = p[1] = p[2] = 0;
                p[3] = (mode == RATA_VTR_EDGE_TRANSPARENT) ? 0 : 255;
                continue;
            }
            float s[4];
            sample_bl(cp, w, h, stride, u, vv, s);
            p[0] = u8f(s[0]); p[1] = u8f(s[1]); p[2] = u8f(s[2]); p[3] = u8f(s[3]);
        }
    }
}

void rata_vfx_cpu(const RataVideoFx* fx, uint8_t* px, int w, int h, int stride, uint32_t frame) {
    if (!fx || !px || w < 2 || h < 2) return;
    float sc = (float)h / 1080.0f;
    switch ((int)fx->type) {
    case RATA_VPROC_COLOR:     run_color(fx, px, w, h, stride); break;
    case RATA_VPROC_DETAIL:    run_detail(fx, px, w, h, stride, sc); break;
    case RATA_VPROC_KEYER:     run_keyer(fx, px, w, h, stride, sc); break;
    case RATA_VPROC_STYLIZE:   run_stylize(fx, px, w, h, stride, sc, frame); break;
    case RATA_VPROC_TRANSFORM: run_transform(fx, px, w, h, stride); break;
    default: break;
    }
}
