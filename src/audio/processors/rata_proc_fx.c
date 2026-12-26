/* Dispatcher of the table-driven processors (Overdrive, Distortion, Fuzz, Delay, Reverb, Mic,
   Transient Shaper, dynamics, Modulation, Filter, EQ, Gain, Normalize, Noise Reduction, Hum Removal, Pitch, Auto-Tune, Vocoder). One heap instance per node, created outside the audio thread for the
   engine's sample rate; in the audio thread a change of the node's settings is detected with
   one memcmp per graph and only then are coefficients recomputed. */

#include "rata_fx_family.h"
#include "rata_proc.h"

#include <stdlib.h>
#include <string.h>

struct RataFxDsp {
    int            type;
    uint32_t       sr;
    void*          impl;
    RataFxSettings last;
    bool           have_last;
    uint32_t       rev;
    bool           cleared;
};

static void impl_update(RataFxDsp* f, const RataFxSettings* fx)
{
    switch (f->type) {
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:      rata_drive_update(f->impl, fx, f->type, f->sr); break;
    case RATA_APROC_DELAY:     rata_delay_update(f->impl, fx, f->sr);          break;
    case RATA_APROC_REVERB:    rata_reverb_update(f->impl, fx, f->sr);         break;
    case RATA_APROC_MIC:       rata_mic_update(f->impl, fx, f->sr);            break;
    case RATA_APROC_TRANSIENT: rata_transient_update(f->impl, fx, f->sr);      break;
    case RATA_APROC_COMPRESSOR: rata_comp_update(f->impl, fx, f->sr);         break;
    case RATA_APROC_LIMITER:   rata_lim_update(f->impl, fx, f->sr);            break;
    case RATA_APROC_GATE:       rata_gate_update(f->impl, fx, f->sr);          break;
    case RATA_APROC_MODULATION: rata_mod_update(f->impl, fx, f->sr);           break;
    case RATA_APROC_FILTER:     rata_filter_update(f->impl, fx, f->sr);        break;
    case RATA_APROC_EQ:         rata_equ_update(f->impl, fx, f->sr);           break;
    case RATA_APROC_GAIN:       rata_gain_update(f->impl, fx, f->sr);          break;
    case RATA_APROC_DENOISE:    rata_dns_update(f->impl, fx, f->sr);           break;
    default: break;
    }
}

static void impl_reset(RataFxDsp* f)
{
    switch (f->type) {
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:      rata_drive_reset(f->impl);     break;
    case RATA_APROC_DELAY:     rata_delay_reset(f->impl);     break;
    case RATA_APROC_REVERB:    rata_reverb_reset(f->impl);    break;
    case RATA_APROC_MIC:       rata_mic_reset(f->impl);       break;
    case RATA_APROC_TRANSIENT: rata_transient_reset(f->impl); break;
    case RATA_APROC_COMPRESSOR: rata_comp_reset(f->impl);    break;
    case RATA_APROC_LIMITER:   rata_lim_reset(f->impl);      break;
    case RATA_APROC_GATE:       rata_gate_reset(f->impl);    break;
    case RATA_APROC_MODULATION: rata_mod_reset(f->impl);     break;
    case RATA_APROC_FILTER:     rata_filter_reset(f->impl);  break;
    case RATA_APROC_EQ:         rata_equ_reset(f->impl);     break;
    case RATA_APROC_GAIN:       rata_gain_reset(f->impl);    break;
    case RATA_APROC_NORMALIZE:  rata_norm_reset(f->impl);    break;
    case RATA_APROC_DENOISE:    rata_dns_reset(f->impl);     break;
    case RATA_APROC_PITCH:      rata_ptx_reset(f->impl);     break;
    case RATA_APROC_HUM:        rata_hum_reset(f->impl);     break;
    case RATA_APROC_AUTOTUNE:   rata_atn_reset(f->impl);     break;
    case RATA_APROC_VOCODER:    rata_voc_reset(f->impl);     break;
    default: break;
    }
}

RataFxDsp* rata_fx_dsp_create(int proc_type, uint32_t sr, const RataFxSettings* init)
{
    if (!rata_fx_is_fx(proc_type) || sr == 0u) return NULL;
    RataFxDsp* f = (RataFxDsp*)calloc(1, sizeof(RataFxDsp));
    if (!f) return NULL;
    f->type = proc_type;
    f->sr   = sr;
    const RataFxDef* fd = rata_fx_def(proc_type);
    for (int c = 0; c < fd->n_curves; ++c) if (fd->curves[c].kind == RATA_FXC_EQ) { rata_eq_bank_prepare(sr); break; }
    switch (proc_type) {
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:      f->impl = rata_drive_create(proc_type, sr); break;
    case RATA_APROC_DELAY:     f->impl = rata_delay_create(sr);            break;
    case RATA_APROC_REVERB:    f->impl = rata_reverb_create(sr);           break;
    case RATA_APROC_MIC:       f->impl = rata_mic_create(sr);              break;
    case RATA_APROC_TRANSIENT: f->impl = rata_transient_create(sr);        break;
    case RATA_APROC_COMPRESSOR: f->impl = rata_comp_create(sr);           break;
    case RATA_APROC_LIMITER:   f->impl = rata_lim_create(sr);              break;
    case RATA_APROC_GATE:       f->impl = rata_gate_create(sr);            break;
    case RATA_APROC_MODULATION: f->impl = rata_mod_create(sr);             break;
    case RATA_APROC_FILTER:     f->impl = rata_filter_create(sr);          break;
    case RATA_APROC_EQ:         f->impl = rata_equ_create(sr);             break;
    case RATA_APROC_GAIN:       f->impl = rata_gain_create(sr);            break;
    case RATA_APROC_NORMALIZE:  f->impl = rata_norm_create(sr);            break;
    case RATA_APROC_DENOISE:    f->impl = rata_dns_create(sr);             break;
    case RATA_APROC_PITCH:      f->impl = rata_ptx_create(sr);             break;
    case RATA_APROC_HUM:        f->impl = rata_hum_create(sr);             break;
    case RATA_APROC_AUTOTUNE:   f->impl = rata_atn_create(sr);             break;
    case RATA_APROC_VOCODER:    f->impl = rata_voc_create(sr);             break;
    default: break;
    }
    if (!f->impl) { free(f); return NULL; }

    RataFxSettings def;
    if (!init) { rata_fx_init_defaults(&def, proc_type); init = &def; }
    impl_update(f, init);
    f->last = *init;
    f->have_last = true;
    /* The shaper tables are built here, not over the first blocks */
    if (proc_type == RATA_APROC_OVERDRIVE || proc_type == RATA_APROC_DISTORTION || proc_type == RATA_APROC_FUZZ)
        rata_drive_settle(f->impl);
    f->cleared = true;
    return f;
}

void rata_fx_dsp_destroy(RataFxDsp* f)
{
    if (!f) return;
    switch (f->type) {
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:      rata_drive_destroy(f->impl);     break;
    case RATA_APROC_DELAY:     rata_delay_destroy(f->impl);     break;
    case RATA_APROC_REVERB:    rata_reverb_destroy(f->impl);    break;
    case RATA_APROC_MIC:       rata_mic_destroy(f->impl);       break;
    case RATA_APROC_TRANSIENT: rata_transient_destroy(f->impl); break;
    case RATA_APROC_COMPRESSOR: rata_comp_destroy(f->impl);    break;
    case RATA_APROC_LIMITER:   rata_lim_destroy(f->impl);      break;
    case RATA_APROC_GATE:       rata_gate_destroy(f->impl);    break;
    case RATA_APROC_MODULATION: rata_mod_destroy(f->impl);     break;
    case RATA_APROC_FILTER:     rata_filter_destroy(f->impl);  break;
    case RATA_APROC_EQ:         rata_equ_destroy(f->impl);     break;
    case RATA_APROC_GAIN:       rata_gain_destroy(f->impl);    break;
    case RATA_APROC_NORMALIZE:  rata_norm_destroy(f->impl);    break;
    case RATA_APROC_DENOISE:    rata_dns_destroy(f->impl);     break;
    case RATA_APROC_PITCH:      rata_ptx_destroy(f->impl);     break;
    case RATA_APROC_HUM:        rata_hum_destroy(f->impl);     break;
    case RATA_APROC_AUTOTUNE:   rata_atn_destroy(f->impl);     break;
    case RATA_APROC_VOCODER:    rata_voc_destroy(f->impl);     break;
    default: break;
    }
    free(f);
}

int      rata_fx_dsp_type(const RataFxDsp* f) { return f ? f->type : -1; }
uint32_t rata_fx_dsp_sr(const RataFxDsp* f)   { return f ? f->sr : 0u; }

/* Settings that changed since the last block reach the processor */
static void take_settings(RataFxDsp* f, const RataFxSettings* fx, const RataProcCtx* ctx)
{
    if (!ctx || ctx->rev == 0u || ctx->rev != f->rev) {
        if (!f->have_last || memcmp(fx, &f->last, sizeof(RataFxSettings)) != 0) {
            impl_update(f, fx);
            f->last = *fx;
            f->have_last = true;
        }
        f->rev = ctx ? ctx->rev : 0u;
    }
}

bool rata_fx_dsp_lanes(int proc_type) { return proc_type == RATA_APROC_COMPRESSOR || proc_type == RATA_APROC_GATE || proc_type == RATA_APROC_EQ; }

void rata_fx_dsp_many(RataFxDsp* const* f, const RataNode* const* nd, float* const* lr, const RataProcCtx* ctx, int count, uint32_t step)
{
    void* impl[RATA_FX_LANES];
    const RataFxSettings* fx[RATA_FX_LANES];
    if (count < 1 || count > RATA_FX_LANES || step == 0u) return;
    if (count == 1) { rata_fx_dsp_process(f[0], nd[0], lr[0], step, &ctx[0]); return; }
    const int type = f[0]->type;
    for (int l = 0; l < count; ++l) {
        impl[l] = f[l]->impl;
        fx[l]   = &nd[l]->fx;
        take_settings(f[l], fx[l], &ctx[l]);
        if (type == RATA_APROC_COMPRESSOR) rata_comp_sidechain(impl[l], ctx[l].sc);
        if (type == RATA_APROC_GATE)       rata_gate_sidechain(impl[l], ctx[l].sc);
        f[l]->cleared = false;
    }
    if (type == RATA_APROC_COMPRESSOR) rata_comp_many(impl, lr, count, step);
    if (type == RATA_APROC_GATE)       rata_gate_many(impl, lr, count, step);
    if (type == RATA_APROC_EQ)         rata_equ_many(impl, fx, lr, count, step);
}

void rata_fx_dsp_process(RataFxDsp* f, const RataNode* nd, float* lr, uint32_t step, const RataProcCtx* ctx)
{
    if (!f || !nd || !lr || step == 0u) return;
    const RataFxSettings* fx = &nd->fx;
    const float* sidechain = ctx ? ctx->sc : NULL;
    take_settings(f, fx, ctx);
    switch (f->type) {
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:      rata_drive_process(f->impl, fx, lr, step);     break;
    case RATA_APROC_DELAY:     rata_delay_process(f->impl, fx, lr, step);     break;
    case RATA_APROC_REVERB:    rata_reverb_process(f->impl, fx, lr, step);    break;
    case RATA_APROC_MIC:       rata_mic_process(f->impl, fx, lr, step);       break;
    case RATA_APROC_TRANSIENT: rata_transient_process(f->impl, fx, lr, step); break;
    case RATA_APROC_COMPRESSOR: rata_comp_sidechain(f->impl, sidechain); rata_comp_process(f->impl, fx, lr, step); break;
    case RATA_APROC_LIMITER:   rata_lim_process(f->impl, fx, lr, step);       break;
    case RATA_APROC_GATE:       rata_gate_sidechain(f->impl, sidechain); rata_gate_process(f->impl, fx, lr, step); break;
    case RATA_APROC_MODULATION: rata_mod_process(f->impl, fx, lr, step);      break;
    case RATA_APROC_FILTER:     rata_filter_process(f->impl, fx, lr, step);   break;
    case RATA_APROC_EQ:         rata_equ_process(f->impl, fx, lr, step);      break;
    case RATA_APROC_GAIN:       rata_gain_process(f->impl, fx, lr, step);     break;
    case RATA_APROC_NORMALIZE:  rata_norm_process(f->impl, fx, lr, step);     break;
    case RATA_APROC_DENOISE:    rata_dns_process(f->impl, fx, lr, step);      break;
    case RATA_APROC_PITCH:      rata_ptx_process(f->impl, fx, lr, step);      break;
    case RATA_APROC_HUM:        rata_hum_process(f->impl, fx, lr, step);      break;
    case RATA_APROC_AUTOTUNE:   rata_atn_process(f->impl, nd, lr, step, ctx); break;
    case RATA_APROC_VOCODER:    rata_voc_process(f->impl, nd, lr, step, ctx); break;
    default: break;
    }
    f->cleared = false;
}

bool rata_fx_dsp_meters(const RataFxDsp* f, float* in_db, float* gr_db)
{
    if (!f) return false;
    if (f->type == RATA_APROC_COMPRESSOR) { rata_comp_meters(f->impl, in_db, gr_db); return true; }
    if (f->type == RATA_APROC_LIMITER)    { rata_lim_meters(f->impl, in_db, gr_db);  return true; }
    if (f->type == RATA_APROC_GATE)       { rata_gate_meters(f->impl, in_db, gr_db); return true; }
    if (f->type == RATA_APROC_NORMALIZE)  { rata_norm_meters(f->impl, in_db, gr_db); return true; }
    if (f->type == RATA_APROC_DENOISE)    { rata_dns_meters(f->impl, in_db, gr_db);  return true; }
    return false;
}

bool rata_fx_dsp_notes(const RataFxDsp* f, RataNoteStatus* o)
{
    if (f && f->type == RATA_APROC_AUTOTUNE) { rata_atn_status(f->impl, o); return true; }
    if (f && f->type == RATA_APROC_VOCODER)  { rata_voc_status(f->impl, o); return true; }
    if (f && f->type == RATA_APROC_HUM) {        /* the mains in in, the hum heard in out, holding in playing */
        *o = (RataNoteStatus){ 0 };
        o->note = -1;
        rata_hum_status(f->impl, &o->in, &o->out, &o->playing);
        return true;
    }
    return false;
}

uint32_t rata_fx_dsp_latency(const RataFxDsp* f, const RataFxSettings* fx, uint32_t sr)
{
    if (!f || !fx) return 0u;
    float ms = 0.0f;
    switch (f->type) {
    case RATA_APROC_COMPRESSOR: ms = fx->val[RATA_CMP_LOOKAHEAD]; break;
    case RATA_APROC_LIMITER:    return rata_lim_latency(fx, sr);
    case RATA_APROC_GATE:       ms = fx->val[RATA_GTE_LOOKAHEAD]; break;
    case RATA_APROC_TRANSIENT:  ms = fx->val[RATA_TRS_LOOKAHEAD]; break;
    case RATA_APROC_DENOISE:    ms = fx->val[RATA_DNS_LOOKAHEAD]; break;
    case RATA_APROC_PITCH:      return rata_ptx_latency(fx, sr);
    case RATA_APROC_AUTOTUNE:   return rata_atn_latency(fx, sr);
    case RATA_APROC_VOCODER:    return rata_voc_latency(fx, sr);
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:       return rata_drive_latency(f->impl);
    case RATA_APROC_MIC:        return rata_mic_latency(f->impl);
    default:                    return 0u;
    }
    return ms > 0.0f ? (uint32_t)(ms * 0.001f * (float)sr + 0.5f) : 0u;
}

bool rata_fx_dsp_eq_gains(const RataFxDsp* f, float* db)
{
    if (!f || f->type != RATA_APROC_EQ) return false;
    rata_equ_band_gains(f->impl, db);
    return true;
}

void rata_fx_dsp_bypass(RataFxDsp* f)
{
    if (!f || f->cleared) return;
    impl_reset(f);
    f->cleared = true;
}

/* ---- Fixed filters beside an EQ curve (drawn by the inspector under the curve) ------------ */

static int resp_lc(RataBq* q, double f, double fs) {
    if (f > 10.5 && f < fs * 0.45) { rata_bq_hp(q, f, 0.7071, fs); return 1; }
    return 0;
}
static int resp_hc(RataBq* q, double f, double fs) {
    if (f < 19990.0 && f < fs * 0.45) { rata_bq_lp(q, f, 0.7071, fs); return 1; }
    return 0;
}
static double resp_cl(double f, double fs) { return f > fs * 0.45 ? fs * 0.45 : f; }

bool rata_fx_filter_response(const RataFxSettings* fx, int proc_type, int curve, double sr,
                             const float* hz, float* db, int n)
{
    if (!fx || !hz || !db || n <= 0) return false;
    const float* v = fx->val;
    RataBq q[8];
    int nq = 0;
    switch (proc_type) {
    case RATA_APROC_EQ:
        if (curve != RATA_EQ_C_DRAWN) return false;
        rata_equ_response(fx, sr, NULL, hz, db, n);
        return true;
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:
        if (curve == RATA_DRV_C_PRE) {
            nq += resp_lc(&q[nq], v[RATA_DRV_PRE_LOWCUT], sr);
            nq += resp_hc(&q[nq], v[RATA_DRV_PRE_HICUT], sr);
            rata_bq_peak(&q[nq++], resp_cl(v[RATA_DRV_PRE_MID_FREQ], sr), v[RATA_DRV_PRE_MID_Q], v[RATA_DRV_PRE_MID_GAIN], sr);
            rata_bq_highshelf(&q[nq++], resp_cl(v[RATA_DRV_EMPH_FREQ], sr), 0.7071, v[RATA_DRV_EMPH], sr);
        } else if (curve == RATA_DRV_C_POST) {
            rata_bq_highshelf(&q[nq++], resp_cl(v[RATA_DRV_EMPH_FREQ], sr), 0.7071, -(double)v[RATA_DRV_EMPH], sr);
            rata_bq_lowshelf(&q[nq++], resp_cl(v[RATA_DRV_BASS_FREQ], sr), 0.7071, v[RATA_DRV_BASS], sr);
            rata_bq_peak(&q[nq++], resp_cl(v[RATA_DRV_MID_FREQ], sr), v[RATA_DRV_MID_Q], v[RATA_DRV_MID], sr);
            rata_bq_highshelf(&q[nq++], resp_cl(v[RATA_DRV_TREBLE_FREQ], sr), 0.7071, v[RATA_DRV_TREBLE], sr);
            rata_bq_highshelf(&q[nq++], resp_cl(v[RATA_DRV_PRESENCE_FREQ], sr), 0.9, v[RATA_DRV_PRESENCE], sr);
            nq += resp_lc(&q[nq], v[RATA_DRV_POST_LOWCUT], sr);
            nq += resp_hc(&q[nq], v[RATA_DRV_POST_HICUT], sr);
        } else return false;
        break;
    case RATA_APROC_DELAY:
        if (curve != RATA_DLY_C_FB) return false;
        nq += resp_lc(&q[nq], v[RATA_DLY_LOWCUT], sr);
        nq += resp_hc(&q[nq], v[RATA_DLY_HICUT], sr);
        break;
    case RATA_APROC_REVERB:
        if (curve != RATA_RVB_C_WET) return false;
        nq += resp_lc(&q[nq], v[RATA_RVB_LOWCUT], sr);
        nq += resp_hc(&q[nq], v[RATA_RVB_HICUT], sr);
        break;
    default:
        return false;
    }
    for (int k = 0; k < n; ++k) {
        double s = 0.0;
        for (int i = 0; i < nq; ++i) s += rata_bq_mag_db(&q[i], (double)hz[k], sr);
        db[k] = (float)s;
    }
    return true;
}