/* Vibrato: sine LFO on a pitch shifter, optionally started by an audio threshold. */

#include "rata_proc.h"

#include <math.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void rata_proc_vibrato_bypass(RataProcState* d)
{
    if (d->vib_pitch_l) rata_pitch_reset(d->vib_pitch_l);
    if (d->vib_pitch_r) rata_pitch_reset(d->vib_pitch_r);
    d->vib_phase          = 0.0;
    d->vib_active         = false;
    d->vib_silence_frames = 0;
}

static void update_trigger(RataProcState* d, const RataNode* nd, const float* lr, uint32_t step, double sr)
{
    if (!nd->vib_trig_on) {
        d->vib_active         = true;
        d->vib_silence_frames = 0;
        return;
    }
    float peak = 0.0f;
    for (uint32_t f = 0; f < step * 2u; ++f) {
        float a = fabsf(lr[f]);
        if (a > peak) peak = a;
    }
    float trig_lin = powf(10.0f, rata_proc_clampf(nd->vib_trig_db, -60.0f, 0.0f) / 20.0f);
    uint64_t wait_frames = (uint64_t)llround((double)rata_proc_clampf(nd->vib_wait_s, 0.05f, 5.0f) * sr);

    if (peak >= trig_lin) {
        if (!d->vib_active) {
            d->vib_phase  = 0.0;
            d->vib_active = true;
        }
        d->vib_silence_frames = 0;
    } else if (d->vib_active) {
        d->vib_silence_frames += step;
        if (d->vib_silence_frames >= wait_frames) {
            d->vib_active         = false;
            d->vib_phase          = 0.0;
            d->vib_silence_frames = 0;
        }
    }
}

void rata_proc_vibrato_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, uint32_t sr)
{
    if (!d->vib_pitch_l || step == 0u) return;

    float lo = rata_proc_clampf(nd->vib_min_st, -24.0f, 24.0f);
    float hi = rata_proc_clampf(nd->vib_max_st, -24.0f, 24.0f);
    if (lo > hi) { float tmp = lo; lo = hi; hi = tmp; }
    float center = 0.5f * (lo + hi);
    float amp    = 0.5f * (hi - lo);

    double lfo_hz = (nd->vib_rate_unit == RATA_VIB_BPM)
        ? ((double)rata_proc_clampf(nd->vib_rate_bpm, 20.0f, 300.0f) / 60.0)
        : (1000.0 / (double)rata_proc_clampf(nd->vib_rate_ms, 20.0f, 5000.0f));
    double two_pi = 2.0 * M_PI;
    double sr_d   = (double)(sr ? sr : 48000u);

    update_trigger(d, nd, lr, step, sr_d);

    uint32_t done = 0u;
    float in_l[32], in_r[32], out_l[32], out_r[32];
    while (done < step) {
        uint32_t sub = step - done;
        if (sub > 32u) sub = 32u;

        float st = 0.0f;
        if (d->vib_active) {
            double ph_step = two_pi * lfo_hz * ((double)sub / sr_d);
            st = center + amp * (float)sin(d->vib_phase + 0.5 * ph_step);
            d->vib_phase += ph_step;
            while (d->vib_phase >= two_pi) d->vib_phase -= two_pi;
        }

        for (uint32_t f = 0; f < sub; ++f) {
            in_l[f] = lr[(done + f) * 2u];
            in_r[f] = lr[(done + f) * 2u + 1u];
        }
        rata_pitch_set_params(d->vib_pitch_l, st, false);
        rata_pitch_process(d->vib_pitch_l, in_l, out_l, sub);
        if (d->vib_pitch_r) {
            rata_pitch_set_params(d->vib_pitch_r, st, false);
            rata_pitch_process(d->vib_pitch_r, in_r, out_r, sub);
        }
        for (uint32_t f = 0; f < sub; ++f) {
            lr[(done + f) * 2u]      = out_l[f];
            lr[(done + f) * 2u + 1u] = d->vib_pitch_r ? out_r[f] : out_l[f];
        }
        done += sub;
    }
}
