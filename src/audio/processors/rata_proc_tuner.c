/* Tuner: YIN pitch detection on the mono sum. Audio passes through unchanged. */

#include "rata_proc.h"

#include <math.h>

void rata_proc_tuner_bypass(RataProcState* d)
{
    if (d->tuner_midi != -1) {
        d->last_midi = -1;
        InterlockedExchange(&d->tuner_midi, -1);
    }
}

static void tuner_analyze(RataProcState* d, uint32_t sr)
{
    const int W = (sr > 60000u) ? 1600 : 1024;
    int min_lag = (int)(sr / 1300u);
    int max_lag = (int)(sr / 35u);
    if (min_lag < 20)   min_lag = 20;
    if (max_lag > 2800) max_lag = 2800;
    int total_len = W + max_lag;

    float buf[4600];
    int start_idx = (d->tuner_rpos - total_len + (int)RATA_PROC_TUNER_RING) & (int)RATA_PROC_TUNER_MASK;
    double mean = 0.0, rms2 = 0.0;
    for (int k = 0; k < total_len; ++k) {
        float s = d->tuner_ring[(start_idx + k) & (int)RATA_PROC_TUNER_MASK];
        buf[k] = s;
        if (k >= max_lag) mean += s;
    }
    mean /= (double)W;
    for (int k = 0; k < total_len; ++k) {
        buf[k] -= (float)mean;
        if (k >= max_lag) rms2 += (double)buf[k] * (double)buf[k];
    }

    if (rms2 / (double)W <= 0.000002) {
        d->silence_cnt++;
        if (d->silence_cnt >= 40) {
            if (d->last_midi != -1) {
                d->last_midi = -1;
                InterlockedExchange(&d->tuner_midi, -1);
                d->tuner_hz = 0.0f;
            }
            d->smooth_hz = 0.0f;
        }
        return;
    }

    d->silence_cnt = 0;
    float cmndf[2804];
    cmndf[0] = 1.0f;
    double running_sum = 0.0;
    int tau_est = -1;
    float min_val = 10.0f;
    int min_tau = -1;

    const float* cur_win = buf + max_lag;
    for (int tau = 1; tau <= max_lag; ++tau) {
        double diff = 0.0;
        const float* lag_win = cur_win - tau;
        for (int k = 0; k < W; ++k) {
            double dv = (double)cur_win[k] - (double)lag_win[k];
            diff += dv * dv;
        }
        running_sum += diff;
        float val = (running_sum > 1e-12) ? (float)(diff * (double)tau / running_sum) : 1.0f;
        cmndf[tau] = val;
        if (tau >= min_lag) {
            if (val < min_val) { min_val = val; min_tau = tau; }
            if (tau_est < 0 && val < 0.16f && tau > min_lag && cmndf[tau] > cmndf[tau - 1]) {
                tau_est = tau - 1;
                break;
            }
        }
    }
    if (tau_est < 0 && min_val < 0.35f) tau_est = min_tau;
    if (tau_est < min_lag || tau_est >= max_lag) return;

    float y0 = cmndf[tau_est - 1], y1 = cmndf[tau_est], y2 = cmndf[tau_est + 1];
    float denom = 2.0f * (y0 - 2.0f * y1 + y2);
    float delta = (fabsf(denom) > 1e-9f) ? ((y0 - y2) / denom) : 0.0f;
    if (delta < -0.5f) delta = -0.5f;
    if (delta >  0.5f) delta =  0.5f;
    float hz = (float)sr / ((float)tau_est + delta);

    d->hist_hz[d->hist_idx] = hz;
    d->hist_idx = (d->hist_idx + 1) % 3;
    float a = d->hist_hz[0], b = d->hist_hz[1], c = d->hist_hz[2];
    float med = (a > b) ? ((b > c) ? b : ((a > c) ? c : a))
                        : ((a > c) ? a : ((b > c) ? c : b));
    if (med <= 20.0f) med = hz;

    if (d->smooth_hz > 20.0f && fabsf(med - d->smooth_hz) / d->smooth_hz < 0.045f) {
        d->smooth_hz += 0.45f * (med - d->smooth_hz);
    } else {
        d->smooth_hz = med;
    }
    float midi_f = 69.0f + 12.0f * (logf(d->smooth_hz / 440.0f) / logf(2.0f));
    int midi = (int)roundf(midi_f);
    d->last_midi   = midi;
    d->tuner_hz    = d->smooth_hz;
    d->tuner_cents = (midi_f - (float)midi) * 100.0f;
    InterlockedExchange(&d->tuner_midi, (LONG)midi);
}

void rata_proc_tuner_process(RataProcState* d, const float* lr, uint32_t step, uint32_t sr)
{
    if (!d->tuner_ring) return;
    int hop_target = (int)(sr / 100u);
    if (hop_target < 240)  hop_target = 240;
    if (hop_target > 1024) hop_target = 1024;
    for (uint32_t i = 0; i < step; ++i) {
        float l = lr[i * 2u], r = lr[i * 2u + 1u];
        d->tuner_ring[d->tuner_rpos] = (fabsf(r) > 0.0001f && fabsf(l) > 0.0001f)
                                     ? (0.5f * (l + r))
                                     : (fabsf(l) >= fabsf(r) ? l : r);
        d->tuner_rpos = (d->tuner_rpos + 1) & (int)RATA_PROC_TUNER_MASK;
        if (++d->tuner_hop >= hop_target) {
            d->tuner_hop = 0;
            tuner_analyze(d, sr);
        }
    }
}
