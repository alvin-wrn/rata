/* Auto-Tune: real-time pitch correction (Chromatic / Scale / MIDI File / MIDI In / Keyboard). */

#include "rata_proc.h"

void rata_proc_autotune_bypass(RataProcState* d)
{
    if (d->autotune) rata_autotune_reset(d->autotune);
    InterlockedExchange(&d->at_status_playing, 0);
    InterlockedExchange(&d->at_status_midi, -1);
}

void rata_proc_autotune_process(RataProcState* d, const RataNode* nd, float* lr, uint32_t step, const RataProcCtx* ctx)
{
    if (!d->autotune) return;
    rata_autotune_set_params(d->autotune, nd->at_mode, nd->at_key, nd->at_scale, nd->at_strictness, nd->at_note_mask);
    rata_autotune_set_midi_cfg(d->autotune, nd->at_midi_trig_db, nd->at_midi_wait_s);

    uint32_t ext[4] = { 0u, 0u, 0u, 0u };
    if (nd->at_mode == RATA_AT_MIDI_IN || nd->at_mode == RATA_AT_KEYBOARD) {
        for (int w = 0; w < 4; ++w) ext[w] = ctx->ext_notes[w];
    }
    rata_autotune_process_stereo_ext(d->autotune, lr, step, ext);

    bool playing = false, has_file = false;
    int target = -1;
    rata_autotune_get_status(d->autotune, &playing, &target, &has_file);
    InterlockedExchange(&d->at_status_playing, playing ? 1 : 0);
    InterlockedExchange(&d->at_status_midi, (LONG)target);
    InterlockedExchange(&d->at_status_has_file, has_file ? 1 : 0);
}
