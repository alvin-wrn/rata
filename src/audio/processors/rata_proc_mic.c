/* Mic Placement: a microphone in front of a speaker, described by physics rather than models.

   Microphone : polar pattern (omni..cardioid..figure-8, continuous) -> proximity effect of its
                pressure-gradient part (exact first-order shelf from the source distance), LF and
                HF roll-offs, presence and air resonances, diaphragm off-axis HF loss.
   Placement  : effective distance to the cone, beaming of the speaker when the mic moves from
                the dust cap towards the edge (HF shelf from the angle seen by the cone), dust-cap
                brightness and edge warmth that grow as the mic gets close.
   Electronics: phantom voltage against the capsule's minimum (fade-out below it, less headroom
                below 48 V), max SPL against the source level (FET clipping, oversampled with
                antiderivative anti-aliasing), pad, low cut, self noise.
   Output     : distance level compensation, time of flight, a few room reflections whose ratio
                to the direct sound grows with distance, Response EQ curve, output, mix.

   All linear parts are biquads designed from the parameters (zero latency); the clipper's
   oversampler adds what its setting asks for (none at 1x), and the dry path is aligned to it. */

#include "rata_fx_family.h"
#include "rata_proc.h"
#include "../rata_eq.h"

#include <stdlib.h>
#include <string.h>

#define MIC_MAX_BQ   12
#define MIC_N_ROOM   6
#define MIC_DRY_RING 64u
#define MIC_REF_M    0.025f      /* Distance the level is referenced to (2.5 cm) */
#define MIC_CRIT_M   0.6f        /* Distance at which full Room equals the direct sound */

static const float kRoomMs[2][MIC_N_ROOM] = { { 2.9f, 4.3f, 6.1f, 8.7f, 11.3f, 14.9f }, { 3.2f, 4.0f, 6.6f, 8.2f, 12.1f, 14.2f } };
static const float kRoomG[MIC_N_ROOM]     = { 0.62f, -0.48f, 0.41f, -0.33f, 0.27f, -0.21f };

typedef struct MicDesign {
    RataBq bq[MIC_MAX_BQ];
    int    nbq;
    float  gain;            /* Linear: pattern on-axis level handled in bq, here distance / pad / phantom */
    float  clip;            /* Linear signal level where the capsule electronics clip (> 100: never) */
    float  pad_out;
    float  noise;           /* Linear self noise level (0 = off) */
    float  room;            /* Linear room level relative to the signal */
    float  tof;             /* Samples */
} MicDesign;

typedef struct Mic {
    float     sr;
    MicDesign ds;
    RataEqBank eq;
    RataOs    os;
    float     ad_x1[2];
    double    ad_F1[2];
    RataDl    tof[2], room[2];
    float     room_lp[2], room_k;
    float     n_hp[2];
    uint32_t  rng;
    float     dry_ring[2][MIC_DRY_RING];
    uint32_t  dry_w;
    float     s_gain, s_out, s_mix, s_room, s_tof;
    bool      s_init;
    float     dry[RATA_PROC_MAX_STEP * 2u];
} Mic;

/* ---------------------------------------------------------------------------------------------
   Design (shared by the processor and the response drawn by the inspector)
   --------------------------------------------------------------------------------------------- */

static double clampd(double v, double lo, double hi) { return v < lo ? lo : (v > hi ? hi : v); }

static void mic_design(const RataFxSettings* fx, double fs, MicDesign* m)
{
    const float* v = fx->val;
    memset(m, 0, sizeof(*m));
    const double nyq = fs * 0.45;
    const double c   = 343.0;

    double B     = clampd(v[RATA_MIC_PATTERN] * 0.01, 0.0, 1.0);    /* pressure-gradient part */
    double A     = 1.0 - B;
    double th    = clampd(fabs(v[RATA_MIC_ANGLE]), 0.0, 90.0) * M_PI / 180.0;   /* symmetric: -90..90 */
    double cth   = cos(th);
    double sth   = sin(th < M_PI * 0.5 ? th : M_PI * 0.5);
    double a_d   = clampd(v[RATA_MIC_DIAPHRAGM], 0.05, 10.0) * 0.005;           /* radius, m */
    double a_s   = clampd(v[RATA_MIC_SPEAKER], 1.0, 30.0) * 0.0127;             /* radius, m */
    double pos   = clampd(v[RATA_MIC_POSITION] * 0.01, 0.0, 2.0);
    double dist  = clampd(v[RATA_MIC_DISTANCE], 0.05, 1000.0) * 0.01;           /* m */
    double r_eff = sqrt(dist * dist + (0.6 * a_s) * (0.6 * a_s));
    double r_ref = sqrt(MIC_REF_M * MIC_REF_M + (0.6 * a_s) * (0.6 * a_s));
    double close = 1.0 / (1.0 + dist * 100.0 / 15.0);
    double szk   = sqrt(12.0 / clampd(v[RATA_MIC_SPEAKER], 1.0, 30.0));

    /* 1. Capsule LF roll-off */
    rata_bq_hp(&m->bq[m->nbq++], clampd(v[RATA_MIC_LF_ROLLOFF], 5.0, nyq), 0.6, fs);

    /* 2. Pattern + proximity: (A + B cos) for the far field, the gradient part rises below
          w0 = c / r with a gentle 25 Hz limit */
    {
        double hf = A + B * cth;
        if (fabs(hf) < 0.03) hf = (hf < 0.0) ? -0.03 : 0.03;
        double w0 = c / r_eff, wl = 2.0 * M_PI * 25.0;
        double bc = B * cth;
        rata_bq_analog1(&m->bq[m->nbq++], hf, hf * wl + bc * w0, 1.0, wl, 100.0, fs);
    }

    /* 3. Presence, 4. air, 5. HF roll-off */
    rata_bq_peak(&m->bq[m->nbq++], clampd(v[RATA_MIC_PRES_FREQ], 20.0, nyq), clampd(v[RATA_MIC_PRES_Q], 0.1, 20.0),
                 v[RATA_MIC_PRES_GAIN], fs);
    rata_bq_highshelf(&m->bq[m->nbq++], clampd(v[RATA_MIC_AIR_FREQ], 20.0, nyq), 0.7071, v[RATA_MIC_AIR_GAIN], fs);
    if (v[RATA_MIC_HF_ROLLOFF] < 19990.0f && v[RATA_MIC_HF_ROLLOFF] < nyq)
        rata_bq_lp(&m->bq[m->nbq++], v[RATA_MIC_HF_ROLLOFF], 0.7071, fs);

    /* 6. Diaphragm off-axis: the capsule averages the wavefront over its width */
    if (sth > 0.02) {
        double fd = 1.6 * c / (2.0 * M_PI * a_d * sth);
        rata_bq_highshelf(&m->bq[m->nbq++], clampd(fd, 200.0, nyq), 0.6, -12.0 * sth, fs);
    }

    /* 7. Speaker beaming: the cone's directivity is a far-field property; close to the cone
          the mic hears mostly the part of the cone in front of it, so the angle is taken from
          an acoustic centre set back by most of the cone radius */
    {
        double off = pos * a_s;
        double sph = sin(atan2(off, dist + 0.8 * a_s));
        if (sph > 0.02) {
            double fb = 1.6 * c / (2.0 * M_PI * 0.45 * a_s * sph);
            rata_bq_highshelf(&m->bq[m->nbq++], clampd(fb, 200.0, nyq), 0.6, -14.0 * sph, fs);
        }
    }

    /* 8. Dust cap brightness, 9. edge warmth (both fade with distance) */
    {
        double p1 = pos > 1.0 ? 1.0 : pos;
        double cap = 4.0 * (1.0 - p1) * (1.0 - p1) * close;
        double edge = 2.5 * p1 * close;
        if (cap > 0.01)  rata_bq_peak(&m->bq[m->nbq++], clampd(4200.0 * szk, 200.0, nyq), 1.4, cap, fs);
        if (edge > 0.01) rata_bq_peak(&m->bq[m->nbq++], clampd(350.0 * szk, 40.0, nyq), 0.9, edge, fs);
    }

    /* 10. Low cut switch */
    if (v[RATA_MIC_LOWCUT] > 10.5f && v[RATA_MIC_LOWCUT] < nyq)
        rata_bq_hp(&m->bq[m->nbq++], v[RATA_MIC_LOWCUT], 0.7071, fs);

    /* Levels */
    double dist_g = (v[RATA_MIC_LEVEL_COMP] >= 0.5f) ? 1.0 : r_ref / r_eff;
    double pad_db = 10.0 * floor(clampd(v[RATA_MIC_PAD], 0.0, 2.0) + 0.5);
    double ph_g   = 1.0, max_spl = v[RATA_MIC_MAX_SPL];
    if (v[RATA_MIC_NEEDS_PHANTOM] >= 0.5f) {
        double V = clampd(v[RATA_MIC_PHANTOM], 0.0, 100.0), vmin = clampd(v[RATA_MIC_PHANTOM_MIN], 0.5, 100.0);
        if (V < vmin) {
            double t = clampd((V - 0.7 * vmin) / (0.3 * vmin), 0.0, 1.0);
            ph_g = t * t * (3.0 - 2.0 * t);
            if (ph_g < 1e-4) ph_g = 1e-4;
        }
        max_spl += 20.0 * log10(clampd(V, 0.5, 100.0) / 48.0);
    }
    /* Signal level 1.0 (full scale) stands for the Source Level; the sound at the capsule is
       louder or softer with distance (independent of the level compensation) */
    double spl_at_mic = v[RATA_MIC_SPL] + 20.0 * log10(r_ref / r_eff);
    double head_db = max_spl + pad_db - spl_at_mic;
    m->clip    = (float)pow(10.0, clampd(head_db, -60.0, 120.0) / 20.0);   /* in signal units, before the level gain */
    m->pad_out = (float)pow(10.0, -pad_db / 20.0);
    m->gain    = (float)(dist_g * ph_g);
    double nz  = v[RATA_MIC_NOISE];
    m->noise   = (nz > 0.05) ? (float)pow(10.0, (nz - v[RATA_MIC_SPL]) / 20.0) : 0.0f;
    double rm  = clampd(v[RATA_MIC_ROOM] * 0.01, 0.0, 1.0);
    m->room    = (float)(rm * (r_eff / MIC_CRIT_M));      /* relative to the direct sound */
    m->tof     = (v[RATA_MIC_TOF] >= 0.5f) ? (float)(r_eff / c * fs) : 0.0f;
}

void rata_mic_response(const RataFxSettings* fx, double sr, const float* hz, float* db, int n)
{
    if (!fx || !hz || !db || n <= 0) return;
    MicDesign m;
    mic_design(fx, sr, &m);
    const RataEqCurve* ec = &fx->curve[RATA_MIC_C_RESP];
    double lx = (ec->enabled && ec->num_pts >= 2 && ec->x_min > 0.0f && ec->x_max > ec->x_min) ? 1.0 / log((double)ec->x_max / (double)ec->x_min) : 0.0;
    double base = 20.0 * log10((double)m.gain * (double)m.pad_out + 1e-12);
    for (int k = 0; k < n; ++k) {
        double f = hz[k], s = base;
        for (int i = 0; i < m.nbq; ++i) s += rata_bq_mag_db(&m.bq[i], f, sr);
        if (lx > 0.0) s += (double)rata_eq_eval(ec, (float)(log(f / (double)ec->x_min) * lx));   /* the bank follows the curve as drawn */
        db[k] = (float)s;
    }
}

/* ---------------------------------------------------------------------------------------------
   Life cycle
   --------------------------------------------------------------------------------------------- */

void* rata_mic_create(uint32_t sr)
{
    Mic* m = (Mic*)calloc(1, sizeof(Mic));
    if (!m) return NULL;
    m->sr = (float)(sr ? sr : 48000u);
    m->os.tmp[0] = (float*)calloc(RATA_OS_SCRATCH, sizeof(float));
    m->os.tmp[1] = (float*)calloc(RATA_OS_SCRATCH, sizeof(float));
    bool ok = m->os.tmp[0] && m->os.tmp[1];
    for (int c = 0; c < 2; ++c) {
        ok = ok && rata_dl_alloc(&m->tof[c], (uint32_t)(0.03f * m->sr) + 8u);
        ok = ok && rata_dl_alloc(&m->room[c], (uint32_t)(0.02f * m->sr) + 8u);
    }
    if (!ok) { rata_mic_destroy(m); return NULL; }
    rata_os_setup(&m->os, 1);
    m->rng = 0x2545F491u;
    m->room_k = 1.0f - expf(-2.0f * (float)M_PI * 5000.0f / m->sr);
    for (int i = 0; i < MIC_MAX_BQ; ++i) rata_bq_identity(&m->ds.bq[i]);
    return m;
}

void rata_mic_destroy(void* p)
{
    Mic* m = (Mic*)p;
    if (!m) return;
    for (int c = 0; c < 2; ++c) { rata_dl_free(&m->tof[c]); rata_dl_free(&m->room[c]); }
    free(m->os.tmp[0]);
    free(m->os.tmp[1]);
    free(m);
}

uint32_t rata_mic_latency(const void* p) { return p ? (uint32_t)((const Mic*)p)->os.latency : 0u; }

void rata_mic_reset(void* p)
{
    Mic* m = (Mic*)p;
    if (!m) return;
    rata_os_clear(&m->os);
    for (int i = 0; i < MIC_MAX_BQ; ++i) rata_bq_clear(&m->ds.bq[i]);
    rata_eq_bank_clear(&m->eq);
    for (int c = 0; c < 2; ++c) { rata_dl_clear(&m->tof[c]); rata_dl_clear(&m->room[c]); }
    memset(m->ad_x1, 0, sizeof(m->ad_x1));
    memset(m->ad_F1, 0, sizeof(m->ad_F1));
    memset(m->room_lp, 0, sizeof(m->room_lp));
    memset(m->n_hp, 0, sizeof(m->n_hp));
    memset(m->dry_ring, 0, sizeof(m->dry_ring));
    m->s_init = false;
}

void rata_mic_update(void* p, const RataFxSettings* fx, uint32_t sr)
{
    Mic* m = (Mic*)p;
    if (!m || !fx) return;
    MicDesign nd;
    mic_design(fx, (double)sr, &nd);
    int stages = (int)lroundf(rata_proc_clampf(fx->val[RATA_MIC_OS], 0.0f, (float)RATA_OS_MAX_STAGES));
    if (stages != m->os.stages) rata_os_setup(&m->os, stages);
    /* Keep filter states where the chain keeps its layout (no click while a knob moves) */
    for (int i = 0; i < nd.nbq; ++i) {
        memcpy(nd.bq[i].s1, m->ds.bq[i].s1, sizeof(nd.bq[i].s1));
        memcpy(nd.bq[i].s2, m->ds.bq[i].s2, sizeof(nd.bq[i].s2));
    }
    m->ds = nd;
    rata_eq_bank_design(&m->eq, &fx->curve[RATA_MIC_C_RESP], sr);
}

/* ---------------------------------------------------------------------------------------------
   Process
   --------------------------------------------------------------------------------------------- */

/* log(cosh(x)), stable for any x: antiderivative of tanh */
static inline double logcosh(double x)
{
    double a = fabs(x);
    return a + log1p(exp(-2.0 * a)) - 0.69314718055994531;
}

static inline float rng_gauss(uint32_t* s)
{
    float acc = 0.0f;
    for (int k = 0; k < 3; ++k) {
        uint32_t x = *s;
        x ^= x << 13; x ^= x >> 17; x ^= x << 5;
        *s = x;
        acc += (float)(x >> 8) * (1.0f / 16777216.0f);
    }
    return (acc - 1.5f) * 2.0f;   /* ~unit variance */
}

void rata_mic_process(void* p, const RataFxSettings* fx, float* lr, uint32_t n)
{
    Mic* m = (Mic*)p;
    if (!m || !fx || n == 0u || n > RATA_PROC_MAX_STEP) return;
    const float* v = fx->val;
    const float sr = m->sr;
    const MicDesign* ds = &m->ds;

    float t_gain = ds->gain;
    float t_out  = rata_db_to_lin(v[RATA_MIC_OUTPUT]) * ds->pad_out;
    float t_mix  = rata_proc_clampf(v[RATA_MIC_MIX] * 0.01f, 0.0f, 1.0f);
    float t_room = ds->room;
    float t_tof  = ds->tof;
    if (!m->s_init) {
        m->s_gain = t_gain; m->s_out = t_out; m->s_mix = t_mix; m->s_room = t_room; m->s_tof = t_tof;
        m->s_init = true;
    }
    const float ks = rata_coef_ms(20.0f, sr), kt = rata_coef_ms(60.0f, sr);

    memcpy(m->dry, lr, (size_t)n * 2u * sizeof(float));

    /* Time of flight + room reflections (before the mic: they reach the capsule too) */
    for (uint32_t f = 0; f < n; ++f) {
        m->s_tof  += (t_tof - m->s_tof) * kt;
        m->s_room += (t_room - m->s_room) * ks;
        for (int c = 0; c < 2; ++c) {
            float x = lr[f * 2u + (uint32_t)c];
            rata_dl_write(&m->tof[c], x);
            float y = (m->s_tof > 2.5f) ? rata_dl_read(&m->tof[c], m->s_tof) : x;
            if (m->s_room > 1e-4f) {
                rata_dl_write(&m->room[c], x);
                float s = 0.0f;
                for (int k = 0; k < MIC_N_ROOM; ++k)
                    s += kRoomG[k] * rata_dl_read_int(&m->room[c], (uint32_t)(kRoomMs[c][k] * 0.001f * sr));
                m->room_lp[c] += m->room_k * (s - m->room_lp[c]);
                y += m->s_room * m->room_lp[c];
            }
            lr[f * 2u + (uint32_t)c] = y;
        }
    }
    m->room_lp[0] = rata_flush(m->room_lp[0]);
    m->room_lp[1] = rata_flush(m->room_lp[1]);

    /* Capsule + placement response */
    for (int i = 0; i < ds->nbq; ++i) rata_bq_run(&m->ds.bq[i], lr, n);

    /* Capsule electronics: FET clipping relative to max SPL (ADAA tanh with a slight
       asymmetry); the oversampler always runs so the latency never changes */
    float clip = ds->clip;
    float* u = rata_os_up(&m->os, lr, n);
    const uint32_t N = n << m->os.stages;
    if (clip < 100.0f) {
        const float inv = 1.0f / clip, b = 0.08f;
        const double tb = tanh((double)b);
        for (uint32_t i = 0; i < N; ++i) {
            for (int c = 0; c < 2; ++c) {
                double x  = (double)(u[i * 2u + (uint32_t)c] * inv) + (double)b;
                double F0 = logcosh(x);
                double dx = x - (double)m->ad_x1[c];
                double y  = (fabs(dx) > 1e-6) ? (F0 - m->ad_F1[c]) / dx : tanh(0.5 * (x + (double)m->ad_x1[c]));
                m->ad_x1[c] = (float)x;
                m->ad_F1[c] = F0;
                u[i * 2u + (uint32_t)c] = (float)((y - tb) * (double)clip);
            }
        }
    } else {
        /* Keep the ADAA history valid for when clipping starts */
        m->ad_x1[0] = m->ad_x1[1] = 0.0f;
        m->ad_F1[0] = m->ad_F1[1] = logcosh(0.0);
    }
    rata_os_down(&m->os, u, lr, n);

    rata_eq_bank_process(&m->eq, lr, n);

    /* Self noise, levels, latency-aligned mix */
    const float nz = ds->noise;
    const float nhp = 1.0f - expf(-2.0f * (float)M_PI * 100.0f / sr);
    const uint32_t lat = (uint32_t)m->os.latency;
    for (uint32_t f = 0; f < n; ++f) {
        m->s_gain += (t_gain - m->s_gain) * ks;
        m->s_out  += (t_out - m->s_out) * ks;
        m->s_mix  += (t_mix - m->s_mix) * ks;
        for (int c = 0; c < 2; ++c) {
            float y = lr[f * 2u + (uint32_t)c];
            if (nz > 0.0f) {
                float w = rng_gauss(&m->rng) * nz;
                m->n_hp[c] += nhp * (w - m->n_hp[c]);
                y += w - m->n_hp[c];
            }
            y *= m->s_gain * m->s_out;
            m->dry_ring[c][m->dry_w] = m->dry[f * 2u + (uint32_t)c];
            float dry = m->dry_ring[c][(m->dry_w - lat) & (MIC_DRY_RING - 1u)];
            lr[f * 2u + (uint32_t)c] = dry + m->s_mix * (y - dry);
        }
        m->dry_w = (m->dry_w + 1u) & (MIC_DRY_RING - 1u);
    }
    for (int i = 0; i < ds->nbq; ++i) rata_bq_flush(&m->ds.bq[i]);
}
