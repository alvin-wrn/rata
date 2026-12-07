#include "ui/rata_underlay.h"
#include "audio/rata_audio.h"

#include <windows.h>
#include <math.h>
#include <string.h>

#define UL_N     8192
#define UL_FLOOR (-120.0f)
#define UL_FALL  36.0f      /* dB per second */

static float    g_in[UL_N * 2];
static float    g_re[UL_N], g_im[UL_N], g_win[UL_N];
static float    g_c[UL_N / 2], g_s[UL_N / 2];
static float    g_pow[UL_N / 2 + 1];
static float    g_hold[RATA_UNDERLAY_MAX];
static bool     g_ready;
static int      g_node = -1, g_n;
static uint32_t g_start, g_end;
static DWORD    g_ms;

static void prepare(void) {
    for (int i = 0; i < UL_N / 2; ++i) {
        double a = 6.283185307179586 * i / UL_N;
        g_c[i] = (float)cos(a);
        g_s[i] = (float)-sin(a);
    }
    for (int i = 0; i < UL_N; ++i) g_win[i] = (float)(0.5 - 0.5 * cos(6.283185307179586 * i / UL_N));
    g_ready = true;
}

static void fft(float* re, float* im) {
    for (int i = 1, j = 0; i < UL_N; ++i) {
        int bit = UL_N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j]; re[j] = t;
            t = im[i]; im[i] = im[j]; im[j] = t;
        }
    }
    for (int len = 2; len <= UL_N; len <<= 1) {
        int half = len >> 1, step = UL_N / len;
        for (int b = 0; b < UL_N; b += len) {
            for (int k = 0; k < half; ++k) {
                float wr = g_c[k * step], wi = g_s[k * step];
                float xr = re[b + k + half] * wr - im[b + k + half] * wi;
                float xi = re[b + k + half] * wi + im[b + k + half] * wr;
                re[b + k + half] = re[b + k] - xr;
                im[b + k + half] = im[b + k] - xi;
                re[b + k] += xr;
                im[b + k] += xi;
            }
        }
    }
}

bool rata_underlay_spectrum(struct RataAudioEngine* audio, int node, const float* hz, float* db, int n) {
    if (!audio || node < 0 || n < 2 || n > RATA_UNDERLAY_MAX) return false;
    if (!g_ready) prepare();
    rata_audio_tap_ask(audio, node, false);
    uint32_t sr = rata_audio_get_sr(audio), end = rata_audio_tap_clock(audio);
    DWORD now = GetTickCount();
    /* Another node, or not drawn for a while: the ring still holds older sound */
    if (node != g_node || n != g_n || (uint32_t)(now - g_ms) > 500u) {
        g_node = node;
        g_n    = n;
        g_start = g_end = end;
        g_ms   = now;
        for (int i = 0; i < n; ++i) g_hold[i] = UL_FLOOR;
        return false;
    }
    float fall = UL_FALL * 0.001f * (float)(uint32_t)(now - g_ms);
    g_ms = now;
    if (end - g_start < UL_N) return false;
    bool fresh = end != g_end;
    g_end = end;
    if (fresh) {
        rata_audio_tap_copy(audio, node, false, g_in, end - UL_N, UL_N);
        for (int i = 0; i < UL_N; ++i) {
            g_re[i] = g_in[2 * i] * g_win[i];
            g_im[i] = g_in[2 * i + 1] * g_win[i];
        }
        fft(g_re, g_im);
        /* Left as the real part, right as the imaginary one: their powers add up from both halves.
           A full-scale sine in both channels reads 0 dB (Hann: amplitude N / 4, twice the power). */
        const float k2 = 8.0f / ((float)UL_N * (float)UL_N);
        for (int k = 0; k <= UL_N / 2; ++k) {
            int m = (UL_N - k) & (UL_N - 1);
            g_pow[k] = 0.5f * k2 * (g_re[k] * g_re[k] + g_im[k] * g_im[k] + g_re[m] * g_re[m] + g_im[m] * g_im[m]);
        }
    }
    for (int i = 0; i < n; ++i) {
        float p = 0.0f;
        if (fresh) {
            float per = (float)UL_N / (float)sr;
            float a = (i > 0 ? 0.5f * (hz[i - 1] + hz[i]) : hz[i]) * per, b = (i + 1 < n ? 0.5f * (hz[i] + hz[i + 1]) : hz[i]) * per;
            int k0 = (int)ceilf(a), k1 = (int)floorf(b);
            if (k1 > UL_N / 2) k1 = UL_N / 2;
            for (int k = k0; k <= k1; ++k) if (g_pow[k] > p) p = g_pow[k];
            float x = hz[i] * per;
            int   k = (int)x;
            if (k < UL_N / 2) {   /* columns narrower than a bin */
                float v = g_pow[k] + (x - (float)k) * (g_pow[k + 1] - g_pow[k]);
                if (v > p) p = v;
            }
        }
        float v = (p > 1e-12f) ? 10.0f * log10f(p) : UL_FLOOR;
        g_hold[i] = fmaxf(v, fmaxf(g_hold[i] - fall, UL_FLOOR));
        db[i] = g_hold[i];
    }
    return true;
}