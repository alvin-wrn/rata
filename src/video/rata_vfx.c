#include "video/rata_vfx.h"
#include "net/rata_files.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"
#include "audio/rata_eq.h"
#include "video/rata_camlog.h"

#include <windows.h>
#include <math.h>
#include <stdio.h>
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
static inline float minf2(float a, float b) { return a < b ? a : b; }
static inline float maxf2(float a, float b) { return a > b ? a : b; }
static inline float smooth(float e0, float e1, float x) {
    if (e1 - e0 < 1e-6f) return x < e0 ? 0.0f : 1.0f;
    float t = clamp01((x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}
static float srgb2lin(float x) { return x <= 0.04045f ? x / 12.92f : powf((x + 0.055f) / 1.055f, 2.4f); }
/* PQ (SMPTE ST 2084): signal 0..1 to light, 1 = 10000 nits, and back */
static float pq2lin(float x) {
    float p = powf(x > 0.0f ? x : 0.0f, 1.0f / 78.84375f), n = p - 0.8359375f;
    return n <= 0.0f ? 0.0f : powf(n / (18.8515625f - 18.6875f * p), 1.0f / 0.1593017578125f);
}
static float lin2pq(float x) {
    float p = powf(x > 0.0f ? x : 0.0f, 0.1593017578125f);
    return powf((0.8359375f + 18.8515625f * p) / (1.0f + 18.6875f * p), 78.84375f);
}
static float lin2srgb(float x) {
    if (x <= 0.0f) return 0.0f;
    return x <= 0.0031308f ? 12.92f * x : 1.055f * powf(x, 1.0f / 2.4f) - 0.055f;
}
static inline float luma709(float r, float g, float b) { return 0.2126f * r + 0.7152f * g + 0.0722f * b; }
/* HSV hue 0..1 (red 0, green 1/3, blue 2/3) and saturation */
static inline float hsv_hue(float r, float g, float b, float* s) {
    float mx = maxf2(r, maxf2(g, b)), mn = minf2(r, minf2(g, b)), d = mx - mn;
    *s = (mx > 1e-6f) ? d / mx : 0.0f;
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

/* Work on independent rows of a large picture, shared with the system's thread pool. This is the
   path without a GPU: one core alone does not keep the frame rate there. fn(ctx, y0, y1) */
#define PAR_MAX   4
#define PAR_ROWS  32
#define PAR_MINPX (640 * 360)
typedef void (*RowsFn)(void* ctx, int y0, int y1);
typedef struct ParRows { RowsFn fn; void* ctx; int h; volatile LONG next; } ParRows;

static void par_run(ParRows* p) {
    for (int y; (y = (int)InterlockedExchangeAdd(&p->next, PAR_ROWS)) < p->h;) p->fn(p->ctx, y, y + PAR_ROWS < p->h ? y + PAR_ROWS : p->h);
}

static void CALLBACK par_cb(PTP_CALLBACK_INSTANCE inst, PVOID ctx, PTP_WORK work) {
    (void)inst; (void)work;
    par_run((ParRows*)ctx);
}

static void par_rows(int w, int h, RowsFn fn, void* ctx) {
    ParRows  p = { fn, ctx, h, 0 };
    PTP_WORK work = w * h >= PAR_MINPX ? CreateThreadpoolWork(par_cb, &p, NULL) : NULL;
    for (int i = 1; work && i < PAR_MAX; ++i) SubmitThreadpoolWork(work);
    par_run(&p);
    if (!work) return;
    WaitForThreadpoolWorkCallbacks(work, TRUE);   /* those that never started are not needed */
    CloseThreadpoolWork(work);
}

uint32_t rata_vfx_frame_now(void) {
    return (uint32_t)(GetTickCount64() / 40ull);
}

/* Scratch buffers per thread (preview and every encoder run on their own threads) */
enum { SB_AUX = 0, SB_ORIG, SB_LINE, SB_COPY, SB_SCALE, SB_WGT, SB_COUNT };
static __thread float* t_buf[SB_COUNT];
static __thread size_t t_cap[SB_COUNT];

static float* scratch(int i, size_t n) {
    if (t_cap[i] < n) {
        free(t_buf[i]);
        t_buf[i] = (float*)malloc(n * sizeof(float));
        t_cap[i] = t_buf[i] ? n : 0;
    }
    return t_buf[i];
}

/* ---------------------------------------------------------------------------------------------
   Tables
   --------------------------------------------------------------------------------------------- */

static float curve_at(const RataEqCurve* c, float x) {
    float span = c->x_max - c->x_min;
    float xn = (span > 1e-6f) ? (x - c->x_min) / span : 0.0f;
    return rata_eq_eval(c, clamp01(xn));
}

/* Weight x (1 - x)^p of the Shadows control, at the same height for every range: 50 % is p = 2,
   towards 0 % it stays in the deepest tones, towards 100 % it reaches into the mids */
static float range_exp(float pct) { return 2.0f * powf(2.0f, (50.0f - pct) * (1.0f / 25.0f)); }
static float range_w(float x, float p) {
    float peak = powf(p, p) / powf(p + 1.0f, p + 1.0f);
    return 1.4f * (4.0f / 27.0f) / peak * x * powf(1.0f - x, p);
}

/* Per-channel tone stage of Color for channel ch (0 R, 1 G, 2 B). Exposure and white balance multiply the light:
   the signal is taken back to light with its own curve, sRGB or, in an HDR frame, PQ, and nothing above white is
   lost on the way, so in HDR a lower exposure brings back what was brighter */
static float light_gain(const float* v, int ch) {
    float t = v[RATA_VCC_TEMP] * 0.01f, m = v[RATA_VCC_TINT] * 0.01f;
    float wb[3] = { 1.0f + 0.25f * t, 1.0f - 0.25f * m, 1.0f - 0.25f * t };
    float wn = luma709(wb[0], wb[1], wb[2]);
    return powf(2.0f, v[RATA_VCC_EXPOSURE]) * (wb[ch] > 0.0f ? wb[ch] : 0.0f) / (wn > 1e-3f ? wn : 1e-3f);
}
static int cam_of(const RataVideoFx* fx) {
    int c = fx->type == RATA_VPROC_COLOR ? (int)lroundf(fx->v[RATA_VCC_CAMERA]) : 0;
    return c > 0 && c < RATA_CLOG_COUNT ? c : 0;
}

static void color_stage_a(const RataVideoFx* fx, int ch, bool pq, float* out) {
    const float* v = fx->v;
    float k_lin = cam_of(fx) ? 1.0f : light_gain(v, ch);      /* with a camera's log it went on the scene light */
    float bi = v[RATA_VCC_BLACK_IN], wi = v[RATA_VCC_WHITE_IN];
    if (wi < bi + 0.01f) wi = bi + 0.01f;
    float piv = v[RATA_VCC_PIVOT], k_con = 1.0f + v[RATA_VCC_CONTRAST] * 0.01f;
    float sh = v[RATA_VCC_SHADOWS] * 0.01f, hl = v[RATA_VCC_HIGHLIGHTS] * 0.01f;
    float shp = range_exp(v[RATA_VCC_SH_RANGE]), hlp = range_exp(v[RATA_VCC_HL_RANGE]);
    float lift = 0.25f * (v[RATA_VCC_LIFT] + v[RATA_VCC_LIFT_R + ch]);
    float gain = powf(2.0f, v[RATA_VCC_GAIN] + v[RATA_VCC_GAIN_R + ch]);
    float gexp = powf(2.0f, -(v[RATA_VCC_GAMMA] + v[RATA_VCC_GAMMA_R + ch]));
    float off  = 0.25f * (v[RATA_VCC_OFFSET] + v[RATA_VCC_OFFSET_R + ch]);
    float bo = v[RATA_VCC_BLACK_OUT], wo = v[RATA_VCC_WHITE_OUT];
    const RataEqCurve* c_all = &fx->curve[RATA_VCC_C_RGB];
    const RataEqCurve* c_ch  = &fx->curve[RATA_VCC_C_R + ch];
    bool use_all = !rata_fx_curve_is_default(c_all, RATA_FXC_TONE);
    bool use_ch  = !rata_fx_curve_is_default(c_ch, RATA_FXC_TONE);
    for (int i = 0; i < RATA_VFX_TAB_N; ++i) {
        float x = (float)i / (float)(RATA_VFX_TAB_N - 1);
        if (k_lin != 1.0f) x = pq ? lin2pq(pq2lin(x) * k_lin) : lin2srgb(srgb2lin(x) * k_lin);
        x = (x - bi) / (wi - bi);
        x = piv + (x - piv) * k_con;
        float xc = clamp01(x);
        if (sh != 0.0f) x += sh * range_w(xc, shp);
        if (hl != 0.0f) x += hl * range_w(1.0f - xc, hlp);
        x = gain * (x + lift * (1.0f - x));
        x = x > 0.0f ? x : 0.0f;
        if (gexp != 1.0f) x = powf(x, gexp);
        x = clamp01(bo + (x + off) * (wo - bo));
        if (use_all) x = clamp01(curve_at(c_all, x));
        if (use_ch)  x = clamp01(curve_at(c_ch, x));
        out[i] = x;
    }
}

/* Adjustment curve (-100..100 %, up to +-200) as a fraction. Hue rows hold one period */
static void pct_row(const RataEqCurve* c, int kind, float* out) {
    bool hue = kind == RATA_FXC_HUE, neutral = rata_fx_curve_is_default(c, kind);
    for (int i = 0; i < RATA_VFX_TAB_N; ++i) {
        float x = hue ? 360.0f * (float)i / (float)RATA_VFX_TAB_N : (float)i / (float)(RATA_VFX_TAB_N - 1);
        out[i] = neutral ? 0.0f : clampf(curve_at(c, x) * 0.01f, -2.0f, 2.0f);
    }
}

typedef struct TabEntry {
    bool        used;
    bool        pq;        /* made for PQ signal */
    uint32_t    stamp;
    RataVideoFx key;
    RataVfxTab  tab;
} TabEntry;
#define TAB_CACHE 32   /* processors with tables a frame can use before the cache turns over */
static __thread TabEntry* t_tabs[TAB_CACHE];
static __thread uint32_t  t_tab_clock;
static volatile LONG      g_tab_id;

void rata_vfx_thread_cleanup(void) {
    for (int i = 0; i < SB_COUNT; ++i) { free(t_buf[i]); t_buf[i] = NULL; t_cap[i] = 0; }
    for (int i = 0; i < TAB_CACHE; ++i) { free(t_tabs[i]); t_tabs[i] = NULL; }
}

static inline float tab_lin(const float* t, float x);

const RataVfxTab* rata_vfx_tables(const RataVideoFx* fx) { return rata_vfx_tables_pq(fx, false); }

const RataVfxTab* rata_vfx_tables_pq(const RataVideoFx* fx, bool pq) {
    pq = pq && fx->type == RATA_VPROC_COLOR;
    TabEntry* e = NULL;
    int old = 0;
    ++t_tab_clock;
    for (int i = 0; i < TAB_CACHE; ++i) {
        if (!t_tabs[i]) { old = i; break; }
        if (t_tabs[i]->pq == pq && memcmp(&t_tabs[i]->key, fx, sizeof(*fx)) == 0) { t_tabs[i]->stamp = t_tab_clock; return &t_tabs[i]->tab; }
        if ((int32_t)(t_tabs[i]->stamp - t_tabs[old]->stamp) < 0) old = i;
    }
    if (!t_tabs[old]) t_tabs[old] = (TabEntry*)malloc(sizeof(TabEntry));
    e = t_tabs[old];
    if (!e) return NULL;
    memcpy(&e->key, fx, sizeof(*fx));
    e->pq    = pq;
    e->stamp = t_tab_clock;
    do { e->tab.id = (uint32_t)InterlockedIncrement(&g_tab_id); } while (e->tab.id == 0u);
    memset(e->tab.t, 0, sizeof(e->tab.t));
    if (fx->type == RATA_VPROC_CURVE) {
        for (int i = 0; i < RATA_VFX_TAB_N; ++i) {
            float y = clamp01(rata_eq_eval(&fx->curve[0], (float)i / (float)(RATA_VFX_TAB_N - 1)) * (1.0f / 255.0f));
            for (int ch = 0; ch < 3; ++ch) e->tab.t[RATA_VFX_TAB_R + ch][i] = y;
        }
        return &e->tab;
    }
    for (int ch = 0; ch < 3; ++ch) color_stage_a(fx, ch, pq, e->tab.t[RATA_VFX_TAB_R + ch]);
    const int cam = cam_of(fx);
    if (cam) {
        float g[3] = { light_gain(fx->v, 0), light_gain(fx->v, 1), light_gain(fx->v, 2) };
        for (int i = 0; i < RATA_VFX_TAB_N; ++i) {
            const float x = rata_camlog_decode(cam, (float)i / (float)(RATA_VFX_TAB_N - 1));
            for (int ch = 0; ch < 3; ++ch) e->tab.t[RATA_VFX_TAB_CAM_R + ch][i] = x * g[ch];
            /* the light at u of rata_camlog_u */
            const float y = rata_camlog_display(rata_camlog_x((float)i / (float)(RATA_VFX_TAB_N - 1)), pq);
            e->tab.t[RATA_VFX_TAB_CAM_OUT][i] = y;
            for (int ch = 0; ch < 3; ++ch) e->tab.t[RATA_VFX_TAB_CAM_TONE_R + ch][i] = tab_lin(e->tab.t[RATA_VFX_TAB_R + ch], y);
        }
    }
    pct_row(&fx->curve[RATA_VCC_C_HUE_SAT],   RATA_FXC_HUE,  e->tab.t[RATA_VFX_TAB_HUE_SAT]);
    pct_row(&fx->curve[RATA_VCC_C_HUE_HUE],   RATA_FXC_HUE,  e->tab.t[RATA_VFX_TAB_HUE_HUE]);
    pct_row(&fx->curve[RATA_VCC_C_HUE_LUMA],  RATA_FXC_HUE,  e->tab.t[RATA_VFX_TAB_HUE_LUMA]);
    pct_row(&fx->curve[RATA_VCC_C_LUMA_SAT],  RATA_FXC_LUMA, e->tab.t[RATA_VFX_TAB_LUMA_SAT]);
    pct_row(&fx->curve[RATA_VCC_C_SAT_SAT],   RATA_FXC_LUMA, e->tab.t[RATA_VFX_TAB_SAT_SAT]);
    pct_row(&fx->curve[RATA_VCC_C_LUMA_LUMA], RATA_FXC_LUMA, e->tab.t[RATA_VFX_TAB_LUMA_LUMA]);
    const RataLut* l = rata_lut_get(fx->lut);
    if (l && l->is_1d) {
        for (int ch = 0; ch < 3; ++ch) {
            for (int i = 0; i < RATA_VFX_TAB_N; ++i) {
                float u = (float)i / (float)(RATA_VFX_TAB_N - 1) * (float)(l->n - 1);
                int   a = (int)u;
                if (a > l->n - 2) a = l->n - 2;
                float f = u - (float)a, y0 = l->rgb[a * 3 + ch], y1 = l->rgb[(a + 1) * 3 + ch];
                e->tab.t[RATA_VFX_TAB_LUT_R + ch][i] = y0 + f * (y1 - y0);
            }
        }
    }
    return &e->tab;
}

static inline float tab_lin(const float* t, float x) {
    float u = clamp01(x) * (float)(RATA_VFX_TAB_N - 1);
    int   i = (int)u;
    int   j = i + 1 < RATA_VFX_TAB_N ? i + 1 : i;
    return t[i] + (u - (float)i) * (t[j] - t[i]);
}
/* tab_lin of a whole block */
#define VFX_BLK 256
static void tab_block(const float* restrict t, const float* restrict x, float* restrict out, int n) {
    int   ix[VFX_BLK];
    float f[VFX_BLK], a[VFX_BLK], b[VFX_BLK];
    for (int i = 0; i < n; ++i) {
        float v = x[i] > 0.0f ? x[i] : 0.0f;
        v = (v < 1.0f ? v : 1.0f) * (float)(RATA_VFX_TAB_N - 1);
        ix[i] = (int)v;
        f[i]  = v - (float)ix[i];
    }
    for (int i = 0; i < n; ++i) {
        a[i] = t[ix[i]];
        b[i] = t[ix[i] + (ix[i] < RATA_VFX_TAB_N - 1)];
    }
    for (int i = 0; i < n; ++i) out[i] = a[i] + f[i] * (b[i] - a[i]);
}
static inline float tab_hue(const float* t, float h) {
    float u = h * (float)RATA_VFX_TAB_N;
    int   i = (int)u;
    float f = u - (float)i;
    float a = t[i & (RATA_VFX_TAB_N - 1)];
    return a + f * (t[(i + 1) & (RATA_VFX_TAB_N - 1)] - a);
}

/* ---------------------------------------------------------------------------------------------
   .cube LUTs (Adobe Cube LUT 1.0)
   --------------------------------------------------------------------------------------------- */

void rata_lut_free(RataLut* l) {
    if (!l) return;
    free(l->rgb);
    memset(l, 0, sizeof(*l));
}

/* A number at *p (blanks skipped), '.' decimal whatever the locale; false when there is none */
static bool lut_num(const char** pp, const char* end, float* out) {
    const char* p = *pp;
    while (p < end && (*p == ' ' || *p == '\t')) ++p;
    double sign = 1.0, v = 0.0, scale = 1.0;
    bool   any = false;
    if (p < end && (*p == '-' || *p == '+')) { if (*p == '-') sign = -1.0; ++p; }
    while (p < end && *p >= '0' && *p <= '9') { v = v * 10.0 + (*p++ - '0'); any = true; }
    if (p < end && *p == '.') {
        ++p;
        while (p < end && *p >= '0' && *p <= '9') { v = v * 10.0 + (*p++ - '0'); scale *= 10.0; any = true; }
    }
    if (!any) return false;
    if (p < end && (*p == 'e' || *p == 'E')) {
        ++p;
        int es = 1, ev = 0;
        if (p < end && (*p == '-' || *p == '+')) { if (*p == '-') es = -1; ++p; }
        while (p < end && *p >= '0' && *p <= '9') { if (ev < 60) ev = ev * 10 + (*p - '0'); ++p; }
        v *= pow(10.0, es * ev);
    }
    *out = (float)(sign * v / scale);
    *pp  = p;
    return true;
}

static bool lut_key(const char** pp, const char* end, const char* key) {
    size_t n = strlen(key);
    if ((size_t)(end - *pp) <= n || memcmp(*pp, key, n) != 0 || ((*pp)[n] != ' ' && (*pp)[n] != '\t')) return false;
    *pp += n;
    return true;
}

bool rata_lut_parse(const char* text, size_t len, RataLut* out) {
    memset(out, 0, sizeof(*out));
    out->hi[0] = out->hi[1] = out->hi[2] = 1.0f;
    const char* p = text, *end = text + len;
    size_t total = 0, have = 0;
    if (len >= 3 && (uint8_t)p[0] == 0xEF && (uint8_t)p[1] == 0xBB && (uint8_t)p[2] == 0xBF) p += 3;
    while (p < end) {
        const char* e = p;
        while (e < end && *e != '\n' && *e != '\r') ++e;
        const char* q = p;
        while (q < e && (*q == ' ' || *q == '\t')) ++q;
        float a = 0.0f, b = 0.0f, c = 0.0f;
        if (q == e || *q == '#') {
            /* blank or comment */
        } else if (lut_key(&q, e, "TITLE")) {
            const char* s = q;
            while (s < e && *s != '"') ++s;
            const char* s1 = s < e ? s + 1 : s;
            const char* s2 = s1;
            while (s2 < e && *s2 != '"') ++s2;
            int n = MultiByteToWideChar(CP_UTF8, 0, s1, (int)((s2 - s1) > 63 ? 63 : (s2 - s1)), out->title, 63);
            out->title[n > 0 ? n : 0] = L'\0';
        } else if (lut_key(&q, e, "LUT_3D_SIZE") || lut_key(&q, e, "LUT_1D_SIZE")) {
            out->is_1d = q[-7] == '1';
            if (total || !lut_num(&q, e, &a) || a < 2.0f || a > (out->is_1d ? 65536.0f : 256.0f)) { rata_lut_free(out); return false; }
            out->n   = (int)a;
            total    = out->is_1d ? (size_t)out->n : (size_t)out->n * (size_t)out->n * (size_t)out->n;
            out->rgb = (float*)malloc(total * 3u * sizeof(float));
            if (!out->rgb) { rata_lut_free(out); return false; }
        } else if (lut_key(&q, e, "DOMAIN_MIN")) {
            if (lut_num(&q, e, &a) && lut_num(&q, e, &b) && lut_num(&q, e, &c)) { out->lo[0] = a; out->lo[1] = b; out->lo[2] = c; }
        } else if (lut_key(&q, e, "DOMAIN_MAX")) {
            if (lut_num(&q, e, &a) && lut_num(&q, e, &b) && lut_num(&q, e, &c)) { out->hi[0] = a; out->hi[1] = b; out->hi[2] = c; }
        } else if (lut_key(&q, e, "LUT_3D_INPUT_RANGE") || lut_key(&q, e, "LUT_1D_INPUT_RANGE")) {
            if (lut_num(&q, e, &a) && lut_num(&q, e, &b)) { for (int i = 0; i < 3; ++i) { out->lo[i] = a; out->hi[i] = b; } }
        } else if ((*q >= '0' && *q <= '9') || *q == '-' || *q == '+' || *q == '.') {
            if (!out->rgb || have >= total || !lut_num(&q, e, &a) || !lut_num(&q, e, &b) || !lut_num(&q, e, &c)) { rata_lut_free(out); return false; }
            out->rgb[have * 3u] = a; out->rgb[have * 3u + 1u] = b; out->rgb[have * 3u + 2u] = c;
            ++have;
        }
        p = e < end ? e + 1 : e;
    }
    for (int i = 0; i < 3; ++i) if (out->hi[i] - out->lo[i] < 1e-6f) { rata_lut_free(out); return false; }
    if (!total || have != total) { rata_lut_free(out); return false; }
    return true;
}

typedef struct LutSlot { wchar_t path[260]; RataLut lut; bool stale, failed; } LutSlot;
#define LUT_MAX 64
static LutSlot* g_luts[LUT_MAX];      /* slot k is number k + 1; filled once, never freed */
static int      g_lut_cnt;
static SRWLOCK  g_lut_lock = SRWLOCK_INIT;

const RataLut* rata_lut_get(uint32_t id) {
    if (id == 0u || id > LUT_MAX) return NULL;
    AcquireSRWLockShared(&g_lut_lock);
    LutSlot* s = (int)id <= g_lut_cnt ? g_luts[id - 1u] : NULL;
    ReleaseSRWLockShared(&g_lut_lock);
    return (s && !s->failed) ? &s->lut : NULL;
}

void rata_lut_refresh(const wchar_t* path) {
    AcquireSRWLockExclusive(&g_lut_lock);
    for (int i = 0; i < g_lut_cnt; ++i) if (_wcsicmp(g_luts[i]->path, path) == 0) g_luts[i]->stale = true;
    ReleaseSRWLockExclusive(&g_lut_lock);
}

uint32_t rata_lut_load(const wchar_t* path) {
    if (!path || !path[0]) return 0u;
    uint32_t id = 0u;
    AcquireSRWLockExclusive(&g_lut_lock);
    for (int i = g_lut_cnt - 1; i >= 0; --i) {
        if (!g_luts[i]->stale && _wcsicmp(g_luts[i]->path, path) == 0) {
            id = g_luts[i]->failed ? 0u : (uint32_t)i + 1u;
            ReleaseSRWLockExclusive(&g_lut_lock);
            return id;
        }
    }
    LutSlot* s = g_lut_cnt < LUT_MAX ? (LutSlot*)calloc(1, sizeof(LutSlot)) : NULL;
    if (s) {
        wcsncpy(s->path, path, 259);
        s->failed = true;
        wchar_t here[260];
        const RataOwner any = { 0u, 0u };
        FILE* f = _wfopen(rata_files_here(path, any, here), L"rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            fseek(f, 0, SEEK_SET);
            char* t = (n > 0 && n < 256L * 1024L * 1024L) ? (char*)malloc((size_t)n) : NULL;
            if (t && fread(t, 1, (size_t)n, f) == (size_t)n) s->failed = !rata_lut_parse(t, (size_t)n, &s->lut);
            free(t);
            fclose(f);
        }
        g_luts[g_lut_cnt++] = s;
        id = s->failed ? 0u : (uint32_t)g_lut_cnt;
    }
    ReleaseSRWLockExclusive(&g_lut_lock);
    return id;
}

/* ---------------------------------------------------------------------------------------------
   Preparation
   --------------------------------------------------------------------------------------------- */

static bool params_neutral(const RataFxDef* def, const float* v, int skip) {
    for (int i = 0; i < def->n_params; ++i) {
        if (i == skip) continue;
        if (fabsf(v[i] - def->params[i].def) > 1e-4f) return false;
    }
    return true;
}

bool rata_vfx_prepare(RataVideoFx* fx, const RataNode* nd) {
    memset(fx, 0, sizeof(*fx));   /* jobs are compared byte by byte */
    fx->type = (RataVideoProcType)nd->proc_type;
    float* v = fx->v;
    if (nd->proc_type == RATA_VPROC_HSL) {
        if (!nd->vp_hsl_on) return false;
        v[0] = nd->vp_hue; v[1] = nd->vp_sat; v[2] = nd->vp_light;
        return fabsf(v[0]) > 0.004f || fabsf(v[1]) > 0.004f || fabsf(v[2]) > 0.004f;
    }
    if (nd->proc_type == RATA_VPROC_CURVE) {
        if (!nd->vp_curve.enabled || nd->vp_curve.num_pts < 2) return false;
        fx->curve[0] = nd->vp_curve;
        for (int i = 0; i <= 255; ++i) {
            if (fabsf(rata_eq_eval(&nd->vp_curve, (float)i / 255.0f) - (float)i) > 0.01f) return true;
        }
        return false;
    }
    const RataFxDef* def = rata_fx_def_video(nd->proc_type);
    if (!def || !nd->fx.on || rata_vproc_is_analyzer(nd->proc_type)) return false;
    const RataFxSettings* s = &nd->fx;
    for (int i = 0; i < def->n_params && i < RATA_FX_MAX_PARAMS; ++i) v[i] = s->val[i];
    int mix_idx = -1;
    for (int i = 0; i < def->n_params; ++i) if (strcmp(def->params[i].key, "mix") == 0) mix_idx = i;
    if (mix_idx >= 0 && v[mix_idx] <= 0.001f) return false;

    switch (nd->proc_type) {
    case RATA_VPROC_COLOR: {
        bool neutral = true;
        for (int c = 0; c < def->n_curves; ++c) {
            fx->curve[c] = s->curve[c];
            if (!rata_fx_curve_is_default(&s->curve[c], def->curves[c].kind)) neutral = false;
        }
        if (nd->vc_lut_path[0] && v[RATA_VCC_LUT_MIX] > 0.001f) fx->lut = rata_lut_load(nd->vc_lut_path);
        if (fx->lut) return true;
        /* controls that do nothing by themselves do not count */
        float keep[4] = { v[RATA_VCC_LUT_POS], v[RATA_VCC_LUT_MIX], v[RATA_VCC_SH_RANGE], v[RATA_VCC_HL_RANGE] };
        v[RATA_VCC_LUT_POS] = def->params[RATA_VCC_LUT_POS].def;
        v[RATA_VCC_LUT_MIX] = def->params[RATA_VCC_LUT_MIX].def;
        v[RATA_VCC_SH_RANGE] = def->params[RATA_VCC_SH_RANGE].def;
        v[RATA_VCC_HL_RANGE] = def->params[RATA_VCC_HL_RANGE].def;
        neutral = neutral && params_neutral(def, v, mix_idx);
        v[RATA_VCC_LUT_POS] = keep[0]; v[RATA_VCC_LUT_MIX] = keep[1];
        v[RATA_VCC_SH_RANGE] = keep[2]; v[RATA_VCC_HL_RANGE] = keep[3];
        return !neutral;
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

bool rata_vfx_writes_alpha(const RataVideoFx* fx) {
    if (fx->type == RATA_VPROC_KEYER) {
        return lroundf(fx->v[RATA_VKY_VIEW]) == RATA_VKY_VIEW_COMPOSITE && fx->v[RATA_VKY_BG] < 0.5f;
    }
    return fx->type == RATA_VPROC_TRANSFORM && lroundf(fx->v[RATA_VTR_EDGE]) == RATA_VTR_EDGE_TRANSPARENT;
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

/* Constants by processor (k[row][xyzw]):
   HSL        0: hue / 60, saturation, lightness
   Color      0: saturation, vibrance, hue rotation, limited range   1: any hue curve, luma-sat curve, mix, cross-channel stage on
              2: sat-sat curve, luma-luma curve, mixer on, LUT kind (0 none, 1 1D, 2 3D)
              3-5: mixer rows; 3.w LUT before grading, 4.w LUT mix    6: LUT domain low, size   7: 1 / domain span
              8-9: camera colours into the frame's (m00 m01 m10 | m11 m20 m21; each row adds up to 1), 8.w camera log on
   Keyer      0: mode, key hue, min saturation, hue width   1: hue softness, luma low, high, softness
              2: saturation softness, matte clip black, 1 / (white - black), invert
              3: 1 / matte gamma, spill, spill hue width, view   4: colour background, mix, shape on, shape inverted
              5: background RGB   6: key chroma direction   7: shape centre (box pixels), cos, sin
              8: shape half size, corner radii   9: 1 / edge width
   Stylize    0: glow, vignette, its start, its width   1: its exponent, its y scale, grain, grain colour
              2: 1 / grain size, pixel block, posterize levels, scanlines   3: scanline spacing, aberration (fraction), 1 / block
   Transform  0: inverse matrix   1: offset, edge mode */
void rata_vfx_cam_consts(const RataVideoFx* fx, bool bt2020, RataVfxK* out) {
    float (*k)[4] = out->k, m[9];
    const int cam = cam_of(fx);
    k[8][3] = cam ? 1.0f : 0.0f;
    if (!cam) return;
    rata_camlog_matrix(cam, bt2020, m);
    k[8][0] = m[0]; k[8][1] = m[1]; k[8][2] = m[3];
    k[9][0] = m[4]; k[9][1] = m[6]; k[9][2] = m[7];
}

/* The camera's log of c into the frame; with tone, through the tone stage too */
static inline void cam_in(const RataVfxTab* t, const float (*k)[4], float c[3], bool tone) {
    float l[3], o[3];
    for (int q = 0; q < 3; ++q) l[q] = tab_lin(t->t[RATA_VFX_TAB_CAM_R + q], c[q]);
    o[0] = k[8][0] * l[0] + k[8][1] * l[1] + (1.0f - k[8][0] - k[8][1]) * l[2];
    o[1] = k[8][2] * l[0] + k[9][0] * l[1] + (1.0f - k[8][2] - k[9][0]) * l[2];
    o[2] = k[9][1] * l[0] + k[9][2] * l[1] + (1.0f - k[9][1] - k[9][2]) * l[2];
    for (int q = 0; q < 3; ++q) c[q] = tab_lin(t->t[tone ? RATA_VFX_TAB_CAM_TONE_R + q : RATA_VFX_TAB_CAM_OUT], rata_camlog_u(o[q]));
}

void rata_vfx_consts(const RataVideoFx* fx, float bw, float bh, RataVfxK* out) {
    float (*k)[4] = out->k;
    const float* v = fx->v;
    float sc = bh / 1080.0f;
    memset(out, 0, sizeof(*out));
    switch ((int)fx->type) {
    case RATA_VPROC_HSL:
        k[0][0] = v[0] / 60.0f; k[0][1] = v[1] * 0.01f; k[0][2] = v[2] * 0.01f;
        break;
    case RATA_VPROC_COLOR: {
        k[0][0] = 1.0f + v[RATA_VCC_SAT] * 0.01f;
        k[0][1] = v[RATA_VCC_VIBRANCE] * 0.01f;
        k[0][2] = v[RATA_VCC_HUE];
        k[0][3] = v[RATA_VCC_RANGE] >= 0.5f ? 1.0f : 0.0f;
        bool hue = !rata_fx_curve_is_default(&fx->curve[RATA_VCC_C_HUE_SAT], RATA_FXC_HUE) ||
                   !rata_fx_curve_is_default(&fx->curve[RATA_VCC_C_HUE_HUE], RATA_FXC_HUE) ||
                   !rata_fx_curve_is_default(&fx->curve[RATA_VCC_C_HUE_LUMA], RATA_FXC_HUE);
        bool ls = !rata_fx_curve_is_default(&fx->curve[RATA_VCC_C_LUMA_SAT], RATA_FXC_LUMA);
        bool ss = !rata_fx_curve_is_default(&fx->curve[RATA_VCC_C_SAT_SAT], RATA_FXC_LUMA);
        bool ll = !rata_fx_curve_is_default(&fx->curve[RATA_VCC_C_LUMA_LUMA], RATA_FXC_LUMA);
        bool mx = false;
        for (int i = 0; i < 9; ++i) {
            float m = v[RATA_VCC_MIX_RR + i] * 0.01f;
            k[3 + i / 3][i % 3] = m;
            if (fabsf(m - (i % 4 == 0 ? 1.0f : 0.0f)) > 1e-5f) mx = true;
        }
        k[1][0] = hue ? 1.0f : 0.0f;
        k[1][1] = ls ? 1.0f : 0.0f;
        k[1][2] = clamp01(v[RATA_VCC_MIX] * 0.01f);
        k[1][3] = (hue || ls || ss || ll || mx || fabsf(k[0][0] - 1.0f) > 1e-4f || fabsf(k[0][1]) > 1e-4f ||
                   fabsf(k[0][2]) > 1e-3f || k[0][3] > 0.5f) ? 1.0f : 0.0f;
        k[2][0] = ss ? 1.0f : 0.0f;
        k[2][1] = ll ? 1.0f : 0.0f;
        k[2][2] = mx ? 1.0f : 0.0f;
        if (cam_of(fx)) rata_vfx_cam_consts(fx, false, out);
        const RataLut* l = rata_lut_get(fx->lut);
        if (l) {
            k[2][3] = l->is_1d ? 1.0f : 2.0f;
            k[3][3] = v[RATA_VCC_LUT_POS] < 0.5f ? 1.0f : 0.0f;
            k[4][3] = clamp01(v[RATA_VCC_LUT_MIX] * 0.01f);
            for (int i = 0; i < 3; ++i) { k[6][i] = l->lo[i]; k[7][i] = 1.0f / (l->hi[i] - l->lo[i]); }
            k[6][3] = (float)l->n;
        }
        break;
    }
    case RATA_VPROC_KEYER: {
        k[0][0] = (float)lroundf(v[RATA_VKY_MODE]);
        k[0][1] = v[RATA_VKY_KEY_HUE];
        k[0][2] = v[RATA_VKY_KEY_SAT] * 0.01f;
        k[0][3] = v[RATA_VKY_TOLERANCE];
        k[1][0] = v[RATA_VKY_SOFTNESS];
        k[1][1] = v[RATA_VKY_LUMA_LOW] * 0.01f;
        k[1][2] = v[RATA_VKY_LUMA_HIGH] * 0.01f;
        k[1][3] = v[RATA_VKY_LUMA_SOFT] * 0.01f;
        k[2][0] = v[RATA_VKY_SAT_SOFT] * 0.01f;
        float cb = clamp01(v[RATA_VKY_CLIP_BLACK] * 0.01f), cw = clamp01(v[RATA_VKY_CLIP_WHITE] * 0.01f);
        k[2][1] = cb;
        k[2][2] = 1.0f / (cw > cb + 0.001f ? cw - cb : 0.001f);
        k[2][3] = v[RATA_VKY_INVERT] >= 0.5f ? 1.0f : 0.0f;
        k[3][0] = 1.0f / clampf(v[RATA_VKY_MATTE_GAMMA], 0.05f, 20.0f);
        k[3][1] = k[0][0] < 0.5f ? v[RATA_VKY_SPILL] * 0.01f : 0.0f;
        k[3][2] = v[RATA_VKY_SPILL_RANGE];
        k[3][3] = (float)lroundf(v[RATA_VKY_VIEW]);
        k[4][0] = v[RATA_VKY_BG] >= 0.5f ? 1.0f : 0.0f;
        k[4][1] = clamp01(v[RATA_VKY_MIX] * 0.01f);
        k[4][2] = v[RATA_VKY_SHAPE] >= 0.5f ? 1.0f : 0.0f;
        k[4][3] = v[RATA_VKY_SHAPE_INVERT] >= 0.5f ? 1.0f : 0.0f;
        k[5][0] = v[RATA_VKY_BG_R] / 255.0f; k[5][1] = v[RATA_VKY_BG_G] / 255.0f; k[5][2] = v[RATA_VKY_BG_B] / 255.0f;
        key_chroma_dir(v[RATA_VKY_KEY_HUE], k[6]);
        float a = v[RATA_VKY_SHAPE_ROT] * (float)M_PI / 180.0f;
        k[7][0] = bw * (0.5f + v[RATA_VKY_SHAPE_X] * 0.01f);
        k[7][1] = bh * (0.5f - v[RATA_VKY_SHAPE_Y] * 0.01f);
        k[7][2] = cosf(a); k[7][3] = sinf(a);
        /* Corners stay round in pixels while they are small and become the ellipse at 100 % */
        float hw = 0.005f * v[RATA_VKY_SHAPE_W] * bh, hh = 0.005f * v[RATA_VKY_SHAPE_H] * bh;
        float rd = clamp01(v[RATA_VKY_SHAPE_ROUND] * 0.01f), mn = minf2(hw, hh);
        k[8][0] = hw; k[8][1] = hh;
        k[8][2] = maxf2(rd * ((1.0f - rd) * mn + rd * hw), 1e-3f);
        k[8][3] = maxf2(rd * ((1.0f - rd) * mn + rd * hh), 1e-3f);
        k[9][0] = 1.0f / (1.0f + v[RATA_VKY_SHAPE_FEATHER] * sc);
        break;
    }
    case RATA_VPROC_STYLIZE: {
        float rnd = clampf(v[RATA_VST_VIG_ROUND] * 0.01f, -1.0f, 1.0f), ca = v[RATA_VST_CA] * sc;
        int   blk = (int)roundf(v[RATA_VST_PIXELATE] * sc);
        k[0][0] = v[RATA_VST_GLOW] * 0.01f;
        k[0][1] = v[RATA_VST_VIGNETTE] * 0.01f;
        k[0][2] = 0.3f + 1.2f * clamp01(v[RATA_VST_VIG_SIZE] * 0.01f);
        k[0][3] = 0.05f + 1.2f * clamp01(v[RATA_VST_VIG_FEATHER] * 0.01f);
        k[1][0] = 2.0f + (rnd < 0.0f ? -rnd * 6.0f : 0.0f);
        k[1][1] = 1.0f + (rnd > 0.0f ? rnd * (bh / bw - 1.0f) : 0.0f);
        k[1][2] = v[RATA_VST_GRAIN] * 0.01f;
        k[1][3] = clamp01(v[RATA_VST_GRAIN_COLOR] * 0.01f);
        k[2][0] = 1.0f / maxf2(1.0f, v[RATA_VST_GRAIN_SIZE] * sc);
        k[2][1] = blk >= 2 ? (float)blk : 0.0f;
        k[2][2] = v[RATA_VST_POSTERIZE];
        k[2][3] = clamp01(v[RATA_VST_SCANLINES] * 0.01f);
        k[3][0] = maxf2(1.0f, v[RATA_VST_SCAN_SPACING] * sc);
        k[3][1] = fabsf(ca) > 0.05f ? ca / sqrtf(0.25f * (bw * bw + bh * bh)) : 0.0f;
        k[3][2] = blk >= 2 ? 1.0f / (float)blk : 1.0f;
        break;
    }
    case RATA_VPROC_TRANSFORM:
        rata_vfx_transform_matrix(fx, bw / bh, k[0], k[1]);
        k[1][2] = (float)lroundf(v[RATA_VTR_EDGE]);
        break;
    default: break;
    }
}

/* ---------------------------------------------------------------------------------------------
   Separable building blocks (packed float RGBA; vertical passes work on whole rows)
   --------------------------------------------------------------------------------------------- */

static void premul(float* px, size_t n) {
    for (size_t i = 0; i < n; ++i, px += 4) { px[0] *= px[3]; px[1] *= px[3]; px[2] *= px[3]; }
}
static void unpremul(float* px, size_t n) {
    for (size_t i = 0; i < n; ++i, px += 4) {
        float k = px[3] > 1e-5f ? 1.0f / px[3] : 0.0f;
        px[0] *= k; px[1] *= k; px[2] *= k;
    }
}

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

static void box_h(const float* in, float* out, int w, int r) {
    double acc[4] = { 0, 0, 0, 0 };
    float  inv = 1.0f / (float)(2 * r + 1);
    for (int k = -r; k <= r; ++k) {
        int j = k < 0 ? 0 : (k >= w ? w - 1 : k);
        for (int c = 0; c < 4; ++c) acc[c] += in[j * 4 + c];
    }
    for (int i = 0; i < w; ++i) {
        int a = i + r + 1 >= w ? w - 1 : i + r + 1, b = i - r < 0 ? 0 : i - r;
        for (int c = 0; c < 4; ++c) {
            out[i * 4 + c] = (float)acc[c] * inv;
            acc[c] += (double)in[a * 4 + c] - (double)in[b * 4 + c];
        }
    }
}

static void box_v(const float* in, float* out, int w, int h, int r, float* acc) {
    size_t n = (size_t)w * 4u;
    float  inv = 1.0f / (float)(2 * r + 1);
    memset(acc, 0, n * sizeof(float));
    for (int k = -r; k <= r; ++k) {
        const float* s = in + n * (size_t)(k < 0 ? 0 : (k >= h ? h - 1 : k));
        for (size_t i = 0; i < n; ++i) acc[i] += s[i];
    }
    for (int y = 0; y < h; ++y) {
        const float* a = in + n * (size_t)(y + r + 1 >= h ? h - 1 : y + r + 1);
        const float* b = in + n * (size_t)(y - r < 0 ? 0 : y - r);
        float* d = out + n * (size_t)y;
        for (size_t i = 0; i < n; ++i) { d[i] = acc[i] * inv; acc[i] += a[i] - b[i]; }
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

static void conv_h(const float* in, float* out, int w, const float* k, int r) {
    memset(out, 0, (size_t)w * 4u * sizeof(float));
    for (int i = 0; i < w; ++i) {
        for (int o = -r; o <= r; ++o) {
            int j = i + o;
            j = j < 0 ? 0 : (j >= w ? w - 1 : j);
            for (int c = 0; c < 4; ++c) out[i * 4 + c] += k[o + r] * in[j * 4 + c];
        }
    }
}

static void conv_v(const float* in, float* out, int w, int h, const float* k, int r) {
    size_t n = (size_t)w * 4u;
    for (int y = 0; y < h; ++y) {
        float* d = out + n * (size_t)y;
        memset(d, 0, n * sizeof(float));
        for (int o = -r; o <= r; ++o) {
            int j = y + o;
            j = j < 0 ? 0 : (j >= h ? h - 1 : j);
            const float* s = in + n * (size_t)j;
            float kk = k[o + r];
            for (size_t i = 0; i < n; ++i) d[i] += kk * s[i];
        }
    }
}

/* Gaussian blur with separate horizontal / vertical sigma, in place: exact kernel below sigma
   2.5, three box passes above */
static void blur2d(float* px, int w, int h, float sx, float sy) {
    size_t n = (size_t)w * 4u;
    float* t = scratch(SB_COPY, n * (size_t)h);
    float* line = scratch(SB_LINE, n);
    if (!t || !line) return;
    float kern[17];
    int rb[3];
    if (sx >= 0.3f && sx < 2.5f) {
        int r = gauss_kernel(sx, kern);
        for (int y = 0; y < h; ++y) {
            memcpy(line, px + n * (size_t)y, n * sizeof(float));
            conv_h(line, px + n * (size_t)y, w, kern, r);
        }
    } else if (sx >= 2.5f) {
        gauss_boxes(sx, rb);
        for (int y = 0; y < h; ++y) {
            for (int p = 0; p < 3; ++p) {
                memcpy(line, px + n * (size_t)y, n * sizeof(float));
                box_h(line, px + n * (size_t)y, w, rb[p]);
            }
        }
    }
    if (sy >= 0.3f && sy < 2.5f) {
        int r = gauss_kernel(sy, kern);
        memcpy(t, px, n * (size_t)h * sizeof(float));
        conv_v(t, px, w, h, kern, r);
    } else if (sy >= 2.5f) {
        gauss_boxes(sy, rb);
        for (int p = 0; p < 3; ++p) {
            memcpy(t, px, n * (size_t)h * sizeof(float));
            box_v(t, px, w, h, rb[p], line);
        }
    }
}

/* Blurred copy of the colours for clarity, sharpen: transparent pixels do not count */
static float* blurred_copy(const float* px, int w, int h, float s, bool alpha) {
    size_t n = (size_t)w * (size_t)h;
    float* aux = scratch(SB_AUX, n * 4u);
    if (!aux) return NULL;
    memcpy(aux, px, n * 4u * sizeof(float));
    if (alpha) premul(aux, n);
    blur2d(aux, w, h, s, s);
    if (alpha) unpremul(aux, n);
    return aux;
}

/* Running min / max over 2r+1 values (van Herk / Gil-Werman); g, hb hold n + 2r values */
static void minmax_line(float* v, int n, int step, int r, bool is_max, float* g, float* hb) {
    int k = 2 * r + 1, len = n + 2 * r;
    for (int i = 0; i < len; ++i) {
        int j = i - r;
        j = j < 0 ? 0 : (j >= n ? n - 1 : j);
        g[i] = hb[i] = v[(size_t)j * (size_t)step];
    }
    for (int i = 1; i < len; ++i) if (i % k) g[i] = is_max ? maxf2(g[i], g[i - 1]) : minf2(g[i], g[i - 1]);
    for (int i = len - 2; i >= 0; --i) if ((i + 1) % k) hb[i] = is_max ? maxf2(hb[i], hb[i + 1]) : minf2(hb[i], hb[i + 1]);
    for (int i = 0; i < n; ++i) v[(size_t)i * (size_t)step] = is_max ? maxf2(g[i + 2 * r], hb[i]) : minf2(g[i + 2 * r], hb[i]);
}

/* Edge-preserving smoothing along lines (one direction per call) */
static void bilateral_line(const float* in, float* out, int n, int step, int r, const float* ws, float inv2, float k) {
    for (int i = 0; i < n; ++i) {
        const float* c = in + i * 4;
        float acc[3] = { 0, 0, 0 }, wsum = 0.0f;
        for (int o = -r; o <= r; ++o) {
            int j = i + o;
            j = j < 0 ? 0 : (j >= n ? n - 1 : j);
            const float* q = in + j * 4;
            float d = maxf2(fabsf(q[0] - c[0]), maxf2(fabsf(q[1] - c[1]), fabsf(q[2] - c[2])));
            float wgt = ws[o + r] * expf(-d * d * inv2);
            acc[0] += wgt * q[0]; acc[1] += wgt * q[1]; acc[2] += wgt * q[2];
            wsum += wgt;
        }
        float* p = out + (size_t)i * (size_t)step;
        for (int ch = 0; ch < 3; ++ch) p[ch] = c[ch] + k * (acc[ch] / wsum - c[ch]);
        p[3] = c[3];
    }
}

static void bilateral2d(float* px, int w, int h, int r, float sigma_r, float k) {
    if (r < 1) return;
    if (r > 16) r = 16;
    float ws[33], ss = 0.5f * (float)r + 0.5f, inv2 = 1.0f / (2.0f * sigma_r * sigma_r);
    for (int o = -r; o <= r; ++o) ws[o + r] = expf(-(float)(o * o) / (2.0f * ss * ss));
    float* line = scratch(SB_LINE, (size_t)(w > h ? w : h) * 4u);
    if (!line) return;
    for (int y = 0; y < h; ++y) {
        float* p = px + (size_t)y * (size_t)w * 4u;
        memcpy(line, p, (size_t)w * 4u * sizeof(float));
        bilateral_line(line, p, w, 4, r, ws, inv2, k);
    }
    for (int x = 0; x < w; ++x) {
        float* p = px + (size_t)x * 4u;
        for (int y = 0; y < h; ++y) memcpy(line + y * 4, p + (size_t)y * (size_t)w * 4u, 4u * sizeof(float));
        bilateral_line(line, p, h, w * 4, r, ws, inv2, k);
    }
}

/* Bilinear sample with clamped edges */
static inline void sample_bl(const float* px, int w, int h, float x, float y, float out[4]) {
    x = clampf(x - 0.5f, 0.0f, (float)(w - 1));
    y = clampf(y - 0.5f, 0.0f, (float)(h - 1));
    int x0 = (int)x, y0 = (int)y;
    int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
    float fx = x - (float)x0, fy = y - (float)y0;
    const float* r0 = px + (size_t)y0 * (size_t)w * 4u;
    const float* r1 = px + (size_t)y1 * (size_t)w * 4u;
    for (int i = 0; i < 4; ++i) {
        float t0 = r0[x0 * 4 + i] + fx * (r0[x1 * 4 + i] - r0[x0 * 4 + i]);
        float t1 = r1[x0 * 4 + i] + fx * (r1[x1 * 4 + i] - r1[x0 * 4 + i]);
        out[i] = t0 + fy * (t1 - t0);
    }
}

/* Catmull-Rom weights of the texels -1 .. 2 around fraction f */
static inline void cubic_w(float f, float w[4]) {
    w[0] = f * (-0.5f + f * (1.0f - 0.5f * f));
    w[1] = 1.0f + f * f * (-2.5f + 1.5f * f);
    w[2] = f * (0.5f + f * (2.0f - 1.5f * f));
    w[3] = f * f * (-0.5f + 0.5f * f);
}

/* Bicubic sample with clamped edges; straight alpha in and out */
static inline void sample_bc(const float* px, int w, int h, float x, float y, bool alpha, float out[4]) {
    x -= 0.5f; y -= 0.5f;
    float bx = floorf(x), by = floorf(y), wx[4], wy[4];
    int x0 = (int)bx, y0 = (int)by;
    cubic_w(x - bx, wx);
    cubic_w(y - by, wy);
    float acc[4] = { 0, 0, 0, 0 };
    for (int j = 0; j < 4; ++j) {
        int yy = y0 - 1 + j;
        yy = yy < 0 ? 0 : (yy >= h ? h - 1 : yy);
        for (int i = 0; i < 4; ++i) {
            int xx = x0 - 1 + i;
            xx = xx < 0 ? 0 : (xx >= w ? w - 1 : xx);
            const float* s = px + ((size_t)yy * (size_t)w + (size_t)xx) * 4u;
            float k = wx[i] * wy[j], ka = alpha ? k * s[3] : k;
            acc[0] += ka * s[0]; acc[1] += ka * s[1]; acc[2] += ka * s[2]; acc[3] += k * s[3];
        }
    }
    float u = alpha ? (acc[3] > 1e-5f ? 1.0f / acc[3] : 0.0f) : 1.0f;
    for (int c = 0; c < 3; ++c) out[c] = clamp01(acc[c] * u);
    out[3] = clamp01(acc[3]);
}

static float* keep_orig(const float* px, int w, int h, float mix) {
    if (mix >= 0.9999f) return NULL;
    size_t n = (size_t)w * (size_t)h * 4u;
    float* o = scratch(SB_ORIG, n);
    if (o) memcpy(o, px, n * sizeof(float));
    return o;
}
static void mix_back(float* px, const float* orig, int w, int h, float m) {
    if (!orig) return;
    for (size_t i = 0, n = (size_t)w * (size_t)h * 4u; i < n; ++i) px[i] = orig[i] + m * (px[i] - orig[i]);
}

/* ---------------------------------------------------------------------------------------------
   Processors
   --------------------------------------------------------------------------------------------- */

static inline float hsl_hue2rgb(float p, float q, float t) {
    if (t < 0.0f) t += 1.0f;
    if (t > 1.0f) t -= 1.0f;
    if (t < 1.0f / 6.0f) return p + (q - p) * 6.0f * t;
    if (t < 0.5f)        return q;
    if (t < 2.0f / 3.0f) return p + (q - p) * (2.0f / 3.0f - t) * 6.0f;
    return p;
}

static void run_hsl(const RataVfxK* kk, float* p, size_t n) {
    float h_shift = kk->k[0][0], s_k = kk->k[0][1], lt = kk->k[0][2];
    for (size_t i = 0; i < n; ++i, p += 4) {
        float r = p[0], g = p[1], b = p[2];
        float mx = maxf2(r, maxf2(g, b)), mn = minf2(r, minf2(g, b)), d = mx - mn;
        if (d > 1e-5f) {
            float l = 0.5f * (mx + mn);
            float s = (l > 0.5f) ? (d / (2.0f - mx - mn)) : (d / (mx + mn));
            float h6;
            if (mx == r)      h6 = (g - b) / d + (g < b ? 6.0f : 0.0f);
            else if (mx == g) h6 = (b - r) / d + 2.0f;
            else              h6 = (r - g) / d + 4.0f;
            h6 += h_shift;
            h6 -= 6.0f * floorf(h6 / 6.0f);
            s = clamp01(s_k < 0.0f ? s * (1.0f + s_k) : s + (1.0f - s) * s_k);
            float q = (l < 0.5f) ? (l * (1.0f + s)) : (l + s - l * s), pp = 2.0f * l - q, hn = h6 * (1.0f / 6.0f);
            r = hsl_hue2rgb(pp, q, hn + 1.0f / 3.0f);
            g = hsl_hue2rgb(pp, q, hn);
            b = hsl_hue2rgb(pp, q, hn - 1.0f / 3.0f);
        }
        if (lt > 0.0f) { r += (1.0f - r) * lt; g += (1.0f - g) * lt; b += (1.0f - b) * lt; }
        else if (lt < 0.0f) { float f = maxf2(1.0f + lt, 0.0f); r *= f; g *= f; b *= f; }
        p[0] = clamp01(r); p[1] = clamp01(g); p[2] = clamp01(b);
    }
}

/* LUT of a colour (tetrahedral interpolation), mixed with its input */
static inline void apply_lut(const RataLut* l, const RataVfxTab* t, const RataVfxK* kk, float c[3]) {
    float u[3], o[3], m = kk->k[4][3];
    for (int i = 0; i < 3; ++i) u[i] = clamp01((c[i] - kk->k[6][i]) * kk->k[7][i]);
    if (l->is_1d) {
        for (int i = 0; i < 3; ++i) o[i] = tab_lin(t->t[RATA_VFX_TAB_LUT_R + i], u[i]);
    } else {
        int   n = l->n, b[3];
        float f[3];
        for (int i = 0; i < 3; ++i) {
            float s = u[i] * (float)(n - 1);
            b[i] = (int)s;
            if (b[i] > n - 2) b[i] = n - 2;
            f[i] = s - (float)b[i];
        }
        size_t st[3] = { 3u, 3u * (size_t)n, 3u * (size_t)n * (size_t)n };
        const float* c0 = l->rgb + (size_t)b[0] * st[0] + (size_t)b[1] * st[1] + (size_t)b[2] * st[2];
        /* axes from the largest fraction to the smallest */
        int hi = f[0] >= f[1] ? (f[0] >= f[2] ? 0 : 2) : (f[1] >= f[2] ? 1 : 2);
        int lo = f[0] < f[1] ? (f[0] < f[2] ? 0 : 2) : (f[1] < f[2] ? 1 : 2);
        int md = 3 - hi - lo;
        const float* c1 = c0 + st[hi];
        const float* c2 = c1 + st[md];
        const float* c3 = c2 + st[lo];
        for (int i = 0; i < 3; ++i) {
            o[i] = c0[i] * (1.0f - f[hi]) + c1[i] * (f[hi] - f[md]) + c2[i] * (f[md] - f[lo]) + c3[i] * f[lo];
        }
    }
    for (int i = 0; i < 3; ++i) c[i] = clamp01(c[i] + m * (o[i] - c[i]));
}

static void hue_matrix(float deg, float m[9]) {
    float a = deg * (float)M_PI / 180.0f, cs = cosf(a), sn = sinf(a);
    m[0] = 0.213f + cs * 0.787f - sn * 0.213f; m[1] = 0.715f - cs * 0.715f - sn * 0.715f; m[2] = 0.072f - cs * 0.072f + sn * 0.928f;
    m[3] = 0.213f - cs * 0.213f + sn * 0.143f; m[4] = 0.715f + cs * 0.285f + sn * 0.140f; m[5] = 0.072f - cs * 0.072f - sn * 0.283f;
    m[6] = 0.213f - cs * 0.213f - sn * 0.787f; m[7] = 0.715f - cs * 0.715f + sn * 0.715f; m[8] = 0.072f + cs * 0.928f + sn * 0.072f;
}

#define CLAMP01V(x) ((x) > 0.0f ? ((x) < 1.0f ? (x) : 1.0f) : 0.0f)

/* color_rows without LUT and hue curves: the same steps over blocks of separate channels */
static void color_blocks(const RataVfxTab* t, const RataVfxK* kk, float* p, size_t n) {
    const float (*k)[4] = kk->k;
    bool  full = k[1][3] > 0.5f, mixer = k[2][2] > 0.5f, ss = k[2][0] > 0.5f, ls = k[1][1] > 0.5f, ll = k[2][1] > 0.5f;
    bool  vib = fabsf(k[0][1]) > 1e-4f, rot = fabsf(k[0][2]) > 1e-3f, cam = k[8][3] > 0.5f;
    float m[9], in[3][VFX_BLK], c[3][VFX_BLK], s[VFX_BLK], Y[VFX_BLK], sf[VFX_BLK], br[VFX_BLK], tb[VFX_BLK];
    float oa = k[0][3] > 0.5f ? 16.0f / 255.0f : 0.0f, ob = k[0][3] > 0.5f ? 219.0f / 255.0f : 1.0f, mix = k[1][2];
    const float cm[9] = { k[8][0], k[8][1], 1.0f - k[8][0] - k[8][1], k[8][2], k[9][0], 1.0f - k[8][2] - k[9][0],
                          k[9][1], k[9][2], 1.0f - k[9][1] - k[9][2] };
    hue_matrix(k[0][2], m);
    for (size_t done = 0; done < n; done += VFX_BLK, p += VFX_BLK * 4) {
        int nb = n - done < VFX_BLK ? (int)(n - done) : VFX_BLK;
        for (int i = 0; i < nb; ++i) { in[0][i] = p[i * 4]; in[1][i] = p[i * 4 + 1]; in[2][i] = p[i * 4 + 2]; }
        if (cam) {
            /* the camera's log into the frame (cam_in), a block at a time; s, Y and sf are free until the
               cross-channel stage */
            float* restrict u[3] = { s, Y, sf };
            for (int q = 0; q < 3; ++q) tab_block(t->t[RATA_VFX_TAB_CAM_R + q], in[q], c[q], nb);
            for (int i = 0; i < nb; ++i) {
                const float l0 = c[0][i], l1 = c[1][i], l2 = c[2][i];
                const float o0 = cm[0] * l0 + cm[1] * l1 + cm[2] * l2;
                const float o1 = cm[3] * l0 + cm[4] * l1 + cm[5] * l2;
                const float o2 = cm[6] * l0 + cm[7] * l1 + cm[8] * l2;
                u[0][i] = o0 > 0.0f ? o0 / (o0 + RATA_CAMLOG_K) : 0.0f;
                u[1][i] = o1 > 0.0f ? o1 / (o1 + RATA_CAMLOG_K) : 0.0f;
                u[2][i] = o2 > 0.0f ? o2 / (o2 + RATA_CAMLOG_K) : 0.0f;
            }
            for (int q = 0; q < 3; ++q) tab_block(t->t[RATA_VFX_TAB_CAM_TONE_R + q], u[q], c[q], nb);
        } else {
            for (int q = 0; q < 3; ++q) tab_block(t->t[RATA_VFX_TAB_R + q], in[q], c[q], nb);
        }
        float* restrict R = c[0], * restrict G = c[1], * restrict B = c[2];
        if (full) {
            if (mixer) {
                for (int i = 0; i < nb; ++i) {
                    float r = k[3][0] * R[i] + k[3][1] * G[i] + k[3][2] * B[i];
                    float g = k[4][0] * R[i] + k[4][1] * G[i] + k[4][2] * B[i];
                    float b = k[5][0] * R[i] + k[5][1] * G[i] + k[5][2] * B[i];
                    R[i] = CLAMP01V(r); G[i] = CLAMP01V(g); B[i] = CLAMP01V(b);
                }
            }
            for (int i = 0; i < nb; ++i) { sf[i] = k[0][0]; br[i] = 1.0f; Y[i] = 0.2126f * R[i] + 0.7152f * G[i] + 0.0722f * B[i]; }
            if (ss || vib) {
                for (int i = 0; i < nb; ++i) {
                    float mx = R[i] > G[i] ? R[i] : G[i], mn = R[i] < G[i] ? R[i] : G[i];
                    mx = mx > B[i] ? mx : B[i];
                    mn = mn < B[i] ? mn : B[i];
                    s[i] = (mx - mn) / (mx > 1e-6f ? mx : 1.0f);
                }
                if (ss)  { tab_block(t->t[RATA_VFX_TAB_SAT_SAT], s, tb, nb); for (int i = 0; i < nb; ++i) sf[i] *= 1.0f + tb[i]; }
                if (vib) { float vb = k[0][1]; for (int i = 0; i < nb; ++i) sf[i] *= 1.0f + vb * (1.0f - s[i]); }
            }
            if (ls) { tab_block(t->t[RATA_VFX_TAB_LUMA_SAT], Y, tb, nb);  for (int i = 0; i < nb; ++i) sf[i] *= 1.0f + tb[i]; }
            if (ll) { tab_block(t->t[RATA_VFX_TAB_LUMA_LUMA], Y, tb, nb); for (int i = 0; i < nb; ++i) br[i] *= 1.0f + tb[i]; }
            if (rot) {
                for (int i = 0; i < nb; ++i) {
                    float r = m[0] * R[i] + m[1] * G[i] + m[2] * B[i];
                    float g = m[3] * R[i] + m[4] * G[i] + m[5] * B[i];
                    float b = m[6] * R[i] + m[7] * G[i] + m[8] * B[i];
                    R[i] = r; G[i] = g; B[i] = b;
                    Y[i] = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                }
            }
            for (int i = 0; i < nb; ++i) {
                float a = br[i] > 0.0f ? br[i] : 0.0f, e = sf[i] > 0.0f ? sf[i] : 0.0f, y = Y[i];
                float r = a * (y + (R[i] - y) * e), g = a * (y + (G[i] - y) * e), b = a * (y + (B[i] - y) * e);
                R[i] = CLAMP01V(r); G[i] = CLAMP01V(g); B[i] = CLAMP01V(b);
            }
        }
        for (int i = 0; i < nb; ++i) {
            p[i * 4]     = in[0][i] + mix * (oa + R[i] * ob - in[0][i]);
            p[i * 4 + 1] = in[1][i] + mix * (oa + G[i] * ob - in[1][i]);
            p[i * 4 + 2] = in[2][i] + mix * (oa + B[i] * ob - in[2][i]);
        }
    }
}

typedef struct ColorJob { const RataVideoFx* fx; const RataVfxTab* t; const RataVfxK* kk; float* px; size_t w; } ColorJob;

static void color_rows(void* ctx, int y0, int y1) {
    const ColorJob* j = (const ColorJob*)ctx;
    const RataVideoFx* fx = j->fx;
    const RataVfxTab* t = j->t;
    const RataVfxK* kk = j->kk;
    float* p = j->px + (size_t)y0 * j->w * 4u;
    size_t n = (size_t)(y1 - y0) * j->w;
    if (kk->k[2][3] <= 0.5f && !(kk->k[1][3] > 0.5f && kk->k[1][0] > 0.5f)) { color_blocks(t, kk, p, n); return; }
    const float (*k)[4] = kk->k;
    const RataLut* lut = k[2][3] > 0.5f ? rata_lut_get(fx->lut) : NULL;
    bool  lut_first = k[3][3] > 0.5f, hue = k[1][0] > 0.5f, ls = k[1][1] > 0.5f, ss = k[2][0] > 0.5f, ll = k[2][1] > 0.5f;
    bool  vib = fabsf(k[0][1]) > 1e-4f, need_hs = hue || vib || ss, rot = fabsf(k[0][2]) > 1e-3f;
    float mix = k[1][2], m0[9];
    hue_matrix(k[0][2], m0);
    for (size_t i = 0; i < n; ++i, p += 4) {
        float c[3] = { p[0], p[1], p[2] };
        const bool cam = k[8][3] > 0.5f, cam_tone = cam && !(lut && lut_first);
        if (cam) cam_in(t, k, c, cam_tone);
        if (lut && lut_first) apply_lut(lut, t, kk, c);
        if (!cam_tone) for (int q = 0; q < 3; ++q) c[q] = tab_lin(t->t[RATA_VFX_TAB_R + q], c[q]);
        if (k[1][3] > 0.5f) {
            float r = c[0], g = c[1], b = c[2];
            if (k[2][2] > 0.5f) {
                r = clamp01(k[3][0] * c[0] + k[3][1] * c[1] + k[3][2] * c[2]);
                g = clamp01(k[4][0] * c[0] + k[4][1] * c[1] + k[4][2] * c[2]);
                b = clamp01(k[5][0] * c[0] + k[5][1] * c[1] + k[5][2] * c[2]);
            }
            float sf = k[0][0], br = 1.0f;
            float mh[9];
            const float* m = m0;
            bool turn = rot;
            if (need_hs) {
                float s, h = hsv_hue(r, g, b, &s);
                if (hue) {
                    sf *= 1.0f + tab_hue(t->t[RATA_VFX_TAB_HUE_SAT], h) * s;
                    br *= 1.0f + tab_hue(t->t[RATA_VFX_TAB_HUE_LUMA], h) * s;
                    float dh = tab_hue(t->t[RATA_VFX_TAB_HUE_HUE], h) * 180.0f;
                    if (fabsf(dh) > 1e-3f) { hue_matrix(k[0][2] + dh, mh); m = mh; turn = true; }
                }
                if (ss)  sf *= 1.0f + tab_lin(t->t[RATA_VFX_TAB_SAT_SAT], s);
                if (vib) sf *= 1.0f + k[0][1] * (1.0f - s);
            }
            float Y = luma709(r, g, b);
            if (ls) sf *= 1.0f + tab_lin(t->t[RATA_VFX_TAB_LUMA_SAT], Y);
            if (ll) br *= 1.0f + tab_lin(t->t[RATA_VFX_TAB_LUMA_LUMA], Y);
            if (sf < 0.0f) sf = 0.0f;
            if (br < 0.0f) br = 0.0f;
            if (turn) {
                float r2 = m[0] * r + m[1] * g + m[2] * b;
                float g2 = m[3] * r + m[4] * g + m[5] * b;
                float b2 = m[6] * r + m[7] * g + m[8] * b;
                r = r2; g = g2; b = b2;
                Y = luma709(r, g, b);
            }
            c[0] = clamp01(br * (Y + (r - Y) * sf));
            c[1] = clamp01(br * (Y + (g - Y) * sf));
            c[2] = clamp01(br * (Y + (b - Y) * sf));
        }
        if (lut && !lut_first) apply_lut(lut, t, kk, c);
        for (int q = 0; q < 3; ++q) {
            if (k[0][3] > 0.5f) c[q] = 16.0f / 255.0f + c[q] * (219.0f / 255.0f);
            p[q] += mix * (c[q] - p[q]);
        }
    }
}

static void run_detail(const RataVideoFx* fx, float* px, int w, int h, float sc, bool alpha) {
    const float* v = fx->v;
    size_t n = (size_t)w * (size_t)h;
    float  mix = clamp01(v[RATA_VDT_MIX] * 0.01f);
    float* orig = keep_orig(px, w, h, mix);

    if (v[RATA_VDT_DENOISE] > 0.01f) {
        int r = (int)roundf(v[RATA_VDT_DN_RADIUS] * sc);
        bilateral2d(px, w, h, r < 1 ? 1 : r, maxf2(1.0f / 255.0f, v[RATA_VDT_DN_THRESH] * 0.01f), clamp01(v[RATA_VDT_DENOISE] * 0.01f));
    }
    if (v[RATA_VDT_BLUR] > 0.01f) {
        float s = 0.5f * v[RATA_VDT_BLUR] * sc, a = clampf(v[RATA_VDT_BLUR_ASPECT] * 0.01f, -1.0f, 1.0f);
        if (alpha) premul(px, n);
        blur2d(px, w, h, s * (1.0f + a), s * (1.0f - a));
        if (alpha) unpremul(px, n);
    }
    if (fabsf(v[RATA_VDT_CLARITY]) > 0.01f) {
        const float* a = blurred_copy(px, w, h, 0.5f * v[RATA_VDT_CL_RADIUS] * sc, alpha);
        float amt = v[RATA_VDT_CLARITY] * 0.01f;
        for (size_t i = 0; a && i < n; ++i) {
            float* p = px + i * 4u;
            float  y = 2.0f * luma709(p[0], p[1], p[2]) - 1.0f, k = maxf2(amt * (1.0f - y * y), -1.0f);
            for (int c = 0; c < 3; ++c) p[c] = clamp01(p[c] + k * (p[c] - a[i * 4u + (size_t)c]));
        }
    }
    if (v[RATA_VDT_SHARPEN] > 0.01f) {
        const float* a = blurred_copy(px, w, h, v[RATA_VDT_SH_RADIUS] * sc, alpha);
        float amt = v[RATA_VDT_SHARPEN] * 0.01f, th = v[RATA_VDT_SH_THRESH] / 255.0f;
        for (size_t i = 0; a && i < n; ++i) {
            float* p = px + i * 4u;
            for (int c = 0; c < 3; ++c) {
                float d = p[c] - a[i * 4u + (size_t)c], ad = maxf2(fabsf(d) - th, 0.0f);
                p[c] = clamp01(p[c] + amt * (d > 0.0f ? ad : -ad));
            }
        }
    }
    mix_back(px, orig, w, h, mix);
}

static inline float hue_dist_deg(float a, float b) {
    float d = fabsf(a - b);
    if (d >= 360.0f) d -= 360.0f;
    return d > 180.0f ? 360.0f - d : d;
}

/* Coverage of the rounded shape at a box pixel: signed distance to its edge over the edge width */
static inline float shape_cover(const float (*k)[4], float x, float y) {
    float dx = x - k[7][0], dy = y - k[7][1];
    float u = fabsf(k[7][2] * dx + k[7][3] * dy), v = fabsf(-k[7][3] * dx + k[7][2] * dy);
    float qx = u - (k[8][0] - k[8][2]), qy = v - (k[8][1] - k[8][3]), d;
    if (qx > 0.0f && qy > 0.0f) {
        float ex = qx / k[8][2], ey = qy / k[8][3];
        float k0 = sqrtf(ex * ex + ey * ey);
        float gx = ex / k[8][2], gy = ey / k[8][3];
        float k1 = sqrtf(gx * gx + gy * gy);
        d = k1 > 1e-9f ? k0 * (k0 - 1.0f) / k1 : -minf2(k[8][2], k[8][3]);
    } else {
        d = maxf2(u - k[8][0], v - k[8][1]);
    }
    float t = clamp01(0.5f - d * k[9][0]);
    return k[9][0] < 0.999f ? t * t * (3.0f - 2.0f * t) : t;
}

static void run_keyer(const RataVideoFx* fx, const RataVfxK* kk, const RataVfxArea* ar, float* px) {
    const float (*k)[4] = kk->k;
    const float* v = fx->v;
    int   w = ar->w, h = ar->h, mode = (int)k[0][0], view = (int)k[3][3];
    size_t n = (size_t)w * (size_t)h;
    float sc = (float)ar->bh / 1080.0f;
    bool  inv = k[2][3] > 0.5f, shape = k[4][2] > 0.5f, shinv = k[4][3] > 0.5f, bg = k[4][0] > 0.5f;

    /* The matte is built in its own plane: what came in keeps its alpha */
    float* mt = scratch(SB_AUX, n * 4u);
    if (!mt) return;
    for (size_t i = 0; i < n; ++i) {
        const float* p = px + i * 4u;
        float y = luma709(p[0], p[1], p[2]);
        float lt = smooth(k[1][1] - k[1][3], k[1][1], y) * (1.0f - smooth(k[1][2], k[1][2] + k[1][3], y)), a = lt;
        if (mode == RATA_VKY_MODE_CHROMA) {
            float s, hd = hue_dist_deg(hsv_hue(p[0], p[1], p[2], &s) * 360.0f, k[0][1]);
            a = 1.0f - (1.0f - smooth(k[0][3], k[0][3] + k[1][0], hd)) * smooth(k[0][2] - k[2][0], k[0][2] + k[2][0], s) * lt;
        } else if (mode == RATA_VKY_MODE_NONE) {
            a = 1.0f;
        }
        mt[i * 4u] = mt[i * 4u + 1u] = mt[i * 4u + 2u] = mt[i * 4u + 3u] = a;
    }
    int ch = (int)roundf(fabsf(v[RATA_VKY_CHOKE]) * sc);
    if (mode != RATA_VKY_MODE_NONE && ch > 0) {
        size_t ln = (size_t)(w > h ? w : h) + 2u * (size_t)ch;
        float* g = scratch(SB_LINE, 2u * ln);
        if (g) {
            bool grow = v[RATA_VKY_CHOKE] < 0.0f;
            for (int y = 0; y < h; ++y) minmax_line(mt + (size_t)y * (size_t)w * 4u + 3u, w, 4, ch, grow, g, g + ln);
            for (int x = 0; x < w; ++x) minmax_line(mt + (size_t)x * 4u + 3u, h, w * 4, ch, grow, g, g + ln);
        }
    }
    float fe = 0.5f * v[RATA_VKY_FEATHER] * sc;
    if (mode != RATA_VKY_MODE_NONE && fe > 0.3f) blur2d(mt, w, h, fe, fe);

    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            size_t i = (size_t)y * (size_t)w + (size_t)x;
            float* p = px + i * 4u;
            float  a = clamp01((mt[i * 4u + 3u] - k[2][1]) * k[2][2]);
            if (k[3][0] != 1.0f) a = powf(a, k[3][0]);
            if (inv) a = 1.0f - a;
            if (shape) {
                float s = shape_cover(k, (float)(ar->ox + x) + 0.5f, (float)(ar->oy + y) + 0.5f);
                a *= shinv ? 1.0f - s : s;
            }
            float c[3] = { p[0], p[1], p[2] }, oa = a * p[3];
            if (k[3][1] > 0.0f) {
                float s, hd = hue_dist_deg(hsv_hue(c[0], c[1], c[2], &s) * 360.0f, k[0][1]);
                float hw = 1.0f - smooth(0.5f * k[3][2], k[3][2], hd), Y = luma709(c[0], c[1], c[2]);
                float amt = (c[0] - Y) * k[6][0] + (c[1] - Y) * k[6][1] + (c[2] - Y) * k[6][2];
                if (amt > 0.0f) for (int q = 0; q < 3; ++q) c[q] -= k[3][1] * hw * amt * k[6][q];
            }
            if (view == RATA_VKY_VIEW_MATTE)       { c[0] = c[1] = c[2] = oa; oa = 1.0f; }
            else if (view == RATA_VKY_VIEW_SOURCE) { c[0] = p[0]; c[1] = p[1]; c[2] = p[2]; oa = p[3]; }
            else if (bg)                           { for (int q = 0; q < 3; ++q) c[q] = k[5][q] + (c[q] - k[5][q]) * oa; oa = 1.0f; }
            for (int q = 0; q < 3; ++q) p[q] = clamp01(p[q] + k[4][1] * (c[q] - p[q]));
            p[3] += k[4][1] * (oa - p[3]);
        }
    }
}

static void run_stylize(const RataVideoFx* fx, const RataVfxK* kk, const RataVfxArea* ar, float* px, bool alpha, uint32_t frame) {
    const float (*k)[4] = kk->k;
    const float* v = fx->v;
    int    w = ar->w, h = ar->h;
    size_t n = (size_t)w * (size_t)h;
    float  mix = clamp01(v[RATA_VST_MIX] * 0.01f), bw = (float)ar->bw, bh = (float)ar->bh, sc = bh / 1080.0f;
    float* orig = keep_orig(px, w, h, mix);

    /* Resampling: pixelate and chromatic aberration read a copy */
    if (k[2][1] > 0.5f || k[3][1] != 0.0f) {
        float* cp = scratch(SB_AUX, n * 4u);
        if (cp) {
            memcpy(cp, px, n * 4u * sizeof(float));
            float cx = 0.5f * bw, cy = 0.5f * bh, ca = k[3][1], ox = (float)ar->ox, oy = (float)ar->oy;
            for (int y = 0; y < h; ++y) {
                float* p = px + (size_t)y * (size_t)w * 4u;
                for (int x = 0; x < w; ++x, p += 4) {
                    float qx = ox + (float)x + 0.5f, qy = oy + (float)y + 0.5f, s[4];
                    if (k[2][1] > 0.5f) {
                        qx = (floorf(qx * k[3][2]) + 0.5f) * k[2][1];
                        qy = (floorf(qy * k[3][2]) + 0.5f) * k[2][1];
                    }
                    sample_bl(cp, w, h, qx - ox, qy - oy, s);
                    if (ca != 0.0f) {
                        float dx = qx - cx, dy = qy - cy, t[4];
                        sample_bl(cp, w, h, cx + dx * (1.0f + ca) - ox, cy + dy * (1.0f + ca) - oy, t); s[0] = t[0];
                        sample_bl(cp, w, h, cx + dx * (1.0f - ca) - ox, cy + dy * (1.0f - ca) - oy, t); s[2] = t[2];
                    }
                    memcpy(p, s, sizeof(s));
                }
            }
        }
    }

    /* Glow: bright parts, blurred, screened on top */
    float* gl = NULL;
    if (k[0][0] > 0.0001f) {
        gl = scratch(SB_AUX, n * 4u);
        if (gl) {
            float th = clampf(v[RATA_VST_GLOW_THRESH] * 0.01f, 0.0f, 0.99f), inv = 1.0f / (1.0f - th);
            for (size_t i = 0; i < n; ++i) {
                float a = alpha ? px[i * 4u + 3u] : 1.0f;
                for (size_t c = 0; c < 3u; ++c) gl[i * 4u + c] = maxf2(0.0f, (px[i * 4u + c] - th) * inv) * a;
                gl[i * 4u + 3u] = 1.0f;
            }
            float s = 0.5f * v[RATA_VST_GLOW_RADIUS] * sc;
            blur2d(gl, w, h, s, s);
        }
    }

    uint32_t gz = (v[RATA_VST_GRAIN_ANIM] >= 0.5f) ? frame * 4u : 0u;
    bool vig = fabsf(k[0][1]) > 1e-4f, grain = k[1][2] > 1e-4f, post = k[2][2] < 255.5f;
    for (int y = 0; y < h; ++y) {
        float* p = px + (size_t)y * (size_t)w * 4u;
        const float* q = gl ? gl + (size_t)y * (size_t)w * 4u : NULL;
        float ly = (float)(ar->oy + y) + 0.5f, ny = ly / (0.5f * bh) - 1.0f;
        float sl = (k[2][3] > 0.0f) ? 1.0f - k[2][3] * 0.5f * (1.0f - cosf(2.0f * (float)M_PI * ly / k[3][0])) : 1.0f;
        for (int x = 0; x < w; ++x, p += 4) {
            float c[3] = { p[0], p[1], p[2] }, lx = (float)(ar->ox + x) + 0.5f;
            if (q) for (int i = 0; i < 3; ++i) c[i] = 1.0f - (1.0f - c[i]) * (1.0f - clamp01(k[0][0] * q[x * 4 + i]));
            if (vig) {
                float nx = lx / (0.5f * bw) - 1.0f;
                float d = powf(powf(fabsf(nx), k[1][0]) + powf(fabsf(ny * k[1][1]), k[1][0]), 1.0f / k[1][0]);
                float t = smooth(k[0][2], k[0][2] + k[0][3], d);
                for (int i = 0; i < 3; ++i) c[i] = (k[0][1] > 0.0f) ? c[i] * (1.0f - k[0][1] * t) : c[i] - (1.0f - c[i]) * k[0][1] * t;
            }
            if (grain) {
                uint32_t gx = (uint32_t)(lx * k[2][0]), gy = (uint32_t)(ly * k[2][0]);
                float Y = luma709(c[0], c[1], c[2]), wgt = 0.35f + 2.6f * Y * (1.0f - Y), nl = tri_noise(hash3(gx, gy, gz));
                for (int i = 0; i < 3; ++i) {
                    float nc = tri_noise(hash3(gx, gy, gz + 1u + (uint32_t)i));
                    c[i] += k[1][2] * 0.25f * wgt * ((1.0f - k[1][3]) * nl + k[1][3] * nc);
                }
            }
            if (post) {
                float L = k[2][2] - 1.0f;
                for (int i = 0; i < 3; ++i) c[i] = floorf(clamp01(c[i]) * L + 0.5f) / L;
            }
            for (int i = 0; i < 3; ++i) p[i] = clamp01(c[i] * sl);
        }
    }
    mix_back(px, orig, w, h, mix);
}

void rata_vfx_transform_matrix(const RataVideoFx* fx, float aspect, float m[4], float t[2]) {
    const float* v = fx->v;
    float z = v[RATA_VTR_ZOOM] * 0.01f;
    float sx = maxf2(1e-3f, z * v[RATA_VTR_ZOOM_X] * 0.01f), sy = maxf2(1e-3f, z * v[RATA_VTR_ZOOM_Y] * 0.01f);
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

void rata_vfx_transform_presize(const RataVideoFx* fx, int bw, int bh, int sw, int sh, int* pw, int* ph) {
    const float* v = fx->v;
    float z = v[RATA_VTR_ZOOM] * 0.01f;
    float kx = tanf(v[RATA_VTR_SKEW_X] * (float)M_PI / 180.0f), ky = tanf(v[RATA_VTR_SKEW_Y] * (float)M_PI / 180.0f);
    float zx = z * v[RATA_VTR_ZOOM_X] * 0.01f * sqrtf(1.0f + ky * ky), zy = z * v[RATA_VTR_ZOOM_Y] * 0.01f * sqrtf(1.0f + kx * kx);
    float w = ceilf((float)bw * zx), h = ceilf((float)bh * zy);
    w = clampf(w, 2.0f, (float)(sw > 2 ? (sw < 8192 ? sw : 8192) : 2));
    h = clampf(h, 2.0f, (float)(sh > 2 ? (sh < 8192 ? sh : 8192) : 2));
    *pw = (int)w;
    *ph = (int)h;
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

/* src covers (sox, soy, its size / scale) of the box */
typedef struct TransJob {
    const RataVfxArea* ar;
    const float* src;
    int      sw, sh;
    float    kx, ky, sox, soy;
    bool     alpha;
    float*   px;
    RataVfxK kk;
} TransJob;

static void transform_rows(void* ctx, int ya, int yb) {
    const TransJob* j = (const TransJob*)ctx;
    const RataVfxArea* ar = j->ar;
    const float* src = j->src;
    const RataVfxK kk = j->kk;
    int   sw = j->sw, sh = j->sh;
    float kx = j->kx, ky = j->ky, sox = j->sox, soy = j->soy;
    bool  alpha = j->alpha;
    float bw = (float)ar->bw, bh = (float)ar->bh, hh = 0.5f * bh, hw = 0.5f * bw;
    const float* m = kk.k[0];
    float lx = (float)(sw - 2), ly = (float)(sh - 2);   /* texel + 2 still exists */
    int mode = (int)kk.k[1][2];
    for (int y = ya; y < yb; ++y) {
        float* p = j->px + (size_t)y * (size_t)ar->w * 4u;
        float  Y = ((float)(ar->oy + y) + 0.5f - hh) / hh - kk.k[1][1];
        for (int x = 0; x < ar->w; ++x, p += 4) {
            float X = ((float)(ar->ox + x) + 0.5f - hw) / hh - kk.k[1][0];
            float u = (m[0] * X + m[1] * Y) * hh + hw, v = (m[2] * X + m[3] * Y) * hh + hh;
            float fx0 = (u - sox) * kx - 0.5f, fy0 = (v - soy) * ky - 0.5f;
            if (!alpha && fx0 >= 1.0f && fy0 >= 1.0f && fx0 < lx && fy0 < ly && u < bw && v < bh) {   /* inside, opaque */
                int   ix = (int)fx0, iy = (int)fy0;
                float a[4], b[4];
                cubic_w(fx0 - (float)ix, a);
                cubic_w(fy0 - (float)iy, b);
                const float* r0 = src + ((size_t)(iy - 1) * (size_t)sw + (size_t)(ix - 1)) * 4u, * r1 = r0 + (size_t)sw * 4u;
                const float* r2 = r1 + (size_t)sw * 4u, * r3 = r2 + (size_t)sw * 4u;
                float col[16], o[4];                  /* down, then across */
                for (int c = 0; c < 16; ++c) col[c] = b[0] * r0[c] + b[1] * r1[c] + b[2] * r2[c] + b[3] * r3[c];
                for (int c = 0; c < 4; ++c) o[c] = a[0] * col[c] + a[1] * col[c + 4] + a[2] * col[c + 8] + a[3] * col[c + 12];
                for (int c = 0; c < 4; ++c) o[c] = o[c] > 0.0f ? o[c] : 0.0f;
                for (int c = 0; c < 4; ++c) o[c] = o[c] < 1.0f ? o[c] : 1.0f;
                memcpy(p, o, sizeof(o));
                continue;
            }
            bool outside = false;
            u = edge_coord(u, bw, mode, &outside);
            v = edge_coord(v, bh, mode, &outside);
            if (outside) {
                p[0] = p[1] = p[2] = 0.0f;
                p[3] = (mode == RATA_VTR_EDGE_TRANSPARENT) ? 0.0f : 1.0f;
                continue;
            }
            sample_bc(src, sw, sh, (u - sox) * kx, (v - soy) * ky, alpha, p);
        }
    }
}

static void transform_run(const RataVideoFx* fx, const RataVfxArea* ar, const float* src, int sw, int sh,
                          float kx, float ky, float sox, float soy, bool alpha, float* px) {
    TransJob j = { ar, src, sw, sh, kx, ky, sox, soy, alpha, px, { { { 0 } } } };
    rata_vfx_consts(fx, (float)ar->bw, (float)ar->bh, &j.kk);
    par_rows(ar->w, ar->h, transform_rows, &j);
}

void rata_vfx_transform_from(const RataVideoFx* fx, const RataVfxArea* a, const float* src, int sw, int sh,
                             bool alpha, float* px) {
    transform_run(fx, a, src, sw, sh, (float)sw / (float)a->bw, (float)sh / (float)a->bh, 0.0f, 0.0f, alpha, px);
}

void rata_vfx_cpu(const RataVideoFx* fx, const RataVfxArea* a, float* px, bool alpha, uint32_t frame) {
    if (!fx || !px || a->w < 1 || a->h < 1 || a->bw < 1 || a->bh < 1) return;
    size_t   n = (size_t)a->w * (size_t)a->h;
    RataVfxK kk;
    rata_vfx_consts(fx, (float)a->bw, (float)a->bh, &kk);
    switch ((int)fx->type) {
    case RATA_VPROC_HSL:     run_hsl(&kk, px, n); break;
    case RATA_VPROC_CURVE: {
        const RataVfxTab* t = rata_vfx_tables(fx);
        for (size_t i = 0; t && i < n; ++i) for (size_t c = 0; c < 3u; ++c) px[i * 4u + c] = tab_lin(t->t[0], px[i * 4u + c]);
        break;
    }
    case RATA_VPROC_COLOR: {
        ColorJob j = { fx, rata_vfx_tables(fx), &kk, px, (size_t)a->w };
        if (j.t) par_rows(a->w, a->h, color_rows, &j);
        break;
    }
    case RATA_VPROC_DETAIL:  run_detail(fx, px, a->w, a->h, (float)a->bh / 1080.0f, alpha); break;
    case RATA_VPROC_KEYER:   run_keyer(fx, &kk, a, px); break;
    case RATA_VPROC_STYLIZE: run_stylize(fx, &kk, a, px, alpha, frame); break;
    case RATA_VPROC_TRANSFORM: {
        float* cp = scratch(SB_AUX, n * 4u);
        if (!cp) break;
        memcpy(cp, px, n * 4u * sizeof(float));
        transform_run(fx, a, cp, a->w, a->h, 1.0f, 1.0f, (float)a->ox, (float)a->oy, alpha, px);
        break;
    }
    default: break;
    }
}

/* ---------------------------------------------------------------------------------------------
   Scaling
   --------------------------------------------------------------------------------------------- */

int rata_vfx_filter_for(int filter, float ratio) {
    if (filter > RATA_SCALER_AUTO && filter < RATA_SCALER_COUNT) return filter;
    return ratio > 3.0f ? RATA_SCALER_AREA : RATA_SCALER_BICUBIC;   /* far down, the plain average looks the same */
}

float rata_vfx_kernel_radius(int filter) {
    switch (filter) {
    case RATA_SCALER_BILINEAR: return 1.0f;
    case RATA_SCALER_BICUBIC:  return 2.0f;
    case RATA_SCALER_LANCZOS:  return 3.0f;
    default:                  return 0.5f;
    }
}

float rata_vfx_kernel(int filter, float x) {
    x = fabsf(x);
    switch (filter) {
    case RATA_SCALER_BILINEAR: return x < 1.0f ? 1.0f - x : 0.0f;
    case RATA_SCALER_BICUBIC:
        if (x < 1.0f) return 1.0f + x * x * (-2.5f + 1.5f * x);
        return x < 2.0f ? 2.0f + x * (-4.0f + x * (2.5f - 0.5f * x)) : 0.0f;
    case RATA_SCALER_LANCZOS: {
        if (x < 1e-4f) return 1.0f;
        if (x >= 3.0f) return 0.0f;
        float a = (float)M_PI * x;
        return 3.0f * sinf(a) * sinf(a / 3.0f) / (a * a);
    }
    default: return x <= 0.5f ? 1.0f : 0.0f;
    }
}

int rata_vfx_axis(int filter, int n_src, int f, int o0, int n_out, int* first, float* wgt, int cap) {
    float ratio = (float)n_src / (float)f, st = maxf2(ratio, 1.0f);
    filter = rata_vfx_filter_for(filter, ratio);
    if (filter == RATA_SCALER_NEAREST || n_src == f) {
        for (int i = 0; i < n_out; ++i) {
            first[i] = (int)floorf(((float)(o0 + i) + 0.5f) * ratio);
            if (wgt) wgt[i] = 1.0f;
        }
        return 1;
    }
    bool  area = filter == RATA_SCALER_AREA;
    float rad = rata_vfx_kernel_radius(filter) * st;
    int   taps = (int)ceilf(2.0f * rad) + (area ? 1 : 0);
    if (taps < 1) taps = 1;
    if (!wgt) return taps;
    if (taps > cap) return 0;
    for (int i = 0; i < n_out; ++i) {
        float s = ((float)(o0 + i) + 0.5f) * ratio - 0.5f, sum = 0.0f;
        int   a = area ? (int)floorf(s - 0.5f * ratio + 0.5f) : (int)floorf(s - rad) + 1;
        if (area && ratio <= 1.0f) a = (int)floorf(s + 0.5f - 0.5f * ratio);
        float* w = wgt + (size_t)i * (size_t)taps;
        for (int t = 0; t < taps; ++t) {
            float x = (float)(a + t);
            if (area) {   /* exact overlap of the texel with the output pixel's footprint */
                float lo = maxf2(x - 0.5f, s - 0.5f * ratio), hi = minf2(x + 0.5f, s + 0.5f * ratio);
                w[t] = hi > lo ? hi - lo : 0.0f;
            } else {
                w[t] = rata_vfx_kernel(filter, (x - s) / st);
            }
            sum += w[t];
        }
        for (int t = 0; t < taps; ++t) w[t] /= sum;
        first[i] = a;
    }
    return taps;
}

/* One row of the oriented source area as float RGBA (premultiplied when its alpha counts) */
static void fetch_row(const RataVfxScale* s, int row, int n, float* out) {
    const uint8_t* base = s->px + ((size_t)s->sy * (size_t)s->src_w + (size_t)s->sx) * 4u;
    ptrdiff_t rowb = (ptrdiff_t)s->src_w * 4, step = 4, start;
    int nh = (s->q & 1) ? s->sw : s->sh;
    int v = s->flip_v ? nh - 1 - row : row;
    switch (s->q & 3) {   /* where (u, v) of the turned picture comes from */
    case 1:  start = (ptrdiff_t)v * 4 + (ptrdiff_t)(s->sh - 1) * rowb;                              step = -rowb; break;
    case 2:  start = (ptrdiff_t)(s->sw - 1) * 4 + (ptrdiff_t)(s->sh - 1 - v) * rowb;                step = -4;    break;
    case 3:  start = (ptrdiff_t)(s->sw - 1 - v) * 4;                                                step = rowb;  break;
    default: start = (ptrdiff_t)v * rowb;                                                           step = 4;     break;
    }
    if (s->flip_h) { start += step * (n - 1); step = -step; }
    const uint8_t* p = base + start;
    const float k = 1.0f / 255.0f;
    if (s->alpha) {
        for (int i = 0; i < n; ++i, p += step) {
            float a = (float)p[3] * k, ka = k * a;
            out[i * 4] = (float)p[2] * ka; out[i * 4 + 1] = (float)p[1] * ka; out[i * 4 + 2] = (float)p[0] * ka; out[i * 4 + 3] = a;
        }
    } else {
        for (int i = 0; i < n; ++i, p += step) {
            out[i * 4] = (float)p[2] * k; out[i * 4 + 1] = (float)p[1] * k; out[i * 4 + 2] = (float)p[0] * k; out[i * 4 + 3] = 1.0f;
        }
    }
}

bool rata_vfx_scale(const RataVfxScale* s, int fw, int fh, int x0, int y0, int w, int h, float* out) {
    int nw = (s->q & 1) ? s->sh : s->sw, nh = (s->q & 1) ? s->sw : s->sh;
    if (w < 1 || h < 1 || nw < 1 || nh < 1 || fw < 1 || fh < 1) return false;
    int tx = rata_vfx_axis(s->filter, nw, fw, x0, 0, NULL, NULL, 0), ty = rata_vfx_axis(s->filter, nh, fh, y0, 0, NULL, NULL, 0);
    size_t wn = (size_t)w * (size_t)tx + (size_t)h * (size_t)ty + (size_t)(w + h);
    float* wb = scratch(SB_WGT, wn);
    float* sc = scratch(SB_SCALE, ((size_t)nw + (size_t)w * (size_t)ty) * 4u + (size_t)ty);
    if (!wb || !sc) return false;
    float* wx = wb, *wy = wb + (size_t)w * (size_t)tx;
    int*   fx = (int*)(void*)(wy + (size_t)h * (size_t)ty);
    int*   fy = fx + w;
    rata_vfx_axis(s->filter, nw, fw, x0, w, fx, wx, tx);
    rata_vfx_axis(s->filter, nh, fh, y0, h, fy, wy, ty);

    /* Rows already resampled across, kept in a ring of ty rows (tag = source row) */
    float* line = sc, *ring = sc + (size_t)nw * 4u;
    int*   tag = (int*)(void*)(ring + (size_t)w * (size_t)ty * 4u);
    size_t rn = (size_t)w * 4u;
    for (int t = 0; t < ty; ++t) tag[t] = -1;
    bool same_x = nw == fw;
    for (int y = 0; y < h; ++y) {
        float* d = out + (size_t)y * rn;
        for (int t = 0; t < ty; ++t) {
            int r = fy[y] + t;
            r = r < 0 ? 0 : (r >= nh ? nh - 1 : r);
            int    slot = r % ty;
            float* rr = ring + (size_t)slot * rn;
            if (tag[slot] != r) {
                tag[slot] = r;
                fetch_row(s, r, nw, line);
                if (same_x) {
                    memcpy(rr, line + (size_t)x0 * 4u, rn * sizeof(float));
                } else {
                    for (int x = 0; x < w; ++x) {
                        float a0 = 0, a1 = 0, a2 = 0, a3 = 0;
                        const float* wp = wx + (size_t)x * (size_t)tx;
                        for (int q = 0; q < tx; ++q) {
                            int j = fx[x] + q;
                            j = j < 0 ? 0 : (j >= nw ? nw - 1 : j);
                            const float* sp = line + (size_t)j * 4u;
                            a0 += wp[q] * sp[0]; a1 += wp[q] * sp[1]; a2 += wp[q] * sp[2]; a3 += wp[q] * sp[3];
                        }
                        rr[x * 4] = a0; rr[x * 4 + 1] = a1; rr[x * 4 + 2] = a2; rr[x * 4 + 3] = a3;
                    }
                }
            }
            float kk = wy[(size_t)y * (size_t)ty + (size_t)t];
            if (t == 0) for (size_t i = 0; i < rn; ++i) d[i] = kk * rr[i];
            else        for (size_t i = 0; i < rn; ++i) d[i] += kk * rr[i];
        }
        if (s->alpha) unpremul(d, (size_t)w);
        for (size_t i = 0; i < rn; ++i) d[i] = clamp01(d[i]);
    }
    return true;
}

/* ---------------------------------------------------------------------------------------------
   Output
   --------------------------------------------------------------------------------------------- */

static inline float blend_ch(int mode, float d, float s) {
    switch (mode) {
    case RATA_BLEND_ADD:        return minf2(d + s, 1.0f);
    case RATA_BLEND_SCREEN:     return 1.0f - (1.0f - d) * (1.0f - s);
    case RATA_BLEND_MULTIPLY:   return d * s;
    case RATA_BLEND_OVERLAY:    return d < 0.5f ? 2.0f * d * s : 1.0f - 2.0f * (1.0f - d) * (1.0f - s);
    case RATA_BLEND_SOFT: {     /* W3C compositing */
        if (s <= 0.5f) return d - (1.0f - 2.0f * s) * d * (1.0f - d);
        float g = d <= 0.25f ? ((16.0f * d - 12.0f) * d + 4.0f) * d : sqrtf(d);
        return d + (2.0f * s - 1.0f) * (g - d);
    }
    case RATA_BLEND_LIGHTEN:    return maxf2(d, s);
    case RATA_BLEND_DARKEN:     return minf2(d, s);
    case RATA_BLEND_DIFFERENCE: return fabsf(d - s);
    default:                    return s;
    }
}

/* An opaque row: dithered to 8 bits */
static void put_row(const float* restrict s, uint32_t* restrict d, uint32_t x0, uint32_t y, int n) {
    uint32_t hy = y * 9560333u + x0 * 12664745u;
    for (int x = 0; x < n; ++x) {
        int32_t h = (int32_t)((hy + (uint32_t)x * 12664745u) & 0xFFFFFFu);
        float   dt = ((float)h * (1.0f / 16777216.0f) - 0.5f) * 0.74f + 0.5f;
        float   r = s[x * 4] * 255.0f + dt, g = s[x * 4 + 1] * 255.0f + dt, b = s[x * 4 + 2] * 255.0f + dt;
        r = r > 0.0f ? r : 0.0f; r = r < 255.0f ? r : 255.0f;
        g = g > 0.0f ? g : 0.0f; g = g < 255.0f ? g : 255.0f;
        b = b > 0.0f ? b : 0.0f; b = b < 255.0f ? b : 255.0f;
        d[x] = 0xFF000000u | ((uint32_t)(int32_t)r << 16) | ((uint32_t)(int32_t)g << 8) | (uint32_t)(int32_t)b;
    }
}

typedef struct PutJob { uint8_t* frame; int frame_w, x0, y0; const float* src; int w; float opacity; int mode; bool over_black; } PutJob;

static void put_rows(void* ctx, int ya, int yb) {
    const PutJob* j = (const PutJob*)ctx;
    uint8_t* frame = j->frame;
    const float* src = j->src;
    int   frame_w = j->frame_w, x0 = j->x0, y0 = j->y0, w = j->w, mode = j->mode;
    float opacity = j->opacity;
    bool  over_black = j->over_black;
    for (int y = ya; y < yb; ++y) {
        uint8_t* d = frame + ((size_t)(y0 + y) * (size_t)frame_w + (size_t)x0) * 4u;
        const float* s = src + (size_t)y * (size_t)w * 4u;
        if (opacity >= 0.9999f && mode == RATA_BLEND_NORMAL) {
            int clear = 0;
            for (int x = 0; x < w; ++x) clear += s[x * 4 + 3] < 0.9999f;
            if (!clear) { put_row(s, (uint32_t*)(void*)d, (uint32_t)x0, (uint32_t)(y0 + y), w); continue; }
        }
        for (int x = 0; x < w; ++x, d += 4, s += 4) {
            float a = s[3] * opacity, dt = 0.5f + rata_vfx_dither((uint32_t)(x0 + x), (uint32_t)(y0 + y));
            float o[3];
            if (a >= 0.9999f && mode == RATA_BLEND_NORMAL) {
                o[0] = s[0]; o[1] = s[1]; o[2] = s[2];
            } else {
                for (int c = 0; c < 3; ++c) {
                    float b = over_black ? 0.0f : (float)d[2 - c] * (1.0f / 255.0f);
                    float m = mode == RATA_BLEND_NORMAL ? s[c] : blend_ch(mode, b, s[c]);
                    o[c] = b + a * (m - b);
                }
            }
            for (int c = 0; c < 3; ++c) {
                float q = o[c] * 255.0f + dt;
                d[2 - c] = (uint8_t)(int)(q < 0.0f ? 0.0f : (q > 255.0f ? 255.0f : q));
            }
            d[3] = 255;
        }
    }
}

void rata_vfx_put(uint8_t* frame, int frame_w, int x0, int y0, const float* src, int w, int h,
                  float opacity, int mode, bool over_black) {
    PutJob j = { frame, frame_w, x0, y0, src, w, opacity, mode, over_black };
    par_rows(w, h, put_rows, &j);
}

typedef struct LoadJob { const uint8_t* bgra; int stride_px, w; float* out; } LoadJob;

static void load_rows(void* ctx, int ya, int yb) {
    const LoadJob* j = (const LoadJob*)ctx;
    const float k = 1.0f / 255.0f;
    int w = j->w;
    for (int y = ya; y < yb; ++y) {
        const uint8_t* restrict s = j->bgra + (size_t)y * (size_t)j->stride_px * 4u;
        float* restrict d = j->out + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; ++x, s += 4, d += 4) {
            d[0] = (float)s[2] * k; d[1] = (float)s[1] * k; d[2] = (float)s[0] * k; d[3] = 1.0f;
        }
    }
}

void rata_vfx_load(const uint8_t* bgra, int stride_px, int w, int h, float* out) {
    LoadJob j = { bgra, stride_px, w, out };
    par_rows(w, h, load_rows, &j);
}
