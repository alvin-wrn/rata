#include "rata_proc.h"
#include <math.h>
#include <string.h>

/* Loudness analyzer: ITU-R BS.1770 K-weighting (high shelf + high pass), 100 ms blocks,
   momentary over 4 blocks (400 ms), short-term over 30 (3 s), integrated with the -70 LUFS
   absolute gate and the -10 LU relative gate over the 400 ms blocks (75 % overlap). */

#define LD_PI 3.14159265358979323846

static float lufs_of(double ms) { return ms > 1e-12 ? (float)(-0.691 + 10.0 * log10(ms)) : -200.0f; }

static void loud_start(RataLoudMeter* m, uint32_t sr) {
    double fs = (double)(sr ? sr : 48000u);
    double f0 = 1681.974450955533, G = 3.999843853973347, Q = 0.7071752369554196;
    double K = tan(LD_PI * f0 / fs), Vh = pow(10.0, G / 20.0), Vb = pow(Vh, 0.4996667741545416);
    double a0 = 1.0 + K / Q + K * K;
    m->kf[0][0] = (Vh + Vb * K / Q + K * K) / a0;
    m->kf[0][1] = 2.0 * (K * K - Vh) / a0;
    m->kf[0][2] = (Vh - Vb * K / Q + K * K) / a0;
    m->kf[0][3] = 2.0 * (K * K - 1.0) / a0;
    m->kf[0][4] = (1.0 - K / Q + K * K) / a0;
    f0 = 38.13547087602444; Q = 0.5003270373238773;
    K = tan(LD_PI * f0 / fs);
    a0 = 1.0 + K / Q + K * K;
    m->kf[1][0] = 1.0; m->kf[1][1] = -2.0; m->kf[1][2] = 1.0;
    m->kf[1][3] = 2.0 * (K * K - 1.0) / a0;
    m->kf[1][4] = (1.0 - K / Q + K * K) / a0;
    memset(m->kz, 0, sizeof(m->kz));
    memset(m->blk, 0, sizeof(m->blk));
    memset(m->ig, 0, sizeof(m->ig));
    memset(m->st_ig, 0, sizeof(m->st_ig));
    /* true-peak interpolator: h[n] = sinc((n - 23.5) / 4) * Blackman, phase p takes h[4j + p];
       each phase is normalized to unity gain so a DC input reads its own level */
    for (int p = 0; p < 4; ++p) {
        double sum = 0.0;
        for (int j = 0; j < 12; ++j) {
            int n = 4 * j + p;
            double t = ((double)n - 23.5) / 4.0;
            double sn = fabs(t) < 1e-9 ? 1.0 : sin(LD_PI * t) / (LD_PI * t);
            double w = 0.42 - 0.5 * cos(2.0 * LD_PI * ((double)n + 0.5) / 48.0) + 0.08 * cos(4.0 * LD_PI * ((double)n + 0.5) / 48.0);
            m->tp_h[p][j] = (float)(sn * w);
            sum += sn * w;
        }
        for (int j = 0; j < 12; ++j) m->tp_h[p][j] = (float)(m->tp_h[p][j] / sum);
    }
    memset(m->tp_x, 0, sizeof(m->tp_x));
    m->tp_pos = 0;
    m->tp_quiet[0] = m->tp_quiet[1] = 0;
    m->btp[0] = m->btp[1] = 0.0f;
    m->max_tp = 0.0f;
    m->sr = sr;
    m->blk_len = (sr ? sr : 48000u) / 10u;
    m->blk_pos = 0;
    m->blk_n = 0;
    m->acc = 0.0;
    m->bpk[0] = m->bpk[1] = 0.0f;
    m->max_pk = 0.0f;
    m->bsq[0] = m->bsq[1] = 0.0;
    m->max_mom = m->max_sht = -200.0f;
    m->armed = true;
    InterlockedExchange(&m->seq0, m->seq);
    InterlockedIncrement(&m->gen);
}

static inline double biquad(const double* k, double* z, double x) {
    double y = k[0] * x + z[0];
    z[0] = k[1] * x - k[3] * y + z[1];
    z[1] = k[2] * x - k[4] * y;
    return y;
}

static void publish_block(RataLoudMeter* m) {
    for (int b = 29; b > 0; --b) m->blk[b] = m->blk[b - 1];
    m->blk[0] = m->acc / (double)m->blk_len;
    if (m->blk_n < 30) m->blk_n++;
    double mo = 0.0, st = 0.0;
    for (int b = 0; b < 4; ++b) mo += m->blk[b];
    for (int b = 0; b < 30; ++b) st += m->blk[b];
    mo *= 0.25;
    st /= 30.0;
    float lm = m->blk_n >= 4 ? lufs_of(mo) : -200.0f;
    float ls = m->blk_n >= 30 ? lufs_of(st) : lm;
    if (m->blk_n >= 4 && lm > RATA_LOUD_BIN_LO) {
        int bin = (int)((lm - RATA_LOUD_BIN_LO) * 10.0f);
        if (bin >= RATA_LOUD_BINS) bin = RATA_LOUD_BINS - 1;
        m->ig[bin]++;
    }
    if (m->blk_n >= 30 && ls > RATA_LOUD_BIN_LO) {
        int bin = (int)((ls - RATA_LOUD_BIN_LO) * 10.0f);
        if (bin >= RATA_LOUD_BINS) bin = RATA_LOUD_BINS - 1;
        m->st_ig[bin]++;
    }
    uint32_t k = (uint32_t)m->seq % RATA_LOUD_HIST;
    m->mom[k] = lm;
    m->sht[k] = ls;
    m->pk[0][k] = m->bpk[0];
    m->pk[1][k] = m->bpk[1];
    m->tp[0][k] = m->btp[0];
    m->tp[1][k] = m->btp[1];
    for (int c = 0; c < 2; ++c) { m->msq[c][k] = (float)(m->bsq[c] / (double)m->blk_len); m->bsq[c] = 0.0; }
    if (m->blk_n >= 4 && lm > m->max_mom) m->max_mom = lm;
    if (m->blk_n >= 30 && ls > m->max_sht) m->max_sht = ls;
    InterlockedIncrement(&m->seq);   /* full barrier: the entry is written before it is counted */
    m->acc = 0.0;
    m->blk_pos = 0;
    m->bpk[0] = m->bpk[1] = 0.0f;
    m->btp[0] = m->btp[1] = 0.0f;
}

void rata_proc_loudness_process(RataLoudMeter* m, const float* lr, uint32_t step, uint32_t sr) {
    if (!m->armed || m->sr != sr || InterlockedExchange(&m->reset_req, 0) != 0) loud_start(m, sr);
    for (uint32_t i = 0; i < step; ++i) {
        double e = 0.0;
        for (int c = 0; c < 2; ++c) {
            float x = lr[i * 2u + (uint32_t)c];
            float ax = fabsf(x);
            m->bsq[c] += (double)x * (double)x;
            if (ax > m->bpk[c]) m->bpk[c] = ax;
            if (ax > m->max_pk) m->max_pk = ax;
            /* true peak: the 4 interpolated points between this sample and the previous ones.
               While the 12-sample window stays near silent, the oversampling is all ~0, so skip it. */
            float* xr = m->tp_x[c];
            xr[m->tp_pos] = xr[m->tp_pos + 12] = x;
            m->tp_quiet[c] = (ax < 1e-5f) ? m->tp_quiet[c] + 1 : 0;
            float tpk = m->btp[c];
            if (m->tp_quiet[c] < 12) {
                const float* xs = xr + m->tp_pos;      /* xs[12 - j] = x[t - j] */
                for (int p = 0; p < 4; ++p) {
                    const float* h = m->tp_h[p];
                    float y = 0.0f;
                    for (int j = 0; j < 12; ++j) y += h[j] * xs[12 - j];
                    float ay = fabsf(y);
                    if (ay > tpk) tpk = ay;
                }
            }
            if (ax > tpk) tpk = ax;
            m->btp[c] = tpk;
            if (tpk > m->max_tp) m->max_tp = tpk;
            double z = biquad(m->kf[1], m->kz[c][1], biquad(m->kf[0], m->kz[c][0], (double)x));
            e += z * z;
        }
        m->acc += e;
        if (++m->tp_pos >= 12) m->tp_pos = 0;
        if (++m->blk_pos >= m->blk_len) publish_block(m);
    }
    /* keep denormals out of the filter state during silence */
    for (int c = 0; c < 2; ++c)
        for (int s = 0; s < 2; ++s)
            for (int z = 0; z < 2; ++z)
                if (fabs(m->kz[c][s][z]) < 1e-30) m->kz[c][s][z] = 0.0;
}

float rata_proc_loudness_integrated(const uint32_t* ig) {
    double se = 0.0;
    uint64_t sn = 0;
    for (int b = 0; b < RATA_LOUD_BINS; ++b) {
        if (!ig[b]) continue;
        double l = RATA_LOUD_BIN_LO + ((double)b + 0.5) * 0.1;
        se += (double)ig[b] * pow(10.0, (l + 0.691) / 10.0);
        sn += ig[b];
    }
    if (!sn) return -200.0f;
    float rel = lufs_of(se / (double)sn) - 10.0f;
    int b0 = (int)ceilf((rel - RATA_LOUD_BIN_LO) * 10.0f - 0.5f);
    if (b0 < 0) b0 = 0;
    se = 0.0; sn = 0;
    for (int b = b0; b < RATA_LOUD_BINS; ++b) {
        if (!ig[b]) continue;
        double l = RATA_LOUD_BIN_LO + ((double)b + 0.5) * 0.1;
        se += (double)ig[b] * pow(10.0, (l + 0.691) / 10.0);
        sn += ig[b];
    }
    return sn ? lufs_of(se / (double)sn) : -200.0f;
}

float rata_proc_loudness_range(const uint32_t* st_ig) {
    /* EBU Tech 3342: short-term values above -70 LUFS, relative gate 20 LU under their power
       mean, then the spread between the 10th and the 95th percentile */
    double se = 0.0;
    uint64_t sn = 0;
    for (int b = 0; b < RATA_LOUD_BINS; ++b) {
        if (!st_ig[b]) continue;
        double l = RATA_LOUD_BIN_LO + ((double)b + 0.5) * 0.1;
        se += (double)st_ig[b] * pow(10.0, (l + 0.691) / 10.0);
        sn += st_ig[b];
    }
    if (sn < 10) return -1.0f;
    float rel = lufs_of(se / (double)sn) - 20.0f;
    int b0 = (int)ceilf((rel - RATA_LOUD_BIN_LO) * 10.0f - 0.5f);
    if (b0 < 0) b0 = 0;
    uint64_t n = 0;
    for (int b = b0; b < RATA_LOUD_BINS; ++b) n += st_ig[b];
    if (n < 10) return -1.0f;
    uint64_t q10 = (n * 10u + 99u) / 100u, q95 = (n * 95u + 99u) / 100u, acc = 0;
    int lo = -1, hi = -1;
    for (int b = b0; b < RATA_LOUD_BINS; ++b) {
        acc += st_ig[b];
        if (lo < 0 && acc >= q10) lo = b;
        if (hi < 0 && acc >= q95) { hi = b; break; }
    }
    if (lo < 0 || hi < 0) return -1.0f;
    return (float)(hi - lo) * 0.1f;
}
