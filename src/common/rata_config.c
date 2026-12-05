#include "common/rata_config.h"
#include "audio/rata_eq.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

void rata_config_init_defaults(RataViewConfig* cfg) {
    if (!cfg) return;
    memset(cfg, 0, sizeof(*cfg));
    cfg->theme          = RATA_THEME_DARK;
    cfg->buffer_samples = 64u;
    cfg->audio_mode     = RATA_MODE_SHARED;
    cfg->sample_rate    = 0u;
    cfg->zoom           = 1.00f;
    cfg->pan_x          = 0.0f;
    cfg->pan_y          = 0.0f;
    cfg->show_dots      = true;
    cfg->show_grid      = false;
    cfg->bg_image_path[0] = L'\0';
    cfg->bg_opacity     = 0.10f;
    cfg->win_w          = 1200;
    cfg->win_h          = 760;
    cfg->win_max        = false;
    cfg->win_pos_valid  = false;
}

void rata_config_clamp(RataViewConfig* cfg) {
    if (!cfg) return;
    if (cfg->theme != RATA_THEME_LIGHT) cfg->theme = RATA_THEME_DARK;
    if (cfg->audio_mode != RATA_MODE_EXCLUSIVE) cfg->audio_mode = RATA_MODE_SHARED;
    if (cfg->buffer_samples < 32u)   cfg->buffer_samples = 64u;
    if (cfg->buffer_samples > 2048u) cfg->buffer_samples = 2048u;
    if (cfg->sample_rate != 0u && cfg->sample_rate != 44100u && cfg->sample_rate != 48000u &&
        cfg->sample_rate != 88200u && cfg->sample_rate != 96000u) {
        cfg->sample_rate = 0u;
    }
    if (!isfinite(cfg->zoom) || cfg->zoom < RATA_ZOOM_MIN) cfg->zoom = RATA_ZOOM_MIN;
    if (cfg->zoom > RATA_ZOOM_MAX) cfg->zoom = RATA_ZOOM_MAX;
    if (!isfinite(cfg->pan_x)) cfg->pan_x = 0.0f;
    if (!isfinite(cfg->pan_y)) cfg->pan_y = 0.0f;
    if (!isfinite(cfg->bg_opacity)) cfg->bg_opacity = 0.10f;
    if (cfg->bg_opacity < 0.0f) cfg->bg_opacity = 0.0f;
    if (cfg->bg_opacity > 1.0f) cfg->bg_opacity = 1.0f;
    if (cfg->win_w < 640)  cfg->win_w = 640;
    if (cfg->win_h < 420)  cfg->win_h = 420;
    if (cfg->win_w > 7680) cfg->win_w = 7680;
    if (cfg->win_h > 4320) cfg->win_h = 4320;
}

void rata_state_init_defaults(RataAppState* st) {
    if (!st) return;
    memset(st, 0, sizeof(*st));
    rata_config_init_defaults(&st->cfg);
    st->buses[0].used       = true;
    st->buses[0].id         = 0u;
    snprintf(st->buses[0].name, sizeof(st->buses[0].name), "RATA Default");
        st->buses[0].routing    = RATA_ROUTING_STEREO;
    st->buses[0].registered = false;
    st->next_bus_id         = 1u;
    st->layouts[0].used     = true;
    st->layouts[0].id       = 0u;
    snprintf(st->layouts[0].name, sizeof(st->layouts[0].name), "RATA Default");
    st->next_layout_id      = 1u;
    st->seq                 = 1u;
}

static void rata_get_ini_path(wchar_t* out, size_t cap) {
    wchar_t appdata[MAX_PATH] = L"";
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        swprintf(out, cap, L"%ls\\RATA", appdata);
        CreateDirectoryW(out, NULL);
        swprintf(out, cap, L"%ls\\RATA\\rata.ini", appdata);
    } else {
        swprintf(out, cap, L"rata.ini");
    }
}

static float parse_mix_val(const char* v) {
    float m = (float)atof(v);
    if (!isfinite(m)) return 1.0f;
    if (m < 0.0f) return 0.0f;
    if (m > 1.0f) return 1.0f;
    return m;
}

void rata_config_load(RataAppState* st) {
    if (!st) return;
    rata_state_init_defaults(st);

    wchar_t path[MAX_PATH];
    rata_get_ini_path(path, MAX_PATH);
    FILE* f = _wfopen(path, L"rb");
    if (!f) return;

    char line[1024];
    int cur_bus    = -1;
    int cur_layout = -1;
    int cur_node   = -1;
    int cur_wire   = -1;

    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (!line[0] || line[0] == '#' || line[0] == ';') continue;

        if (strncmp(line, "[bus ", 5) == 0) {
            cur_bus    = atoi(line + 5);
            cur_layout = -1;
            cur_node   = -1;
            cur_wire   = -1;
            if (cur_bus >= 0 && cur_bus < RATA_MAX_BUSES) {
                memset(&st->buses[cur_bus], 0, sizeof(RataBus));
                st->buses[cur_bus].used    = true;
                st->buses[cur_bus].routing = RATA_ROUTING_STEREO;
                if (cur_bus == 0) {
                    snprintf(st->buses[0].name, sizeof(st->buses[0].name), "RATA Default");
                }
            } else {
                cur_bus = -1;
            }
            continue;
        }
        if (strncmp(line, "[layout ", 8) == 0) {
            cur_layout = atoi(line + 8);
            cur_bus    = -1;
            cur_node   = -1;
            cur_wire   = -1;
            if (cur_layout >= 0 && cur_layout < RATA_MAX_LAYOUTS) {
                memset(&st->layouts[cur_layout], 0, sizeof(RataLayout));
                st->layouts[cur_layout].used = true;
                if (cur_layout == 0) {
                    snprintf(st->layouts[0].name, sizeof(st->layouts[0].name), "RATA Default");
                }
            } else {
                cur_layout = -1;
            }
            continue;
        }
        if (strncmp(line, "[node ", 6) == 0) {
            cur_node   = atoi(line + 6);
            cur_bus    = -1;
            cur_layout = -1;
            cur_wire   = -1;
            if (cur_node >= 0 && cur_node < RATA_MAX_NODES) {
                memset(&st->nodes[cur_node], 0, sizeof(RataNode));
                st->nodes[cur_node].used = true;
                st->nodes[cur_node].w    = 168.0f;
                st->nodes[cur_node].h    = 68.0f;
                rata_node_init_dsp_defaults(&st->nodes[cur_node]);
            } else {
                cur_node = -1;
            }
            continue;
        }
        if (strncmp(line, "[wire ", 6) == 0) {
            cur_wire   = atoi(line + 6);
            cur_bus    = -1;
            cur_layout = -1;
            cur_node   = -1;
            if (cur_wire >= 0 && cur_wire < RATA_MAX_WIRES) {
                memset(&st->wires[cur_wire], 0, sizeof(RataWire));
                st->wires[cur_wire].used       = true;
                st->wires[cur_wire].vid_w      = 1.0f;
                st->wires[cur_wire].vid_h      = 1.0f;
                st->wires[cur_wire].vid_aspect = RATA_ASP_FREE;
            } else {
                cur_wire = -1;
            }
            continue;
        }

        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* k = line;
        const char* v = eq + 1;

        if (cur_bus >= 0) {
            RataBus* b = &st->buses[cur_bus];
            if (strcmp(k, "id") == 0)           b->id = (uint32_t)atoi(v);
            else if (strcmp(k, "name") == 0)    snprintf(b->name, sizeof(b->name), "%s", v);
            else if (strcmp(k, "routing") == 0) b->routing = (atoi(v) == 1) ? RATA_ROUTING_MONO : RATA_ROUTING_STEREO;
            if (b->id >= st->next_bus_id) st->next_bus_id = b->id + 1u;
        } else if (cur_layout >= 0) {
            RataLayout* l = &st->layouts[cur_layout];
            if (strcmp(k, "id") == 0)        l->id = (uint32_t)atoi(v);
            else if (strcmp(k, "name") == 0) snprintf(l->name, sizeof(l->name), "%s", v);
            if (l->id >= st->next_layout_id) st->next_layout_id = l->id + 1u;
        } else if (cur_node >= 0) {
            RataNode* nd = &st->nodes[cur_node];
            if (strcmp(k, "kind") == 0)           nd->kind = (RataNodeKind)atoi(v);
            else if (strcmp(k, "name") == 0)      snprintf(nd->name, sizeof(nd->name), "%s", v);
            else if (strcmp(k, "dev_id") == 0)    MultiByteToWideChar(CP_UTF8, 0, v, -1, nd->dev_id, 256);
            else if (strcmp(k, "bus_id") == 0)    nd->bus_id = (uint32_t)atoi(v);
            else if (strcmp(k, "layout_id") == 0) nd->layout_id = (uint32_t)atoi(v);
            else if (strcmp(k, "muted") == 0)  nd->muted  = (atoi(v) != 0);
            else if (strcmp(k, "x") == 0)      nd->x = (float)atof(v);
            else if (strcmp(k, "y") == 0)      nd->y = (float)atof(v);
            else if (strcmp(k, "w") == 0)      { float w = (float)atof(v); if (w >= 80.0f) nd->w = w; }
            else if (strcmp(k, "h") == 0)      { float h = (float)atof(v); if (h >= 40.0f) nd->h = h; }
            else if (strcmp(k, "audio_mode") == 0)     nd->audio_mode = (atoi(v) == 1) ? RATA_MODE_EXCLUSIVE : RATA_MODE_SHARED;
            else if (strcmp(k, "buf_samples") == 0)    { uint32_t bs = (uint32_t)atoi(v); if (bs >= 32u && bs <= 1024u) nd->buf_samples = bs; }
            else if (strcmp(k, "vol_on") == 0)         nd->vol_on = (atoi(v) != 0);
            else if (strcmp(k, "gain_db") == 0)        nd->gain_db = (float)atof(v);
            else if (strcmp(k, "gain_min_db") == 0)    nd->gain_min_db = (float)atof(v);
            else if (strcmp(k, "gain_max_db") == 0)    nd->gain_max_db = (float)atof(v);
            else if (strcmp(k, "tuner_on") == 0)       nd->tuner_on = (atoi(v) != 0);
            else if (strcmp(k, "norm_on") == 0)        nd->norm_on = (atoi(v) != 0);
            else if (strcmp(k, "norm_target_db") == 0) nd->norm_target_db = (float)atof(v);
            else if (strcmp(k, "norm_min_db") == 0)    nd->norm_min_db = (float)atof(v);
            else if (strcmp(k, "norm_max_db") == 0)    nd->norm_max_db = (float)atof(v);
            else if (strcmp(k, "pitch_on") == 0)       nd->pitch_on = (atoi(v) != 0);
            else if (strcmp(k, "pitch_st") == 0)       nd->pitch_st = (float)atof(v);
            else if (strcmp(k, "pitch_min_st") == 0)   nd->pitch_min_st = (float)atof(v);
            else if (strcmp(k, "pitch_max_st") == 0)   nd->pitch_max_st = (float)atof(v);
            else if (strcmp(k, "pitch_mix") == 0)      nd->pitch_mix = parse_mix_val(v);
            else if (strcmp(k, "at_on") == 0)          nd->at_on = (atoi(v) != 0);
            else if (strcmp(k, "at_mode") == 0)        { int am = atoi(v); nd->at_mode = (am >= 0 && am < RATA_AT_MODE_COUNT) ? (RataAtMode)am : RATA_AT_CHROMATIC; }
            else if (strcmp(k, "at_key") == 0)         { int ak = atoi(v) % 12; if (ak < 0) ak += 12; nd->at_key = ak; }
            else if (strcmp(k, "at_scale") == 0)       { int sc = atoi(v); if (sc >= 0 && sc < RATA_SCALE_COUNT) nd->at_scale = (RataAtScale)sc; }
            else if (strcmp(k, "at_strictness") == 0)  { float s = (float)atof(v); if (s < 0.0f) s = 0.0f; if (s > 1.0f) s = 1.0f; nd->at_strictness = s; }
            else if (strcmp(k, "at_mask") == 0)        { uint32_t m = (uint32_t)atoi(v) & 0x0FFFu; nd->at_note_mask = (m != 0u) ? (uint16_t)m : 0x0FFFu; }
            else if (strcmp(k, "at_mix") == 0)         nd->at_mix = parse_mix_val(v);
            else if (strcmp(k, "at_midi_path") == 0)   MultiByteToWideChar(CP_UTF8, 0, v, -1, nd->at_midi_path, 260);
            else if (strcmp(k, "at_midi_trig") == 0)   { float td = (float)atof(v); if (td < -60.0f) td = -60.0f; if (td > 0.0f) td = 0.0f; nd->at_midi_trig_db = td; }
            else if (strcmp(k, "at_midi_wait") == 0)   { float ws = (float)atof(v); if (ws < 0.05f) ws = 0.05f; if (ws > 5.0f) ws = 5.0f; nd->at_midi_wait_s = ws; }
            else if (strcmp(k, "at_midi_in") == 0)     snprintf(nd->at_midi_in_name, sizeof(nd->at_midi_in_name), "%s", v);
            else if (strcmp(k, "at_kbd_oct") == 0)     { int oc = atoi(v); if (oc < -2) oc = -2; if (oc > 2) oc = 2; nd->at_kbd_oct = oc; }
            else if (strcmp(k, "vib_on") == 0)         nd->vib_on = (atoi(v) != 0);
            else if (strcmp(k, "vib_min") == 0)        { float m = (float)atof(v); if (m < -24.0f) m = -24.0f; if (m > 24.0f) m = 24.0f; nd->vib_min_st = m; }
            else if (strcmp(k, "vib_max") == 0)        { float m = (float)atof(v); if (m < -24.0f) m = -24.0f; if (m > 24.0f) m = 24.0f; nd->vib_max_st = m; }
            else if (strcmp(k, "vib_unit") == 0)       nd->vib_rate_unit = (atoi(v) == 1) ? RATA_VIB_BPM : RATA_VIB_MS;
            else if (strcmp(k, "vib_ms") == 0)         { float ms = (float)atof(v); if (ms < 20.0f) ms = 20.0f; if (ms > 5000.0f) ms = 5000.0f; nd->vib_rate_ms = ms; }
            else if (strcmp(k, "vib_bpm") == 0)        { float bp = (float)atof(v); if (bp < 20.0f) bp = 20.0f; if (bp > 300.0f) bp = 300.0f; nd->vib_rate_bpm = bp; }
            else if (strcmp(k, "vib_trig_on") == 0)    nd->vib_trig_on = (atoi(v) != 0);
            else if (strcmp(k, "vib_trig") == 0)       { float td = (float)atof(v); if (td < -60.0f) td = -60.0f; if (td > 0.0f) td = 0.0f; nd->vib_trig_db = td; }
            else if (strcmp(k, "vib_wait") == 0)       { float ws = (float)atof(v); if (ws < 0.05f) ws = 0.05f; if (ws > 5.0f) ws = 5.0f; nd->vib_wait_s = ws; }
            else if (strcmp(k, "vib_mix") == 0)        nd->vib_mix = parse_mix_val(v);
            else if (strcmp(k, "comp_on") == 0)        nd->comp_on = (atoi(v) != 0);
            else if (strcmp(k, "comp_thresh") == 0)    nd->comp_thresh_db = (float)atof(v);
            else if (strcmp(k, "comp_ratio") == 0)     { float r = (float)atof(v); if (r < 1.0f) r = 1.0f; if (r > 30.0f) r = 30.0f; nd->comp_ratio = r; }
            else if (strcmp(k, "comp_att") == 0)       { float a = (float)atof(v); if (a < 0.2f) a = 0.2f; nd->comp_attack_ms = a; }
            else if (strcmp(k, "comp_rel") == 0)       { float rl = (float)atof(v); if (rl < 5.0f) rl = 5.0f; nd->comp_release_ms = rl; }
            else if (strcmp(k, "comp_makeup") == 0)    nd->comp_makeup_db = (float)atof(v);
            else if (strcmp(k, "comp_mix") == 0)       nd->comp_mix = parse_mix_val(v);
            else if (strcmp(k, "lim_on") == 0)         nd->lim_on = (atoi(v) != 0);
            else if (strcmp(k, "lim_ceil") == 0)       nd->lim_ceiling_db = (float)atof(v);
            else if (strcmp(k, "lim_rel") == 0)        { float rl = (float)atof(v); if (rl < 2.0f) rl = 2.0f; nd->lim_release_ms = rl; }
            else if (strcmp(k, "lim_mix") == 0)        nd->lim_mix = parse_mix_val(v);
            else if (strcmp(k, "eq_en") == 0)          nd->eq.enabled = (atoi(v) != 0);
            else if (strcmp(k, "eq_mix") == 0)         nd->eq.mix = parse_mix_val(v);
            else if (strcmp(k, "eq_xmin") == 0)        nd->eq.x_min = (float)atof(v);
            else if (strcmp(k, "eq_xmax") == 0)        nd->eq.x_max = (float)atof(v);
            else if (strcmp(k, "eq_ymin") == 0)        nd->eq.y_min = (float)atof(v);
            else if (strcmp(k, "eq_ymax") == 0)        nd->eq.y_max = (float)atof(v);
            else if (strcmp(k, "eq_n") == 0) {
                int np = atoi(v);
                if (np >= 2 && np <= RATA_EQ_MAX_PTS) nd->eq.num_pts = np;
            } else if (strncmp(k, "eq_pt", 5) == 0) {
                int pi = atoi(k + 5);
                if (pi >= 0 && pi < RATA_EQ_MAX_PTS) {
                    float px = 0.0f, py = 0.0f;
                    if (sscanf(v, "%f,%f", &px, &py) == 2) {
                        nd->eq.pts[pi].x_norm = px;
                        nd->eq.pts[pi].y_db   = py;
                    }
                }
            } else if (strcmp(k, "teq_en") == 0)       nd->tonal_eq.enabled = (atoi(v) != 0);
            else if (strcmp(k, "teq_mix") == 0)        nd->tonal_eq.mix = parse_mix_val(v);
            else if (strcmp(k, "teq_xmin") == 0)       nd->tonal_eq.x_min = (float)atof(v);
            else if (strcmp(k, "teq_xmax") == 0)       nd->tonal_eq.x_max = (float)atof(v);
            else if (strcmp(k, "teq_ymin") == 0)       nd->tonal_eq.y_min = (float)atof(v);
            else if (strcmp(k, "teq_ymax") == 0)       nd->tonal_eq.y_max = (float)atof(v);
            else if (strcmp(k, "teq_n") == 0) {
                int np = atoi(v);
                if (np >= 2 && np <= RATA_EQ_MAX_PTS) nd->tonal_eq.num_pts = np;
            } else if (strncmp(k, "teq_pt", 6) == 0) {
                int pi = atoi(k + 6);
                if (pi >= 0 && pi < RATA_EQ_MAX_PTS) {
                    float px = 0.0f, py = 0.0f;
                    if (sscanf(v, "%f,%f", &px, &py) == 2) {
                        nd->tonal_eq.pts[pi].x_norm = px;
                        nd->tonal_eq.pts[pi].y_db   = py;
                    }
                }
            } else if (strcmp(k, "scr_res") == 0)     { int r = atoi(v); if (r >= 0 && r < RATA_SCR_RES_COUNT) nd->scr_res = (RataScreenResPreset)r; }
            else if (strcmp(k, "scr_w") == 0)         { uint32_t sw = (uint32_t)atoi(v); if (sw >= 160u && sw <= 7680u) nd->scr_w = sw & ~1u; }
            else if (strcmp(k, "scr_h") == 0)         { uint32_t sh = (uint32_t)atoi(v); if (sh >= 120u && sh <= 4320u) nd->scr_h = sh & ~1u; }
            else if (strcmp(k, "scr_aspect") == 0)    { int a = atoi(v); if (a >= 0 && a < RATA_ASP_COUNT) nd->scr_aspect = (RataScreenAspect)a; }
            else if (strcmp(k, "scr_fit") == 0)       { int ft = atoi(v); if (ft >= 0 && ft < RATA_SCR_FIT_CNT) nd->scr_fit = (RataScreenFit)ft; }
            else if (strcmp(k, "scr_fps") == 0)       { uint32_t fp = (uint32_t)atoi(v); if (fp >= 5u && fp <= 120u) nd->scr_fps = fp; }
            else if (strcmp(k, "scr_fps_lock") == 0)  nd->scr_fps_lock = (atoi(v) != 0);
            else if (strcmp(k, "scr_bitrate") == 0)   { uint32_t br = (uint32_t)atoi(v); if (br <= 100000u) nd->scr_bitrate_kbps = br; }
            else if (strcmp(k, "scr_cursor") == 0)    nd->scr_cursor = (atoi(v) != 0);
            else if (strcmp(k, "scr_out_dir") == 0)   MultiByteToWideChar(CP_UTF8, 0, v, -1, nd->scr_out_dir, 260);
            else if (strcmp(k, "scr_crop_x") == 0)    { float v0 = (float)atof(v); if (v0 >= 0.0f && v0 <= 0.95f) nd->scr_crop_x = v0; }
            else if (strcmp(k, "scr_crop_y") == 0)    { float v0 = (float)atof(v); if (v0 >= 0.0f && v0 <= 0.95f) nd->scr_crop_y = v0; }
            else if (strcmp(k, "scr_crop_w") == 0)    { float v0 = (float)atof(v); if (v0 >= 0.05f && v0 <= 1.0f) nd->scr_crop_w = v0; }
            else if (strcmp(k, "scr_crop_h") == 0)    { float v0 = (float)atof(v); if (v0 >= 0.05f && v0 <= 1.0f) nd->scr_crop_h = v0; }
            else if (strcmp(k, "scr_crop_lock_ar") == 0) nd->scr_crop_lock_ar = (atoi(v) != 0);
            else if (strcmp(k, "scr_crop_aspect") == 0)  { int a = atoi(v); if (a >= 0 && a < RATA_ASP_COUNT) nd->scr_crop_aspect = (RataScreenAspect)a; }
            else if (strcmp(k, "scr_outline_on") == 0)   nd->scr_outline_on = (atoi(v) != 0);
            else if (strcmp(k, "scr_outline_px") == 0)   { uint32_t p = (uint32_t)atoi(v); if (p >= 1u && p <= 24u) nd->scr_outline_px = p; }
            else if (strcmp(k, "scr_outline_rgb") == 0)  nd->scr_outline_rgb = (uint32_t)strtoul(v, NULL, 16) & 0x00FFFFFFu;
            else if (strcmp(k, "scr_hsl_on") == 0)    nd->scr_hsl_on = (atoi(v) != 0);
            else if (strcmp(k, "scr_hue") == 0)       { float h = (float)atof(v); if (h < -180.0f) h = -180.0f; if (h > 180.0f) h = 180.0f; nd->scr_hue = h; }
            else if (strcmp(k, "scr_sat") == 0)       { float s = (float)atof(v); if (s < -100.0f) s = -100.0f; if (s > 100.0f) s = 100.0f; nd->scr_sat = s; }
            else if (strcmp(k, "scr_light") == 0)     { float l = (float)atof(v); if (l < -100.0f) l = -100.0f; if (l > 100.0f) l = 100.0f; nd->scr_light = l; }
            else if (strcmp(k, "scv_en") == 0)        nd->scr_curve.enabled = (atoi(v) != 0);
            else if (strcmp(k, "scv_n") == 0) {
                int np = atoi(v);
                if (np >= 2 && np <= RATA_EQ_MAX_PTS) nd->scr_curve.num_pts = np;
            } else if (strncmp(k, "scv_pt", 6) == 0) {
                int pi = atoi(k + 6);
                if (pi >= 0 && pi < RATA_EQ_MAX_PTS) {
                    float px = 0.0f, py = 0.0f;
                    if (sscanf(v, "%f,%f", &px, &py) == 2) {
                        if (px < 0.0f) px = 0.0f;
                        if (px > 1.0f) px = 1.0f;
                        if (py < 0.0f) py = 0.0f;
                        if (py > 255.0f) py = 255.0f;
                        nd->scr_curve.pts[pi].x_norm = px;
                        nd->scr_curve.pts[pi].y_db   = py;
                    }
                }
            }
        } else if (cur_wire >= 0) {
            RataWire* wr = &st->wires[cur_wire];
            if (strcmp(k, "src") == 0)             wr->src_node = atoi(v);
            else if (strcmp(k, "sp") == 0)         wr->src_pin  = atoi(v);
            else if (strcmp(k, "dst") == 0)        wr->dst_node = atoi(v);
            else if (strcmp(k, "dp") == 0)         wr->dst_pin  = atoi(v);
            else if (strcmp(k, "muted") == 0)      wr->muted    = (atoi(v) != 0);
            else if (strcmp(k, "vid_x") == 0)      wr->vid_x    = (float)atof(v);
            else if (strcmp(k, "vid_y") == 0)      wr->vid_y    = (float)atof(v);
            else if (strcmp(k, "vid_w") == 0)      { float vw = (float)atof(v); if (vw >= 0.05f && vw <= 4.0f) wr->vid_w = vw; }
            else if (strcmp(k, "vid_h") == 0)      { float vh = (float)atof(v); if (vh >= 0.05f && vh <= 4.0f) wr->vid_h = vh; }
            else if (strcmp(k, "vid_black") == 0)  wr->vid_black  = (atoi(v) != 0);
            else if (strcmp(k, "vid_hidden") == 0) wr->vid_hidden = (atoi(v) != 0);
            else if (strcmp(k, "vid_z") == 0)      wr->vid_z      = atoi(v);
            else if (strcmp(k, "vid_aspect") == 0) { int a = atoi(v); if (a >= 0 && a < RATA_ASP_COUNT) wr->vid_aspect = (RataScreenAspect)a; }
            else if (strcmp(k, "vid_fit") == 0)    { int ft = atoi(v); if (ft >= 0 && ft < RATA_SCR_FIT_CNT) wr->vid_fit = (RataScreenFit)ft; }
            else if (strcmp(k, "vid_lock_pos") == 0) wr->vid_lock_pos = (atoi(v) != 0);
            else if (strcmp(k, "vid_lock_ar") == 0)  wr->vid_lock_ar  = (atoi(v) != 0);
        } else {
            RataViewConfig* cfg = &st->cfg;
            if (strcmp(k, "theme") == 0)               cfg->theme = (atoi(v) == 1) ? RATA_THEME_LIGHT : RATA_THEME_DARK;
            else if (strcmp(k, "buffer_samples") == 0) cfg->buffer_samples = (uint32_t)atoi(v);
            else if (strcmp(k, "audio_mode") == 0)     cfg->audio_mode = (atoi(v) == 1) ? RATA_MODE_EXCLUSIVE : RATA_MODE_SHARED;
            else if (strcmp(k, "sample_rate") == 0)    cfg->sample_rate = (uint32_t)atoi(v);
            else if (strcmp(k, "zoom") == 0)           cfg->zoom  = (float)atof(v);
            else if (strcmp(k, "pan_x") == 0)          cfg->pan_x = (float)atof(v);
            else if (strcmp(k, "pan_y") == 0)          cfg->pan_y = (float)atof(v);
            else if (strcmp(k, "show_dots") == 0)      cfg->show_dots = (atoi(v) != 0);
            else if (strcmp(k, "show_grid") == 0)      cfg->show_grid = (atoi(v) != 0);
            else if (strcmp(k, "bg_image") == 0)       MultiByteToWideChar(CP_UTF8, 0, v, -1, cfg->bg_image_path, 260);
            else if (strcmp(k, "bg_opacity") == 0)     cfg->bg_opacity = (float)atof(v);
            else if (strcmp(k, "win_x") == 0)          { cfg->win_x = atoi(v); cfg->win_pos_valid = true; }
            else if (strcmp(k, "win_y") == 0)          { cfg->win_y = atoi(v); cfg->win_pos_valid = true; }
            else if (strcmp(k, "win_w") == 0)          cfg->win_w = atoi(v);
            else if (strcmp(k, "win_h") == 0)          cfg->win_h = atoi(v);
            else if (strcmp(k, "win_max") == 0)        cfg->win_max = (atoi(v) != 0);
            else if (strcmp(k, "next_bus_id") == 0)    { uint32_t nb = (uint32_t)atoi(v); if (nb > st->next_bus_id) st->next_bus_id = nb; }
            else if (strcmp(k, "next_layout_id") == 0) { uint32_t nl = (uint32_t)atoi(v); if (nl > st->next_layout_id) st->next_layout_id = nl; }
        }
    }

    fclose(f);
    if (!st->buses[0].used) {
        st->buses[0].used = true;
        st->buses[0].id   = 0u;
        snprintf(st->buses[0].name, sizeof(st->buses[0].name), "RATA Default");
        st->buses[0].routing = RATA_ROUTING_STEREO;
    }
    if (!st->layouts[0].used) {
        st->layouts[0].used = true;
        st->layouts[0].id   = 0u;
        snprintf(st->layouts[0].name, sizeof(st->layouts[0].name), "RATA Default");
    }
    /* Prune invalid legacy wires targeting Screen input or connecting Screen to non-Layout */
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        if (wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES ||
            wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES ||
            !st->nodes[wr->src_node].used || !st->nodes[wr->dst_node].used) {
            wr->used = false;
            continue;
        }
        RataNodeKind sk = st->nodes[wr->src_node].kind;
        RataNodeKind dk = st->nodes[wr->dst_node].kind;
        if (dk == RATA_NODE_SCREEN) { wr->used = false; continue; }
        if (sk == RATA_NODE_SCREEN && (dk != RATA_NODE_LAYOUT || wr->dst_pin != 0)) { wr->used = false; continue; }
        if (sk != RATA_NODE_SCREEN && dk == RATA_NODE_LAYOUT && wr->dst_pin == 0) { wr->used = false; continue; }
    }
    rata_config_clamp(&st->cfg);
}

void rata_config_save(const RataAppState* st) {
    if (!st) return;
    const RataViewConfig* cfg = &st->cfg;
    wchar_t path[MAX_PATH];
    rata_get_ini_path(path, MAX_PATH);
    FILE* f = _wfopen(path, L"wb");
    if (!f) return;

    fprintf(f, "theme=%d\n",          (int)cfg->theme);
    fprintf(f, "buffer_samples=%u\n", (unsigned)cfg->buffer_samples);
    fprintf(f, "audio_mode=%d\n",     (int)cfg->audio_mode);
    fprintf(f, "sample_rate=%u\n",    (unsigned)cfg->sample_rate);
    fprintf(f, "zoom=%.4f\n",         cfg->zoom);
    fprintf(f, "pan_x=%.2f\n",        cfg->pan_x);
    fprintf(f, "pan_y=%.2f\n",        cfg->pan_y);
    fprintf(f, "show_dots=%d\n",      cfg->show_dots ? 1 : 0);
    fprintf(f, "show_grid=%d\n",      cfg->show_grid ? 1 : 0);
    {
        char bg_u8[1024] = "";
        if (cfg->bg_image_path[0]) {
            WideCharToMultiByte(CP_UTF8, 0, cfg->bg_image_path, -1, bg_u8, sizeof(bg_u8), NULL, NULL);
        }
        fprintf(f, "bg_image=%s\n",   bg_u8);
        fprintf(f, "bg_opacity=%.3f\n", cfg->bg_opacity);
    }
    fprintf(f, "win_x=%d\n",          (int)cfg->win_x);
    fprintf(f, "win_y=%d\n",          (int)cfg->win_y);
    fprintf(f, "win_w=%d\n",          (int)cfg->win_w);
    fprintf(f, "win_h=%d\n",          (int)cfg->win_h);
    fprintf(f, "win_max=%d\n",        cfg->win_max ? 1 : 0);
    fprintf(f, "next_bus_id=%u\n",    (unsigned)st->next_bus_id);
    fprintf(f, "next_layout_id=%u\n", (unsigned)st->next_layout_id);

    for (int i = 0; i < RATA_MAX_BUSES; ++i) {
        const RataBus* b = &st->buses[i];
        if (!b->used) continue;
        fprintf(f, "[bus %d]\nid=%u\nname=%s\nrouting=%d\n",
                i, (unsigned)b->id, b->name, (int)b->routing);
    }

    for (int i = 0; i < RATA_MAX_LAYOUTS; ++i) {
        const RataLayout* l = &st->layouts[i];
        if (!l->used) continue;
        fprintf(f, "[layout %d]\nid=%u\nname=%s\n",
                i, (unsigned)l->id, l->name);
    }

    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        char dev_u8[512] = "";
        WideCharToMultiByte(CP_UTF8, 0, nd->dev_id, -1, dev_u8, sizeof(dev_u8), NULL, NULL);
        fprintf(f, "[node %d]\nkind=%d\nname=%s\ndev_id=%s\nbus_id=%u\nlayout_id=%u\nmuted=%d\nx=%.1f\ny=%.1f\nw=%.1f\nh=%.1f\naudio_mode=%d\nbuf_samples=%u\n",
                i, (int)nd->kind, nd->name, dev_u8, (unsigned)nd->bus_id, (unsigned)nd->layout_id, nd->muted ? 1 : 0, nd->x, nd->y, nd->w, nd->h,
                (int)nd->audio_mode, (unsigned)(nd->buf_samples ? nd->buf_samples : 64u));
        fprintf(f, "vol_on=%d\ngain_db=%.2f\ngain_min_db=%.2f\ngain_max_db=%.2f\ntuner_on=%d\nnorm_on=%d\nnorm_target_db=%.2f\nnorm_min_db=%.2f\nnorm_max_db=%.2f\n",
                nd->vol_on ? 1 : 0, nd->gain_db, nd->gain_min_db, nd->gain_max_db, nd->tuner_on ? 1 : 0,
                nd->norm_on ? 1 : 0, nd->norm_target_db, nd->norm_min_db, nd->norm_max_db);
        fprintf(f, "pitch_on=%d\npitch_st=%.2f\npitch_min_st=%.2f\npitch_max_st=%.2f\npitch_mix=%.3f\n",
                nd->pitch_on ? 1 : 0, nd->pitch_st, nd->pitch_min_st, nd->pitch_max_st, nd->pitch_mix);
        fprintf(f, "at_on=%d\nat_mode=%d\nat_key=%d\nat_scale=%d\nat_strictness=%.3f\nat_mask=%u\nat_mix=%.3f\n",
                nd->at_on ? 1 : 0, (int)nd->at_mode, nd->at_key, (int)nd->at_scale, nd->at_strictness, (unsigned)nd->at_note_mask, nd->at_mix);
        {
            char mpath_u8[1024] = "";
            if (nd->at_midi_path[0]) {
                WideCharToMultiByte(CP_UTF8, 0, nd->at_midi_path, -1, mpath_u8, sizeof(mpath_u8), NULL, NULL);
            }
            fprintf(f, "at_midi_path=%s\nat_midi_trig=%.2f\nat_midi_wait=%.2f\nat_midi_in=%s\nat_kbd_oct=%d\n",
                    mpath_u8, nd->at_midi_trig_db, nd->at_midi_wait_s, nd->at_midi_in_name, nd->at_kbd_oct);
        }
        fprintf(f, "vib_on=%d\nvib_min=%.2f\nvib_max=%.2f\nvib_unit=%d\nvib_ms=%.1f\nvib_bpm=%.1f\nvib_trig_on=%d\nvib_trig=%.2f\nvib_wait=%.2f\nvib_mix=%.3f\n",
                nd->vib_on ? 1 : 0, nd->vib_min_st, nd->vib_max_st, (int)nd->vib_rate_unit,
                nd->vib_rate_ms, nd->vib_rate_bpm, nd->vib_trig_on ? 1 : 0, nd->vib_trig_db, nd->vib_wait_s, nd->vib_mix);
        fprintf(f, "comp_on=%d\ncomp_thresh=%.2f\ncomp_ratio=%.2f\ncomp_att=%.2f\ncomp_rel=%.2f\ncomp_makeup=%.2f\ncomp_mix=%.3f\n",
                nd->comp_on ? 1 : 0, nd->comp_thresh_db, nd->comp_ratio, nd->comp_attack_ms, nd->comp_release_ms, nd->comp_makeup_db, nd->comp_mix);
        fprintf(f, "lim_on=%d\nlim_ceil=%.2f\nlim_rel=%.2f\nlim_mix=%.3f\n",
                nd->lim_on ? 1 : 0, nd->lim_ceiling_db, nd->lim_release_ms, nd->lim_mix);
        fprintf(f, "eq_en=%d\neq_mix=%.3f\neq_xmin=%.1f\neq_xmax=%.1f\neq_ymin=%.2f\neq_ymax=%.2f\neq_n=%d\n",
                nd->eq.enabled ? 1 : 0, nd->eq.mix, nd->eq.x_min, nd->eq.x_max, nd->eq.y_min, nd->eq.y_max, nd->eq.num_pts);
        for (int p = 0; p < nd->eq.num_pts && p < RATA_EQ_MAX_PTS; ++p) {
            fprintf(f, "eq_pt%d=%.5f,%.3f\n", p, nd->eq.pts[p].x_norm, nd->eq.pts[p].y_db);
        }
        fprintf(f, "teq_en=%d\nteq_mix=%.3f\nteq_xmin=%.1f\nteq_xmax=%.1f\nteq_ymin=%.2f\nteq_ymax=%.2f\nteq_n=%d\n",
                nd->tonal_eq.enabled ? 1 : 0, nd->tonal_eq.mix, nd->tonal_eq.x_min, nd->tonal_eq.x_max, nd->tonal_eq.y_min, nd->tonal_eq.y_max, nd->tonal_eq.num_pts);
        for (int p = 0; p < nd->tonal_eq.num_pts && p < RATA_EQ_MAX_PTS; ++p) {
            fprintf(f, "teq_pt%d=%.5f,%.3f\n", p, nd->tonal_eq.pts[p].x_norm, nd->tonal_eq.pts[p].y_db);
        }
        {
            char sdir_u8[1024] = "";
            if (nd->scr_out_dir[0]) {
                WideCharToMultiByte(CP_UTF8, 0, nd->scr_out_dir, -1, sdir_u8, sizeof(sdir_u8), NULL, NULL);
            }
            fprintf(f, "scr_res=%d\nscr_w=%u\nscr_h=%u\nscr_aspect=%d\nscr_fit=%d\nscr_fps=%u\nscr_bitrate=%u\nscr_cursor=%d\nscr_out_dir=%s\n",
                    (int)nd->scr_res, (unsigned)nd->scr_w, (unsigned)nd->scr_h, (int)nd->scr_aspect,
                    (int)nd->scr_fit, (unsigned)nd->scr_fps, (unsigned)nd->scr_bitrate_kbps,
                    nd->scr_cursor ? 1 : 0, sdir_u8);
            fprintf(f, "scr_fps_lock=%d\n", nd->scr_fps_lock ? 1 : 0);
            fprintf(f, "scr_crop_x=%.4f\nscr_crop_y=%.4f\nscr_crop_w=%.4f\nscr_crop_h=%.4f\nscr_crop_lock_ar=%d\nscr_crop_aspect=%d\nscr_outline_on=%d\nscr_outline_px=%u\nscr_outline_rgb=%06X\nscr_hsl_on=%d\nscr_hue=%.2f\nscr_sat=%.2f\nscr_light=%.2f\n",
                    nd->scr_crop_x, nd->scr_crop_y, nd->scr_crop_w, nd->scr_crop_h, nd->scr_crop_lock_ar ? 1 : 0,
                    (int)nd->scr_crop_aspect, nd->scr_outline_on ? 1 : 0, (unsigned)nd->scr_outline_px, (unsigned)(nd->scr_outline_rgb & 0x00FFFFFFu),
                    nd->scr_hsl_on ? 1 : 0, nd->scr_hue, nd->scr_sat, nd->scr_light);
            fprintf(f, "scv_en=%d\nscv_n=%d\n", nd->scr_curve.enabled ? 1 : 0, nd->scr_curve.num_pts);
            for (int p = 0; p < nd->scr_curve.num_pts && p < RATA_EQ_MAX_PTS; ++p) {
                fprintf(f, "scv_pt%d=%.5f,%.2f\n", p, nd->scr_curve.pts[p].x_norm, nd->scr_curve.pts[p].y_db);
            }
        }
    }

    for (int i = 0; i < RATA_MAX_WIRES; ++i) {
        const RataWire* wr = &st->wires[i];
        if (!wr->used) continue;
        fprintf(f, "[wire %d]\nsrc=%d\nsp=%d\ndst=%d\ndp=%d\nmuted=%d\nvid_x=%.4f\nvid_y=%.4f\nvid_w=%.4f\nvid_h=%.4f\nvid_black=%d\nvid_hidden=%d\nvid_z=%d\nvid_aspect=%d\nvid_fit=%d\nvid_lock_pos=%d\nvid_lock_ar=%d\n",
                i, (int)wr->src_node, (int)wr->src_pin, (int)wr->dst_node, (int)wr->dst_pin, wr->muted ? 1 : 0,
                wr->vid_x, wr->vid_y, wr->vid_w, wr->vid_h,
                wr->vid_black ? 1 : 0, wr->vid_hidden ? 1 : 0, (int)wr->vid_z,
                (int)wr->vid_aspect, (int)wr->vid_fit, wr->vid_lock_pos ? 1 : 0, wr->vid_lock_ar ? 1 : 0);
    }

    fclose(f);
}
