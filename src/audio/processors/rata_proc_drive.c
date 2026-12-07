/* Overdrive, Distortion and Fuzz: one engine, the same controls, different defaults.

   Chain (base rate unless noted):
     input gain -> [band split: lows below the split go round the clipper, clean]
     -> low cut / high cut / mid focus -> Pre EQ curve -> emphasis shelf (+E)
     -> [oversampled: 1..4 gain stages (drive shared between them, coupling high-pass and
         rolloff low-pass between stages, optional polarity inversion), each one the same
         parametric clipping curve (LUT + ADAA, slope-dependent second branch for hysteresis
         and the drawn wave) with bias, sag and bias drift -> slew limit -> optional push-pull
         power stage]
     -> DC blocker -> + clean low band -> de-emphasis (-E) -> tone stack (bass, mid, treble,
        presence) -> low cut / high cut -> Post EQ curve -> gate -> auto gain -> output
     -> latency-aligned dry/wet mix.

   The nonlinear part runs at up to 16x through low-latency IIR half-band stages and uses
   first-order antiderivative anti-aliasing on top. The shaper tables are rebuilt in slices
   over a few blocks (never a long stall in the audio thread) and swapped when complete; while
   a knob keeps moving, the newest settings are built as soon as the current build ends. */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define JOB_SLICE   1024
#define CURVE_SAMP  4097
#define DRY_RING    128u
#define MAX_STAGES  4
#define TABLE_RANGE 32.0f

typedef struct Sig {
    RataDriveCurveParams cp;
    float       pknee, pcross;
    RataEqCurve shape, wave;
} Sig;

typedef struct Drive {
    float      sr;
    RataOs     os;
    int        os_stages;

    /* Tables: [cur] is live, [cur ^ 1] is being built */
    RataShape* sh[2];       /* Clipping curve */
    RataShape* ax[2];       /* Half gap between falling and rising branches */
    RataShape* pw[2];       /* Power stage */
    bool       has_ax[2];
    int        cur;

    /* Table job */
    bool       job, pending, built_valid;
    int        job_next;
    Sig        want, job_sig, built;
    bool       use_shape, use_wave;
    float      cs_shape[CURVE_SAMP], cs_wave[CURVE_SAMP];

    /* Nonlinear state (oversampled) */
    RataAdaa   adaa[MAX_STAGES + 1];
    float      dir_s[MAX_STAGES][2], x_prev[MAX_STAGES][2];
    float      hp_x1[MAX_STAGES][2], hp_y1[MAX_STAGES][2], lp_y[MAX_STAGES][2];
    float      slew_y[2];

    /* Base-rate filters */
    RataBq     xo_lp[2], xo_hp[2];          /* Linkwitz-Riley 4 split */
    bool       split_on;
    RataBq     pre_lc, pre_hc, pre_mid, emph_pre, emph_post;
    RataBq     bass, mid, treble, presence, post_lc, post_hc;
    RataEqBank pre_eq, post_eq;
    float      dc_x1[2], dc_y1[2], dc_r;

    /* Dynamics and smoothing */
    float      env, gate_env, gate_g;
    bool       gate_open;
    float      ag_in, ag_out, ag_g, ag_target;
    uint32_t   ag_cold;                   /* frames with sound still to come until the gain is known well enough to move slowly */
    float      s_in, s_drive, s_bias, s_pdrive, s_out, s_mix, s_low;
    bool       smooth_init;

    float      dry_ring[2][DRY_RING], low_ring[2][DRY_RING];
    uint32_t   dry_w;

    float      dmod[RATA_PROC_MAX_STEP];
    float      bmod[RATA_PROC_MAX_STEP];
    float      gmod[RATA_PROC_MAX_STEP];
    float      pmod[RATA_PROC_MAX_STEP];
    float      dry[RATA_PROC_MAX_STEP * 2u];
    float      low[RATA_PROC_MAX_STEP * 2u];
} Drive;

/* ---------------------------------------------------------------------------------------------
   Table jobs
   --------------------------------------------------------------------------------------------- */

static double satp(double x, double p)
{
    double a = fabs(x);
    if (a < 1e-12) return x;
    return x / pow(1.0 + pow(a, p), 1.0 / p);
}

/* Push-pull power stage: symmetric, knee from soft to hard, class-AB crossover notch */
static double power_fn(double x, double knee, double cross)
{
    double dz = 0.25 * cross;
    if (dz > 1e-6) x = x - dz * tanh(x / dz);
    return satp(x, pow(40.0, knee));
}

static void job_start(Drive* d)
{
    d->job      = true;
    d->pending  = false;
    d->job_next = 0;
    d->job_sig  = d->want;
    d->use_shape = d->job_sig.cp.curve_mix > 0.0f;
    d->use_wave  = d->job_sig.cp.wave_mix > 0.0f;
    if (d->use_shape) rata_curve_sample(&d->job_sig.shape, d->cs_shape, CURVE_SAMP);
    if (d->use_wave)  rata_curve_sample(&d->job_sig.wave, d->cs_wave, CURVE_SAMP);
    int b = d->cur ^ 1;
    RataShape* t[3] = { d->sh[b], d->ax[b], d->pw[b] };
    for (int i = 0; i < 3; ++i) {
        t[i]->range    = TABLE_RANGE;
        t[i]->scale    = (float)RATA_SHAPE_N / (2.0f * TABLE_RANGE);
        t[i]->periodic = false;
    }
    d->has_ax[b] = d->job_sig.cp.hyst > 0.0f || d->job_sig.cp.wave_mix > 0.0f;
}

static void job_fill(Drive* d, int i0, int i1)
{
    int b = d->cur ^ 1;
    RataShape* s = d->sh[b];
    RataShape* a = d->ax[b];
    RataShape* p = d->pw[b];
    const Sig* g = &d->job_sig;
    for (int i = i0; i < i1; ++i) {
        double x = -(double)s->range + (double)i / (double)s->scale;
        double w = 0.0;
        double y = rata_drive_curve_eval(&g->cp, x,
                                         d->use_shape ? d->cs_shape : NULL, CURVE_SAMP, g->shape.x_min, g->shape.x_max,
                                         d->use_wave ? d->cs_wave : NULL, CURVE_SAMP, &w);
        s->f[i] = (float)y;
        a->f[i] = (float)w;
        double py = power_fn(x, (double)g->pknee, (double)g->pcross);
        p->f[i] = isfinite(py) ? (float)py : 0.0f;
    }
}

static void job_step(Drive* d, bool all)
{
    while (d->job) {
        int end = all ? RATA_SHAPE_N + 1 : d->job_next + JOB_SLICE;
        if (end > RATA_SHAPE_N + 1) end = RATA_SHAPE_N + 1;
        job_fill(d, d->job_next, end);
        d->job_next = end;
        if (d->job_next <= RATA_SHAPE_N) return;

        int b = d->cur ^ 1;
        rata_shape_finish(d->sh[b]);
        rata_shape_finish(d->pw[b]);
        d->cur = b;
        d->job = false;
        d->built = d->job_sig;
        d->built_valid = true;
        /* ADAA continues on the new tables without a step */
        for (int c = 0; c < 2; ++c) {
            for (int s = 0; s < MAX_STAGES; ++s) d->adaa[s].F1[c] = rata_shape_F(d->sh[b], (double)d->adaa[s].x1[c]);
            d->adaa[MAX_STAGES].F1[c] = rata_shape_F(d->pw[b], (double)d->adaa[MAX_STAGES].x1[c]);
        }
        if (d->pending && memcmp(&d->want, &d->built, sizeof(Sig)) != 0) {
            job_start(d);
            if (!all) return;
        } else {
            d->pending = false;
        }
    }
}

/* ---------------------------------------------------------------------------------------------
   Life cycle
   --------------------------------------------------------------------------------------------- */

void* rata_drive_create(int proc_type, uint32_t sr)
{
    (void)proc_type;
    Drive* d = (Drive*)calloc(1, sizeof(Drive));
    if (!d) return NULL;
    d->sr = (float)(sr ? sr : 48000u);
    bool ok = true;
    for (int i = 0; i < 2; ++i) {
        d->sh[i] = (RataShape*)calloc(1, sizeof(RataShape));
        d->ax[i] = (RataShape*)calloc(1, sizeof(RataShape));
        d->pw[i] = (RataShape*)calloc(1, sizeof(RataShape));
        ok = ok && d->sh[i] && d->ax[i] && d->pw[i];
    }
    d->os.tmp[0] = (float*)calloc(RATA_OS_SCRATCH, sizeof(float));
    d->os.tmp[1] = (float*)calloc(RATA_OS_SCRATCH, sizeof(float));
    if (!ok || !d->os.tmp[0] || !d->os.tmp[1]) {
        rata_drive_destroy(d);
        return NULL;
    }
    rata_os_setup(&d->os, 0);
    d->os_stages = 0;
    RataBq* bqs[] = { &d->xo_lp[0], &d->xo_lp[1], &d->xo_hp[0], &d->xo_hp[1], &d->pre_lc, &d->pre_hc,
                      &d->pre_mid, &d->emph_pre, &d->emph_post, &d->bass, &d->mid, &d->treble,
                      &d->presence, &d->post_lc, &d->post_hc };
    for (size_t i = 0; i < sizeof(bqs) / sizeof(bqs[0]); ++i) rata_bq_identity(bqs[i]);
    d->ag_cold = 1u << 30;
    d->ag_g = d->ag_target = 1.0f;
    d->gate_g = 1.0f;
    return d;
}

void rata_drive_destroy(void* p)
{
    Drive* d = (Drive*)p;
    if (!d) return;
    for (int i = 0; i < 2; ++i) { free(d->sh[i]); free(d->ax[i]); free(d->pw[i]); }
    free(d->os.tmp[0]);
    free(d->os.tmp[1]);
    free(d);
}

uint32_t rata_drive_latency(const void* p) { return p ? (uint32_t)((const Drive*)p)->os.latency : 0u; }

void rata_drive_reset(void* p)
{
    Drive* d = (Drive*)p;
    if (!d) return;
    rata_os_clear(&d->os);
    memset(d->adaa, 0, sizeof(d->adaa));
    for (int c = 0; c < 2; ++c) {
        for (int s = 0; s < MAX_STAGES; ++s) d->adaa[s].F1[c] = rata_shape_F(d->sh[d->cur], 0.0);
        d->adaa[MAX_STAGES].F1[c] = rata_shape_F(d->pw[d->cur], 0.0);
    }
    memset(d->dir_s, 0, sizeof(d->dir_s));
    memset(d->x_prev, 0, sizeof(d->x_prev));
    memset(d->hp_x1, 0, sizeof(d->hp_x1));
    memset(d->hp_y1, 0, sizeof(d->hp_y1));
    memset(d->lp_y, 0, sizeof(d->lp_y));
    memset(d->slew_y, 0, sizeof(d->slew_y));
    memset(d->dc_x1, 0, sizeof(d->dc_x1));
    memset(d->dc_y1, 0, sizeof(d->dc_y1));
    memset(d->dry_ring, 0, sizeof(d->dry_ring));
    memset(d->low_ring, 0, sizeof(d->low_ring));
    RataBq* bqs[] = { &d->xo_lp[0], &d->xo_lp[1], &d->xo_hp[0], &d->xo_hp[1], &d->pre_lc, &d->pre_hc,
                      &d->pre_mid, &d->emph_pre, &d->emph_post, &d->bass, &d->mid, &d->treble,
                      &d->presence, &d->post_lc, &d->post_hc };
    for (size_t i = 0; i < sizeof(bqs) / sizeof(bqs[0]); ++i) rata_bq_clear(bqs[i]);
    rata_eq_bank_clear(&d->pre_eq);
    rata_eq_bank_clear(&d->post_eq);
    d->env = d->gate_env = 0.0f;
    d->gate_g = 1.0f;
    d->gate_open = false;
    d->ag_in = d->ag_out = 0.0f;
    d->ag_g = d->ag_target = 1.0f;
    d->ag_cold = 1u << 30;
    d->smooth_init = false;
}

static void set_lc(RataBq* q, double f, double fs)
{
    if (f > 10.5 && f < fs * 0.45) rata_bq_hp(q, f, 0.7071, fs); else rata_bq_identity(q);
}

static void set_hc(RataBq* q, double f, double fs)
{
    if (f < 19990.0 && f < fs * 0.45) rata_bq_lp(q, f, 0.7071, fs); else rata_bq_identity(q);
}

static double cl_f(double f, double fs) { return f > fs * 0.45 ? fs * 0.45 : f; }

void rata_drive_update(void* p, const RataFxSettings* fx, int proc_type, uint32_t sr)
{
    (void)proc_type;
    Drive* d = (Drive*)p;
    if (!d || !fx) return;
    d->sr = (float)sr;
    const float* v = fx->val;
    double fs = (double)sr;

    int stages = (int)lroundf(v[RATA_DRV_OS]);
    if (stages < 0) stages = 0;
    if (stages > RATA_OS_MAX_STAGES) stages = RATA_OS_MAX_STAGES;
    if (stages != d->os_stages) {
        rata_os_setup(&d->os, stages);
        d->os_stages = stages;
    }

    double split = v[RATA_DRV_SPLIT];
    bool split_on = split > 10.5 && split < fs * 0.45;
    if (split_on) {
        for (int i = 0; i < 2; ++i) {
            rata_bq_lp(&d->xo_lp[i], split, 0.7071, fs);
            rata_bq_hp(&d->xo_hp[i], split, 0.7071, fs);
        }
        if (!d->split_on) { for (int i = 0; i < 2; ++i) { rata_bq_clear(&d->xo_lp[i]); rata_bq_clear(&d->xo_hp[i]); } }
    }
    d->split_on = split_on;

    set_lc(&d->pre_lc, v[RATA_DRV_PRE_LOWCUT], fs);
    set_hc(&d->pre_hc, v[RATA_DRV_PRE_HICUT], fs);
    rata_bq_peak(&d->pre_mid, cl_f(v[RATA_DRV_PRE_MID_FREQ], fs), v[RATA_DRV_PRE_MID_Q], v[RATA_DRV_PRE_MID_GAIN], fs);
    double ef = cl_f(v[RATA_DRV_EMPH_FREQ], fs);
    rata_bq_highshelf(&d->emph_pre,  ef, 0.7071,  (double)v[RATA_DRV_EMPH], fs);
    rata_bq_highshelf(&d->emph_post, ef, 0.7071, -(double)v[RATA_DRV_EMPH], fs);
    rata_bq_lowshelf(&d->bass, cl_f(v[RATA_DRV_BASS_FREQ], fs), 0.7071, v[RATA_DRV_BASS], fs);
    rata_bq_peak(&d->mid, cl_f(v[RATA_DRV_MID_FREQ], fs), v[RATA_DRV_MID_Q], v[RATA_DRV_MID], fs);
    rata_bq_highshelf(&d->treble, cl_f(v[RATA_DRV_TREBLE_FREQ], fs), 0.7071, v[RATA_DRV_TREBLE], fs);
    rata_bq_highshelf(&d->presence, cl_f(v[RATA_DRV_PRESENCE_FREQ], fs), 0.9, v[RATA_DRV_PRESENCE], fs);
    set_lc(&d->post_lc, v[RATA_DRV_POST_LOWCUT], fs);
    set_hc(&d->post_hc, v[RATA_DRV_POST_HICUT], fs);
    rata_eq_bank_design(&d->pre_eq,  &fx->curve[RATA_DRV_C_PRE],  sr);
    rata_eq_bank_design(&d->post_eq, &fx->curve[RATA_DRV_C_POST], sr);
    d->dc_r = expf(-2.0f * (float)M_PI * 8.0f / d->sr);

    /* Shaper tables */
    Sig w;
    memset(&w, 0, sizeof(w));
    rata_drive_curve_params(fx, &w.cp);
    w.pknee  = rata_proc_clampf(v[RATA_DRV_POWER_KNEE] * 0.01f, 0.0f, 1.0f);
    w.pcross = rata_proc_clampf(v[RATA_DRV_POWER_CROSS] * 0.01f, 0.0f, 1.0f);
    if (w.cp.curve_mix > 0.0f) w.shape = fx->curve[RATA_DRV_C_SHAPE];
    if (w.cp.wave_mix > 0.0f)  w.wave  = fx->curve[RATA_DRV_C_WAVE];
    d->want = w;
    if (d->job) {
        if (memcmp(&w, &d->job_sig, sizeof(Sig)) != 0) d->pending = true;
    } else if (!d->built_valid || memcmp(&w, &d->built, sizeof(Sig)) != 0) {
        job_start(d);
    }
}

/* Builds the pending tables at once (outside the audio thread, at creation) */
void rata_drive_settle(void* p)
{
    Drive* d = (Drive*)p;
    if (d) job_step(d, true);
}

/* ---------------------------------------------------------------------------------------------
   Process
   --------------------------------------------------------------------------------------------- */

void rata_drive_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Drive* d = (Drive*)p;
    if (!d || !fx || n == 0u || n > RATA_PROC_MAX_STEP) return;
    const float* v = fx->val;
    const float sr = d->sr;

    job_step(d, false);

    int   nst     = (int)lroundf(v[RATA_DRV_STAGES]) + 1;
    if (nst < 1) nst = 1;
    if (nst > MAX_STAGES) nst = MAX_STAGES;
    float inv_n   = 1.0f / (float)nst;
    float t_in    = rata_db_to_lin(v[RATA_DRV_INPUT]);
    float t_drive = v[RATA_DRV_DRIVE];                       /* dB, shared between stages */
    float t_bias  = v[RATA_DRV_BIAS] * 0.005f;
    bool  power   = v[RATA_DRV_POWER] >= 0.5f;
    float t_pdrv  = rata_db_to_lin(v[RATA_DRV_POWER_DRIVE]);
    float t_out   = rata_db_to_lin(v[RATA_DRV_OUTPUT]);
    float t_mix   = rata_proc_clampf(v[RATA_DRV_MIX] * 0.01f, 0.0f, 1.0f);
    float t_low   = rata_db_to_lin(v[RATA_DRV_LOW_LEVEL]);
    float sag     = rata_proc_clampf(v[RATA_DRV_SAG] * 0.01f, 0.0f, 1.0f);
    float drift   = rata_proc_clampf(v[RATA_DRV_BIAS_DRIFT] * 0.01f, -1.0f, 1.0f);
    bool  gate_on = v[RATA_DRV_GATE] > -119.5f;
    float gate_th = rata_db_to_lin(v[RATA_DRV_GATE]);
    bool  autog   = v[RATA_DRV_AUTOGAIN] >= 0.5f;
    bool  invert  = v[RATA_DRV_INVERT] >= 0.5f;
    if (!d->smooth_init) {
        d->s_in = t_in; d->s_drive = t_drive; d->s_bias = t_bias; d->s_pdrive = t_pdrv;
        d->s_out = t_out; d->s_mix = t_mix; d->s_low = t_low;
        d->smooth_init = true;
    }
    const float ks = rata_coef_ms(15.0f, sr);

    memcpy(d->dry, lr, (size_t)n * 2u * sizeof(float));

    /* Input gain; the auto gain integrates the power sample by sample (a per-block measure
       would wobble with the block grid and amplitude-modulate the output) */
    const float kpw = rata_coef_ms(350.0f, sr);
    for (uint32_t f = 0; f < n; ++f) {
        d->s_in += (t_in - d->s_in) * ks;
        float l = lr[f * 2u] * d->s_in, r = lr[f * 2u + 1u] * d->s_in;
        lr[f * 2u] = l;
        lr[f * 2u + 1u] = r;
        if (autog) d->ag_in += kpw * (0.5f * (l * l + r * r) - d->ag_in);
    }

    /* Band split: Linkwitz-Riley 4 (two Butterworth sections each side, sums flat) */
    if (d->split_on) {
        memcpy(d->low, lr, (size_t)n * 2u * sizeof(float));
        rata_bq_run(&d->xo_lp[0], d->low, n);
        rata_bq_run(&d->xo_lp[1], d->low, n);
        rata_bq_run(&d->xo_hp[0], lr, n);
        rata_bq_run(&d->xo_hp[1], lr, n);
    }

    /* Pre-shaping */
    rata_bq_run(&d->pre_lc, lr, n);
    rata_bq_run(&d->pre_hc, lr, n);
    rata_bq_run(&d->pre_mid, lr, n);
    rata_eq_bank_process(&d->pre_eq, lr, n);
    rata_bq_run(&d->emph_pre, lr, n);

    /* Envelopes -> per-frame stage gain / bias / power drive / gate */
    const float ka  = rata_coef_ms(5.0f, sr);
    const float kr  = rata_coef_ms(rata_proc_clampf(v[RATA_DRV_SAG_TIME], 1.0f, 5000.0f), sr);
    const float gka = rata_coef_ms(0.5f, sr),   gkr = rata_coef_ms(40.0f, sr);
    const float gga = rata_coef_ms(1.0f, sr),   ggr = rata_coef_ms(rata_proc_clampf(v[RATA_DRV_GATE_REL], 1.0f, 5000.0f), sr);
    for (uint32_t f = 0; f < n; ++f) {
        float l = lr[f * 2u], r = lr[f * 2u + 1u];
        float a = fmaxf(fabsf(l), fabsf(r));
        d->env += ((a > d->env) ? ka : kr) * (a - d->env);
        d->s_drive  += (t_drive - d->s_drive) * ks;
        d->s_bias   += (t_bias - d->s_bias) * ks;
        d->s_pdrive += (t_pdrv - d->s_pdrive) * ks;
        float e = fminf(d->env * rata_db_to_lin(d->s_drive * 0.5f), 2.0f);   /* how hard it is driven */
        float sg = 1.0f / (1.0f + 2.0f * sag * e);
        d->dmod[f] = rata_db_to_lin(d->s_drive * inv_n) * sg;
        d->bmod[f] = d->s_bias + 0.25f * drift * e;
        d->pmod[f] = d->s_pdrive * (power ? (0.5f + 0.5f * sg) : 1.0f);
        if (gate_on) {
            d->gate_env += ((a > d->gate_env) ? gka : gkr) * (a - d->gate_env);
            if (d->gate_open) { if (d->gate_env < gate_th * 0.63f) d->gate_open = false; }
            else              { if (d->gate_env > gate_th) d->gate_open = true; }
            float tg = d->gate_open ? 1.0f : 0.0f;
            d->gate_g += (tg - d->gate_g) * ((tg > d->gate_g) ? gga : ggr);
            d->gmod[f] = d->gate_g;
        }
    }
    d->env      = rata_flush(d->env);
    d->gate_env = rata_flush(d->gate_env);

    /* Oversampled nonlinear section */
    const int   st   = d->os_stages;
    const float fso  = sr * (float)(1 << st);
    float*      u    = rata_os_up(&d->os, lr, n);
    const uint32_t N = n << st;
    const RataShape* sh = d->sh[d->cur];
    const RataShape* ax = d->ax[d->cur];
    const RataShape* pw = d->pw[d->cur];
    const bool  has_ax  = d->has_ax[d->cur];
    const float dir_k   = 1.0f - expf(-1.0f / (0.00015f * fso));
    const float cpl     = rata_proc_clampf(v[RATA_DRV_COUPLING], 1.0f, fso * 0.2f);
    const float hp_a    = 1.0f / (1.0f + 2.0f * (float)M_PI * cpl / fso);
    const float rol     = rata_proc_clampf(v[RATA_DRV_ROLLOFF], 50.0f, fso * 0.45f);
    const bool  rol_on  = v[RATA_DRV_ROLLOFF] < 19990.0f;
    const float lp_b    = 1.0f - expf(-2.0f * (float)M_PI * rol / fso);
    const float slew_pc = v[RATA_DRV_SLEW];
    const bool  slew_on = slew_pc > 0.01f;
    const float slew_mx = slew_on ? (2.0e5f * powf(10.0f, -2.5f * slew_pc * 0.01f)) / fso : 0.0f;
    const bool  flip    = invert && ((nst - 1) & 1);
    for (uint32_t i = 0; i < N; ++i) {
        uint32_t f = i >> st;
        float gs = d->dmod[f], bm = d->bmod[f], pg = d->pmod[f];
        for (int c = 0; c < 2; ++c) {
            float x = u[i * 2u + (uint32_t)c];
            for (int s = 0; s < nst; ++s) {
                if (s > 0) {
                    /* Coupling capacitor and the next stage's input rolloff */
                    float hy = hp_a * (d->hp_y1[s][c] + x - d->hp_x1[s][c]);
                    d->hp_x1[s][c] = x;
                    d->hp_y1[s][c] = hy;
                    x = hy;
                    if (rol_on) { d->lp_y[s][c] += lp_b * (x - d->lp_y[s][c]); x = d->lp_y[s][c]; }
                    if (invert) x = -x;
                }
                x = x * gs + bm;
                float y = rata_adaa_tick(sh, &d->adaa[s], c, x);
                if (has_ax) {
                    float dx = x - d->x_prev[s][c];
                    float tgt = (dx > 0.0f) ? 1.0f : ((dx < 0.0f) ? 0.0f : d->dir_s[s][c]);
                    d->dir_s[s][c] += (tgt - d->dir_s[s][c]) * dir_k;
                    d->x_prev[s][c] = x;
                    y += (1.0f - 2.0f * d->dir_s[s][c]) * rata_shape_f(ax, x);
                }
                x = y;
            }
            if (flip) x = -x;
            if (slew_on) {
                float dy = rata_proc_clampf(x - d->slew_y[c], -slew_mx, slew_mx);
                x = d->slew_y[c] + dy;
                d->slew_y[c] = x;
            }
            if (power) x = rata_adaa_tick(pw, &d->adaa[MAX_STAGES], c, x * pg);
            u[i * 2u + (uint32_t)c] = x;
        }
    }
    for (int s = 0; s < MAX_STAGES; ++s) {
        for (int c = 0; c < 2; ++c) {
            d->hp_y1[s][c] = rata_flush(d->hp_y1[s][c]);
            d->lp_y[s][c]  = rata_flush(d->lp_y[s][c]);
        }
    }
    rata_os_down(&d->os, u, lr, n);

    /* DC blocker (bias, even harmonics and rectification all make DC) + clean low band */
    const uint32_t lat = (uint32_t)d->os.latency;
    for (uint32_t f = 0; f < n; ++f) {
        if (d->split_on) d->s_low += (t_low - d->s_low) * ks;
        for (int c = 0; c < 2; ++c) {
            float x = lr[f * 2u + (uint32_t)c];
            float y = x - d->dc_x1[c] + d->dc_r * d->dc_y1[c];
            d->dc_x1[c] = x;
            d->dc_y1[c] = y;
            if (d->split_on) {
                uint32_t w = (d->dry_w + f) & (DRY_RING - 1u);
                d->low_ring[c][w] = d->low[f * 2u + (uint32_t)c];
                y += d->s_low * d->low_ring[c][(w - lat) & (DRY_RING - 1u)];
            }
            lr[f * 2u + (uint32_t)c] = y;
        }
    }
    d->dc_y1[0] = rata_flush(d->dc_y1[0]);
    d->dc_y1[1] = rata_flush(d->dc_y1[1]);

    /* Tone */
    rata_bq_run(&d->emph_post, lr, n);
    rata_bq_run(&d->bass, lr, n);
    rata_bq_run(&d->mid, lr, n);
    rata_bq_run(&d->treble, lr, n);
    rata_bq_run(&d->presence, lr, n);
    rata_bq_run(&d->post_lc, lr, n);
    rata_bq_run(&d->post_hc, lr, n);
    rata_eq_bank_process(&d->post_eq, lr, n);
    if (gate_on) {
        for (uint32_t f = 0; f < n; ++f) { lr[f * 2u] *= d->gmod[f]; lr[f * 2u + 1u] *= d->gmod[f]; }
    }

    /* Auto gain: matches the processed loudness to the input's */
    if (autog) {
        for (uint32_t f = 0; f < n; ++f) {
            float l = lr[f * 2u], r = lr[f * 2u + 1u];
            d->ag_out += kpw * (0.5f * (l * l + r * r) - d->ag_out);
        }
        d->ag_in  = rata_flush(d->ag_in);
        d->ag_out = rata_flush(d->ag_out);
        if (d->ag_in > 1e-8f && d->ag_out > 1e-12f) {
            d->ag_target = rata_proc_clampf(sqrtf(d->ag_in / d->ag_out), 0.0631f, 15.85f);
            /* The first sound after a start: the gain goes there at once, or the first notes come out
               as loud as the drive makes them */
            if (d->ag_cold == 1u << 30) { d->ag_g = d->ag_target < 1.0f ? d->ag_target : 1.0f; d->ag_cold = (uint32_t)sr / 4u; }
            else d->ag_cold -= d->ag_cold < n ? d->ag_cold : n;
        }
    } else {
        d->ag_target = 1.0f;
    }
    const float kag = rata_coef_ms(d->ag_cold && d->ag_cold < 1u << 30 ? 8.0f : 120.0f, sr);

    /* Output and latency-aligned dry/wet */
    for (uint32_t f = 0; f < n; ++f) {
        d->ag_g  += (d->ag_target - d->ag_g) * kag;
        d->s_out += (t_out - d->s_out) * ks;
        d->s_mix += (t_mix - d->s_mix) * ks;
        float g = d->ag_g * d->s_out;
        for (int c = 0; c < 2; ++c) {
            d->dry_ring[c][d->dry_w] = d->dry[f * 2u + (uint32_t)c];
            float dry = d->dry_ring[c][(d->dry_w - lat) & (DRY_RING - 1u)];
            float wet = lr[f * 2u + (uint32_t)c] * g;
            lr[f * 2u + (uint32_t)c] = dry + d->s_mix * (wet - dry);
        }
        d->dry_w = (d->dry_w + 1u) & (DRY_RING - 1u);
    }
}
