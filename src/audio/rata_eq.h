#ifndef RATA_EQ_H
#define RATA_EQ_H

#include "../common/rata_types.h"
#include <math.h>
#include <string.h>

static inline void rata_eq_init_default(RataEqCurve* c) {
    if (!c) return;
    memset(c, 0, sizeof(*c));
    c->enabled = false;
    c->mix     = 1.0f;
    c->x_min   = 20.0f;
    c->x_max   = 20000.0f;
    c->y_min   = -24.0f;
    c->y_max   = 24.0f;
    c->num_pts = 2;
    c->pts[0]  = (RataEqPoint){ 0.0f, 0.0f };
    c->pts[1]  = (RataEqPoint){ 1.0f, 0.0f };
}

static inline void rata_light_curve_init_default(RataEqCurve* c) {
    if (!c) return;
    memset(c, 0, sizeof(*c));
    c->enabled = false;
    c->mix     = 1.0f;
    c->x_min   = 0.0f;
    c->x_max   = 255.0f;
    c->y_min   = 0.0f;
    c->y_max   = 255.0f;
    c->num_pts = 2;
    c->pts[0]  = (RataEqPoint){ 0.0f, 0.0f };
    c->pts[1]  = (RataEqPoint){ 1.0f, 255.0f };
}

static inline void rata_node_init_dsp_defaults(RataNode* nd) {
    if (!nd) return;
    nd->audio_mode      = RATA_MODE_SHARED;
    nd->buf_samples     = 64u;
    nd->tuner_on        = false;
    nd->at_on           = false;
    nd->at_mode         = RATA_AT_CHROMATIC;
    nd->at_key          = 0;
    nd->at_scale        = RATA_SCALE_IONIAN;
    nd->at_strictness   = 0.80f;
    nd->at_note_mask    = 0x0FFFu;
    nd->at_mix          = 1.0f;
    nd->at_midi_path[0] = L'\0';
    nd->at_midi_trig_db = -40.0f;
    nd->at_midi_wait_s  = 1.0f;
    nd->at_midi_in_name[0] = '\0';
    nd->at_kbd_oct      = 0;
    nd->vib_on          = false;
    nd->vib_min_st      = -1.0f;
    nd->vib_max_st      = 1.0f;
    nd->vib_rate_unit   = RATA_VIB_MS;
    nd->vib_rate_ms     = 200.0f;
    nd->vib_rate_bpm    = 120.0f;
    nd->vib_trig_on     = true;
    nd->vib_trig_db     = -40.0f;
    nd->vib_wait_s      = 1.0f;
    nd->vib_mix         = 1.0f;
    nd->pitch_on        = false;
    nd->pitch_st        = 0.0f;
    nd->pitch_min_st    = -12.0f;
    nd->pitch_max_st    = 12.0f;
    nd->pitch_mix       = 1.0f;
    rata_eq_init_default(&nd->eq);
    nd->comp_on         = false;
    nd->comp_thresh_db  = -18.0f;
    nd->comp_ratio      = 4.0f;
    nd->comp_attack_ms  = 10.0f;
    nd->comp_release_ms = 120.0f;
    nd->comp_makeup_db  = 0.0f;
    nd->comp_mix        = 1.0f;
    rata_eq_init_default(&nd->tonal_eq);
    nd->lim_on          = false;
    nd->lim_ceiling_db  = -1.0f;
    nd->lim_release_ms  = 60.0f;
    nd->lim_mix         = 1.0f;
    nd->vol_on          = false;
    nd->gain_db         = 0.0f;
    nd->gain_min_db     = -48.0f;
    nd->gain_max_db     = 24.0f;
    nd->norm_on         = false;
    nd->norm_target_db  = -6.0f;
    nd->norm_min_db     = -24.0f;
    nd->norm_max_db     = 0.0f;
    nd->scr_res          = (nd->kind == RATA_NODE_LAYOUT) ? RATA_SCR_RES_1080P : RATA_SCR_RES_NATIVE;
    nd->scr_w            = 1920u;
    nd->scr_h            = 1080u;
    nd->scr_aspect       = (nd->kind == RATA_NODE_LAYOUT) ? RATA_ASP_16_9 : RATA_ASP_SOURCE;
    nd->scr_fit          = RATA_SCR_FIT;
    nd->scr_fps          = 60u;
    nd->scr_fps_lock     = true;
    nd->scr_bitrate_kbps = 0u;
    nd->scr_cursor       = true;
    nd->scr_out_dir[0]   = L'\0';
    nd->scr_crop_x       = 0.0f;
    nd->scr_crop_y       = 0.0f;
    nd->scr_crop_w       = 1.0f;
    nd->scr_crop_h       = 1.0f;
    nd->scr_crop_lock_ar = false;
    nd->scr_crop_aspect  = RATA_ASP_FREE;
    nd->scr_outline_on   = false;
    nd->scr_outline_px   = 3u;
    nd->scr_outline_rgb  = 0x00FFFFFFu;
    nd->scr_hsl_on       = false;
    nd->scr_hue          = 0.0f;
    nd->scr_sat          = 0.0f;
    nd->scr_light        = 0.0f;
    rata_light_curve_init_default(&nd->scr_curve);
}

/* Smooth C1 cubic Hermite spline interpolation (no per-segment tension or neighbor-pull). */
static inline float rata_eq_eval(const RataEqCurve* c, float x_norm) {
    if (!c || c->num_pts < 2) return 0.0f;
    int n = c->num_pts;
    if (n > RATA_EQ_MAX_PTS) n = RATA_EQ_MAX_PTS;
    if (x_norm <= c->pts[0].x_norm) return c->pts[0].y_db;
    if (x_norm >= c->pts[n - 1].x_norm) return c->pts[n - 1].y_db;

    int seg = 0;
    for (int i = 0; i < n - 1; ++i) {
        if (x_norm >= c->pts[i].x_norm && x_norm <= c->pts[i + 1].x_norm) {
            seg = i;
            break;
        }
    }

    float dx_seg = c->pts[seg + 1].x_norm - c->pts[seg].x_norm;
    if (dx_seg < 1e-6f) return c->pts[seg].y_db;
    float u = (x_norm - c->pts[seg].x_norm) / dx_seg;

    float m[RATA_EQ_MAX_PTS];
    for (int i = 0; i < n - 1; ++i) {
        float dxi = c->pts[i + 1].x_norm - c->pts[i].x_norm;
        m[i] = (dxi > 1e-6f) ? ((c->pts[i + 1].y_db - c->pts[i].y_db) / dxi) : 0.0f;
    }

    float d[RATA_EQ_MAX_PTS];
    d[0]     = m[0];
    d[n - 1] = m[n - 2];
    for (int i = 1; i < n - 1; ++i) {
        float dx_prev  = c->pts[i].x_norm - c->pts[i - 1].x_norm;
        float dx_next  = c->pts[i + 1].x_norm - c->pts[i].x_norm;
        float denom    = dx_prev + dx_next;
        float catmull  = (denom > 1e-6f) ? ((c->pts[i + 1].y_db - c->pts[i - 1].y_db) / denom) : 0.0f;
        float weighted = (denom > 1e-6f) ? ((m[i - 1] * dx_next + m[i] * dx_prev) / denom) : 0.0f;
        if (m[i - 1] * m[i] <= 0.0f) {
            d[i] = 0.25f * catmull;
        } else {
            d[i] = 0.5f * (catmull + weighted);
            float min_s = fabsf(m[i - 1]) < fabsf(m[i]) ? fabsf(m[i - 1]) : fabsf(m[i]);
            float max_slope = 3.0f * min_s;
            if (fabsf(d[i]) > max_slope) d[i] = (d[i] >= 0.0f) ? max_slope : -max_slope;
        }
    }

    float u2  = u * u;
    float u3  = u2 * u;
    float h00 =  2.0f * u3 - 3.0f * u2 + 1.0f;
    float h10 =         u3 - 2.0f * u2 + u;
    float h01 = -2.0f * u3 + 3.0f * u2;
    float h11 =         u3 -        u2;

    return h00 * c->pts[seg].y_db
         + h10 * dx_seg * d[seg]
         + h01 * c->pts[seg + 1].y_db
         + h11 * dx_seg * d[seg + 1];
}

#endif
