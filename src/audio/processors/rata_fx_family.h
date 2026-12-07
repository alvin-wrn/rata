#ifndef RATA_FX_FAMILY_H
#define RATA_FX_FAMILY_H

/* Internal interface of the table-driven processor families (see rata_proc_fx.c).
   update() runs whenever the node's settings changed, inside the audio thread, so it only
   recomputes coefficients; anything heavy is spread over several blocks by the family. */

#include "rata_fxdsp.h"
#include "../../common/rata_fx.h"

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

#endif
