/* Gain (table-driven): level, pan, channel routing, width, mono lows, polarity, delay and DC
   removal. Everything is smoothed, and with every control at its default the samples come out
   exactly as they went in.

   pan law  : how much quieter the center is than the sides. At 0 dB the center passes unchanged
              and panning only lowers the far side (balance); at -3 dB the sum keeps its power,
              at -6 dB its amplitude.
   mono low : the side signal is high-passed (24 dB/oct), so only the stereo part of the lows goes
   delay    : fractional; a new time is reached by crossfading between two reads, without the
              pitch bend of a sliding one */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

typedef struct Gai {
    float  sr;
    float  s_lv[2];              /* smoothed left / right level (pan and polarity included) */
    float  s_w;
    float  s_m[2][2];            /* channel matrix [out][in] */
    bool   s_init;
    RataBq mb[2];
    bool   mb_on;
    RataDl dl[2];
    float  d0[2], d1[2], dx;     /* delay read now, next one, crossfade position (0 = settled) */
    float  dc_x[2], dc_y[2];
} Gai;

void* rata_gain_create(uint32_t sr)
{
    Gai* g = (Gai*)calloc(1, sizeof(Gai));
    if (!g) return NULL;
    g->sr = (float)(sr ? sr : 48000u);
    uint32_t n = (uint32_t)((RATA_GAI_MAX_DELAY_MS + 100.0f) * 0.001f * g->sr) + 16u;
    if (!rata_dl_alloc(&g->dl[0], n) || !rata_dl_alloc(&g->dl[1], n)) { rata_gain_destroy(g); return NULL; }
    return g;
}

void rata_gain_destroy(void* p)
{
    Gai* g = (Gai*)p;
    if (!g) return;
    rata_dl_free(&g->dl[0]);
    rata_dl_free(&g->dl[1]);
    free(g);
}

void rata_gain_reset(void* p)
{
    Gai* g = (Gai*)p;
    if (!g) return;
    for (int c = 0; c < 2; ++c) {
        rata_dl_clear(&g->dl[c]);
        rata_bq_clear(&g->mb[c]);
        g->dc_x[c] = g->dc_y[c] = 0.0f;
    }
    g->dx = 0.0f;
    g->s_init = false;
}

void rata_gain_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Gai* g = (Gai*)p;
    if (!g || !fx) return;
    double f = fx->val[RATA_GAI_MONO_BELOW], nyq = (double)sr * 0.45;
    bool on = f > 10.5;
    if (on) {
        if (f > nyq) f = nyq;
        rata_bq_hp(&g->mb[0], f, 0.5412, (double)sr);
        rata_bq_hp(&g->mb[1], f, 1.3066, (double)sr);
        if (!g->mb_on) { rata_bq_clear(&g->mb[0]); rata_bq_clear(&g->mb[1]); }
    }
    g->mb_on = on;
}

/* Delay in samples; under 1 sample the linear read keeps 0 exact */
static float read_delay(const RataDl* d, float t)
{
    if (t < 2.0f) {
        uint32_t i = (uint32_t)t;
        float fr = t - (float)i;
        float a = rata_dl_read_int(d, i + 1u);
        return fr > 0.0f ? a + fr * (rata_dl_read_int(d, i + 2u) - a) : a;
    }
    /* rata_dl_read(d, x) is the sample x writes ago, counted from the next write */
    return rata_dl_read(d, t + 1.0f);
}

/* Level of each side: pan and polarity included */
static void side_levels(const float* v, float t_lv[2])
{
    float lin = v[RATA_GAI_LEVEL] <= -119.9f ? 0.0f : rata_db_to_lin(v[RATA_GAI_LEVEL]);
    float pan = rata_proc_clampf(v[RATA_GAI_PAN] * 0.01f, -1.0f, 1.0f);
    float law = rata_proc_clampf(v[RATA_GAI_PAN_LAW], -6.0f, 0.0f);
    /* near side: from the center level up to 0 dB; far side: from the center level to silence */
    float ce = rata_db_to_lin(law), a = fabsf(pan);
    float near_g = 1.0f, far_g;
    if (law > -0.05f) far_g = cosf(a * 1.5707963f);
    else {
        /* sin^e keeps the chosen law at the center for every position in between */
        float e = law / -3.0103f;
        near_g = a >= 1.0f ? 1.0f : powf(sinf((1.0f + a) * 0.78539816f), e);
        far_g  = a >= 1.0f ? 0.0f : powf(sinf((1.0f - a) * 0.78539816f), e);
        if (a < 1e-4f) near_g = far_g = ce;
    }
    t_lv[0] = lin * (pan > 0.0f ? far_g : near_g);
    t_lv[1] = lin * (pan < 0.0f ? far_g : near_g);
    if (v[RATA_GAI_INV_L] >= 0.5f) t_lv[0] = -t_lv[0];
    if (v[RATA_GAI_INV_R] >= 0.5f) t_lv[1] = -t_lv[1];
}

bool rata_gain_levels(const RataFxSettings* fx, float lv[2])
{
    const float* v = fx->val;
    side_levels(v, lv);
    return lroundf(v[RATA_GAI_CHANNELS]) == 0 && v[RATA_GAI_WIDTH] == 100.0f && v[RATA_GAI_MONO_BELOW] <= 10.5f && v[RATA_GAI_DELAY] <= 0.0f &&
           v[RATA_GAI_DELAY_LR] == 0.0f && v[RATA_GAI_DC] < 0.5f;
}

void rata_gain_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Gai* g = (Gai*)p;
    if (!g || !fx) return;
    const float* v = fx->val;
    float t_lv[2];
    side_levels(v, t_lv);
    static const float kM[7][2][2] = {
        { { 1.0f, 0.0f }, { 0.0f, 1.0f } },   { { 0.0f, 1.0f }, { 1.0f, 0.0f } },   { { 0.5f, 0.5f }, { 0.5f, 0.5f } },
        { { 1.0f, 0.0f }, { 1.0f, 0.0f } },   { { 0.0f, 1.0f }, { 0.0f, 1.0f } },   { { 0.5f, 0.5f }, { 0.5f, 0.5f } },
        { { 0.5f, -0.5f }, { -0.5f, 0.5f } }
    };
    int ci = (int)lroundf(v[RATA_GAI_CHANNELS]);
    if (ci < 0 || ci > 6) ci = 0;
    float t_w = rata_proc_clampf(v[RATA_GAI_WIDTH] * 0.01f, 0.0f, 4.0f);
    float base = rata_proc_clampf(v[RATA_GAI_DELAY], 0.0f, RATA_GAI_MAX_DELAY_MS), off = rata_proc_clampf(v[RATA_GAI_DELAY_LR], -100.0f, 100.0f);
    float want[2] = { (base + (off < 0.0f ? -off : 0.0f)) * 0.001f * g->sr, (base + (off > 0.0f ? off : 0.0f)) * 0.001f * g->sr };
    bool  dc = v[RATA_GAI_DC] >= 0.5f;
    float dc_r = expf(-2.0f * (float)M_PI * 5.0f / g->sr);
    float ks = rata_coef_ms(10.0f, g->sr), kx = 1.0f / (0.020f * g->sr);

    if (!g->s_init) {
        g->s_lv[0] = t_lv[0]; g->s_lv[1] = t_lv[1];
        g->s_w = t_w;
        memcpy(g->s_m, kM[ci], sizeof(g->s_m));
        g->d0[0] = g->d1[0] = want[0]; g->d0[1] = g->d1[1] = want[1];
        g->dx = 0.0f;
        g->s_init = true;
    }
    if (g->dx <= 0.0f && (fabsf(want[0] - g->d0[0]) > 1e-3f || fabsf(want[1] - g->d0[1]) > 1e-3f)) {
        g->d1[0] = want[0]; g->d1[1] = want[1];
        g->dx = kx;
    }

    /* Nothing on its way to a new value and no delay: one matrix for the block */
    if (g->dx <= 0.0f && g->d0[0] <= 0.0f && g->d0[1] <= 0.0f && !dc && !g->mb_on && g->s_w == t_w && g->s_lv[0] == t_lv[0] && g->s_lv[1] == t_lv[1] &&
        memcmp(g->s_m, kM[ci], sizeof(g->s_m)) == 0) {
        const float m00 = g->s_m[0][0], m01 = g->s_m[0][1], m10 = g->s_m[1][0], m11 = g->s_m[1][1], lv0 = t_lv[0], lv1 = t_lv[1];
        for (uint32_t f = 0; f < n; ) {
            uint32_t w = g->dl[0].w, k = g->dl[0].mask + 1u - w;
            if (k > n - f) k = n - f;
            float *restrict x = lr + 2u * f, *restrict a0 = g->dl[0].buf + w, *restrict a1 = g->dl[1].buf + w;
            for (uint32_t i = 0; i < k; ++i) {
                float l = m00 * x[2u * i] + m01 * x[2u * i + 1u], r = m10 * x[2u * i] + m11 * x[2u * i + 1u];
                if (t_w != 1.0f) { float m = 0.5f * (l + r), s = 0.5f * (l - r) * t_w; l = m + s; r = m - s; }
                a0[i] = l;
                a1[i] = r;
                x[2u * i]      = l * lv0;
                x[2u * i + 1u] = r * lv1;
            }
            g->dl[0].w = g->dl[1].w = (w + k) & g->dl[0].mask;
            f += k;
        }
        return;
    }

    for (uint32_t f = 0; f < n; ++f) {
        float in[2] = { lr[f * 2u], lr[f * 2u + 1u] }, x[2];
        for (int o = 0; o < 2; ++o) for (int i = 0; i < 2; ++i) g->s_m[o][i] += (kM[ci][o][i] - g->s_m[o][i]) * ks;
        x[0] = g->s_m[0][0] * in[0] + g->s_m[0][1] * in[1];
        x[1] = g->s_m[1][0] * in[0] + g->s_m[1][1] * in[1];
        g->s_w += (t_w - g->s_w) * ks;
        if (g->s_w != 1.0f || g->mb_on) {
            float m = 0.5f * (x[0] + x[1]), s = 0.5f * (x[0] - x[1]) * g->s_w;
            if (g->mb_on) s = rata_bq_tick(&g->mb[1], 0, rata_bq_tick(&g->mb[0], 0, s));
            x[0] = m + s; x[1] = m - s;
        }
        for (int c = 0; c < 2; ++c) {
            rata_dl_write(&g->dl[c], x[c]);
            float y = (g->d0[c] > 0.0f) ? read_delay(&g->dl[c], g->d0[c]) : x[c];
            if (g->dx > 0.0f) y += g->dx * (((g->d1[c] > 0.0f) ? read_delay(&g->dl[c], g->d1[c]) : x[c]) - y);
            if (dc) {
                float h = y - g->dc_x[c] + dc_r * g->dc_y[c];
                g->dc_x[c] = y;
                g->dc_y[c] = rata_flush(h);
                y = h;
            }
            g->s_lv[c] += (t_lv[c] - g->s_lv[c]) * ks;
            lr[f * 2u + (uint32_t)c] = y * g->s_lv[c];
        }
        if (g->dx > 0.0f) {
            g->dx += kx;
            if (g->dx >= 1.0f) { g->d0[0] = g->d1[0]; g->d0[1] = g->d1[1]; g->dx = 0.0f; }
        }
    }
    /* Land exactly on the targets: neutral settings are bit-exact */
    if (fabsf(g->s_w - t_w) < 1e-5f) g->s_w = t_w;
    for (int c = 0; c < 2; ++c) {
        if (fabsf(g->s_lv[c] - t_lv[c]) < 1e-6f) g->s_lv[c] = t_lv[c];
        for (int i = 0; i < 2; ++i) if (fabsf(g->s_m[c][i] - kM[ci][c][i]) < 1e-6f) g->s_m[c][i] = kM[ci][c][i];
    }
    rata_bq_flush(&g->mb[0]);
    rata_bq_flush(&g->mb[1]);
}