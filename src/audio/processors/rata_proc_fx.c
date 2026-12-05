/* Dispatcher of the table-driven processors (Overdrive, Distortion, Fuzz, Delay, Reverb, Mic,
   Transient Shaper). One heap instance per node, created outside the audio thread for the
   engine's sample rate; in the audio thread a change of the node's settings is detected with
   one memcmp per block and only then are coefficients recomputed. */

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
    default: break;
    }
    free(f);
}

int      rata_fx_dsp_type(const RataFxDsp* f) { return f ? f->type : -1; }
uint32_t rata_fx_dsp_sr(const RataFxDsp* f)   { return f ? f->sr : 0u; }

void rata_fx_dsp_process(RataFxDsp* f, const RataNode* nd, float* lr, uint32_t step)
{
    if (!f || !nd || !lr || step == 0u) return;
    const RataFxSettings* fx = &nd->fx;
    if (!f->have_last || memcmp(fx, &f->last, sizeof(RataFxSettings)) != 0) {
        impl_update(f, fx);
        f->last = *fx;
        f->have_last = true;
    }
    switch (f->type) {
    case RATA_APROC_OVERDRIVE:
    case RATA_APROC_DISTORTION:
    case RATA_APROC_FUZZ:      rata_drive_process(f->impl, fx, lr, step);     break;
    case RATA_APROC_DELAY:     rata_delay_process(f->impl, fx, lr, step);     break;
    case RATA_APROC_REVERB:    rata_reverb_process(f->impl, fx, lr, step);    break;
    case RATA_APROC_MIC:       rata_mic_process(f->impl, fx, lr, step);       break;
    case RATA_APROC_TRANSIENT: rata_transient_process(f->impl, fx, lr, step); break;
    case RATA_APROC_COMPRESSOR: rata_comp_process(f->impl, fx, lr, step);    break;
    case RATA_APROC_LIMITER:   rata_lim_process(f->impl, fx, lr, step);       break;
    default: break;
    }
    f->cleared = false;
}

bool rata_fx_dsp_meters(const RataFxDsp* f, float* in_db, float* gr_db)
{
    if (!f) return false;
    if (f->type == RATA_APROC_COMPRESSOR) { rata_comp_meters(f->impl, in_db, gr_db); return true; }
    if (f->type == RATA_APROC_LIMITER)    { rata_lim_meters(f->impl, in_db, gr_db);  return true; }
    return false;
}

void rata_fx_dsp_bypass(RataFxDsp* f)
{
    if (!f || f->cleared) return;
    impl_reset(f);
    f->cleared = true;
}
