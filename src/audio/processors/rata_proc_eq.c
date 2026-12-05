/* EQ: drawn curve realised as a bank of RATA_EQ_BANDS peaking biquads on a log grid.
   The bank is also used by the curves of the drive, delay, reverb and mic processors. */

#include "rata_proc.h"
#include "../rata_eq.h"

#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

static void bank_clear_state(RataEqBiquad* bq)
{
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        bq[b].z1[0] = bq[b].z1[1] = 0.0f;
        bq[b].z2[0] = bq[b].z2[1] = 0.0f;
    }
}

bool rata_eq_bank_design(RataEqBiquad* bq, const RataEqCurve* c, uint32_t sr)
{
    if (!c || !c->enabled || c->num_pts < 2 || sr == 0u) return false;

    float f_min = c->x_min;
    float f_max = c->x_max;
    if (f_min < 5.0f) f_min = 5.0f;
    if (f_max <= f_min + 10.0f) f_max = f_min + 100.0f;
    if (f_max > (float)sr * 0.48f) f_max = (float)sr * 0.48f;

    float log_ratio = logf(f_max / f_min);
    float target_db[RATA_EQ_BANDS];
    bool all_flat = true;
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        float xn = (float)b / (float)(RATA_EQ_BANDS - 1);
        target_db[b] = rata_eq_eval(c, xn);
        if (fabsf(target_db[b]) > 0.005f) all_flat = false;
    }
    if (all_flat) return false;

    /* Two passes of neighbour compensation so overlapping bands sum to the drawn curve */
    float band_db[RATA_EQ_BANDS];
    for (int b = 0; b < RATA_EQ_BANDS; ++b) band_db[b] = target_db[b];
    for (int iter = 0; iter < 2; ++iter) {
        for (int b = 0; b < RATA_EQ_BANDS; ++b) {
            float nb = 0.0f;
            if (b > 0)                 nb += 0.21f * band_db[b - 1];
            if (b + 1 < RATA_EQ_BANDS) nb += 0.21f * band_db[b + 1];
            band_db[b] = target_db[b] - nb;
        }
    }

    const float Q = 2.15f;
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        float db = band_db[b];
        if (fabsf(db) < 0.005f) {
            bq[b].b0 = 1.0f;
            bq[b].b1 = bq[b].b2 = bq[b].a1 = bq[b].a2 = 0.0f;
            continue;
        }
        float xn = (float)b / (float)(RATA_EQ_BANDS - 1);
        float fc = f_min * expf(xn * log_ratio);
        float w0 = 2.0f * (float)M_PI * fc / (float)sr;
        if (w0 < 0.0002f) w0 = 0.0002f;
        if (w0 > 3.02f)   w0 = 3.02f;
        float A = powf(10.0f, db / 40.0f);
        if (A < 1e-4f) A = 1e-4f;
        if (A > 1e4f)  A = 1e4f;
        float alpha = sinf(w0) / (2.0f * Q);
        float cosw  = cosf(w0);
        float a0    = 1.0f + alpha / A;
        bq[b].b0 = (1.0f + alpha * A) / a0;
        bq[b].b1 = (-2.0f * cosw)     / a0;
        bq[b].b2 = (1.0f - alpha * A) / a0;
        bq[b].a1 = (-2.0f * cosw)     / a0;
        bq[b].a2 = (1.0f - alpha / A) / a0;
    }
    return true;
}

void rata_eq_bank_process(RataEqBiquad* bqs, float* lr, uint32_t step)
{
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        RataEqBiquad* q = &bqs[b];
        if (q->b0 == 1.0f && q->b1 == 0.0f && q->b2 == 0.0f && q->a1 == 0.0f && q->a2 == 0.0f) continue;
        float z1_0 = q->z1[0], z2_0 = q->z2[0];
        float z1_1 = q->z1[1], z2_1 = q->z2[1];
        for (uint32_t f = 0; f < step; ++f) {
            float x0 = lr[f * 2u];
            float y0 = q->b0 * x0 + z1_0;
            z1_0 = q->b1 * x0 - q->a1 * y0 + z2_0;
            z2_0 = q->b2 * x0 - q->a2 * y0;
            lr[f * 2u] = y0;

            float x1 = lr[f * 2u + 1u];
            float y1 = q->b0 * x1 + z1_1;
            z1_1 = q->b1 * x1 - q->a1 * y1 + z2_1;
            z2_1 = q->b2 * x1 - q->a2 * y1;
            lr[f * 2u + 1u] = y1;
        }
        /* Flush denormals */
        q->z1[0] = (fabsf(z1_0) > 1e-24f) ? z1_0 : 0.0f;
        q->z2[0] = (fabsf(z2_0) > 1e-24f) ? z2_0 : 0.0f;
        q->z1[1] = (fabsf(z1_1) > 1e-24f) ? z1_1 : 0.0f;
        q->z2[1] = (fabsf(z2_1) > 1e-24f) ? z2_1 : 0.0f;
    }
}

float rata_eq_bank_tick(RataEqBiquad* bqs, int ch, float x)
{
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        RataEqBiquad* q = &bqs[b];
        if (q->b0 == 1.0f && q->b1 == 0.0f && q->b2 == 0.0f && q->a1 == 0.0f && q->a2 == 0.0f) continue;
        float y = q->b0 * x + q->z1[ch];
        q->z1[ch] = q->b1 * x - q->a1 * y + q->z2[ch];
        q->z2[ch] = q->b2 * x - q->a2 * y;
        x = y;
    }
    return x;
}

void rata_eq_bank_flush(RataEqBiquad* bqs)
{
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        for (int c = 0; c < 2; ++c) {
            if (fabsf(bqs[b].z1[c]) < 1e-24f) bqs[b].z1[c] = 0.0f;
            if (fabsf(bqs[b].z2[c]) < 1e-24f) bqs[b].z2[c] = 0.0f;
        }
    }
}

double rata_eq_bank_mag_db(const RataEqBiquad* bqs, double f, double sr)
{
    double total = 0.0;
    double w = 2.0 * M_PI * f / sr;
    double c1 = cos(w), s1 = sin(w), c2 = cos(2.0 * w), s2 = sin(2.0 * w);
    for (int b = 0; b < RATA_EQ_BANDS; ++b) {
        const RataEqBiquad* q = &bqs[b];
        double nr = q->b0 + q->b1 * c1 + q->b2 * c2, ni = -(q->b1 * s1 + q->b2 * s2);
        double dr = 1.0 + q->a1 * c1 + q->a2 * c2,   di = -(q->a1 * s1 + q->a2 * s2);
        double n2 = nr * nr + ni * ni, d2 = dr * dr + di * di;
        if (n2 > 1e-30 && d2 > 1e-30) total += 10.0 * log10(n2 / d2);
    }
    return total;
}

void rata_proc_eq_update(RataProcState* d, const RataEqCurve* c, uint32_t sr)
{
    bool active = rata_eq_bank_design(d->bq, c, sr);
    if (!active && d->eq_active) bank_clear_state(d->bq);
    d->eq_active = active;
}

void rata_proc_eq_process(RataProcState* d, float* lr, uint32_t step)
{
    rata_eq_bank_process(d->bq, lr, step);
}
