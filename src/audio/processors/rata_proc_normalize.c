/* Normalize (table-driven): rides the level toward a target, like a hand on the fader.

   measure : K-weighted loudness (ITU-R BS.1770, LUFS), RMS or peak, over Measured Over. While the
             signal is under Holds Below (a pause, room noise) nothing is measured and the gain
             stays where it was, so silence is never pumped up.
   gain    : moves toward target - level, slower as it gets close, never faster than Turns Up /
             Turns Down and never beyond Most Gain / Most Reduction
   ceiling : a fast peak limiter after the gain, for what comes in louder than measured */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

#define NRM_CTL 32u

typedef struct Nrm {
    float    sr;
    double   kc[2][5], kz[2][2][2];   /* K weighting: [stage] b0 b1 b2 a1 a2, [channel][stage] state */
    double   ms, acc;                 /* measured mean square, sum of the control block */
    float    fast;                    /* short level of the pause detector (mean square) */
    float    pk, blk_pk;
    uint32_t pos;
    bool     heard;                   /* something over the gate was measured already */
    float    heard_s;                 /* how much of it, up to the window: the first words count at once */
    float    g_db, g_lin, g_step;
    float    lim;
    float    m_in, m_gr;
} Nrm;

static void k_design(Nrm* q)
{
    double fs = (double)q->sr;
    double K = tan(M_PI * 1681.974450955533 / fs), Q = 0.7071752369554196;
    double Vh = pow(10.0, 3.999843853973347 / 20.0), Vb = pow(Vh, 0.4996667741545416), a0 = 1.0 + K / Q + K * K;
    q->kc[0][0] = (Vh + Vb * K / Q + K * K) / a0;
    q->kc[0][1] = 2.0 * (K * K - Vh) / a0;
    q->kc[0][2] = (Vh - Vb * K / Q + K * K) / a0;
    q->kc[0][3] = 2.0 * (K * K - 1.0) / a0;
    q->kc[0][4] = (1.0 - K / Q + K * K) / a0;
    K = tan(M_PI * 38.13547087602444 / fs); Q = 0.5003270373238773; a0 = 1.0 + K / Q + K * K;
    q->kc[1][0] = 1.0; q->kc[1][1] = -2.0; q->kc[1][2] = 1.0;
    q->kc[1][3] = 2.0 * (K * K - 1.0) / a0;
    q->kc[1][4] = (1.0 - K / Q + K * K) / a0;
}

void* rata_norm_create(uint32_t sr)
{
    Nrm* q = (Nrm*)calloc(1, sizeof(Nrm));
    if (!q) return NULL;
    q->sr = (float)(sr ? sr : 48000u);
    k_design(q);
    rata_norm_reset(q);
    return q;
}

void rata_norm_destroy(void* p) { free(p); }

void rata_norm_reset(void* p)
{
    Nrm* q = (Nrm*)p;
    if (!q) return;
    memset(q->kz, 0, sizeof(q->kz));
    q->ms = q->acc = 0.0;
    q->fast = q->pk = q->blk_pk = 0.0f;
    q->pos = 0u;
    q->heard = false;
    q->heard_s = 0.0f;
    q->g_db = 0.0f;
    q->g_lin = 1.0f;
    q->g_step = 0.0f;
    q->lim = 1.0f;
    q->m_in = -120.0f;
    q->m_gr = 0.0f;
}

void rata_norm_update(void* p, const RataFxSettings* fx, uint32_t sr) { (void)p; (void)fx; (void)sr; }

static double k_tick(Nrm* q, int ch, double x)
{
    for (int s = 0; s < 2; ++s) {
        double* z = q->kz[ch][s];
        const double* c = q->kc[s];
        double y = c[0] * x + z[0];
        z[0] = c[1] * x - c[3] * y + z[1];
        z[1] = c[2] * x - c[4] * y;
        x = y;
    }
    return x;
}

static void control(Nrm* q, const float* v, int meas, float target)
{
    float dt = (float)NRM_CTL / q->sr;
    double ms = q->acc / (double)NRM_CTL;          /* sum of both channels */
    q->acc = 0.0;
    float win = rata_proc_clampf(v[RATA_NRM_WINDOW], 10.0f, 30000.0f) * 0.001f;
    q->fast += ((float)ms - q->fast) * (1.0f - expf(-dt / 0.030f));
    /* Level of a signal in both channels: LUFS for loudness, dBFS of a sine for RMS */
    float cal = (meas == RATA_NRMM_LOUDNESS) ? -0.691f : 0.0f;
    float fast_db = 10.0f * log10f(q->fast + 1e-12f) + cal;
    if (meas == RATA_NRMM_PEAK) fast_db = rata_lin_to_db(q->blk_pk + 1e-9f);
    bool open = fast_db > v[RATA_NRM_GATE];

    if (open) {
        if (q->heard_s < win) q->heard_s += dt;
        float w = q->heard_s < win ? q->heard_s : win;
        double k = q->heard ? 1.0 - exp(-(double)dt / (double)w) : 1.0;
        q->ms += (ms - q->ms) * k;
        if (q->blk_pk > q->pk) q->pk = q->blk_pk;
        else q->pk += (q->blk_pk - q->pk) * (1.0f - expf(-dt / win));
        q->heard = true;
    }
    q->blk_pk = 0.0f;
    float lv = (meas == RATA_NRMM_PEAK) ? rata_lin_to_db(q->pk + 1e-9f) : 10.0f * log10f((float)q->ms + 1e-12f) + cal;
    q->m_in = fast_db;
    float next = q->g_db;
    if (open && q->heard_s > 0.010f) {
        float want = rata_proc_clampf(target - lv, -v[RATA_NRM_MAX_CUT], v[RATA_NRM_MAX_GAIN]);
        float err = want - q->g_db, sp = err / 0.15f;            /* eases in over the last 150 ms */
        sp = rata_proc_clampf(sp, -v[RATA_NRM_FALL], v[RATA_NRM_RISE]);
        next += sp * dt;
    }
    q->g_db = next;
    q->g_step = (rata_db_to_lin(next) - q->g_lin) / (float)NRM_CTL;
    q->m_gr = next;
}

void rata_norm_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Nrm* q = (Nrm*)p;
    if (!q || !fx) return;
    const float* v = fx->val;
    int meas = (int)lroundf(v[RATA_NRM_MEASURE]), sd = (int)lroundf(v[RATA_NRM_STANDARD]);
    float target = v[RATA_NRM_TARGET], ceil_db = v[RATA_NRM_CEILING];
    if (sd > 0 && sd < RATA_LOUD_STD_COUNT) {
        /* a delivery standard: its loudness, and the peaks held half a decibel under its true peak, room
           for what comes back between the samples */
        meas    = RATA_NRMM_LOUDNESS;
        target  = rata_loud_std[sd].lufs;
        ceil_db = rata_loud_std[sd].tp - 0.5f;
    }
    float ceil_l = rata_db_to_lin(rata_proc_clampf(ceil_db, -60.0f, 0.0f));
    float k_rel = rata_coef_ms(60.0f, q->sr);
    for (uint32_t f = 0; f < n; ++f) {
        float l = lr[f * 2u], r = lr[f * 2u + 1u];
        double a = (double)l, b = (double)r;
        if (meas == RATA_NRMM_LOUDNESS) { a = k_tick(q, 0, a); b = k_tick(q, 1, b); }
        q->acc += a * a + b * b;
        float pk = fmaxf(fabsf(l), fabsf(r));
        if (pk > q->blk_pk) q->blk_pk = pk;
        if (++q->pos >= NRM_CTL) { q->pos = 0u; control(q, v, meas, target); }
        q->g_lin += q->g_step;
        float o = pk * q->g_lin, need = (o > ceil_l) ? ceil_l / o : 1.0f;
        q->lim = (need < q->lim) ? need : q->lim + (need - q->lim) * k_rel;
        lr[f * 2u]      = l * q->g_lin * q->lim;
        lr[f * 2u + 1u] = r * q->g_lin * q->lim;
    }
    for (int c = 0; c < 2; ++c) for (int s = 0; s < 2; ++s) for (int i = 0; i < 2; ++i) if (!(fabs(q->kz[c][s][i]) > 1e-20)) q->kz[c][s][i] = 0.0;
}

void rata_norm_meters(const void* p, float* in_db, float* gr_db)
{
    const Nrm* q = (const Nrm*)p;
    if (in_db) *in_db = q ? q->m_in : -120.0f;
    if (gr_db) *gr_db = q ? q->m_gr : 0.0f;
}