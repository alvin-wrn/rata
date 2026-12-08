/* Vocoder (table-driven): the node around rata_vocoder.c. The voice of Mix waits as long as the mouth
   of the instrument takes, so both say the same at once. */

#include "rata_fx_family.h"
#include "rata_dry.h"
#include "audio/rata_vocoder.h"

#include <math.h>
#include <stdlib.h>

typedef struct Voc {
    uint32_t     sr;
    RataVocoder* core;
    RataNoteSrc  src;
    RataDry      dry;
} Voc;

uint32_t rata_voc_latency(const RataFxSettings* fx, uint32_t sr) { return fx ? rata_vocoder_latency(fx->val[RATA_VOC_P_DELAY], sr) : 0u; }

void* rata_voc_create(uint32_t sr)
{
    Voc* d = (Voc*)calloc(1, sizeof(Voc));
    if (!d) return NULL;
    d->sr   = sr;
    d->core = rata_vocoder_create(sr);
    if (!d->core || !rata_dry_alloc(&d->dry, rata_vocoder_latency(RATA_VOCODER_MAX_MS, sr))) { rata_voc_destroy(d); return NULL; }
    return d;
}

void rata_voc_destroy(void* p)
{
    Voc* d = (Voc*)p;
    if (!d) return;
    rata_vocoder_destroy(d->core);
    rata_dry_free(&d->dry);
    free(d);
}

void rata_voc_reset(void* p)
{
    Voc* d = (Voc*)p;
    if (!d) return;
    rata_vocoder_reset(d->core);
    rata_notesrc_reset(&d->src);
    rata_dry_clear(&d->dry);
}

void rata_voc_process(void* p, const RataNode* nd, float* lr, uint32_t n, const RataProcCtx* ctx)
{
    Voc* d = (Voc*)p;
    if (!d || !nd || n > RATA_PROC_MAX_STEP) return;
    const float* v = nd->fx.val;
    RataVocoderParams q;
    q.played     = rata_notesrc_step(&d->src, nd, ctx ? ctx->seq : NULL, ctx ? ctx->ext_notes : NULL, lr, n, d->sr, q.notes);
    q.harmony    = (int)(v[RATA_VOC_P_HARMONY] + 0.5f);
    q.carrier    = (int)(v[RATA_VOC_P_CARRIER] + 0.5f);
    q.octave     = (int)floorf(v[RATA_VOC_P_OCTAVE] + 0.5f);
    q.spread     = rata_proc_clampf(v[RATA_VOC_P_SPREAD] * 0.01f, 0.0f, 1.0f);
    q.follow     = rata_proc_clampf(v[RATA_VOC_P_FOLLOW] * 0.01f, 0.0f, 1.0f);
    q.glide_ms   = v[RATA_VOC_P_GLIDE];
    q.bands      = (int)(v[RATA_VOC_P_BANDS] + 0.5f);
    q.formant    = v[RATA_VOC_P_FORMANT];
    q.attack_ms  = v[RATA_VOC_P_ATTACK];
    q.release_ms = v[RATA_VOC_P_RELEASE];
    q.consonants = rata_proc_clampf(v[RATA_VOC_P_CONSONANTS] * 0.01f, 0.0f, 1.0f);
    q.clean      = rata_proc_clampf(v[RATA_VOC_P_CLEAN] * 0.01f, 0.0f, 1.0f);
    q.even       = rata_proc_clampf(v[RATA_VOC_P_EVEN] * 0.01f, 0.0f, 1.0f);
    q.ref        = v[RATA_VOC_P_REF];
    q.lo_hz      = v[RATA_VOC_P_LO];
    q.hi_hz      = v[RATA_VOC_P_HI];
    q.delay_ms   = v[RATA_VOC_P_DELAY];
    q.gain       = powf(10.0f, v[RATA_VOC_P_LEVEL] / 20.0f);
    rata_dry_take(&d->dry, lr, n);
    rata_vocoder_process(d->core, &q, lr, ctx ? ctx->sc : NULL, n);
    rata_dry_blend(&d->dry, lr, n, rata_vocoder_latency(q.delay_ms, d->sr), rata_proc_clampf(v[RATA_VOC_P_MIX] * 0.01f, 0.0f, 1.0f), rata_coef_ms(15.0f, (float)d->sr));
}

void rata_voc_status(const void* p, RataNoteStatus* o)
{
    const Voc* d = (const Voc*)p;
    RataVocoderStatus s;
    rata_vocoder_status(d->core, &s);
    o->playing = d->src.playing;
    o->note    = s.note;
    o->count   = s.count;
    o->in      = s.in;
    o->out     = (float)s.note;
    o->shift   = 0.0f;
    o->chord   = false;
}
