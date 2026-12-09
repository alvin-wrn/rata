#include "audio/rata_simplify.h"
#include "audio/rata_eq.h"
#include "common/rata_fx.h"
#include "common/rata_node.h"
#include "video/rata_vfx.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* The pictures of rata_simplify: what processors do to them, and one that does what two did */

typedef RataSimplifyStep Step;

#define NPIC 2                         /* two shapes: what only matches in one of them is not the same */
static const int kW[NPIC] = { 960, 480 }, kH[NPIC] = { 540, 600 };
#define MAX_PX (960 * 540)

struct RataSimVideo {
    float* in[NPIC];
    float* want[NPIC];                 /* what the original gives */
    float* softer[NPIC];               /* the same, a little blurred */
};

static float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

/* ---------------------------------------------------------------------------------------------
   The test picture
   --------------------------------------------------------------------------------------------- */

static float rnd(uint32_t* s) { *s ^= *s << 13; *s ^= *s >> 17; *s ^= *s << 5; return (float)(*s >> 8) * (1.0f / 16777216.0f); }

static void hsv(float h, float s, float v, float o[3])
{
    for (int i = 0; i < 3; ++i) {
        float x = h * 6.0f + (i == 0 ? 0.0f : i == 1 ? 4.0f : 2.0f);
        x = fabsf(fmodf(x, 6.0f) - 3.0f) - 1.0f;
        o[i] = v * (1.0f - s + s * clampf(x, 0.0f, 1.0f));
    }
}

/* Every hue from dark to light, strong and faint; grays; noise, stripes and text-like edges; a keyed
   screen with something in front; and a part that is half transparent */
static void test_picture(float* px, int w, int h)
{
    uint32_t s = 0x9E3779B9u;
    for (int y = 0; y < h; ++y) for (int x = 0; x < w; ++x) {
        const float u = (x + 0.5f) / (float)w, v = (y + 0.5f) / (float)h, fx = u * 3.0f, fy = v * 2.0f;
        const int   c = (int)fx, r = (int)fy;
        const float a = fx - (float)c, b = fy - (float)r, n = rnd(&s);
        float o[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
        if (r == 0 && c == 0) {
            if (b < 0.5f) hsv(a, 1.0f, b * 2.0f, o); else hsv(a, 2.0f - 2.0f * b, 1.0f, o);
        } else if (r == 0 && c == 1) {
            hsv(a, 0.1f + 0.5f * b, 0.1f + 0.8f * fmodf(b * 4.0f, 1.0f), o);
        } else if (r == 0) {                                          /* skin, sky and leaves, with light on them */
            const float l = 0.25f + 0.75f * fabsf(sinf(a * 5.0f + b * 3.0f)), g = 0.03f * (n - 0.5f);
            hsv(b < 0.33f ? 0.07f : b < 0.66f ? 0.58f : 0.28f, b < 0.33f ? 0.42f : 0.6f, l, o);
            for (int i = 0; i < 3; ++i) o[i] = clampf(o[i] + g, 0.0f, 1.0f);
        } else if (c == 0) {
            const float t = b < 0.3f ? a : b < 0.5f ? floorf(a * 12.0f) / 11.0f : b < 0.75f ? 0.5f + 0.5f * sinf(a * a * 260.0f) : 0.5f + 0.25f * (n - 0.5f) + 0.2f * sinf(a * 9.0f);
            o[0] = o[1] = o[2] = t;
        } else if (c == 1) {
            const int k = (int)(a * 24.0f) * 7 + (int)(b * 18.0f) * 13;
            const bool ink = (k * k / 3) % 5 < 2;
            hsv((float)((int)(a * 4.0f)) * 0.25f + 0.02f, b > 0.5f ? 0.7f : 0.0f, ink ? 0.95f : 0.08f, o);
        } else {
            const float dx = a - 0.5f, dy = b - 0.55f, d = sqrtf(dx * dx + dy * dy * 1.3f) + 0.02f * sinf(atan2f(dy, dx) * 23.0f);
            const float k = clampf((d - 0.3f) * 60.0f, 0.0f, 1.0f);
            float f[3];
            hsv(0.06f + 0.6f * a, 0.5f, 0.35f + 0.5f * b, f);
            hsv(0.34f, 0.78f, 0.72f + 0.08f * a, o);
            for (int i = 0; i < 3; ++i) o[i] = f[i] + (o[i] - f[i]) * k;
            if (a > 0.85f) o[3] = 1.0f - 0.8f * b;
        }
        memcpy(px + ((size_t)y * (size_t)w + (size_t)x) * 4u, o, sizeof(o));
    }
}

static void run_step(const Step* s, float* px, int w, int h)
{
    RataVideoFx fx;
    const RataVfxArea a = { w, h, 0, 0, w, h };
    if (!s->nd.bypass && rata_vfx_prepare(&fx, &s->nd)) rata_vfx_cpu(&fx, &a, px, true, 7u);
}

/* Each pixel with its neighbours (1 2 1), its color weighted by how opaque it is */
static void soften(float* px, int w, int h)
{
    float* line = (float*)malloc((size_t)(w > h ? w : h) * 4u * sizeof(float));
    if (!line) return;
    for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) for (int c = 0; c < 3; ++c) px[i * 4u + (size_t)c] *= px[i * 4u + 3u];
    for (int pass = 0; pass < 2; ++pass) {
        const int    n = pass ? h : w, m = pass ? w : h;
        const size_t st = pass ? (size_t)w * 4u : 4u, sl = pass ? 4u : (size_t)w * 4u;
        for (int k = 0; k < m; ++k) {
            float* p = px + (size_t)k * sl;
            for (int i = 0; i < n; ++i) memcpy(line + 4 * i, p + (size_t)i * st, 4u * sizeof(float));
            for (int i = 0; i < n; ++i) for (int c = 0; c < 4; ++c) {
                const int a = i > 0 ? i - 1 : 0, b = i < n - 1 ? i + 1 : n - 1;
                p[(size_t)i * st + (size_t)c] = 0.25f * (line[4 * a + c] + line[4 * b + c]) + 0.5f * line[4 * i + c];
            }
        }
    }
    for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) {
        const float a = px[i * 4u + 3u];
        for (int c = 0; c < 3; ++c) px[i * 4u + (size_t)c] = a > 1e-5f ? px[i * 4u + (size_t)c] / a : 0.0f;
    }
    free(line);
}

/* ---------------------------------------------------------------------------------------------
   Seeing the difference
   --------------------------------------------------------------------------------------------- */

static float lin(float v) { v = clampf(v, 0.0f, 1.0f); return v <= 0.04045f ? v / 12.92f : powf((v + 0.055f) / 1.055f, 2.4f); }

static void oklab(const float c[3], float o[3])
{
    const float r = lin(c[0]), g = lin(c[1]), b = lin(c[2]);
    const float l = cbrtf(0.4122215f * r + 0.5363325f * g + 0.0514460f * b), m = cbrtf(0.2119035f * r + 0.6806995f * g + 0.1073970f * b), s = cbrtf(0.0883025f * r + 0.2817188f * g + 0.6299787f * b);
    o[0] = 0.2104543f * l + 0.7936178f * m - 0.0040721f * s;
    o[1] = 1.9779985f * l - 2.4285922f * m + 0.4505937f * s;
    o[2] = 0.0259040f * l + 0.7827718f * m - 0.8086758f * s;
}

/* How far apart two colors look, x 100 (about 2 can be told side by side); over black and over white,
   so transparency counts too */
static float apart(const float* a, const float* b)
{
    float top = 0.0f;
    if (fabsf(a[0] - b[0]) + fabsf(a[1] - b[1]) + fabsf(a[2] - b[2]) + fabsf(a[3] - b[3]) < 1e-5f) return 0.0f;
    for (int bg = 0; bg < (a[3] < 0.999f || b[3] < 0.999f ? 2 : 1); ++bg) {
        float p[3], q[3], x[3], y[3];
        for (int c = 0; c < 3; ++c) { p[c] = a[c] * a[3] + (float)bg * (1.0f - a[3]); q[c] = b[c] * b[3] + (float)bg * (1.0f - b[3]); }
        oklab(p, x);
        oklab(q, y);
        const float d = sqrtf((x[0] - y[0]) * (x[0] - y[0]) + (x[1] - y[1]) * (x[1] - y[1]) + (x[2] - y[2]) * (x[2] - y[2])) * 100.0f;
        if (d > top) top = d;
    }
    return top < 200.0f ? top : 200.0f;
}

void rata_simv_close(RataSimVideo* v)
{
    if (!v) return;
    for (int i = 0; i < NPIC; ++i) { free(v->in[i]); free(v->want[i]); free(v->softer[i]); }
    free(v);
    rata_vfx_thread_cleanup();
}

void rata_simv_thread_end(void) { rata_vfx_thread_cleanup(); }

RataSimVideo* rata_simv_open(const Step* s, int n)
{
    RataSimVideo* v = (RataSimVideo*)calloc(1, sizeof(*v));
    if (!v) return NULL;
    for (int i = 0; i < NPIC; ++i) {
        const size_t size = (size_t)kW[i] * (size_t)kH[i] * 4u * sizeof(float);
        v->in[i] = (float*)malloc(size); v->want[i] = (float*)malloc(size); v->softer[i] = (float*)malloc(size);
        if (!v->in[i] || !v->want[i] || !v->softer[i]) { rata_simv_close(v); return NULL; }
        test_picture(v->in[i], kW[i], kH[i]);
        memcpy(v->want[i], v->in[i], size);
        for (int k = 0; k < n; ++k) run_step(&s[k], v->want[i], kW[i], kH[i]);
        memcpy(v->softer[i], v->want[i], size);
        soften(v->softer[i], kW[i], kH[i]);
    }
    return v;
}

void rata_simv_judge(const RataSimVideo* v, RataSimCand* c)
{
    enum { H = 2000 };
    float* px = (float*)malloc((size_t)MAX_PX * 4u * sizeof(float));
    c->ok = px != NULL; c->cost = c->diff = px ? 0.0f : 1e9f;
    for (int i = 0; i < NPIC && px; ++i) {
        const size_t n = (size_t)kW[i] * (size_t)kH[i];
        const float* want = c->soft ? v->softer[i] : v->want[i];
        uint32_t hist[H + 1];
        double   sum = 0.0;
        memset(hist, 0, sizeof(hist));
        memcpy(px, v->in[i], n * 4u * sizeof(float));
        for (int k = 0; k < c->n; ++k) run_step(&c->s[k], px, kW[i], kH[i]);
        if (c->soft) soften(px, kW[i], kH[i]);
        for (size_t k = 0; k < n; ++k) {
            const float d = apart(want + k * 4u, px + k * 4u);
            const int   h = (int)(d * 100.0f);
            sum += d;
            hist[h >= 0 && h < H ? h : H]++;
        }
        float p99 = 0.0f, p9999 = 0.0f;
        size_t at = 0;
        for (int h = H; h >= 0; --h) {
            at += hist[h];
            if (p9999 == 0.0f && at > n / 10000u) p9999 = (float)h * 0.01f;
            if (at > n / 100u) { p99 = (float)h * 0.01f; break; }
        }
        const float mean = (float)(sum / (double)n);
        if (mean > 0.3f || p99 > 1.5f || p9999 > 3.5f) c->ok = false;
        c->cost += mean * 4.0f + p99 + p9999 * 0.2f;
        if (p99 > c->diff) c->diff = p99;
    }
    free(px);
}

/* ---------------------------------------------------------------------------------------------
   Two as one
   --------------------------------------------------------------------------------------------- */

static bool set_val(Step* s, int i, float v)
{
    const RataFxDef* d = rata_node_fx_def(&s->nd);
    if (!d || i < 0 || i >= d->n_params || !(v >= d->params[i].hard_lo - 0.005f) || !(v <= d->params[i].hard_hi + 0.005f)) return false;
    rata_fx_set_value(&s->nd.fx, d, i, v);
    return true;
}

static void reset_val(Step* s, int i) { const RataFxDef* d = rata_node_fx_def(&s->nd); s->nd.fx.val[i] = d->params[i].def; }

static void make_type(Step* s, int type)
{
    s->nd.proc_type = type;
    rata_node_init_defaults(&s->nd);
    s->nd.vc_lut_path[0] = 0;
}

/* ---- Transform: turned, stretched and moved twice is once ---- */

static bool merge_transform(const Step* a, const Step* b, int way, Step* o)
{
    RataVideoFx fa, fb;
    float ma[4], mb[4], ta[2], tb[2];
    const float asp = 16.0f / 9.0f, ea = a->nd.fx.val[RATA_VTR_EDGE], eb = b->nd.fx.val[RATA_VTR_EDGE];
    if (way == 1 && ea == eb) return false;
    if (!rata_vfx_prepare(&fa, &a->nd) || !rata_vfx_prepare(&fb, &b->nd)) return false;
    rata_vfx_transform_matrix(&fa, asp, ma, ta);
    rata_vfx_transform_matrix(&fb, asp, mb, tb);
    /* from what is shown back to the source: M = Ma Mb. The way there is F, its inverse */
    const double m0 = ma[0] * mb[0] + ma[1] * mb[2], m1 = ma[0] * mb[1] + ma[1] * mb[3], m2 = ma[2] * mb[0] + ma[3] * mb[2], m3 = ma[2] * mb[1] + ma[3] * mb[3];
    const double det = m0 * m3 - m1 * m2, db = (double)mb[0] * mb[3] - (double)mb[1] * mb[2];
    if (fabs(det) < 1e-9 || fabs(db) < 1e-9) return false;
    const double f00 = m3 / det, f01 = -m1 / det, f10 = -m2 / det, f11 = m0 / det;
    const double tx = tb[0] + (mb[3] * ta[0] - mb[1] * ta[1]) / db, ty = tb[1] + (-mb[2] * ta[0] + mb[0] * ta[1]) / db;
    /* F = turn x skew x stretch; one skew is enough */
    double ang = atan2(f10, f00), sx = hypot(f00, f10);
    bool   fh = false, fv = false;
    if (f00 * f11 - f01 * f10 < 0.0) {
        if (fabs(ang) > 0.5 * M_PI) { fh = true; ang += ang > 0.0 ? -M_PI : M_PI; } else fv = true;
    }
    const double cs = cos(ang), sn = sin(ang), sy = fabs((f00 * f11 - f01 * f10) / sx), k = (cs * f01 + sn * f11) / (fv ? -sy : sy);
    *o = *b;
    make_type(o, RATA_VPROC_TRANSFORM);
    double z = 1.0;
    if (fabs(sx - sy) < 1e-4 * sx) z = sx;
    return set_val(o, RATA_VTR_FLIP_H, fh ? 1.0f : 0.0f) && set_val(o, RATA_VTR_FLIP_V, fv ? 1.0f : 0.0f) && set_val(o, RATA_VTR_ROTATE, (float)(ang * 180.0 / M_PI)) &&
           set_val(o, RATA_VTR_ZOOM, (float)(z * 100.0)) && set_val(o, RATA_VTR_ZOOM_X, (float)(sx / z * 100.0)) && set_val(o, RATA_VTR_ZOOM_Y, (float)(sy / z * 100.0)) &&
           set_val(o, RATA_VTR_SKEW_X, (float)(atan(k) * 180.0 / M_PI)) && set_val(o, RATA_VTR_PAN_X, (float)(tx / (0.02 * asp))) && set_val(o, RATA_VTR_PAN_Y, (float)(-ty / 0.02)) &&
           set_val(o, RATA_VTR_EDGE, way == 0 ? eb : ea);
}

/* ---- Colors ---- */

#define NG RATA_SIMPLIFY_GRID

/* A Color reading a camera's log is the start of the grade, and stays as it is */
static bool is_color(const Step* s) {
    return s->nd.proc_type == RATA_VPROC_HSL || s->nd.proc_type == RATA_VPROC_CURVE ||
           (s->nd.proc_type == RATA_VPROC_COLOR && lroundf(s->nd.fx.val[RATA_VCC_CAMERA]) == 0);
}
static bool has_lut(const Step* s) { return s->nd.proc_type == RATA_VPROC_COLOR && s->nd.vc_lut_path[0] && s->nd.fx.val[RATA_VCC_LUT_MIX] > 0.001f; }

/* When each channel only depends on itself: what it does to it. False otherwise */
static bool tone_of(const Step* s, float f[3][NG])
{
    enum { N = NG + 512 };
    float* px = (float*)malloc(N * 4u * sizeof(float));
    float  in[512][3];
    uint32_t r = 77u;
    if (!px) return false;
    for (int i = 0; i < NG; ++i) for (int c = 0; c < 4; ++c) px[i * 4 + c] = c < 3 ? (float)i / (float)(NG - 1) : 1.0f;
    for (int i = 0; i < 512; ++i) {
        for (int c = 0; c < 3; ++c) px[(NG + i) * 4 + c] = in[i][c] = floorf(rnd(&r) * (float)NG) / (float)(NG - 1);
        px[(NG + i) * 4 + 3] = 1.0f;
    }
    run_step(s, px, N, 1);
    for (int i = 0; i < NG; ++i) for (int c = 0; c < 3; ++c) f[c][i] = px[i * 4 + c];
    bool ok = true;
    for (int i = 0; i < 512 && ok; ++i) for (int c = 0; c < 3; ++c)
        if (fabsf(px[(NG + i) * 4 + c] - f[c][lroundf(in[i][c] * (float)(NG - 1))]) > 0.002f) ok = false;
    free(px);
    return ok;
}

static float tone_at(const float* f, float x)
{
    const float p = clampf(x, 0.0f, 1.0f) * (float)(NG - 1);
    int i = (int)p;
    if (i > NG - 2) i = NG - 2;
    return f[i] + (f[i + 1] - f[i]) * (p - (float)i);
}

/* A color processor without its tone stage */
static void strip_tone(Step* s)
{
    for (int i = 0; i < RATA_VCC_SAT; ++i) reset_val(s, i);
    reset_val(s, RATA_VCC_SH_RANGE);
    reset_val(s, RATA_VCC_HL_RANGE);
    for (int c = RATA_VCC_C_RGB; c <= RATA_VCC_C_B; ++c) rata_fx_curve_default(&s->nd.fx.curve[c], RATA_FXC_TONE);
}

/* The tone curves of a color processor drawn after f */
static bool draw_tone(Step* s, float f[3][NG])
{
    bool alike = true;
    for (int i = 0; i < NG; ++i) if (fabsf(f[0][i] - f[1][i]) > 0.001f || fabsf(f[0][i] - f[2][i]) > 0.001f) alike = false;
    for (int c = 0; c < (alike ? 1 : 3); ++c) {
        RataEqCurve* q = &s->nd.fx.curve[alike ? RATA_VCC_C_RGB : RATA_VCC_C_R + c];
        rata_fx_curve_default(q, RATA_FXC_TONE);
        if (rata_simplify_fit(f[c], q, 0.0015f, 0.0f, 1.0f) > 0.02f) return false;
    }
    return true;
}

static bool full_mix(const Step* s) { return s->nd.proc_type != RATA_VPROC_COLOR || (s->nd.fx.val[RATA_VCC_MIX] >= 99.99f && s->nd.fx.val[RATA_VCC_RANGE] < 0.5f); }

/* What comes before is only a tone, so it goes into the tone of the second */
static bool tone_first(const Step* a, const Step* b, Step* o)
{
    float f[3][NG], g[3][NG];
    if (!full_mix(b) || !tone_of(a, f)) return false;
    if (tone_of(b, g)) {
        if (a->nd.proc_type == RATA_VPROC_CURVE && b->nd.proc_type == RATA_VPROC_CURVE) {
            *o = *b;
            make_type(o, RATA_VPROC_CURVE);
            float y[NG];
            for (int i = 0; i < NG; ++i) y[i] = tone_at(g[0], f[0][i]) * 255.0f;
            o->nd.vp_curve.enabled = true;
            return rata_simplify_fit(y, &o->nd.vp_curve, 0.4f, 0.0f, 255.0f) < 5.0f;
        }
        *o = *b;
        make_type(o, RATA_VPROC_COLOR);
    } else {
        if (b->nd.proc_type != RATA_VPROC_COLOR || (has_lut(b) && b->nd.fx.val[RATA_VCC_LUT_POS] < 0.5f)) return false;
        RataVideoFx fx;
        if (!rata_vfx_prepare(&fx, &b->nd)) return false;
        const RataVfxTab* t = rata_vfx_tables(&fx);
        if (!t) return false;
        for (int c = 0; c < 3; ++c) for (int i = 0; i < NG; ++i) g[c][i] = t->t[RATA_VFX_TAB_R + c][lroundf((float)i / (float)(NG - 1) * (float)(RATA_VFX_TAB_N - 1))];
        *o = *b;
        strip_tone(o);
    }
    float h[3][NG];
    for (int c = 0; c < 3; ++c) for (int i = 0; i < NG; ++i) h[c][i] = tone_at(g[c], f[c][i]);
    return draw_tone(o, h);
}

/* Both only a tone and the first one drew nothing: its settings stay and the second one is its curve */
static bool tone_second(const Step* a, const Step* b, Step* o)
{
    float f[3][NG];
    if (a->nd.proc_type != RATA_VPROC_COLOR || has_lut(a) || !full_mix(a) || !tone_of(a, f) || !tone_of(b, f)) return false;
    for (int c = RATA_VCC_C_RGB; c <= RATA_VCC_C_B; ++c) if (!rata_fx_curve_is_default(&a->nd.fx.curve[c], RATA_FXC_TONE)) return false;
    *o = *a;
    return draw_tone(o, f);
}

/* Whether it only mixes the channels, and how */
static bool matrix_of(const Step* s, float m[3][3])
{
    enum { N = 4 + 256 };
    float px[N * 4], in[N][3];
    uint32_t r = 99u;
    for (int i = 0; i < N; ++i) {
        for (int c = 0; c < 3; ++c) px[i * 4 + c] = in[i][c] = i < 4 ? 0.4f + (i == c + 1 ? 0.1f : 0.0f) : 0.3f + 0.2f * rnd(&r);
        px[i * 4 + 3] = 1.0f;
    }
    run_step(s, px, N, 1);
    for (int c = 0; c < 3; ++c) for (int i = 0; i < 3; ++i) m[c][i] = (px[(i + 1) * 4 + c] - px[c]) * 10.0f;
    for (int i = 0; i < N; ++i) for (int c = 0; c < 3; ++c)
        if (fabsf(m[c][0] * in[i][0] + m[c][1] * in[i][1] + m[c][2] * in[i][2] - px[i * 4 + c]) > 0.002f) return false;
    return true;
}

/* A tone and a mix of the channels, then another mix */
static bool mix_twice(const Step* a, const Step* b, Step* o)
{
    float x[3][3], y[3][3];
    if (a->nd.proc_type != RATA_VPROC_COLOR || has_lut(a) || has_lut(b) || !full_mix(a) || !full_mix(b) || !matrix_of(b, y)) return false;
    Step s = *a;
    strip_tone(&s);
    if (!matrix_of(&s, x)) return false;
    *o = *a;
    reset_val(o, RATA_VCC_SAT);
    reset_val(o, RATA_VCC_HUE);
    for (int c = 0; c < 3; ++c) for (int i = 0; i < 3; ++i)
        if (!set_val(o, RATA_VCC_MIX_RR + 3 * c + i, 100.0f * (y[c][0] * x[0][i] + y[c][1] * x[1][i] + y[c][2] * x[2][i]))) return false;
    return true;
}

/* A LUT and nothing else, next to one without a LUT */
static bool lut_beside(const Step* a, const Step* b, Step* o)
{
    const Step *l = has_lut(a) ? a : b, *g = l == a ? b : a;
    RataVideoFx fx;
    if (!has_lut(l) || has_lut(g) || g->nd.proc_type != RATA_VPROC_COLOR || !full_mix(l) || !full_mix(g)) return false;
    Step s = *l;
    s.nd.vc_lut_path[0] = 0;
    if (rata_vfx_prepare(&fx, &s.nd)) return false;
    *o = *g;
    memcpy(o->nd.vc_lut_path, l->nd.vc_lut_path, sizeof(o->nd.vc_lut_path));
    return set_val(o, RATA_VCC_LUT_MIX, l->nd.fx.val[RATA_VCC_LUT_MIX]) && set_val(o, RATA_VCC_LUT_POS, l == a ? 0.0f : 1.0f);
}

/* Two hue, saturation and lightness */
static bool merge_hsl(const Step* a, const Step* b, Step* o)
{
    const float x[2] = { a->nd.vp_sat * 0.01f, a->nd.vp_light * 0.01f }, y[2] = { b->nd.vp_sat * 0.01f, b->nd.vp_light * 0.01f };
    float r[2], h = a->nd.vp_hue + b->nd.vp_hue;
    for (int i = 0; i < 2; ++i) {
        if (x[i] * y[i] < 0.0f) {                        /* one up and one down: where a middling one ends */
            const float m = x[i] < 0.0f ? 0.5f * (1.0f + x[i]) : 0.5f + 0.5f * x[i], e = y[i] < 0.0f ? m * (1.0f + y[i]) : m + (1.0f - m) * y[i];
            r[i] = e < 0.5f ? 2.0f * e - 1.0f : 2.0f * e - 1.0f;
        } else r[i] = x[i] + y[i] + (x[i] < 0.0f || y[i] < 0.0f ? x[i] * y[i] : -x[i] * y[i]);
    }
    if (h > 180.0f) h -= 360.0f;
    if (h < -180.0f) h += 360.0f;
    *o = *b;
    o->nd.vp_hue = h; o->nd.vp_sat = clampf(r[0] * 100.0f, -100.0f, 100.0f); o->nd.vp_light = clampf(r[1] * 100.0f, -100.0f, 100.0f);
    return true;
}

/* The settings of one color processor that come closest to both on every color, each step from the
   slopes of all of them at once (Levenberg and Marquardt) */
#define GC 9
#define NCOL (GC * GC * GC)
static const int kFree[] = { RATA_VCC_EXPOSURE, RATA_VCC_TEMP, RATA_VCC_TINT, RATA_VCC_CONTRAST, RATA_VCC_SHADOWS, RATA_VCC_HIGHLIGHTS, RATA_VCC_LIFT, RATA_VCC_GAMMA, RATA_VCC_GAIN,
                             RATA_VCC_OFFSET, RATA_VCC_SAT, RATA_VCC_VIBRANCE, RATA_VCC_HUE };
#define NFREE ((int)(sizeof(kFree) / sizeof(kFree[0])))

static void colors(float* px)
{
    for (int i = 0; i < NCOL; ++i) {
        px[i * 4] = (float)(i % GC) / (GC - 1); px[i * 4 + 1] = (float)(i / GC % GC) / (GC - 1); px[i * 4 + 2] = (float)(i / GC / GC) / (GC - 1); px[i * 4 + 3] = 1.0f;
    }
}

static double labs_of(const Step* s, const Step* t, float* px, float* lab, const float* want)
{
    double e = 0.0;
    colors(px);
    run_step(s, px, NCOL, 1);
    if (t) run_step(t, px, NCOL, 1);
    for (int i = 0; i < NCOL; ++i) oklab(px + i * 4, lab + i * 3);
    for (int i = 0; want && i < NCOL * 3; ++i) e += (double)(lab[i] - want[i]) * (lab[i] - want[i]);
    return e;
}

static bool solve(double a[NFREE][NFREE], double* b)
{
    for (int i = 0; i < NFREE; ++i) {
        int p = i;
        for (int k = i + 1; k < NFREE; ++k) if (fabs(a[k][i]) > fabs(a[p][i])) p = k;
        if (fabs(a[p][i]) < 1e-18) return false;
        for (int k = 0; k < NFREE; ++k) { const double t = a[i][k]; a[i][k] = a[p][k]; a[p][k] = t; }
        const double t = b[i]; b[i] = b[p]; b[p] = t;
        for (int k = i + 1; k < NFREE; ++k) {
            const double f = a[k][i] / a[i][i];
            for (int q = i; q < NFREE; ++q) a[k][q] -= f * a[i][q];
            b[k] -= f * b[i];
        }
    }
    for (int i = NFREE - 1; i >= 0; --i) { for (int k = i + 1; k < NFREE; ++k) b[i] -= a[i][k] * b[k]; b[i] /= a[i][i]; }
    return true;
}

static bool fit_color(const Step* a, const Step* b, Step* o)
{
    if (has_lut(a) || has_lut(b) || !full_mix(a) || !full_mix(b)) return false;
    float* m = (float*)malloc((size_t)(NCOL * (4 + 3 * (3 + NFREE))) * sizeof(float));
    if (!m) return false;
    float *px = m, *want = px + NCOL * 4, *now = want + NCOL * 3, *nxt = now + NCOL * 3, *jac = nxt + NCOL * 3;
    const RataFxDef* def = rata_fx_def_video(RATA_VPROC_COLOR);
    labs_of(a, b, px, want, NULL);
    /* it starts with what each of them says */
    if (a->nd.proc_type == RATA_VPROC_COLOR && b->nd.proc_type == RATA_VPROC_COLOR) {
        if (!rata_simplify_same(a, b, 0, o)) *o = *a;
    } else if (a->nd.proc_type == RATA_VPROC_COLOR) *o = *a;
    else if (b->nd.proc_type == RATA_VPROC_COLOR) *o = *b;
    else { *o = *b; make_type(o, RATA_VPROC_COLOR); }
    for (int k = 0; k < 2; ++k) {
        const Step* s = k ? b : a;
        if (s->nd.proc_type != RATA_VPROC_HSL) continue;
        float h = o->nd.fx.val[RATA_VCC_HUE] + s->nd.vp_hue;
        h -= 360.0f * roundf(h / 360.0f);
        rata_fx_set_value(&o->nd.fx, def, RATA_VCC_HUE, h);
        rata_fx_set_value(&o->nd.fx, def, RATA_VCC_SAT, o->nd.fx.val[RATA_VCC_SAT] + s->nd.vp_sat);
    }
    double e = labs_of(o, NULL, px, now, want), damp = 1e-3;
    const double good = NCOL * 3 * 1e-7;
    for (int it = 0; it < 24 && e > good && damp < 1e6; ++it) {
        double A[NFREE][NFREE], g[NFREE];
        for (int p = 0; p < NFREE; ++p) {
            const RataFxParamDesc* d = &def->params[kFree[p]];
            Step t = *o;
            const float h0 = 0.002f * (d->hi - d->lo), v = o->nd.fx.val[kFree[p]], h = v + h0 > d->hard_hi ? -h0 : h0;
            t.nd.fx.val[kFree[p]] = v + h;
            labs_of(&t, NULL, px, nxt, NULL);
            for (int i = 0; i < NCOL * 3; ++i) jac[p * NCOL * 3 + i] = (nxt[i] - now[i]) * h0 / h;
        }
        for (int p = 0; p < NFREE; ++p) {
            g[p] = 0.0;
            for (int i = 0; i < NCOL * 3; ++i) g[p] += (double)jac[p * NCOL * 3 + i] * (want[i] - now[i]);
            for (int q = 0; q < NFREE; ++q) { A[p][q] = 0.0; for (int i = 0; i < NCOL * 3; ++i) A[p][q] += (double)jac[p * NCOL * 3 + i] * jac[q * NCOL * 3 + i]; }
        }
        bool better = false;
        for (int r = 0; r < 6 && !better && damp < 1e6; ++r) {
            double B[NFREE][NFREE], x[NFREE];
            memcpy(B, A, sizeof(A));
            memcpy(x, g, sizeof(g));
            for (int p = 0; p < NFREE; ++p) B[p][p] = A[p][p] * (1.0 + damp) + 1e-9;
            if (!solve(B, x)) { damp *= 10.0; continue; }
            Step t = *o;
            for (int p = 0; p < NFREE; ++p) {
                const RataFxParamDesc* d = &def->params[kFree[p]];
                rata_fx_set_value(&t.nd.fx, def, kFree[p], clampf(o->nd.fx.val[kFree[p]] + (float)x[p] * 0.002f * (d->hi - d->lo), d->hard_lo, d->hard_hi));
            }
            const double q = labs_of(&t, NULL, px, nxt, want);
            if (q < e * 0.9999) {
                better = true;
                if (q > e * 0.995 && damp < 1e-6) it = 24;
                e = q; *o = t; damp *= 0.2;
                memcpy(now, nxt, NCOL * 3 * sizeof(float));
            } else damp *= 6.0;
        }
        if (!better) break;
    }
    free(m);
    return sqrt(e / NCOL) * 100.0 < 3.0;
}

int rata_simv_merge(const Step* a, const Step* b, int way, Step* o, bool* soft)
{
    const int x = a->nd.proc_type, y = b->nd.proc_type;
    if (is_color(a) && is_color(b)) {
        switch (way) {
        case 0: return x == y && x == RATA_VPROC_HSL ? merge_hsl(a, b, o) : x == y && x == RATA_VPROC_COLOR && !has_lut(a) && !has_lut(b) && rata_simplify_same(a, b, 0, o);
        case 1: return lut_beside(a, b, o);
        case 2: return tone_second(a, b, o);
        case 3: return tone_first(a, b, o);
        case 4: return mix_twice(a, b, o);
        case 5: return fit_color(a, b, o);
        default: return -1;
        }
    }
    if (x != y || way > (x == RATA_VPROC_DETAIL ? 5 : 1)) return -1;
    if (x == RATA_VPROC_TRANSFORM) { *soft = true; return merge_transform(a, b, way, o); }
    if (x == RATA_VPROC_DETAIL && way != 1) {
        static const float kB[6] = { 1.0f, 0.0f, 0.97f, 1.03f, 0.94f, 1.06f };                         /* small ones are not quite what they say */
        const float p = a->nd.fx.val[RATA_VDT_BLUR], q = b->nd.fx.val[RATA_VDT_BLUR];
        const bool  two = p > 0.0f && q > 0.0f;
        if (!rata_simplify_same(a, b, 0, o) && !two) return 0;
        if (way > 1 && !two) return 0;
        return !two || set_val(o, RATA_VDT_BLUR, kB[way] * sqrtf(p * p + q * q));                      /* blurs add up like this */
    }
    return rata_simplify_same(a, b, way, o);
}

bool rata_simv_fixed(const Step* s)
{
    if (rata_vproc_is_analyzer(s->nd.proc_type)) return true;
    if (s->nd.proc_type == RATA_VPROC_KEYER) return lroundf(s->nd.fx.val[RATA_VKY_VIEW]) != RATA_VKY_VIEW_COMPOSITE;
    return has_lut(s) && !rata_lut_load(s->nd.vc_lut_path);       /* its file is not there now; it may come back */
}

bool rata_simv_idle(const Step* s)
{
    RataVideoFx fx;
    if (rata_vproc_is_analyzer(s->nd.proc_type)) return false;
    if (s->nd.bypass) return true;
    const bool off = s->nd.proc_type == RATA_VPROC_HSL ? !s->nd.vp_hsl_on : s->nd.proc_type == RATA_VPROC_CURVE ? !s->nd.vp_curve.enabled : !s->nd.fx.on;
    if (off) return true;
    return !rata_simv_fixed(s) && !rata_vfx_prepare(&fx, &s->nd);
}
