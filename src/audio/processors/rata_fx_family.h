#ifndef RATA_FX_FAMILY_H
#define RATA_FX_FAMILY_H

/* Internal interface of the table-driven processor families (see rata_proc_fx.c).
   update() runs whenever the node's settings changed, inside the audio thread, so it only
   recomputes coefficients; anything heavy is spread over several blocks by the family. */

#include "rata_fxdsp.h"
#include "../../common/rata_fx.h"
#include "../rata_notesrc.h"

struct RataProcCtx;

void* rata_drive_create(int proc_type, uint32_t sr);
void  rata_drive_destroy(void* p);
void  rata_drive_update(void* p, const RataFxSettings* fx, int proc_type, uint32_t sr);
void  rata_drive_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_drive_reset(void* p);
void  rata_drive_settle(void* p);   /* Builds pending shaper tables at once (creation only) */

void* rata_delay_create(uint32_t sr);
void  rata_delay_destroy(void* p);
void  rata_delay_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_delay_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_delay_reset(void* p);

void* rata_reverb_create(uint32_t sr);
void  rata_reverb_destroy(void* p);
void  rata_reverb_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_reverb_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_reverb_reset(void* p);

void* rata_mic_create(uint32_t sr);
void  rata_mic_destroy(void* p);
void  rata_mic_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_mic_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_mic_reset(void* p);

void* rata_transient_create(uint32_t sr);
void  rata_transient_destroy(void* p);
void  rata_transient_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_transient_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_transient_reset(void* p);

void* rata_comp_create(uint32_t sr);
void  rata_comp_destroy(void* p);
void  rata_comp_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_comp_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_comp_reset(void* p);
void  rata_comp_meters(const void* p, float* in_db, float* gr_db);

void* rata_lim_create(uint32_t sr);
void  rata_lim_destroy(void* p);
void  rata_lim_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_lim_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_lim_reset(void* p);
void  rata_lim_meters(const void* p, float* in_db, float* gr_db);

void* rata_gate_create(uint32_t sr);
void  rata_gate_destroy(void* p);
void  rata_gate_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_gate_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_gate_reset(void* p);
void  rata_gate_meters(const void* p, float* in_db, float* gr_db);

void* rata_mod_create(uint32_t sr);
void  rata_mod_destroy(void* p);
void  rata_mod_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_mod_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_mod_reset(void* p);

void* rata_filter_create(uint32_t sr);
void  rata_filter_destroy(void* p);
void  rata_filter_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_filter_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_filter_reset(void* p);

/* Sidechain of the next process() call (interleaved stereo, NULL = the signal itself) */
void  rata_comp_sidechain(void* p, const float* sc);
void  rata_gate_sidechain(void* p, const float* sc);

uint32_t rata_lim_latency(const RataFxSettings* fx, uint32_t sr);
uint32_t rata_drive_latency(const void* p);
uint32_t rata_mic_latency(const void* p);

void* rata_equ_create(uint32_t sr);
void  rata_equ_destroy(void* p);
void  rata_equ_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_equ_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_equ_reset(void* p);
/* Gain of every band now, dynamics included (dB) */
void  rata_equ_band_gains(const void* p, float* db);
/* Response of the bands (dB at each hz[k]); dyn_gain: gains now, or NULL for the settings */
void  rata_equ_response(const RataFxSettings* fx, double sr, const float* dyn_gain, const float* hz, float* db, int n);

void* rata_gain_create(uint32_t sr);
void  rata_gain_destroy(void* p);
void  rata_gain_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_gain_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_gain_reset(void* p);
bool  rata_gain_levels(const RataFxSettings* fx, float lv[2]);   /* false: it does more than setting the level of each side */

void* rata_norm_create(uint32_t sr);
void  rata_norm_destroy(void* p);
void  rata_norm_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_norm_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_norm_reset(void* p);
void  rata_norm_meters(const void* p, float* in_db, float* gr_db);

void* rata_ptx_create(uint32_t sr);
void  rata_ptx_destroy(void* p);
void  rata_ptx_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_ptx_reset(void* p);
uint32_t rata_ptx_latency(const RataFxSettings* fx, uint32_t sr);

void* rata_atn_create(uint32_t sr);
void  rata_atn_destroy(void* p);
void  rata_atn_process(void* p, const RataNode* nd, float* lr, uint32_t step, const struct RataProcCtx* ctx);
void  rata_atn_reset(void* p);
uint32_t rata_atn_latency(const RataFxSettings* fx, uint32_t sr);
void  rata_atn_status(const void* p, RataNoteStatus* o);

void* rata_voc_create(uint32_t sr);
void  rata_voc_destroy(void* p);
void  rata_voc_process(void* p, const RataNode* nd, float* lr, uint32_t step, const struct RataProcCtx* ctx);
void  rata_voc_reset(void* p);
uint32_t rata_voc_latency(const RataFxSettings* fx, uint32_t sr);
void  rata_voc_status(const void* p, RataNoteStatus* o);

void* rata_hum_create(uint32_t sr);
void  rata_hum_destroy(void* p);
void  rata_hum_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_hum_reset(void* p);
void  rata_hum_status(const void* p, float* hz, float* db, bool* hold);

void* rata_dns_create(uint32_t sr);
void  rata_dns_destroy(void* p);
void  rata_dns_update(void* p, const RataFxSettings* fx, uint32_t sr);
void  rata_dns_process(void* p, const RataFxSettings* fx, float* lr, uint32_t step);
void  rata_dns_reset(void* p);
void  rata_dns_meters(const void* p, float* in_db, float* gr_db);

/* Up to 8 at once (rata_lanes.h): the same as process() with each */
void  rata_comp_many(void* const* p, float* const* lr, int count, uint32_t step);
void  rata_gate_many(void* const* p, float* const* lr, int count, uint32_t step);
void  rata_equ_many(void* const* p, const RataFxSettings* const* fx, float* const* lr, int count, uint32_t step);

#endif
