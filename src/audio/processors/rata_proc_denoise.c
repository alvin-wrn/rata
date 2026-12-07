/* Noise Reduction (table-driven): spectral detection, zero-latency filtering.

   A spectral denoiser normally resynthesises the sound from its FFT frames and delays it by a
   whole frame. Here the FFT only listens: it decides how much each frequency has to come down, and
   that curve drives the resonator bank of rata_proc_eq.c, which filters the signal itself.
   The sound is not delayed; only the decisions are as late as half a frame (about 10 ms), and
   Lookahead can cover that.

   noise   : Follow tracks the minimum of each frequency's smoothed power over Follows Changes In
             (speech and music leave gaps, steady noise does not); Learn averages whatever is
             heard while it is selected; Use What Was Learned keeps that profile.
   gain    : per frequency, full Reduction well under noise + threshold, none well over it, smooth
             over the knee; then smoothed across frequency and in time (opens fast, closes slowly)
   attacks : a sound that starts is let through whole at once. Six band-pass filters compare the
             instantaneous power with the noise expected in each band; when one is clearly over it
             and the filter is still closed there, the output moves to the untouched signal within
             half a millisecond and returns when the spectral decision has had time to arrive. The
             band has to fall quiet before it can do it again.
   hum     : narrow notches at the mains frequency and its harmonics
   cost    : the FFT and the filter design run in different audio blocks */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define DNS_MAX_N 4096
#define DNS_SUB   8
#define DNS_HUM   24
#define DNS_K     RATA_EQ_K
#define DNS_ONS   6

typedef struct HumBq { double b0, b1, b2, a1, a2, s1[2], s2[2]; } HumBq;

typedef struct Dns {
    uint32_t sr;
    int      N, bits, hop;
    float   *win, *ring, *fr, *fi, *cs, *sn;
    float*   pre;                    /* running sum of the power spectrum */
    int      wpos, hop_pos, stage;   /* stage 1: a decision waits to become a filter */
    float    b_lo[DNS_K], b_hi[DNS_K];   /* bins each frequency averages */
    float    oct[DNS_K];             /* octave position */
    float    p_db[DNS_K], ps[DNS_K];     /* fast power, smoothed power */
    float    mn[DNS_SUB][DNS_K], noise[DNS_K], learned[DNS_K], weight[DNS_K];
    float    gr[DNS_K];              /* smoothed reduction, dB (<= 0) */
    int      sub_i;
    float    sub_t;
    uint32_t frames;
    float    learn_n;
    int      profile;
    RataEqBank bank;
    RataDl   la[2];
    HumBq    hum[DNS_HUM];
    int      n_hum;
    float    on_b0[DNS_ONS], on_a1[DNS_ONS], on_a2[DNS_ONS];   /* band-pass b0 (1 - z^-2) */
    float    on_s1[2][DNS_ONS], on_s2[2][DNS_ONS];
    float    on_k[DNS_ONS], on_pw[DNS_ONS], on_gain[DNS_ONS];  /* smoothing, power, power a unit density gives */
    float    on_thr[DNS_ONS], on_need[DNS_ONS];                /* power that opens, how closed the band is */
    float    on_left[DNS_ONS], on_hold;       /* frames an attack still lasts, and its length */
    float    on_quiet[DNS_ONS], on_rearm;
    int      on_at[DNS_ONS];
    float    open;
    float    s_mix, s_lis;
    bool     s_init;
    float    m_in, m_gr;
} Dns;

static void fft(Dns* d)
{
    int N = d->N;
    float *re = d->fr, *im = d->fi;
    for (int i = 1, j = 0; i < N; ++i) {
        int b = N >> 1;
        for (; j & b; b >>= 1) j ^= b;
        j ^= b;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= N; len <<= 1) {
        int h = len >> 1, st = N / len;
        for (int i = 0; i < N; i += len) {
            for (int k = 0; k < h; ++k) {
                float c = d->cs[k * st], s = d->sn[k * st];
                float xr = re[i + k + h] * c - im[i + k + h] * s, xi = re[i + k + h] * s + im[i + k + h] * c;
                re[i + k + h] = re[i + k] - xr; im[i + k + h] = im[i + k] - xi;
                re[i + k] += xr; im[i + k] += xi;
            }
        }
    }
}

void* rata_dns_create(uint32_t sr)
{
    Dns* d = (Dns*)calloc(1, sizeof(Dns));
    if (!d) return NULL;
    d->sr = sr ? sr : 48000u;
    d->N = d->sr <= 50000u ? 1024 : d->sr <= 100000u ? 2048 : DNS_MAX_N;
    d->hop = d->N / 4;
    size_t N = (size_t)d->N;
    d->win  = (float*)malloc(N * sizeof(float));
    d->ring = (float*)calloc(N * 2u, sizeof(float));
    d->fr   = (float*)malloc(N * sizeof(float));
    d->fi   = (float*)malloc(N * sizeof(float));
    d->cs   = (float*)malloc(N / 2u * sizeof(float));
    d->sn   = (float*)malloc(N / 2u * sizeof(float));
    d->pre  = (float*)malloc((N / 2u + 2u) * sizeof(float));
    uint32_t la = (uint32_t)(RATA_DYN_MAX_LOOKAHEAD_MS * 0.001f * (float)d->sr) + 8u;
    rata_eq_bank_prepare(d->sr);
    const float* hz = rata_eq_bank_freqs(d->sr);
    if (!d->win || !d->ring || !d->fr || !d->fi || !d->cs || !d->sn || !d->pre || !hz ||
        !rata_dl_alloc(&d->la[0], la) || !rata_dl_alloc(&d->la[1], la)) { rata_dns_destroy(d); return NULL; }
    double norm = 0.0;
    for (int i = 0; i < d->N; ++i) { double w = 0.5 - 0.5 * cos(2.0 * M_PI * i / d->N); d->win[i] = (float)w; norm += w * w; }
    for (int i = 0; i < d->N; ++i) d->win[i] /= (float)sqrt(norm);
    for (int i = 0; i < d->N / 2; ++i) { d->cs[i] = (float)cos(2.0 * M_PI * i / d->N); d->sn[i] = (float)-sin(2.0 * M_PI * i / d->N); }
    for (int k = 0; k < DNS_K; ++k) {
        float c = hz[k] * (float)d->N / (float)d->sr, w = c * 0.06f;   /* 1/6 octave, at least 3 bins */
        if (w < 1.5f) w = 1.5f;
        d->b_lo[k] = rata_proc_clampf(c - w + 0.5f, 0.0f, (float)d->N * 0.5f - 1.0f);
        d->b_hi[k] = rata_proc_clampf(c + w + 0.5f, 1.0f, (float)d->N * 0.5f);
        d->oct[k]  = log2f(hz[k]);
    }
    d->on_rearm = 0.030f * (float)d->sr;
    d->on_hold = 1.25f * (float)d->N;   /* a frame to hear it, a hop to move there */
    static const float kOnHz[DNS_ONS] = { 160.0f, 400.0f, 1000.0f, 2500.0f, 6000.0f, 12500.0f };
    for (int b = 0; b < DNS_ONS; ++b) {
        double w = 2.0 * M_PI * kOnHz[b] / (double)d->sr, al = sin(w) * 0.5, a0 = 1.0 + al;   /* Q 1 */
        d->on_b0[b] = (float)(al / a0);
        d->on_a1[b] = (float)(-2.0 * cos(w) / a0);
        d->on_a2[b] = (float)((1.0 - al) / a0);
        d->on_gain[b] = (float)(al / a0);   /* sum of h^2 of this filter is exactly b0 */
        d->on_k[b] = (float)(1.0 - exp(-(double)kOnHz[b] / (double)d->sr));
        int at = 0;
        while (at < DNS_K - 1 && hz[at] < kOnHz[b]) ++at;
        d->on_at[b] = at;
    }
    rata_dns_reset(d);
    return d;
}

void rata_dns_destroy(void* p)
{
    Dns* d = (Dns*)p;
    if (!d) return;
    free(d->win); free(d->ring); free(d->fr); free(d->fi); free(d->cs); free(d->sn); free(d->pre);
    rata_dl_free(&d->la[0]);
    rata_dl_free(&d->la[1]);
    free(d);
}

/* Bypassing keeps the learned profile */
void rata_dns_reset(void* p)
{
    Dns* d = (Dns*)p;
    if (!d) return;
    memset(d->ring, 0, (size_t)d->N * 2u * sizeof(float));
    d->wpos = d->hop_pos = d->stage = 0;
    for (int k = 0; k < DNS_K; ++k) {
        d->ps[k] = d->noise[k] = 0.0f;
        d->p_db[k] = -160.0f;
        d->gr[k] = 0.0f;
        for (int s = 0; s < DNS_SUB; ++s) d->mn[s][k] = 1e30f;
    }
    d->sub_i = 0;
    d->sub_t = 0.0f;
    d->frames = 0u;
    rata_eq_bank_clear(&d->bank);
    rata_dl_clear(&d->la[0]);
    rata_dl_clear(&d->la[1]);
    for (int h = 0; h < DNS_HUM; ++h) memset(d->hum[h].s1, 0, sizeof(double) * 4u);
    memset(d->on_s1, 0, sizeof(d->on_s1));
    memset(d->on_s2, 0, sizeof(d->on_s2));
    for (int b = 0; b < DNS_ONS; ++b) { d->on_pw[b] = d->on_need[b] = 0.0f; d->on_thr[b] = 1e30f; d->on_left[b] = d->on_hold; d->on_quiet[b] = 0.0f; }
    d->open = 0.0f;
    d->s_init = false;
    d->m_in = -120.0f;
    d->m_gr = 0.0f;
}

void rata_dns_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Dns* d = (Dns*)p;
    if (!d || !fx) return;
    const float* v = fx->val;
    const RataEqCurve* c = &fx->curve[RATA_DNS_C_WEIGHT];
    const float* hz = rata_eq_bank_freqs(d->sr);
    float smp[128];
    bool cv = c->enabled && c->num_pts >= 2 && c->x_min > 0.0f && c->x_max > c->x_min && hz;
    if (cv) rata_curve_sample(c, smp, 128);
    for (int k = 0; k < DNS_K; ++k) {
        float w = 0.0f;
        if (cv) {
            float x = logf(hz[k] / c->x_min) / logf(c->x_max / c->x_min) * 127.0f;
            if (x <= 0.0f) w = smp[0]; else if (x >= 127.0f) w = smp[127];
            else { int i = (int)x; w = smp[i] + (x - (float)i) * (smp[i + 1] - smp[i]); }
        }
        d->weight[k] = w;
    }
    int prof = (int)lroundf(v[RATA_DNS_PROFILE]);
    if (prof == RATA_DNSP_LEARN && d->profile != RATA_DNSP_LEARN) d->learn_n = 0.0f;
    d->profile = prof;

    float depth = rata_proc_clampf(v[RATA_DNS_HUM], 0.0f, 80.0f);
    int   nh = depth > 0.01f ? (int)lroundf(rata_proc_clampf(v[RATA_DNS_HUM_HARM], 1.0f, (float)DNS_HUM)) : 0;
    double f0 = rata_proc_clampf(v[RATA_DNS_HUM_FREQ], 20.0f, 400.0f), G = pow(10.0, -(double)depth / 20.0);
    double bw = rata_proc_clampf(v[RATA_DNS_HUM_WIDTH], 0.1f, 40.0f);
    int made = 0;
    for (int h = 0; h < nh; ++h) {
        double f = f0 * (double)(h + 1);
        if (f > (double)sr * 0.45) break;
        /* 1 + (G - 1) BP: the width stays the same at any depth */
        double w = 2.0 * M_PI * f / (double)sr, t = tan(M_PI * bw / (double)sr), a0 = 1.0 + t;
        HumBq* q = &d->hum[made++];
        q->a1 = -2.0 * cos(w) / a0;
        q->a2 = (1.0 - t) / a0;
        q->b0 = (1.0 + G * t) / a0;
        q->b1 = q->a1;
        q->b2 = (1.0 - G * t) / a0;
        if (made > d->n_hum) memset(q->s1, 0, sizeof(double) * 4u);
    }
    d->n_hum = made;
}

/* 0..1: how much of the untouched signal a starting sound needs right now, per frame */
static void onsets(Dns* d, const float* lr, uint32_t n, float amount, float* open)
{
    float up = rata_coef_ms(0.3f, (float)d->sr), down = rata_coef_ms(12.0f, (float)d->sr);
    for (uint32_t f = 0; f < n; ++f) {
        float e[DNS_ONS] = { 0.0f }, t = 0.0f;
        for (int c = 0; c < 2; ++c) {
            float x = lr[f * 2u + (uint32_t)c];
            for (int b = 0; b < DNS_ONS; ++b) {
                float y = d->on_b0[b] * x + d->on_s1[c][b];
                d->on_s1[c][b] = d->on_s2[c][b] - d->on_a1[b] * y;
                d->on_s2[c][b] = -d->on_b0[b] * x - d->on_a2[b] * y;
                e[b] += y * y;
            }
        }
        for (int b = 0; b < DNS_ONS; ++b) {
            d->on_pw[b] += (e[b] - d->on_pw[b]) * d->on_k[b];
            bool loud = d->on_pw[b] > d->on_thr[b];
            /* A voice is loud and quiet again every few ms: only a lasting pause arms the band */
            if (loud) d->on_quiet[b] = 0.0f;
            else if ((d->on_quiet[b] += 1.0f) > d->on_rearm) d->on_left[b] = d->on_hold;
            if (d->on_left[b] > 0.0f && (loud || d->on_left[b] < d->on_hold)) {
                d->on_left[b] -= 1.0f;
                t = d->on_need[b] > t ? d->on_need[b] : t;
            }
        }
        t *= amount;
        d->open += (t - d->open) * (t > d->open ? up : down);
        open[f] = d->open;
    }
    for (int b = 0; b < DNS_ONS; ++b) {
        d->on_pw[b] = rata_flush(d->on_pw[b]);
        for (int c = 0; c < 2; ++c) { d->on_s1[c][b] = rata_flush(d->on_s1[c][b]); d->on_s2[c][b] = rata_flush(d->on_s2[c][b]); }
    }
    d->open = rata_flush(d->open);
}

static void analyse(Dns* d, const float* v)
{
    int N = d->N, half = N / 2;
    float dt = (float)d->hop / (float)d->sr;
    /* One complex transform carries both channels: |Z(k)|^2 + |Z(N-k)|^2 = 2 (|L|^2 + |R|^2) */
    for (int i = 0; i < N; ++i) {
        int j = (d->wpos + i) & (N - 1);
        d->fr[i] = d->ring[j * 2] * d->win[i];
        d->fi[i] = d->ring[j * 2 + 1] * d->win[i];
    }
    fft(d);
    d->pre[0] = 0.0f;
    double run = 0.0;
    for (int k = 0; k <= half; ++k) {
        int m = (N - k) & (N - 1);
        run += 0.5 * ((double)d->fr[k] * d->fr[k] + (double)d->fi[k] * d->fi[k] + (double)d->fr[m] * d->fr[m] + (double)d->fi[m] * d->fi[m]);
        d->pre[k + 1 > half + 1 ? half + 1 : k + 1] = (float)run;
    }
    /* Minimum tracking: a ring of sub-windows that together span the adaptation time */
    float sub_len = rata_proc_clampf(v[RATA_DNS_ADAPT], 0.2f, 120.0f) / (float)DNS_SUB;
    d->sub_t += dt;
    if (d->sub_t >= sub_len) {
        d->sub_t = 0.0f;
        d->sub_i = (d->sub_i + 1) % DNS_SUB;
        for (int k = 0; k < DNS_K; ++k) d->mn[d->sub_i][k] = 1e30f;
    }
    d->frames++;
    float k_ps = 1.0f - expf(-dt / 0.060f);
    if (d->frames < 4u) k_ps = 1.0f;
    bool learn = d->profile == RATA_DNSP_LEARN;
    if (learn) d->learn_n += 1.0f;
    for (int k = 0; k < DNS_K; ++k) {
        float a = d->b_lo[k], b = d->b_hi[k];
        int ia = (int)a, ib = (int)b;
        float pa = d->pre[ia] + (a - (float)ia) * (d->pre[ia + 1] - d->pre[ia]);
        float pb = (ib > half) ? d->pre[half + 1] : d->pre[ib] + (b - (float)ib) * (d->pre[ib + 1] - d->pre[ib]);
        float pw = (pb - pa) / (b - a > 0.5f ? b - a : 0.5f);
        if (!(pw > 1e-16f)) pw = 1e-16f;
        d->ps[k] += (pw - d->ps[k]) * k_ps;
        if (d->frames >= 4u && d->ps[k] < d->mn[d->sub_i][k]) d->mn[d->sub_i][k] = d->ps[k];
        if (learn) d->learned[k] += (pw - d->learned[k]) / d->learn_n;
        if (d->profile == RATA_DNSP_FOLLOW || (d->learn_n < 1.0f)) {
            float m = 1e30f;
            for (int s = 0; s < DNS_SUB; ++s) if (d->mn[s][k] < m) m = d->mn[s][k];
            d->noise[k] = m < 1e29f ? m * 1.6f : 0.0f;   /* a minimum sits about 2 dB under the mean */
        } else {
            d->noise[k] = d->learned[k];
        }
        d->p_db[k] = 10.0f * log10f(pw);
    }

    /* Reduction wanted at each frequency */
    float red = v[RATA_DNS_REDUCE], thr = v[RATA_DNS_THRESH], knee = v[RATA_DNS_KNEE] < 0.5f ? 0.5f : v[RATA_DNS_KNEE];
    float want[DNS_K], lo = log2f(v[RATA_DNS_LO] > 10.0f ? v[RATA_DNS_LO] : 10.0f), hi = log2f(v[RATA_DNS_HI] > 10.0f ? v[RATA_DNS_HI] : 10.0f);
    bool lo_open = v[RATA_DNS_LO] <= 20.5f, hi_open = v[RATA_DNS_HI] >= 19999.0f;
    for (int k = 0; k < DNS_K; ++k) {
        float w = 0.0f;
        if (d->noise[k] > 1e-15f) {
            float over = d->p_db[k] - 10.0f * log10f(d->noise[k]) - thr;
            float t = rata_proc_clampf(0.5f - over / knee, 0.0f, 1.0f);
            float r = red > 0.0f ? red + d->weight[k] : 0.0f;
            w = (r > 0.0f ? r : 0.0f) * t * t * (3.0f - 2.0f * t);
        }
        float m = 1.0f;   /* a third of an octave of fade at the ends of the range */
        if (!lo_open) m *= rata_proc_clampf((d->oct[k] - lo) * 3.0f + 1.0f, 0.0f, 1.0f);
        if (!hi_open) m *= rata_proc_clampf((hi - d->oct[k]) * 3.0f + 1.0f, 0.0f, 1.0f);
        want[k] = -w * m;
    }
    float sm = v[RATA_DNS_SMOOTH] * 0.5f;
    if (sm > 0.01f) {
        double cum[DNS_K + 1];
        cum[0] = 0.0;
        for (int k = 0; k < DNS_K; ++k) cum[k + 1] = cum[k] + (double)want[k];
        int a = 0, b = 0;
        for (int k = 0; k < DNS_K; ++k) {
            while (d->oct[a] < d->oct[k] - sm) ++a;
            while (b < DNS_K && d->oct[b] <= d->oct[k] + sm) ++b;
            want[k] = (float)((cum[b] - cum[a]) / (double)(b - a));
        }
    }
    float ka = 1.0f - expf(-dt * 1000.0f / rata_proc_clampf(v[RATA_DNS_ATTACK], 0.5f, 1000.0f));
    float kr = 1.0f - expf(-dt * 1000.0f / rata_proc_clampf(v[RATA_DNS_RELEASE], 1.0f, 5000.0f));
    float mean = 0.0f;
    for (int k = 0; k < DNS_K; ++k) {
        d->gr[k] += (want[k] - d->gr[k]) * (want[k] > d->gr[k] ? ka : kr);
        mean += d->gr[k];
    }
    d->m_gr = mean / (float)DNS_K;
    /* Attacks: 12 dB over the mean is something the noise alone reaches about once in millions */
    float over = rata_db_to_lin(2.0f * (thr + 6.0f > 12.0f ? thr + 6.0f : 12.0f));
    for (int b = 0; b < DNS_ONS; ++b) {
        int at = d->on_at[b];
        d->on_thr[b] = d->noise[at] > 1e-15f ? d->noise[at] * d->on_gain[b] * over : 1e30f;
        d->on_need[b] = rata_proc_clampf((-d->gr[at] - 1.0f) / 5.0f, 0.0f, 1.0f);
    }
    d->stage = 1;
}

void rata_dns_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Dns* d = (Dns*)p;
    if (!d || !fx) return;
    const float* v = fx->val;
    float t_mix = rata_proc_clampf(v[RATA_DNS_MIX] * 0.01f, 0.0f, 1.0f), t_lis = v[RATA_DNS_LISTEN] >= 0.5f ? 1.0f : 0.0f;
    uint32_t la = (uint32_t)(rata_proc_clampf(v[RATA_DNS_LOOKAHEAD], 0.0f, RATA_DYN_MAX_LOOKAHEAD_MS) * 0.001f * (float)d->sr + 0.5f);
    float ks = rata_coef_ms(15.0f, (float)d->sr), pk = 0.0f;
    if (!d->s_init) { d->s_mix = t_mix; d->s_lis = t_lis; d->s_init = true; }

    if (d->stage == 1) {
        rata_eq_bank_target(&d->bank, d->gr, d->sr, (uint32_t)d->hop);
        d->stage = 0;
    }
    bool due = false;
    while (n > 0u) {
        uint32_t m = n > 64u ? 64u : n;
        float dry[128], open[64];
        onsets(d, lr, m, rata_proc_clampf(v[RATA_DNS_ONSET] * 0.01f, 0.0f, 1.0f), open);
        for (uint32_t f = 0; f < m; ++f) {
            float l = lr[f * 2u], r = lr[f * 2u + 1u];
            d->ring[d->wpos * 2] = l;
            d->ring[d->wpos * 2 + 1] = r;
            d->wpos = (d->wpos + 1) & (d->N - 1);
            pk = fmaxf(pk, fmaxf(fabsf(l), fabsf(r)));
            if (la > 0u) {
                rata_dl_write(&d->la[0], l);
                rata_dl_write(&d->la[1], r);
                l = rata_dl_read_int(&d->la[0], la + 1u);
                r = rata_dl_read_int(&d->la[1], la + 1u);
                lr[f * 2u] = l; lr[f * 2u + 1u] = r;
            }
            dry[f * 2u] = l; dry[f * 2u + 1u] = r;
        }
        d->hop_pos += (int)m;
        if (d->hop_pos >= d->hop) { d->hop_pos -= d->hop; due = true; }
        for (int h = 0; h < d->n_hum; ++h) {
            HumBq* q = &d->hum[h];
            for (uint32_t c = 0; c < 2u; ++c) {
                double s1 = q->s1[c], s2 = q->s2[c];
                for (uint32_t f = 0; f < m; ++f) {
                    double x = (double)lr[f * 2u + c], y = q->b0 * x + s1;
                    s1 = q->b1 * x - q->a1 * y + s2;
                    s2 = q->b2 * x - q->a2 * y;
                    lr[f * 2u + c] = (float)y;
                }
                q->s1[c] = fabs(s1) > 1e-20 ? s1 : 0.0;
                q->s2[c] = fabs(s2) > 1e-20 ? s2 : 0.0;
            }
        }
        float hum[128];   /* an attack skips the noise filter, not the hum removal */
        memcpy(hum, lr, m * 2u * sizeof(float));
        rata_eq_bank_process(&d->bank, lr, m);
        for (uint32_t f = 0; f < m; ++f) {
            lr[f * 2u]      += open[f] * (hum[f * 2u] - lr[f * 2u]);
            lr[f * 2u + 1u] += open[f] * (hum[f * 2u + 1u] - lr[f * 2u + 1u]);
        }
        for (uint32_t f = 0; f < m; ++f) {
            d->s_mix += (t_mix - d->s_mix) * ks;
            d->s_lis += (t_lis - d->s_lis) * ks;
            for (uint32_t c = 0; c < 2u; ++c) {
                float x = dry[f * 2u + c], y = x + d->s_mix * (lr[f * 2u + c] - x);
                lr[f * 2u + c] = y + d->s_lis * ((x - lr[f * 2u + c]) - y);
            }
        }
        lr += m * 2u;
        n -= m;
    }
    d->m_in = rata_lin_to_db(pk + 1e-7f);
    if (due) analyse(d, v);
}

void rata_dns_meters(const void* p, float* in_db, float* gr_db)
{
    const Dns* d = (const Dns*)p;
    if (in_db) *in_db = d ? d->m_in : -120.0f;
    if (gr_db) *gr_db = d ? d->m_gr : 0.0f;
}