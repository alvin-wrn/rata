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
    m->sr = sr;
    m->blk_len = (sr ? sr : 48000u) / 10u;
    m->blk_pos = 0;
    m->blk_n = 0;
    m->acc = 0.0;
    m->bpk[0] = m->bpk[1] = 0.0f;
    m->max_pk = 0.0f;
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
    uint32_t k = (uint32_t)m->seq % RATA_LOUD_HIST;
    m->mom[k] = lm;
    m->sht[k] = ls;
    m->pk[0][k] = m->bpk[0];
    m->pk[1][k] = m->bpk[1];
    InterlockedIncrement(&m->seq);   /* full barrier: the entry is written before it is counted */
    m->acc = 0.0;
    m->blk_pos = 0;
    m->bpk[0] = m->bpk[1] = 0.0f;
}

void rata_proc_loudness_process(RataLoudMeter* m, const float* lr, uint32_t step, uint32_t sr) {
    if (!m->armed || m->sr != sr || InterlockedExchange(&m->reset_req, 0) != 0) loud_start(m, sr);
    for (uint32_t i = 0; i < step; ++i) {
        double e = 0.0;
        for (int c = 0; c < 2; ++c) {
            float x = lr[i * 2u + (uint32_t)c];
            float ax = fabsf(x);
            if (ax > m->bpk[c]) m->bpk[c] = ax;
            if (ax > m->max_pk) m->max_pk = ax;
            double z = biquad(m->kf[1], m->kz[c][1], biquad(m->kf[0], m->kz[c][0], (double)x));
            e += z * z;
        }
        m->acc += e;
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
