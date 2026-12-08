#ifndef RATA_FFT_H
#define RATA_FFT_H

/* Small complex transform in place (powers of two), for measurements and filter design: a few
   hundred a second. What runs far more often (rata_pitchx.c) has its own. */

#include <math.h>

/* tw: n floats, for transforms of up to n points */
static inline void rata_fft_table(float* tw, int n)
{
    for (int i = 0; i < n / 2; ++i) {
        tw[2 * i]     = (float)cos(6.283185307179586 * i / n);
        tw[2 * i + 1] = (float)-sin(6.283185307179586 * i / n);
    }
}

static inline void rata_fft(const float* tw, int tn, int n, float* re, float* im)
{
    for (int i = 1, j = 0; i < n; ++i) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        const int h = len / 2, st = tn / len;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < h; ++k) {
                const float wr = tw[2 * k * st], wi = tw[2 * k * st + 1];
                const int   a = i + k, b = a + h;
                const float tr = re[b] * wr - im[b] * wi, ti = re[b] * wi + im[b] * wr;
                re[b] = re[a] - tr; im[b] = im[a] - ti;
                re[a] += tr; im[a] += ti;
            }
    }
}

#endif