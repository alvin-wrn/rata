/* Hum removal for single-coil pickups (see rata_dehum.h).

   Every harmonic k of the mains is a tone whose amplitude and phase change slowly: it is followed
   with a complex amplitude a_k against an oscillator at exactly k times the mains (least squares,
   one step a sample), and what it predicts is subtracted. Each one works as a notch as narrow as
   Follows Changes In allows (about 1.6 Hz wide at 100 ms) that moves with the mains; between the
   harmonics the sound is not touched at all, and there is no delay.

   Mains: in Auto, one second at a time, which of 50 or 60 Hz has steady tones at its harmonics
   (power at the harmonic against 3 Hz on each side, kept from one second to the next), leaving out
   the harmonics they share. The exact
   frequency (it drifts by a few hundredths of a Hz) is followed from how the harmonics turn against
   their oscillators.

   Level: when the guitar turns towards the amp the whole hum grows at once; all the harmonics are
   scaled together by what is left that looks like the whole hum (40 ms), which a note does not.

   Playing: a guitar note near a harmonic would bend that harmonic's estimate. When much more sound is
   left after the hum than the hum and the quiet floor, and it is not at the harmonics (a hum that
   just appeared is), the harmonics follow 30 times slower and the frequency is not followed: the
   hum stays as it was heard last, the notes pass. */
#include "audio/rata_dehum.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#define KMAX   400              /* harmonics, up to 20 kHz at 50 Hz */
#define CH     64               /* samples between exact oscillators */
#define DK     8                /* harmonics the detector listens to */
#define PI2D   6.283185307179586

struct RataDehum {
    uint32_t sr;
    int      nominal;           /* 50, 60 or 0 while unknown */
    double   hz, th;            /* frequency followed; phase of the mains in cycles */
    int      k;                 /* harmonics in use */
    float    rc[KMAX], rs[KMAX], sc[KMAX], ss[KMAX];
    float    alr[KMAX], ali[KMAX], arr[KMAX], ari[KMAX];
    float    plr[KMAX], pli[KMAX], prr[KMAX], pri[KMAX];    /* the amplitudes when the frequency was last followed */
    int      since;             /* samples since then */
    /* the detector: for 50 and 60 Hz, each harmonic and 3 Hz on each side */
    double   dr[2][DK][3], di[2][DK][3], dsr[2][DK][3], dsi[2][DK][3], ar[2][DK][3], ai[2][DK][3];
    double   prev[2][DK];        /* power at each harmonic the second before: a hum stays, a note fades */
    bool     have_prev;
    int      dn, votes, want;
    /* playing */
    float    pe, floor_;
    float    a0lr[KMAX], a0li[KMAX], a0rr[KMAX], a0ri[KMAX];  /* the amplitudes at the start of the piece */
    float    hsl[KMAX], hsli[KMAX], hsr[KMAX], hsri[KMAX];    /* what is left at each harmonic, over 0.3 s */
    float    etot, wtot, rho;   /* all that is left over the same time; how much of it is at the harmonics (0..1) */
    bool     playing;
    int      quiet;
    float    s_amt, s_lis;
    bool     s_init;
    float    hum_db;
};

static void detector_start(RataDehum* d)
{
    for (int m = 0; m < 2; ++m)
        for (int k = 0; k < DK; ++k)
            for (int b = 0; b < 3; ++b) {
                const double f = (double)(m ? 60 : 50) * (k + 1) + (double)(b - 1) * 3.0, w = PI2D * f / (double)d->sr;
                d->dr[m][k][b] = 1.0; d->di[m][k][b] = 0.0;
                d->dsr[m][k][b] = cos(w); d->dsi[m][k][b] = sin(w);
                d->ar[m][k][b] = d->ai[m][k][b] = 0.0;
            }
    d->dn = 0;
}

RataDehum* rata_dehum_create(uint32_t sr)
{
    RataDehum* d = (RataDehum*)calloc(1, sizeof(*d));
    if (!d) return NULL;
    d->sr = sr >= 8000u ? sr : 48000u;
    rata_dehum_reset(d);
    return d;
}

void rata_dehum_destroy(RataDehum* d) { free(d); }

static void forget(RataDehum* d)
{
    memset(d->alr, 0, sizeof d->alr); memset(d->ali, 0, sizeof d->ali);
    memset(d->arr, 0, sizeof d->arr); memset(d->ari, 0, sizeof d->ari);
    memset(d->plr, 0, sizeof d->plr); memset(d->pli, 0, sizeof d->pli);
    memset(d->prr, 0, sizeof d->prr); memset(d->pri, 0, sizeof d->pri);
    memset(d->hsl, 0, sizeof d->hsl); memset(d->hsli, 0, sizeof d->hsli);
    memset(d->hsr, 0, sizeof d->hsr); memset(d->hsri, 0, sizeof d->hsri);
    d->etot = d->wtot = 0.0f; d->rho = 1.0f;
    d->since = 0;
}

void rata_dehum_reset(RataDehum* d)
{
    if (!d) return;
    forget(d);
    d->nominal = 0; d->hz = 0.0; d->th = 0.0; d->k = 0;
    d->votes = 0; d->want = 0; d->have_prev = false;
    detector_start(d);
    d->pe = 0.0f; d->floor_ = 1e30f; d->playing = false; d->quiet = 0;
    d->s_init = false;
    d->hum_db = -200.0f;
}

static void use_mains(RataDehum* d, int hz)
{
    if (d->nominal == hz) return;
    d->nominal = hz;
    d->hz = (double)hz;
    forget(d);
}

/* One second heard: which mains has steady tones at its harmonics. A harmonic counts when it stands over
   3 Hz on each side and has kept its power since the second before (a note fades, a hum stays); the
   winner needs three of them. */
static void detector_decide(RataDehum* d)
{
    float score[2] = { 0.0f, 0.0f };
    int   cnt[2] = { 0, 0 };
    for (int m = 0; m < 2; ++m)
        for (int k = 0; k < DK; ++k) {
            double p[3];
            for (int b = 0; b < 3; ++b) p[b] = d->ar[m][k][b] * d->ar[m][k][b] + d->ai[m][k][b] * d->ai[m][k][b];
            const double before = d->prev[m][k];
            d->prev[m][k] = p[1];
            if ((m ? 60 : 50) * (k + 1) % 300 == 0 || !d->have_prev) continue;   /* 300 Hz and its multiples belong to both */
            const double r = 10.0 * log10((p[1] + 1e-30) / (0.5 * (p[0] + p[2]) + 1e-30));
            const double held = fabs(10.0 * log10((p[1] + 1e-30) / (before + 1e-30)));
            if (r > 6.0 && held < 4.0) { score[m] += (float)(r < 30.0 ? r : 30.0); ++cnt[m]; }
        }
    d->have_prev = true;
    const int w = score[1] > score[0] ? 1 : 0, best = w ? 60 : 50;
    if (cnt[w] >= 3 && score[w] - score[1 - w] > 6.0f) {
        if (d->nominal == 0) use_mains(d, best);                    /* the first answer is taken at once */
        else if (best != d->nominal) {
            if (d->want == best) ++d->votes; else { d->want = best; d->votes = 1; }
            if (d->votes >= 3) { use_mains(d, best); d->votes = 0; }
        } else d->votes = 0;
    }
    detector_start(d);
}
static void detector_run(RataDehum* d, const float* lr, int n)
{
    for (int m = 0; m < 2; ++m)
        for (int k = 0; k < DK; ++k)
            for (int b = 0; b < 3; ++b) {
                double cr = d->dr[m][k][b], ci = d->di[m][k][b], ar = d->ar[m][k][b], ai = d->ai[m][k][b];
                const double sr = d->dsr[m][k][b], si = d->dsi[m][k][b];
                for (int i = 0; i < n; ++i) {
                    const double x = (double)lr[2 * i] + (double)lr[2 * i + 1];
                    ar += x * cr; ai -= x * ci;
                    const double t = cr * sr - ci * si;
                    ci = cr * si + ci * sr; cr = t;
                }
                const double g = 1.5 - 0.5 * (cr * cr + ci * ci);
                d->dr[m][k][b] = cr * g; d->di[m][k][b] = ci * g;
                d->ar[m][k][b] = ar; d->ai[m][k][b] = ai;
            }
    d->dn += n;
    if (d->dn >= (int)d->sr) detector_decide(d);
}

/* The exact frequency: how the harmonics turned against their oscillators since the last time. A hum
   turns all of them by the same frequency; when they do not agree (notes, noise) nothing changes. */
static void follow(RataDehum* d)
{
    double s0 = 0.0, s1 = 0.0, s2 = 0.0, moved = 0.0;
    const double T = (double)d->since / (double)d->sr;
    for (int k = 0; k < d->k; ++k) {
        const double cr = (double)d->plr[k] * d->alr[k] + (double)d->pli[k] * d->ali[k] + (double)d->prr[k] * d->arr[k] + (double)d->pri[k] * d->ari[k];
        const double ci = (double)d->plr[k] * d->ali[k] - (double)d->pli[k] * d->alr[k] + (double)d->prr[k] * d->ari[k] - (double)d->pri[k] * d->arr[k];
        const double w = (double)d->alr[k] * d->alr[k] + (double)d->ali[k] * d->ali[k] + (double)d->arr[k] * d->arr[k] + (double)d->ari[k] * d->ari[k];
        if (w < 1e-14) continue;
        const double f = atan2(ci, cr) / (PI2D * (k + 1) * T);
        const double v = (double)d->plr[k] * d->plr[k] + (double)d->pli[k] * d->pli[k] + (double)d->prr[k] * d->prr[k] + (double)d->pri[k] * d->pri[k];
        s0 += w; s1 += w * f; s2 += w * f * f; moved += (sqrt(w) - sqrt(v)) * (sqrt(w) - sqrt(v));
    }
    if (s0 > 1e-12) {
        const double m = s1 / s0, sd = sqrt(fmax(s2 / s0 - m * m, 0.0));
        /* settled (the amplitudes hardly changed) and all the harmonics agree */
        if (moved < 0.003 * s0 && sd < 0.01) {
            const double step = fmax(-0.02, fmin(0.02, 0.5 * m));
            double hz = d->hz + step, lo = d->nominal - 0.3, hi = d->nominal + 0.3;
            d->hz = hz < lo ? lo : hz > hi ? hi : hz;
        }
    }
    memcpy(d->plr, d->alr, sizeof d->plr); memcpy(d->pli, d->ali, sizeof d->pli);
    memcpy(d->prr, d->arr, sizeof d->prr); memcpy(d->pri, d->ari, sizeof d->pri);
    d->since = 0;
}
void rata_dehum_process(RataDehum* d, const RataDehumParams* p, float* lr, uint32_t frames)
{
    if (!d || !p || !lr) return;
    if (p->mains == RATA_DEHUM_50) use_mains(d, 50);
    else if (p->mains == RATA_DEHUM_60) use_mains(d, 60);
    const float amt = p->amount < 0.0f ? 0.0f : p->amount > 1.0f ? 1.0f : p->amount, lis = p->listen ? 1.0f : 0.0f;
    if (!d->s_init) { d->s_amt = amt; d->s_lis = lis; d->s_init = true; }
    const float ks = 1.0f - expf(-1.0f / (0.015f * (float)d->sr));
    float fol = p->follow_ms < 10.0f ? 10.0f : p->follow_ms > 10000.0f ? 10000.0f : p->follow_ms;
    const float mu0 = 2.0f / (fol * 0.001f * (float)d->sr);
    const float kp = 1.0f - expf(-(float)CH / (0.03f * (float)d->sr));          /* sound after the hum, over 30 ms */
    const float rise = powf(10.0f, 3.0f / 10.0f * (float)CH / (float)d->sr);    /* its floor rises 3 dB a second */
    const float gain_s = 0.04f;                                                  /* the level of the whole hum follows in 40 ms */

    while (frames > 0u) {
        const int n = frames > CH ? CH : (int)frames;
        if (p->mains == RATA_DEHUM_AUTO) detector_run(d, lr, n);
        if (d->nominal == 0) {                                      /* nothing known yet: the sound passes */
            lr += 2 * n; frames -= (uint32_t)n;
            continue;
        }
        /* Harmonics in use and their exact oscillators for this piece */
        double top = p->up_to_hz < 100.0f ? 100.0f : (double)p->up_to_hz;
        if (top > 0.45 * d->sr) top = 0.45 * d->sr;
        int K = (int)(top / d->hz);
        K = K < 1 ? 1 : K > KMAX ? KMAX : K;
        for (int k = K; k < d->k; ++k) { d->alr[k] = d->ali[k] = d->arr[k] = d->ari[k] = 0.0f; d->plr[k] = d->pli[k] = d->prr[k] = d->pri[k] = 0.0f; }
        d->k = K;
        {
            const double a = PI2D * d->th, w = PI2D * d->hz / (double)d->sr;
            const double c1 = cos(a), s1 = sin(a), cw = cos(w), sw = sin(w);
            double cr = c1, ci = s1, wr = cw, wi = sw;
            for (int k = 0; k < K; ++k) {
                d->rc[k] = (float)cr; d->rs[k] = (float)ci; d->sc[k] = (float)wr; d->ss[k] = (float)wi;
                double t = cr * c1 - ci * s1; ci = cr * s1 + ci * c1; cr = t;
                t = wr * cw - wi * sw; wi = wr * sw + wi * cw; wr = t;
            }
        }
        const float mu = (p->hold && d->playing) ? mu0 * (1.0f / 30.0f) : mu0;
        float* restrict rc = d->rc; float* restrict rs = d->rs;
        const float* restrict sc = d->sc; const float* restrict ss = d->ss;
        float* restrict alr = d->alr; float* restrict ali = d->ali; float* restrict arr = d->arr; float* restrict ari = d->ari;
        memcpy(d->a0lr, alr, (size_t)K * sizeof(float)); memcpy(d->a0li, ali, (size_t)K * sizeof(float));
        memcpy(d->a0rr, arr, (size_t)K * sizeof(float)); memcpy(d->a0ri, ari, (size_t)K * sizeof(float));
        float pe = 0.0f, pul = 0.0f, pur = 0.0f, cl = 0.0f, cr_ = 0.0f;
        for (int i = 0; i < n; ++i) {
            float hl = 0.0f, hr = 0.0f;
            for (int k = 0; k < K; ++k) {
                hl += alr[k] * rc[k] - ali[k] * rs[k];
                hr += arr[k] * rc[k] - ari[k] * rs[k];
            }
            const float xl = lr[2 * i], xr = lr[2 * i + 1], el = xl - hl, er = xr - hr, ml = mu * el, mr = mu * er;
            pe += el * el + er * er;
            pul += hl * hl; pur += hr * hr;
            cl += el * hl; cr_ += er * hr;
            for (int k = 0; k < K; ++k) {
                const float c = rc[k], s = rs[k];
                alr[k] += ml * c; ali[k] -= ml * s;
                arr[k] += mr * c; ari[k] -= mr * s;
                rc[k] = c * sc[k] - s * ss[k];
                rs[k] = c * ss[k] + s * sc[k];
            }
            d->s_amt += (amt - d->s_amt) * ks;
            d->s_lis += (lis - d->s_lis) * ks;
            const float yl = xl - d->s_amt * hl, yr = xr - d->s_amt * hr;
            lr[2 * i]     = yl + d->s_lis * (d->s_amt * hl - yl);
            lr[2 * i + 1] = yr + d->s_lis * (d->s_amt * hr - yr);
        }
        d->th += d->hz * (double)n / (double)d->sr;
        d->th -= floor(d->th);
        /* What was left at each harmonic in this piece is what its amplitude moved, over the step */
        {
            const float lam = expf(-(float)n / (0.3f * (float)d->sr)), im = 1.0f / mu;
            float hs = 0.0f;
            for (int k = 0; k < K; ++k) {
                d->hsl[k]  = lam * d->hsl[k]  + (alr[k] - d->a0lr[k]) * im; d->hsli[k] = lam * d->hsli[k] + (ali[k] - d->a0li[k]) * im;
                d->hsr[k]  = lam * d->hsr[k]  + (arr[k] - d->a0rr[k]) * im; d->hsri[k] = lam * d->hsri[k] + (ari[k] - d->a0ri[k]) * im;
                hs += d->hsl[k] * d->hsl[k] + d->hsli[k] * d->hsli[k] + d->hsr[k] * d->hsr[k] + d->hsri[k] * d->hsri[k];
            }
            d->etot = lam * d->etot + pe;
            d->wtot = lam * d->wtot + (float)n;
            d->rho = d->etot > 1e-20f ? 2.0f * hs / (d->wtot * d->etot) : 1.0f;
        }
        /* The level of the whole hum moves fast (as fast as the player turns), its shape slowly: all the
           harmonics grow or shrink together by what is left that looks like the whole hum. A guitar note
           does not look like the whole row of harmonics, so it hardly moves it. */
        {
            const float rest = 0.05f * pe / (float)(2 * n) + 1e-12f, step = (float)n / (gain_s * (float)d->sr) * ((p->hold && d->playing) ? 0.33f : 1.0f);
            float fl = 1.0f + step * cl / (pul + (float)n * rest), fr = 1.0f + step * cr_ / (pur + (float)n * rest);
            fl = fl < 0.8f ? 0.8f : fl > 1.25f ? 1.25f : fl;
            fr = fr < 0.8f ? 0.8f : fr > 1.25f ? 1.25f : fr;
            for (int k = 0; k < K; ++k) { alr[k] *= fl; ali[k] *= fl; arr[k] *= fr; ari[k] *= fr; }
        }
        /* Playing: much more sound left after the hum than the hum itself and the quiet floor. A hum that
           grows or fades (the guitar turned towards the amp) leaves about its own size, and is followed. */
        pe /= (float)(2 * n);
        d->pe = d->floor_ > 1e29f ? pe : d->pe + (pe - d->pe) * kp;
        d->floor_ = d->pe < d->floor_ ? d->pe : d->floor_ * rise;
        if (d->floor_ < 1e-14f) d->floor_ = 1e-14f;
        float hp = 0.0f;
        for (int k = 0; k < K; ++k) hp += alr[k] * alr[k] + ali[k] * ali[k] + arr[k] * arr[k] + ari[k] * ari[k];
        const float ref = 0.25f * hp + d->floor_;
        if (d->pe > 8.0f * ref && d->rho < 0.3f) { d->playing = true; d->quiet = 0; }
        else if (d->pe < 3.0f * ref || d->rho > 0.6f) { if ((d->quiet += n) > (int)(0.2f * (float)d->sr)) d->playing = false; }
        else d->quiet = 0;

        d->since += n;
        if (d->since >= (int)(0.05f * (float)d->sr)) {
            if (!d->playing) follow(d);
            else { d->since = 0; memcpy(d->plr, d->alr, sizeof d->plr); memcpy(d->pli, d->ali, sizeof d->pli); memcpy(d->prr, d->arr, sizeof d->prr); memcpy(d->pri, d->ari, sizeof d->pri); }
            double pw = 0.0;
            for (int k = 0; k < K; ++k) pw += (double)alr[k] * alr[k] + (double)ali[k] * ali[k] + (double)arr[k] * arr[k] + (double)ari[k] * ari[k];
            d->hum_db = (float)(10.0 * log10(pw * 0.25 + 1e-20));
        }
        lr += 2 * n;
        frames -= (uint32_t)n;
    }
}

void rata_dehum_status(const RataDehum* d, RataDehumStatus* o)
{
    if (!o) return;
    o->hz = d && d->nominal ? (float)d->hz : 0.0f;
    o->hum_db = d && d->nominal ? d->hum_db : -200.0f;
    o->playing = d ? d->playing : false;
}
