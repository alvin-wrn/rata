#include "common/rata_config.h"
#include "common/rata_room.h"
#include "common/rata_preset.h"
#include "common/rata_graph.h"
#include "common/rata_variant.h"
#include "common/rata_node.h"
#include "common/rata_text.h"
#include "media/rata_hdr.h"

#include <windows.h>
#include <wincrypt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

static int g_instance = 1;

/* To read a text file; some editors put three bytes (the UTF-8 mark) before its first line */
static FILE* open_text(const wchar_t* path) {
    FILE* f = _wfopen(path, L"rb");
    if (f && !(fgetc(f) == 0xEF && fgetc(f) == 0xBB && fgetc(f) == 0xBF)) rewind(f);
    return f;
}

/* Version 2: processor / encoder / export node graph. Older files keep their buses and
   view settings; their nodes, wires and layouts are discarded. */
#define RATA_CONFIG_VERSION 2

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
    cfg->insp_w         = 340;
    cfg->perf           = RATA_PERF_O2;
    cfg->perf_cores     = 0;
    cfg->perf_detail    = RATA_DETAIL_AUTO;
    cfg->perf_fps       = 0;
    cfg->hdr_white      = (uint16_t)RATA_HDR_WHITE_STD;
    cfg->hdr_peak       = (uint16_t)RATA_HDR_PEAK_STD;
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
    if (cfg->insp_w < 340) cfg->insp_w = 340;
    if (cfg->insp_w > 640) cfg->insp_w = 640;
    cfg->perf &= RATA_PERF_ALL;
    if (cfg->perf_cores > 64u) cfg->perf_cores = 0;
    if (cfg->perf_detail >= RATA_DETAIL_COUNT) cfg->perf_detail = RATA_DETAIL_AUTO;
    if (cfg->perf_fps > 144u) cfg->perf_fps = 0;
    /* ...and the HDR levels are the ones in use from now on */
    rata_hdr_set((float)cfg->hdr_white, (float)cfg->hdr_peak);
    cfg->hdr_white = (uint16_t)rata_hdr_white();
    cfg->hdr_peak  = (uint16_t)rata_hdr_peak();
}

void rata_state_init_defaults(RataAppState* st) {
    if (!st) return;
    /* What is past the tops was never touched: big and empty */
    for (int i = 0; i < rata_top.nodes; ++i)    memset(&st->nodes[i],    0, sizeof(st->nodes[i]));
    for (int i = 0; i < rata_top.wires; ++i)    memset(&st->wires[i],    0, sizeof(st->wires[i]));
    for (int i = 0; i < rata_top.notes; ++i)    memset(&st->notes[i],    0, sizeof(st->notes[i]));
    for (int i = 0; i < rata_top.pwires; ++i)   memset(&st->pwires[i],   0, sizeof(st->pwires[i]));
    for (int i = 0; i < rata_top.variants; ++i) memset(&st->variants[i], 0, sizeof(st->variants[i]));
    for (int i = 0; i < rata_top.buses; ++i)    memset(&st->buses[i],    0, sizeof(st->buses[i]));
    for (int i = 0; i < rata_top.layouts; ++i)  memset(&st->layouts[i],  0, sizeof(st->layouts[i]));
    memset(&st->devs, 0, sizeof(st->devs));
    st->next_variant_id = 0u;
    st->map_scope       = 0u;
    st->main_zoom = st->main_pan_x = st->main_pan_y = 0.0f;
    rata_config_init_defaults(&st->cfg);
    /* No ASIO bus by default: RATA is not only audio, so buses are created when needed.
       Ids start at 1 (0 was the old "RATA Default", still loaded from older configs). */
    st->next_bus_id         = 1u + 1000u * (uint32_t)(g_instance - 1);      /* Windows knows buses and cameras by their id */
    st->next_layout_id      = 1u;
    st->next_cam_id         = 1u + 1000u * (uint32_t)(g_instance - 1);
    st->seq                 = 1u;
}

void rata_config_set_instance(int n) { g_instance = n < 1 ? 1 : n; }
int  rata_config_instance(void)      { return g_instance; }

static bool several_path(wchar_t* out, size_t cap) {
    wchar_t appdata[MAX_PATH] = L"";
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n == 0 || n >= MAX_PATH - 32) return false;
    swprintf(out, cap, L"%ls\\RATA", appdata);
    CreateDirectoryW(out, NULL);
    swprintf(out, cap, L"%ls\\RATA\\several.on", appdata);
    return true;
}

bool rata_config_several(void) {
    wchar_t p[MAX_PATH];
    return several_path(p, MAX_PATH) && GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES;
}

bool rata_config_set_several(bool on) {
    wchar_t p[MAX_PATH];
    if (!several_path(p, MAX_PATH)) return false;
    if (!on) return DeleteFileW(p) || GetLastError() == ERROR_FILE_NOT_FOUND;
    HANDLE h = CreateFileW(p, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h);
    return true;
}

static void rata_get_ini_path(wchar_t* out, size_t cap) {
    wchar_t appdata[MAX_PATH] = L"";
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        swprintf(out, cap, L"%ls\\RATA", appdata);
        CreateDirectoryW(out, NULL);
        if (g_instance > 1) swprintf(out, cap, L"%ls\\RATA\\rata-%d.ini", appdata, g_instance);
        else                swprintf(out, cap, L"%ls\\RATA\\rata.ini", appdata);
    } else {
        swprintf(out, cap, L"rata.ini");
    }
}

/* ---------------------------------------------------------------------------------------------
   Value parsing helpers
   --------------------------------------------------------------------------------------------- */

static float parse_clamped(const char* v, float lo, float hi, float fallback) {
    float f = (float)atof(v);
    if (!isfinite(f)) return fallback;
    if (f < lo) return lo;
    if (f > hi) return hi;
    return f;
}

static float parse_mix_val(const char* v) { return parse_clamped(v, 0.0f, 1.0f, 1.0f); }
static bool  parse_bool(const char* v)    { return atoi(v) != 0; }

static void utf8_to_wide(const char* v, wchar_t* out, int cap) {
    out[0] = L'\0';
    /* Too long for the buffer (a hand-edited file): cut, and the call leaves no terminator */
    if (MultiByteToWideChar(CP_UTF8, 0, v, -1, out, cap) == 0) out[cap - 1] = L'\0';
}

static void wide_to_utf8(const wchar_t* v, char* out, int cap) {
    out[0] = '\0';
    if (v && v[0]) WideCharToMultiByte(CP_UTF8, 0, v, -1, out, cap, NULL, NULL);
}

static bool parse_curve_key(RataEqCurve* c, const char* prefix, const char* k, const char* v, bool light) {
    size_t pl = strlen(prefix);
    if (strncmp(k, prefix, pl) != 0) return false;
    const char* s = k + pl;
    if (strcmp(s, "en") == 0)        c->enabled = parse_bool(v);
    else if (strcmp(s, "mix") == 0)  c->mix = parse_mix_val(v);
    else if (strcmp(s, "xmin") == 0) c->x_min = (float)atof(v);
    else if (strcmp(s, "xmax") == 0) c->x_max = (float)atof(v);
    else if (strcmp(s, "ymin") == 0) c->y_min = (float)atof(v);
    else if (strcmp(s, "ymax") == 0) c->y_max = (float)atof(v);
    else if (strcmp(s, "n") == 0) {
        int np = atoi(v);
        if (np >= 2 && np <= RATA_EQ_MAX_PTS) c->num_pts = np;
    } else if (strncmp(s, "pt", 2) == 0) {
        int pi = atoi(s + 2);
        float px = 0.0f, py = 0.0f;
        if (pi >= 0 && pi < RATA_EQ_MAX_PTS && sscanf(v, "%f,%f", &px, &py) == 2) {
            if (light) {
                if (px < 0.0f) px = 0.0f;
                if (px > 1.0f) px = 1.0f;
                if (py < 0.0f) py = 0.0f;
                if (py > 255.0f) py = 255.0f;
            }
            c->pts[pi].x_norm = px;
            c->pts[pi].y_db   = py;
        }
    } else {
        return false;
    }
    return true;
}

static void save_curve(FILE* f, const char* prefix, const RataEqCurve* c) {
    fprintf(f, "%sen=%d\n%smix=%.3f\n%sxmin=%.2f\n%sxmax=%.2f\n%symin=%.2f\n%symax=%.2f\n%sn=%d\n",
            prefix, c->enabled ? 1 : 0, prefix, c->mix, prefix, c->x_min, prefix, c->x_max,
            prefix, c->y_min, prefix, c->y_max, prefix, c->num_pts);
    for (int p = 0; p < c->num_pts && p < RATA_EQ_MAX_PTS; ++p) {
        fprintf(f, "%spt%d=%.5f,%.3f\n", prefix, p, c->pts[p].x_norm, c->pts[p].y_db);
    }
}

/* ---------------------------------------------------------------------------------------------
   Secrets: stream keys are stored encrypted with DPAPI (current user), as hex
   --------------------------------------------------------------------------------------------- */

static void secret_encrypt(const char* plain, char* hex, size_t hex_cap) {
    hex[0] = '\0';
    if (!plain[0]) return;
    DATA_BLOB in = { (DWORD)strlen(plain), (BYTE*)plain }, out = { 0, NULL };
    if (!CryptProtectData(&in, L"RATA", NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out)) return;
    if ((size_t)out.cbData * 2u + 1u <= hex_cap) {
        static const char dig[] = "0123456789abcdef";
        for (DWORD i = 0; i < out.cbData; ++i) {
            hex[i * 2]     = dig[out.pbData[i] >> 4];
            hex[i * 2 + 1] = dig[out.pbData[i] & 15];
        }
        hex[out.cbData * 2] = '\0';
    }
    LocalFree(out.pbData);
}

static int hex_val(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static void secret_decrypt(const char* hex, char* plain, size_t plain_cap) {
    plain[0] = '\0';
    size_t n = strlen(hex);
    if (n == 0 || (n & 1u)) return;
    BYTE* buf = (BYTE*)malloc(n / 2);
    if (!buf) return;
    for (size_t i = 0; i < n / 2; ++i) {
        int hi = hex_val(hex[i * 2]), lo = hex_val(hex[i * 2 + 1]);
        if (hi < 0 || lo < 0) { free(buf); return; }
        buf[i] = (BYTE)(hi << 4 | lo);
    }
    DATA_BLOB in = { (DWORD)(n / 2), buf }, out = { 0, NULL };
    if (CryptUnprotectData(&in, NULL, NULL, NULL, NULL, CRYPTPROTECT_UI_FORBIDDEN, &out)) {
        size_t m = (out.cbData < plain_cap - 1) ? out.cbData : plain_cap - 1;
        memcpy(plain, out.pbData, m);
        plain[m] = '\0';
        SecureZeroMemory(out.pbData, out.cbData);
        LocalFree(out.pbData);
    }
    free(buf);
}

/* ---------------------------------------------------------------------------------------------
   Table-driven processors: fx_on, fx_<key>=value,min,max and fxc_<curve>_* curve keys
   --------------------------------------------------------------------------------------------- */

static bool load_fx_key(RataNode* nd, const char* k, const char* v) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return false;
    if (strcmp(k, "fx_on") == 0) { nd->fx.on = parse_bool(v); return true; }
    if (strncmp(k, "fxc_", 4) == 0) {
        for (int c = 0; c < def->n_curves; ++c) {
            char prefix[64];
            snprintf(prefix, sizeof(prefix), "fxc_%s_", def->curves[c].key);
            if (parse_curve_key(&nd->fx.curve[c], prefix, k, v, false)) return true;
        }
        return false;
    }
    if (strncmp(k, "fx_", 3) != 0) return false;
    if (nd->kind == RATA_NODE_AUDIO_PROC && (strcmp(k, "fx_delay") == 0 || strcmp(k, "fx_latency") == 0)) {
        /* Before any time could be asked for, one of these ("delay": without the shortest) */
        static const float kPtx[] = { 1.3333f, 2.6667f, 5.3333f, 10.6667f, 21.3333f }, kAtn[] = { 1.0f, 3.0f, 6.0f, 12.0f }, kVoc[] = { 2.5f, 4.0f, 6.5f };     /* it said 1, 3 and 6, and took this */
        const bool   first = k[3] == 'd';
        const int    t = def->proc_type, par = t == RATA_APROC_PITCH ? RATA_PTX_DELAY : t == RATA_APROC_AUTOTUNE ? RATA_ATN_DELAY : RATA_VOC_P_DELAY;
        const float* ms = t == RATA_APROC_PITCH ? kPtx : t == RATA_APROC_AUTOTUNE ? kAtn : t == RATA_APROC_VOCODER && !first ? kVoc : NULL;
        const int    n = t == RATA_APROC_PITCH ? 5 : t == RATA_APROC_AUTOTUNE ? 4 : 3;
        if (ms) {
            int i = atoi(v) + (first ? (t == RATA_APROC_PITCH ? 2 : 1) : 0);
            rata_fx_set_value(&nd->fx, def, par, ms[i < 0 ? 0 : i >= n ? n - 1 : i]);
            return true;
        }
    }
    for (int i = 0; i < def->n_params; ++i) {
        if (strcmp(k + 3, def->params[i].key) != 0) continue;
        const RataFxParamDesc* d = &def->params[i];
        float val = d->def, lo = d->lo, hi = d->hi;
        int n = sscanf(v, "%f,%f,%f", &val, &lo, &hi);
        if (n >= 3 && d->kind == RATA_FXP_NUM) {
            /* Bounds first (kept inside the hard limits and apart), then the value */
            nd->fx.lo[i] = d->hard_lo; nd->fx.hi[i] = d->hard_hi;
            rata_fx_set_bound(&nd->fx, def, i, 0, lo);
            rata_fx_set_bound(&nd->fx, def, i, 1, hi);
        }
        if (n >= 1) rata_fx_set_value(&nd->fx, def, i, val);
        return true;
    }
    return true;   /* unknown fx_ key from another version: ignored */
}

static void save_fx(FILE* f, const RataNode* nd) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return;
    fprintf(f, "fx_on=%d\n", nd->fx.on ? 1 : 0);
    for (int i = 0; i < def->n_params; ++i) {
        fprintf(f, "fx_%s=%.4f,%.4f,%.4f\n", def->params[i].key, nd->fx.val[i], nd->fx.lo[i], nd->fx.hi[i]);
    }
    for (int c = 0; c < def->n_curves; ++c) {
        char prefix[64];
        snprintf(prefix, sizeof(prefix), "fxc_%s_", def->curves[c].key);
        save_curve(f, prefix, &nd->fx.curve[c]);
    }
}

/* ---------------------------------------------------------------------------------------------
   Load
   --------------------------------------------------------------------------------------------- */

/* Files from before these processors were table-driven: their comp_* / lim_* / eq_* / norm_* /
   gain_* keys become the table's values (the old compressor had a fixed 2 dB knee, the old limiter
   no lookahead, the old normalizer followed the peak at the speeds written here) */
static void legacy_dynamics_to_fx(RataNode* nd) {
    if (nd->kind != RATA_NODE_AUDIO_PROC) return;
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return;
    if (nd->proc_type == RATA_APROC_COMPRESSOR) {
        nd->fx.on = nd->comp_on;
        rata_fx_set_value(&nd->fx, def, RATA_CMP_THRESH,  nd->comp_thresh_db);
        rata_fx_set_value(&nd->fx, def, RATA_CMP_RATIO,   nd->comp_ratio);
        rata_fx_set_value(&nd->fx, def, RATA_CMP_KNEE,    2.0f);
        rata_fx_set_value(&nd->fx, def, RATA_CMP_ATTACK,  nd->comp_attack_ms);
        rata_fx_set_value(&nd->fx, def, RATA_CMP_RELEASE, nd->comp_release_ms);
        rata_fx_set_value(&nd->fx, def, RATA_CMP_MAKEUP,  nd->comp_makeup_db);
        rata_fx_set_value(&nd->fx, def, RATA_CMP_MIX,     nd->comp_mix * 100.0f);
    } else if (nd->proc_type == RATA_APROC_LIMITER) {
        nd->fx.on = nd->lim_on;
        rata_fx_set_value(&nd->fx, def, RATA_LIM_CEILING,   nd->lim_ceiling_db);
        rata_fx_set_value(&nd->fx, def, RATA_LIM_RELEASE,   nd->lim_release_ms);
        rata_fx_set_value(&nd->fx, def, RATA_LIM_LOOKAHEAD, 0.0f);
        rata_fx_set_value(&nd->fx, def, RATA_LIM_TRUE_PEAK, 0.0f);
    } else if (nd->proc_type == RATA_APROC_EQ) {
        nd->fx.on = nd->eq.enabled;
        nd->fx.curve[RATA_EQ_C_DRAWN] = nd->eq;
        nd->fx.curve[RATA_EQ_C_DRAWN].enabled = true;
        nd->fx.curve[RATA_EQ_C_DRAWN].mix = 1.0f;
        rata_fx_set_value(&nd->fx, def, RATA_EQ_MIX, nd->eq.mix * 100.0f);
    } else if (nd->proc_type == RATA_APROC_NORMALIZE) {
        nd->fx.on = nd->norm_on;
        rata_fx_set_bound(&nd->fx, def, RATA_NRM_TARGET, 0, nd->norm_min_db);
        rata_fx_set_bound(&nd->fx, def, RATA_NRM_TARGET, 1, nd->norm_max_db);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_TARGET,   nd->norm_target_db);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_MEASURE,  (float)RATA_NRMM_PEAK);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_WINDOW,   120.0f);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_RISE,     60.0f);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_FALL,     240.0f);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_MAX_GAIN, 24.0f);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_MAX_CUT,  34.0f);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_GATE,     -55.0f);
        rata_fx_set_value(&nd->fx, def, RATA_NRM_CEILING,  -0.1f);
    } else if (nd->proc_type == RATA_APROC_GAIN) {
        nd->fx.on = nd->gain_on;
        rata_fx_set_bound(&nd->fx, def, RATA_GAI_LEVEL, 0, nd->gain_min_db);
        rata_fx_set_bound(&nd->fx, def, RATA_GAI_LEVEL, 1, nd->gain_max_db);
        rata_fx_set_value(&nd->fx, def, RATA_GAI_LEVEL, nd->gain_db);
    }
}

/* The keys of the first Pitch. Its limits can be missing (presets): the value moves them. */
static bool load_old_pitch_key(RataNode* nd, const char* k, const char* v) {
    if (strncmp(k, "pitch_", 6) != 0) return false;
    if (nd->kind != RATA_NODE_AUDIO_PROC || nd->proc_type != RATA_APROC_PITCH) return true;
    const RataFxDef* def = rata_node_fx_def(nd);
    float x = (float)atof(v);
    if (!def || !isfinite(x)) return true;
    if      (strcmp(k, "pitch_on") == 0)     nd->fx.on = parse_bool(v);
    else if (strcmp(k, "pitch_st") == 0)     rata_fx_set_value(&nd->fx, def, RATA_PTX_SHIFT, x);
    else if (strcmp(k, "pitch_min_st") == 0) rata_fx_set_bound(&nd->fx, def, RATA_PTX_SHIFT, 0, x);
    else if (strcmp(k, "pitch_max_st") == 0) rata_fx_set_bound(&nd->fx, def, RATA_PTX_SHIFT, 1, x);
    else if (strcmp(k, "pitch_mix") == 0)    rata_fx_set_value(&nd->fx, def, RATA_PTX_MIX, parse_mix_val(v) * 100.0f);
    return true;
}

/* The keys of the first Auto-Tune. Strictness was one control for how far, how fast and how steady,
   and it went to the octave that was played. */
static bool load_old_autotune_key(RataNode* nd, const char* k, const char* v) {
    bool on = strcmp(k, "at_on") == 0, strict = strcmp(k, "at_strictness") == 0;
    if (!on && !strict && strcmp(k, "at_mix") != 0) return false;
    if (nd->kind != RATA_NODE_AUDIO_PROC || nd->proc_type != RATA_APROC_AUTOTUNE) return true;
    const RataFxDef* def = rata_node_fx_def(nd);
    if (on) nd->fx.on = parse_bool(v);
    else if (strict) {
        float s = parse_clamped(v, 0.0f, 1.0f, 0.8f);
        rata_fx_set_value(&nd->fx, def, RATA_ATN_TUNE,   fminf(s * 125.0f, 100.0f));
        rata_fx_set_value(&nd->fx, def, RATA_ATN_STEADY, fmaxf((s - 0.6f) * 250.0f, 0.0f));
        rata_fx_set_value(&nd->fx, def, RATA_ATN_SPEED,  (1.0f - s) * 200.0f);
        rata_fx_set_value(&nd->fx, def, RATA_ATN_OCTAVE, 0.0f);
    } else rata_fx_set_value(&nd->fx, def, RATA_ATN_MIX, parse_mix_val(v) * 100.0f);
    return true;
}

static void load_node_key_inner(RataNode* nd, const char* k, const char* v);

static RataOwner parse_owner(const char* v) {
    char* e = NULL;
    RataOwner o;
    o.ip = (uint32_t)strtoul(v, &e, 10);
    o.no = e && *e == ',' ? (uint32_t)strtoul(e + 1, NULL, 10) : 0u;
    return o;
}

/* A bus, with its name and id apart. In a preset the nodes of the bus carry it. */
static void save_bus_keys(FILE* f, const RataBus* b, const char* pre) {
    fprintf(f, "%sch_to=%u\n%sch_from=%u\n", pre, (unsigned)b->ch_to, pre, (unsigned)b->ch_from);
    if (b->exclusive) fprintf(f, "%sexclusive=1\n", pre);
    if (b->format)    fprintf(f, "%sformat=%u\n", pre, (unsigned)b->format);
    if (b->buffer)    fprintf(f, "%sbuffer=%u\n", pre, (unsigned)b->buffer);
    if (b->rate_lock) fprintf(f, "%srate_lock=1\n", pre);
    if (b->names)     fprintf(f, "%snames=1\n", pre);
    if (b->owner.ip)  fprintf(f, "%sowner=%u,%u\n", pre, (unsigned)b->owner.ip, (unsigned)b->owner.no);
    if (b->win_id)    fprintf(f, "%swin_id=%u\n", pre, (unsigned)b->win_id);
}

static void load_bus_key(RataBus* b, const char* k, const char* v) {
    int n = atoi(v), ch = n < 1 ? 1 : n > RATA_BUS_CH ? RATA_BUS_CH : n;
    if      (strcmp(k, "ch_to") == 0)     b->ch_to = (uint16_t)ch;
    else if (strcmp(k, "ch_from") == 0)   b->ch_from = (uint16_t)ch;
    else if (strcmp(k, "routing") == 0 || strcmp(k, "mono") == 0) b->ch_to = b->ch_from = n == 1 ? 1 : 2;      /* older versions */
    else if (strcmp(k, "exclusive") == 0) b->exclusive = n != 0;
    else if (strcmp(k, "format") == 0)    b->format = (uint8_t)(n >= 0 && n <= 2 ? n : 0);
    else if (strcmp(k, "buffer") == 0)    b->buffer = (uint16_t)(n >= 32 && n <= 2048 ? n & ~31 : 0);
    else if (strcmp(k, "rate_lock") == 0) b->rate_lock = n != 0;
    else if (strcmp(k, "names") == 0)     b->names = n != 0;
    else if (strcmp(k, "owner") == 0)     b->owner = parse_owner(v);
    else if (strcmp(k, "win_id") == 0)    b->win_id = (uint32_t)strtoul(v, NULL, 10);
}

static void load_node_key(RataNode* nd, const char* k, const char* v) {
    load_node_key_inner(nd, k, v);
    if (strncmp(k, "comp_", 5) == 0 || strncmp(k, "lim_", 4) == 0 || strncmp(k, "eq_", 3) == 0 ||
        strncmp(k, "norm_", 5) == 0 || strncmp(k, "gain_", 5) == 0) legacy_dynamics_to_fx(nd);
}

static void load_node_key_inner(RataNode* nd, const char* k, const char* v) {
    if (strcmp(k, "kind") == 0) {
        int kd = atoi(v);
        nd->kind = (kd >= 0 && kd < RATA_NODE_KIND_COUNT) ? (RataNodeKind)kd : RATA_NODE_INPUT;
        rata_node_init_defaults(nd);
        nd->scr_filter = RATA_SCALER_BILINEAR;   /* files without the key */
    } else if (strcmp(k, "proc_type") == 0) {
        nd->proc_type = atoi(v);
        int cnt = (nd->kind == RATA_NODE_VIDEO_PROC) ? RATA_VPROC_COUNT : RATA_APROC_COUNT;
        if (nd->proc_type < 0 || nd->proc_type >= cnt) nd->proc_type = 0;
        if (nd->kind == RATA_NODE_AUDIO_PROC && nd->proc_type == RATA_APROC_PITCH_OLD) nd->proc_type = RATA_APROC_PITCH;
        rata_node_init_defaults(nd);
    }
    else if (strcmp(k, "name") == 0)        snprintf(nd->name, sizeof(nd->name), "%s", strcmp(v, "Pitch Experimental") == 0 ? "Pitch" : v);   /* its name before */
    else if (strcmp(k, "dev_id") == 0)      { utf8_to_wide(v, nd->dev_id, 256); rata_node_source_defaults(nd); }
    else if (strcmp(k, "bus_id") == 0)      nd->bus_id = (uint32_t)atoi(v);
    else if (strcmp(k, "layout_id") == 0)   nd->layout_id = (uint32_t)atoi(v);
    else if (strcmp(k, "muted") == 0)       nd->muted = parse_bool(v);
    else if (strcmp(k, "bypass") == 0)      nd->bypass = parse_bool(v);
    else if (strcmp(k, "advised") == 0)     nd->advised = parse_bool(v);
    else if (strcmp(k, "x") == 0)           nd->x = (float)atof(v);
    else if (strcmp(k, "y") == 0)           nd->y = (float)atof(v);
    else if (strcmp(k, "w") == 0)           { float w = (float)atof(v); if (w >= 80.0f) nd->w = w; }
    else if (strcmp(k, "h") == 0)           { float h = (float)atof(v); if (h >= 40.0f) nd->h = h; }
    /* WASAPI stream */
    else if (strcmp(k, "audio_mode") == 0)  nd->audio_mode = (atoi(v) == 1) ? RATA_MODE_EXCLUSIVE : RATA_MODE_SHARED;
    else if (strcmp(k, "buf_samples") == 0) { uint32_t bs = (uint32_t)atoi(v); if (bs >= 32u && bs <= 1024u) nd->buf_samples = bs; }
    else if (strcmp(k, "sample_rate") == 0) { uint32_t sr = (uint32_t)atoi(v); nd->sample_rate = (sr >= 8000u && sr <= 384000u) ? sr : 0u; }
    /* Tuner */
    else if (strcmp(k, "tuner_on") == 0)       nd->tuner_on = parse_bool(v);
    else if (strcmp(k, "tuner_ref") == 0)      nd->tuner_ref = parse_clamped(v, 390.0f, 494.0f, 440.0f);
    /* Auto-Tune and Vocoder: their notes */
    else if (strcmp(k, "at_mode") == 0)        { int am = atoi(v); rata_node_set_at_mode(nd, (am >= 0 && am < RATA_AT_MODE_COUNT) ? (RataAtMode)am : RATA_AT_CHROMATIC); }
    else if (strcmp(k, "at_key") == 0)         { int ak = atoi(v) % 12; if (ak < 0) ak += 12; nd->at_key = ak; }
    else if (strcmp(k, "at_scale") == 0)       { int sc = atoi(v); if (sc >= 0 && sc < RATA_SCALE_COUNT) nd->at_scale = (RataAtScale)sc; }
    else if (strcmp(k, "at_mask") == 0)        { uint32_t m = (uint32_t)atoi(v) & 0x0FFFu; nd->at_note_mask = (m != 0u) ? (uint16_t)m : 0x0FFFu; }
    else if (strcmp(k, "at_midi_path") == 0)   utf8_to_wide(v, nd->at_midi_path, 260);
    else if (strcmp(k, "at_midi_trig") == 0)   nd->at_midi_trig_db = parse_clamped(v, -60.0f, 0.0f, -40.0f);
    else if (strcmp(k, "at_midi_wait") == 0)   nd->at_midi_wait_s = parse_clamped(v, 0.05f, 5.0f, 1.0f);
    else if (strcmp(k, "at_midi_in") == 0)     snprintf(nd->at_midi_in_name, sizeof(nd->at_midi_in_name), "%s", v);
    else if (strcmp(k, "enh_off") == 0)     nd->enh_off = atoi(v) != 0;
    else if (strcmp(k, "med_once") == 0)    nd->med_once = atoi(v) != 0;
    else if (strcmp(k, "med_stop") == 0)    nd->med.stop = atoi(v) != 0;
    else if (strcmp(k, "med_in") == 0)      nd->med_in = (float)atof(v);
    else if (strcmp(k, "med_out") == 0)     nd->med_out = (float)atof(v);
    else if (strcmp(k, "hidden") == 0)      nd->hidden = atoi(v) != 0;
    else if (strcmp(k, "mute_by") == 0) {
        unsigned a = 0, b = 0, c = 0, d = 0;
        if (sscanf(v, "%u,%u,%u,%u", &a, &b, &c, &d) == 4 && a < RATA_TRIG_COUNT && b < 256u && c < 65536u) nd->mute_by = (RataTrigger){ (uint8_t)a, (uint8_t)b, (uint16_t)c, d };
    }
    else if (strcmp(k, "mute_while") == 0)  nd->mute_while = atoi(v) != 0;
    else if (strcmp(k, "mute_own") == 0)    nd->mute_own = parse_owner(v);
    else if (strcmp(k, "owner") == 0)       nd->owner = parse_owner(v);
    else if (strcmp(k, "ch_pair") == 0)     { int cp = atoi(v); nd->ch_pair = (uint8_t)(cp >= 0 && cp <= 64 ? cp : 0); }
    else if (strcmp(k, "at_midi_ch") == 0)  { int mc = atoi(v); nd->at_midi_ch = (uint8_t)(mc >= 0 && mc <= 16 ? mc : 0); }
    else if (strcmp(k, "at_kbd_oct") == 0)     { int oc = atoi(v); if (oc < -2) oc = -2; if (oc > 2) oc = 2; nd->at_kbd_oct = oc; }
    /* Vibrato */
    else if (strcmp(k, "vib_on") == 0)         nd->vib_on = parse_bool(v);
    else if (strcmp(k, "vib_min") == 0)        nd->vib_min_st = parse_clamped(v, -24.0f, 24.0f, -1.0f);
    else if (strcmp(k, "vib_max") == 0)        nd->vib_max_st = parse_clamped(v, -24.0f, 24.0f, 1.0f);
    else if (strcmp(k, "vib_unit") == 0)       nd->vib_rate_unit = (atoi(v) == 1) ? RATA_VIB_BPM : RATA_VIB_MS;
    else if (strcmp(k, "vib_ms") == 0)         nd->vib_rate_ms = parse_clamped(v, 20.0f, 5000.0f, 200.0f);
    else if (strcmp(k, "vib_bpm") == 0)        nd->vib_rate_bpm = parse_clamped(v, 20.0f, 300.0f, 120.0f);
    else if (strcmp(k, "vib_trig_on") == 0)    nd->vib_trig_on = parse_bool(v);
    else if (strcmp(k, "vib_trig") == 0)       nd->vib_trig_db = parse_clamped(v, -60.0f, 0.0f, -40.0f);
    else if (strcmp(k, "vib_wait") == 0)       nd->vib_wait_s = parse_clamped(v, 0.05f, 5.0f, 1.0f);
    else if (strcmp(k, "vib_mix") == 0)        nd->vib_mix = parse_mix_val(v);
    else if (strcmp(k, "vib_delay") == 0)      nd->vib_delay_ms = parse_clamped(v, 0.5f, 40.0f, 3.0f);
    /* Pitch, Auto-Tune */
    else if (load_old_pitch_key(nd, k, v)) {}
    else if (load_old_autotune_key(nd, k, v)) {}
    /* EQ */
    else if (parse_curve_key(&nd->eq, "eq_", k, v, false)) {}
    else if (load_fx_key(nd, k, v)) {}
    /* Compressor */
    else if (strcmp(k, "comp_on") == 0)        nd->comp_on = parse_bool(v);
    else if (strcmp(k, "comp_thresh") == 0)    nd->comp_thresh_db = (float)atof(v);
    else if (strcmp(k, "comp_ratio") == 0)     nd->comp_ratio = parse_clamped(v, 1.0f, 30.0f, 4.0f);
    else if (strcmp(k, "comp_att") == 0)       nd->comp_attack_ms = parse_clamped(v, 0.2f, 1000.0f, 10.0f);
    else if (strcmp(k, "comp_rel") == 0)       nd->comp_release_ms = parse_clamped(v, 5.0f, 5000.0f, 120.0f);
    else if (strcmp(k, "comp_makeup") == 0)    nd->comp_makeup_db = (float)atof(v);
    else if (strcmp(k, "comp_mix") == 0)       nd->comp_mix = parse_mix_val(v);
    /* Limiter */
    else if (strcmp(k, "lim_on") == 0)         nd->lim_on = parse_bool(v);
    else if (strcmp(k, "lim_ceil") == 0)       nd->lim_ceiling_db = (float)atof(v);
    else if (strcmp(k, "lim_rel") == 0)        nd->lim_release_ms = parse_clamped(v, 2.0f, 5000.0f, 60.0f);
    else if (strcmp(k, "lim_mix") == 0)        nd->lim_mix = parse_mix_val(v);
    /* Normalize */
    else if (strcmp(k, "norm_on") == 0)        nd->norm_on = parse_bool(v);
    else if (strcmp(k, "norm_target_db") == 0) nd->norm_target_db = (float)atof(v);
    else if (strcmp(k, "norm_min_db") == 0)    nd->norm_min_db = (float)atof(v);
    else if (strcmp(k, "norm_max_db") == 0)    nd->norm_max_db = (float)atof(v);
    /* Gain */
    else if (strcmp(k, "gain_on") == 0)        nd->gain_on = parse_bool(v);
    else if (strcmp(k, "gain_db") == 0)        nd->gain_db = (float)atof(v);
    else if (strcmp(k, "gain_min_db") == 0)    nd->gain_min_db = (float)atof(v);
    else if (strcmp(k, "gain_max_db") == 0)    nd->gain_max_db = (float)atof(v);
    /* Video frame */
    else if (strcmp(k, "scr_res") == 0)        { int r = atoi(v); if (r >= 0 && r < RATA_SCR_RES_COUNT) nd->scr_res = (RataScreenResPreset)r; }
    else if (strcmp(k, "scr_w") == 0)          { uint32_t sw = (uint32_t)atoi(v); if (sw >= 16u && sw <= 7680u) nd->scr_w = sw & ~1u; }
    else if (strcmp(k, "scr_h") == 0)          { uint32_t sh = (uint32_t)atoi(v); if (sh >= 16u && sh <= 4320u) nd->scr_h = sh & ~1u; }
    else if (strcmp(k, "scr_aspect") == 0)     { int a = atoi(v); if (a >= 0 && a < RATA_ASP_COUNT) nd->scr_aspect = (RataScreenAspect)a; }
    else if (strcmp(k, "scr_fit") == 0)        { int ft = atoi(v); if (ft >= 0 && ft < RATA_SCR_FIT_CNT) nd->scr_fit = (RataScreenFit)ft; }
    else if (strcmp(k, "scr_filter") == 0)     { int x = atoi(v); if (x >= 0 && x < RATA_SCALER_COUNT) nd->scr_filter = (uint8_t)x; }
    else if (strcmp(k, "scr_fps") == 0)        { uint32_t fp = (uint32_t)atoi(v); if (fp >= 5u && fp <= 240u) nd->scr_fps = fp; }
    else if (strcmp(k, "scr_fps_den") == 0)    nd->scr_fps_den = (atoi(v) == 1001) ? 1001 : 1;
    else if (strcmp(k, "scr_fps_lock") == 0)   nd->scr_fps_lock = parse_bool(v);
    else if (strcmp(k, "scr_bitrate") == 0)    { uint32_t br = (uint32_t)atoi(v); if (br <= 500000u) nd->scr_bitrate_kbps = br; }
    else if (strcmp(k, "scr_cursor") == 0)     nd->scr_cursor = parse_bool(v);
    else if (strcmp(k, "scr_crop_x") == 0)     { float c = (float)atof(v); if (c >= 0.0f && c <= 0.95f) nd->scr_crop_x = c; }
    else if (strcmp(k, "scr_crop_y") == 0)     { float c = (float)atof(v); if (c >= 0.0f && c <= 0.95f) nd->scr_crop_y = c; }
    else if (strcmp(k, "scr_crop_w") == 0)     { float c = (float)atof(v); if (c >= 0.05f && c <= 1.0f) nd->scr_crop_w = c; }
    else if (strcmp(k, "scr_crop_h") == 0)     { float c = (float)atof(v); if (c >= 0.05f && c <= 1.0f) nd->scr_crop_h = c; }
    else if (strcmp(k, "scr_crop_lock_ar") == 0) nd->scr_crop_lock_ar = parse_bool(v);
    else if (strcmp(k, "scr_crop_aspect") == 0)  { int a = atoi(v); if (a >= 0 && a < RATA_ASP_COUNT) nd->scr_crop_aspect = (RataScreenAspect)a; }
    else if (strcmp(k, "scr_rotate") == 0)     { float r = (float)atof(v); if (r >= -180.0f && r <= 180.0f) nd->scr_rotate = r; }
    else if (strcmp(k, "scr_flip_h") == 0)     nd->scr_flip_h = parse_bool(v);
    else if (strcmp(k, "scr_flip_v") == 0)     nd->scr_flip_v = parse_bool(v);
    else if (strcmp(k, "lay_fade_ms") == 0)    { int ms = atoi(v); nd->lay_fade_ms = (uint16_t)(ms < 0 ? 0 : (ms > 2000 ? 2000 : ms)); }
    else if (strcmp(k, "lay_trans") == 0)      { int x = atoi(v); if (x >= 0 && x < RATA_TRANS_COUNT) nd->lay_trans = (uint8_t)x; }
    else if (strcmp(k, "lay_trans_variant") == 0) nd->lay_trans_variant = parse_bool(v);
    /* Video processors */
    else if (strcmp(k, "vc_lut") == 0)         utf8_to_wide(v, nd->vc_lut_path, 260);
    else if (strcmp(k, "vp_hsl_on") == 0)      nd->vp_hsl_on = parse_bool(v);
    else if (strcmp(k, "vp_hue") == 0)         nd->vp_hue = parse_clamped(v, -180.0f, 180.0f, 0.0f);
    else if (strcmp(k, "vp_sat") == 0)         nd->vp_sat = parse_clamped(v, -100.0f, 100.0f, 0.0f);
    else if (strcmp(k, "vp_light") == 0)       nd->vp_light = parse_clamped(v, -100.0f, 100.0f, 0.0f);
    else if (parse_curve_key(&nd->vp_curve, "vp_curve_", k, v, true)) {}
    /* Encoders */
    else if (strcmp(k, "venc_codec") == 0)     { int c = atoi(v); nd->venc_codec = (c >= 0 && c < RATA_VCODEC_COUNT) ? (RataVideoCodec)c : RATA_VCODEC_H264; }
    else if (strcmp(k, "aenc_codec") == 0)     { int c = atoi(v); nd->aenc_codec = (c >= 0 && c < RATA_ACODEC_COUNT) ? (RataAudioCodec)c : RATA_ACODEC_AAC; }
    else if (strcmp(k, "aenc_sr") == 0)        { uint32_t sr = (uint32_t)atoi(v); if (sr >= 8000u && sr <= 192000u) nd->aenc_sample_rate = sr; }
    else if (strcmp(k, "aenc_kbps") == 0)      { uint32_t kb = (uint32_t)atoi(v); if (kb >= 32u && kb <= 512u) nd->aenc_bitrate_kbps = kb; }
    else if (strcmp(k, "aenc_bits") == 0)      { uint32_t b = (uint32_t)atoi(v); nd->aenc_fmt = (b == 24u) ? 1u : 0u; }   /* older files */
    else if (strcmp(k, "aenc_fmt") == 0)       { int c = atoi(v); if (c >= 0 && c < 5) nd->aenc_fmt = (uint8_t)c; }
    else if (strcmp(k, "aenc_dither") == 0)    { int c = atoi(v); if (c >= 0 && c < 3) nd->aenc_dither = (uint8_t)c; }
    else if (strcmp(k, "aenc_flac") == 0)      { int c = atoi(v); if (c >= 0 && c <= 8) nd->aenc_flac_level = (uint8_t)c; }
    else if (strcmp(k, "venc_jpeg_q") == 0)    { int c = atoi(v); if (c >= 1 && c <= 100) nd->venc_jpeg_q = (uint8_t)c; }
    else if (strcmp(k, "venc_jpeg_sub") == 0)  { int c = atoi(v); if (c >= 0 && c < 3) nd->venc_jpeg_sub = (uint8_t)c; }
    else if (strcmp(k, "venc_gif_q") == 0)     { int c = atoi(v); if (c >= 1 && c <= 100) nd->venc_gif_q = (uint8_t)c; }
    else if (strcmp(k, "venc_gif_colors") == 0) { int c = atoi(v); if (c >= 2 && c <= 256) nd->venc_gif_colors = (uint16_t)c; }
    else if (strcmp(k, "venc_gif_dither") == 0) { int c = atoi(v); if (c >= 0 && c < 3) nd->venc_gif_dither = (uint8_t)c; }
    else if (strcmp(k, "venc_gif_once") == 0)  nd->venc_gif_once = atoi(v) != 0;
    else if (strcmp(k, "venc_rc") == 0)        { int c = atoi(v); if (c >= 0 && c < RATA_VENC_RC_COUNT) nd->venc_rc = (uint8_t)c; }
    else if (strcmp(k, "venc_quality") == 0)   { int c = atoi(v); if (c >= 1 && c <= 100) nd->venc_quality = (uint8_t)c; }
    else if (strcmp(k, "venc_max_kbps") == 0)  { uint32_t c = (uint32_t)atoi(v); if (c <= 800000u) nd->venc_max_kbps = c; }
    else if (strcmp(k, "venc_keyint") == 0)    { int c = atoi(v); if (c >= 0 && c <= 200) nd->venc_keyint_ds = (uint16_t)c; }
    else if (strcmp(k, "venc_bframes") == 0)   { int c = atoi(v); if (c >= 0 && c <= 3) nd->venc_bframes = (uint8_t)c; }
    else if (strcmp(k, "venc_profile") == 0)   { int c = atoi(v); if (c >= 0 && c < 3) nd->venc_profile = (uint8_t)c; }
    else if (strcmp(k, "venc_color") == 0)     { int c = atoi(v); if (c >= 0 && c < 4) nd->venc_color = (uint8_t)c; }
    else if (strcmp(k, "img_fmt") == 0)        { int c = atoi(v); if (c >= 0 && c < RATA_IMAGE_FORMAT_COUNT) nd->img_fmt = (uint8_t)c; }
    else if (strcmp(k, "img_depth") == 0)      { int c = atoi(v); if (c >= 0 && c < RATA_IMAGE_DEPTH_COUNT) nd->img_depth = (uint8_t)c; }
    else if (strcmp(k, "venc_speed") == 0)     { int c = atoi(v); if (c >= 0 && c <= 100) nd->venc_speed = (uint8_t)c; }
    else if (strcmp(k, "venc_engine") == 0)    snprintf(nd->venc_engine, sizeof(nd->venc_engine), "%s", v);
    else if (strcmp(k, "aenc_offset") == 0)    { int c = atoi(v); if (c >= -1000 && c <= 1000) nd->aenc_offset_ms = (int16_t)c; }
    /* Export */
    else if (strcmp(k, "exp_mode") == 0)       { int m = atoi(v); nd->exp_mode = (m >= 0 && m < RATA_EXPORT_MODE_COUNT) ? (RataExportMode)m : RATA_EXPORT_SPLIT; }
    else if (strcmp(k, "exp_same_dir") == 0)   nd->exp_same_dir = parse_bool(v);
    else if (strcmp(k, "exp_dir") == 0)        utf8_to_wide(v, nd->exp_dir, 260);
    else if (strcmp(k, "exp_mix_name") == 0)   snprintf(nd->exp_mix_name, sizeof(nd->exp_mix_name), "%s", v);
    else if (strcmp(k, "exp_tracks") == 0)     { int c = atoi(v); if (c >= 0 && c < RATA_TRACKS_COUNT) nd->exp_tracks = (uint8_t)c; }
    else if (strcmp(k, "exp_split_min") == 0)  { int c = atoi(v); if (c >= 0 && c <= 1440) nd->exp_split_min = (uint16_t)c; }
    else if (strcmp(k, "exp_split_mb") == 0)   { int c = atoi(v); if (c == 0 || (c >= 50 && c <= 4000000)) nd->exp_split_mb = (uint32_t)c; }
    else if (strncmp(k, "exp_file", 8) == 0) {
        /* exp_file<i>_enc / exp_file<i>_dir / exp_file<i>_name */
        int fi = atoi(k + 8);
        const char* us = strchr(k + 8, '_');
        if (fi >= 0 && fi < RATA_EXPORT_MAX_FILES && us) {
            RataExportFile* ef = &nd->exp_files[fi];
            if (strcmp(us, "_enc") == 0)       ef->enc_node = atoi(v);
            else if (strcmp(us, "_dir") == 0)  { wchar_t d[260]; utf8_to_wide(v, d, 260); ef->dir = rata_text_w(d); }
            else if (strcmp(us, "_name") == 0) { char n[RATA_EXPORT_NAME]; snprintf(n, sizeof(n), "%s", v); ef->name = rata_text(n); }
        }
    }
    /* Stream */
    else if (strcmp(k, "str_vcam") == 0)       nd->str_vcam = parse_bool(v);
    else if (strcmp(k, "str_rtmp") == 0)       nd->str_rtmp = parse_bool(v);
    else if (strcmp(k, "str_service") == 0)    { int s = atoi(v); nd->str_service = (s >= 0 && s < RATA_STREAM_SERVICE_COUNT) ? (RataStreamService)s : RATA_STREAM_CUSTOM; }
    else if (strcmp(k, "str_server") == 0)     snprintf(nd->str_server, sizeof(nd->str_server), "%s", v);
    else if (strcmp(k, "str_key") == 0)        secret_decrypt(v, nd->str_key, sizeof(nd->str_key));
    else if (strcmp(k, "str_dyn") == 0)        nd->str_dyn = parse_bool(v);
    else if (strcmp(k, "str_min_kbps") == 0)   { uint32_t c = (uint32_t)atoi(v); if (c <= 100000u) nd->str_min_kbps = c; }
    else if (strcmp(k, "str_cam_id") == 0)     { long c = atol(v); nd->str_cam_id = (c > 0 && c <= 0xFFFF) ? (uint32_t)c : 0u; }
    /* Variant membership (parked: a position that is not the active one) */
    else if (strcmp(k, "variant") == 0)        { int x = atoi(v); nd->variant = (uint8_t)((x >= 0 && x <= RATA_MAX_VARIANTS) ? x : 0); }
    else if (strcmp(k, "vpos") == 0)           { int x = atoi(v); nd->vpos = (uint8_t)((x >= 0 && x < RATA_VARIANT_MAX_POS) ? x : 0); }
    else if (strcmp(k, "parked") == 0)         nd->parked = parse_bool(v);
    else if (strcmp(k, "var_ref") == 0)        { int x = atoi(v); nd->var_ref = (uint8_t)((x >= 0 && x <= RATA_MAX_VARIANTS) ? x : 0); }
}

/* ---------------------------------------------------------------------------------------------
   Notes: text is one line in the file ("\n" and "\\" escaped)
   --------------------------------------------------------------------------------------------- */

static void write_escaped(FILE* f, const char* s) {
    for (; *s; ++s) {
        if (*s == '\\')      fputs("\\\\", f);
        else if (*s == '\n') fputs("\\n", f);
        else if (*s != '\r') fputc(*s, f);
    }
}

static void unescape_into(const char* v, char* out, size_t cap) {
    size_t n = 0;
    for (; *v && n + 1 < cap; ++v) {
        if (*v == '\\' && v[1] == 'n')       { out[n++] = '\n'; ++v; }
        else if (*v == '\\' && v[1] == '\\') { out[n++] = '\\'; ++v; }
        else out[n++] = *v;
    }
    /* never end inside a UTF-8 sequence */
    while (n > 0 && ((unsigned char)out[n - 1] & 0xC0u) == 0x80u) {
        size_t s = n - 1;
        while (s > 0 && ((unsigned char)out[s] & 0xC0u) == 0x80u) --s;
        unsigned char lead = (unsigned char)out[s];
        size_t need = (lead >= 0xF0u) ? 4u : (lead >= 0xE0u) ? 3u : (lead >= 0xC0u) ? 2u : 1u;
        if (n - s >= need) break;
        n = s;
    }
    out[n] = '\0';
}

static void save_note(FILE* f, int i, const RataNote* n, int node, float ox, float oy) {
    fprintf(f, "[note %d]\nkind=%d\nnode=%d\ncolor=%d\n", i, (int)n->kind, node, (int)n->color);
    if (n->kind == RATA_NOTE_PARAM) fprintf(f, "key=%s\n", n->key);
    if (n->kind == RATA_NOTE_MAP) fprintf(f, "x=%.1f\ny=%.1f\nw=%.1f\nh=%.1f\n", n->x - ox, n->y - oy, n->w, n->h);
    if (n->kind == RATA_NOTE_MAP && n->variant) {
        fprintf(f, "variant=%u\nvpos=%u\n", (unsigned)n->variant, (unsigned)n->vpos);
        if (n->parked) fputs("parked=1\n", f);
    }
    if (n->title[0]) {
        fputs("title=", f);
        write_escaped(f, n->title);
        fputc('\n', f);
    }
    fputs("text=", f);
    write_escaped(f, n->text);
    fputc('\n', f);
}

static void load_note_key(RataNote* n, const char* k, const char* v) {
    if (strcmp(k, "kind") == 0)       { int kd = atoi(v); n->kind = (uint8_t)((kd >= 0 && kd <= RATA_NOTE_PARAM) ? kd : RATA_NOTE_MAP); }
    else if (strcmp(k, "node") == 0)  n->node = atoi(v);
    else if (strcmp(k, "color") == 0) { int c = atoi(v); n->color = (uint8_t)((c >= 0 && c < RATA_NOTE_COLORS) ? c : 0); }
    else if (strcmp(k, "key") == 0)   snprintf(n->key, sizeof(n->key), "%s", v);
    else if (strcmp(k, "x") == 0)     n->x = (float)atof(v);
    else if (strcmp(k, "y") == 0)     n->y = (float)atof(v);
    else if (strcmp(k, "w") == 0)     { float w = (float)atof(v); if (w >= 80.0f && w <= 2000.0f) n->w = w; }
    else if (strcmp(k, "h") == 0)     { float h = (float)atof(v); if (h >= 50.0f && h <= 2000.0f) n->h = h; }
    else if (strcmp(k, "title") == 0) unescape_into(v, n->title, sizeof(n->title));
    else if (strcmp(k, "text") == 0)  unescape_into(v, n->text, sizeof(n->text));
    else if (strcmp(k, "variant") == 0) { int x = atoi(v); n->variant = (uint8_t)((x >= 0 && x <= RATA_MAX_VARIANTS) ? x : 0); }
    else if (strcmp(k, "vpos") == 0)    { int x = atoi(v); n->vpos = (uint8_t)((x >= 0 && x < RATA_VARIANT_MAX_POS) ? x : 0); }
    else if (strcmp(k, "parked") == 0)  n->parked = parse_bool(v);
}

static void note_init(RataNote* n) {
    memset(n, 0, sizeof(*n));
    n->used = true;
    n->node = -1;
    n->w    = 200.0f;
    n->h    = 130.0f;
}

/* Notes whose node is gone (or never loaded) are dropped */
static void prune_notes(RataAppState* st) {
    for (int i = 0; i < rata_top.notes; ++i) {
        RataNote* n = &st->notes[i];
        if (!n->used || n->kind == RATA_NOTE_MAP) continue;
        if (n->node < 0 || n->node >= RATA_MAX_NODES || (!st->nodes[n->node].used && !st->nodes[n->node].parked)) n->used = false;
    }
}

static void load_wire_key(RataWire* wr, const char* k, const char* v) {
    if (strcmp(k, "src") == 0)               wr->src_node = atoi(v);
    else if (strcmp(k, "sp") == 0)           wr->src_pin  = atoi(v);
    else if (strcmp(k, "dst") == 0)          wr->dst_node = atoi(v);
    else if (strcmp(k, "dp") == 0)           wr->dst_pin  = atoi(v);
    else if (strcmp(k, "muted") == 0)        wr->muted    = parse_bool(v);
    else if (strcmp(k, "vid_x") == 0)        wr->vid_x    = (float)atof(v);
    else if (strcmp(k, "vid_y") == 0)        wr->vid_y    = (float)atof(v);
    else if (strcmp(k, "vid_w") == 0)        { float vw = (float)atof(v); if (vw >= 0.05f && vw <= 4.0f) wr->vid_w = vw; }
    else if (strcmp(k, "vid_h") == 0)        { float vh = (float)atof(v); if (vh >= 0.05f && vh <= 4.0f) wr->vid_h = vh; }
    else if (strcmp(k, "vid_black") == 0)    wr->vid_black  = parse_bool(v);
    else if (strcmp(k, "vid_hidden") == 0)   wr->vid_hidden = parse_bool(v);
    else if (strcmp(k, "vid_z") == 0)        wr->vid_z      = atoi(v);
    else if (strcmp(k, "vid_aspect") == 0)   { int a = atoi(v); if (a >= 0 && a < RATA_ASP_COUNT) wr->vid_aspect = (RataScreenAspect)a; }
    else if (strcmp(k, "vid_fit") == 0)      { int ft = atoi(v); if (ft >= 0 && ft < RATA_SCR_FIT_CNT) wr->vid_fit = (RataScreenFit)ft; }
    else if (strcmp(k, "vid_lock_pos") == 0) wr->vid_lock_pos = parse_bool(v);
    else if (strcmp(k, "vid_lock_ar") == 0)  wr->vid_lock_ar  = parse_bool(v);
    else if (strcmp(k, "vid_opacity") == 0)  { float o = (float)atof(v); wr->vid_transp = (o >= 0.0f && o <= 1.0f) ? 1.0f - o : 0.0f; }
    else if (strcmp(k, "vid_filter") == 0)   { int x = atoi(v); if (x >= 0 && x < RATA_SCALER_COUNT) wr->vid_filter = (uint8_t)x; }
    else if (strcmp(k, "vid_blend") == 0)    { int x = atoi(v); if (x >= 0 && x < RATA_BLEND_COUNT) wr->vid_blend = (uint8_t)x; }
    else if (strcmp(k, "vid_hotkey") == 0)   { int h = atoi(v); if (h > 0 && h <= 0x7FFF) wr->vid_hotkey = (uint16_t)h; }
    else if (strcmp(k, "variant") == 0)      { int x = atoi(v); wr->variant = (uint8_t)((x >= 0 && x <= RATA_MAX_VARIANTS) ? x : 0); }
    else if (strcmp(k, "vpos") == 0)         { int x = atoi(v); wr->vpos = (uint8_t)((x >= 0 && x < RATA_VARIANT_MAX_POS) ? x : 0); }
    else if (strcmp(k, "parked") == 0)       wr->parked = parse_bool(v);
}

/* ---------------------------------------------------------------------------------------------
   Variants: [variant i] boxes and [pwire i] port wires (props as wire keys)
   --------------------------------------------------------------------------------------------- */

static void variant_init(RataVariant* va) {
    memset(va, 0, sizeof(*va));
    va->used  = true;
    va->n_pos = 1;
}

static void load_variant_key(RataVariant* va, const char* k, const char* v) {
    if (strcmp(k, "id") == 0)           va->id = (uint32_t)atoi(v);
    else if (strcmp(k, "name") == 0)    snprintf(va->name, sizeof(va->name), "%s", v);
    else if (strcmp(k, "n_pos") == 0)   { int n = atoi(v); va->n_pos = (uint8_t)((n >= 1 && n <= RATA_VARIANT_MAX_POS) ? n : 1); }
    else if (strcmp(k, "active") == 0)  { int a = atoi(v); va->active = (uint8_t)((a >= 0 && a < RATA_VARIANT_MAX_POS) ? a : 0); }
    else if (strcmp(k, "view_zoom") == 0) { float z = (float)atof(v); va->view_zoom = (z >= RATA_ZOOM_MIN && z <= RATA_ZOOM_MAX) ? z : 0.0f; }
    else if (strcmp(k, "view_x") == 0)    va->view_pan_x = (float)atof(v);
    else if (strcmp(k, "view_y") == 0)    va->view_pan_y = (float)atof(v);
    else if (strncmp(k, "hk", 2) == 0)  { int p = atoi(k + 2), h = atoi(v); if (p >= 0 && p < RATA_VARIANT_MAX_POS && h > 0 && h <= 0x7FFF) va->hotkey[p] = (uint16_t)h; }
    else if (strncmp(k, "pn", 2) == 0)  { int p = atoi(k + 2); if (p >= 0 && p < RATA_VARIANT_MAX_POS) snprintf(va->pos_name[p], sizeof(va->pos_name[p]), "%s", v); }
}

/* Presets leave out the view: the inside lands elsewhere and is fitted when it opens */
static void save_variant(FILE* f, int i, const RataVariant* va, bool view) {
    fprintf(f, "[variant %d]\nid=%u\nname=%s\nn_pos=%u\nactive=%u\n", i, (unsigned)va->id, va->name,
            (unsigned)va->n_pos, (unsigned)va->active);
    if (view && va->view_zoom > 0.0f)
        fprintf(f, "view_zoom=%.4f\nview_x=%.2f\nview_y=%.2f\n", va->view_zoom, va->view_pan_x, va->view_pan_y);
    for (int p = 0; p < va->n_pos && p < RATA_VARIANT_MAX_POS; ++p) {
        if (va->hotkey[p])      fprintf(f, "hk%d=%u\n", p, (unsigned)va->hotkey[p]);
        if (va->pos_name[p][0]) fprintf(f, "pn%d=%s\n", p, va->pos_name[p]);
    }
}

static void pwire_init(RataPortWire* p) {
    memset(p, 0, sizeof(*p));
    p->used           = true;
    p->props.vid_w    = 1.0f;
    p->props.vid_h    = 1.0f;
    p->props.vid_aspect = RATA_ASP_FREE;
    p->props.vid_filter = RATA_SCALER_BILINEAR;
    p->props.pw_owner = -1;
}

static void load_pwire_key(RataPortWire* p, const char* k, const char* v) {
    if (strcmp(k, "variant") == 0)       { int x = atoi(v); p->variant = (uint8_t)((x >= 0 && x < RATA_MAX_VARIANTS) ? x : 0); }
    else if (strcmp(k, "pos") == 0)      { int x = atoi(v); p->pos = (uint8_t)((x >= 0 && x < RATA_VARIANT_MAX_POS) ? x : 0); }
    else if (strcmp(k, "side") == 0)     p->side = (uint8_t)(atoi(v) ? 1 : 0);
    else if (strcmp(k, "inner") == 0)    p->inner = parse_bool(v);
    else if (strcmp(k, "pin") == 0)      { int x = atoi(v); p->port_pin = (uint8_t)((x >= 0 && x < RATA_VPORT_PINS) ? x : 0); }
    else if (strcmp(k, "node") == 0)     p->node = atoi(v);
    else if (strcmp(k, "node_pin") == 0) p->node_pin = atoi(v);
    else                                 load_wire_key(&p->props, k, v);
}

static void load_view_key(RataAppState* st, const char* k, const char* v, int* version) {
    RataViewConfig* cfg = &st->cfg;
    if (strcmp(k, "config_version") == 0)      *version = atoi(v);
    else if (strcmp(k, "theme") == 0)          cfg->theme = (atoi(v) == 1) ? RATA_THEME_LIGHT : RATA_THEME_DARK;
    else if (strcmp(k, "buffer_samples") == 0) cfg->buffer_samples = (uint32_t)atoi(v);
    else if (strcmp(k, "audio_mode") == 0)     cfg->audio_mode = (atoi(v) == 1) ? RATA_MODE_EXCLUSIVE : RATA_MODE_SHARED;
    else if (strcmp(k, "sample_rate") == 0)    cfg->sample_rate = (uint32_t)atoi(v);
    else if (strcmp(k, "zoom") == 0)           cfg->zoom  = (float)atof(v);
    else if (strcmp(k, "pan_x") == 0)          cfg->pan_x = (float)atof(v);
    else if (strcmp(k, "pan_y") == 0)          cfg->pan_y = (float)atof(v);
    else if (strcmp(k, "show_dots") == 0)      cfg->show_dots = parse_bool(v);
    else if (strcmp(k, "show_grid") == 0)      cfg->show_grid = parse_bool(v);
    else if (strcmp(k, "bg_image") == 0)       utf8_to_wide(v, cfg->bg_image_path, 260);
    else if (strcmp(k, "bg_opacity") == 0)     cfg->bg_opacity = (float)atof(v);
    else if (strcmp(k, "win_x") == 0)          { cfg->win_x = atoi(v); cfg->win_pos_valid = true; }
    else if (strcmp(k, "win_y") == 0)          { cfg->win_y = atoi(v); cfg->win_pos_valid = true; }
    else if (strcmp(k, "win_w") == 0)          cfg->win_w = atoi(v);
    else if (strcmp(k, "insp_w") == 0)         cfg->insp_w = atoi(v);
    else if (strcmp(k, "perf_change") == 0)       cfg->perf ^= (uint32_t)atoi(v);   /* what is not as it comes: anything new starts as it should */
    else if (strcmp(k, "perf_cores") == 0)     cfg->perf_cores = (uint8_t)atoi(v);
    else if (strcmp(k, "perf_detail") == 0)    cfg->perf_detail = (uint8_t)atoi(v);
    else if (strcmp(k, "perf_fps") == 0)       cfg->perf_fps = (uint8_t)atoi(v);
    else if (strcmp(k, "hdr_white") == 0)      cfg->hdr_white = (uint16_t)atoi(v);
    else if (strcmp(k, "hdr_peak") == 0)       cfg->hdr_peak = (uint16_t)atoi(v);
    else if (strcmp(k, "win_h") == 0)          cfg->win_h = atoi(v);
    else if (strcmp(k, "win_max") == 0)        cfg->win_max = parse_bool(v);
    else if (strcmp(k, "next_bus_id") == 0)    { uint32_t nb = (uint32_t)atoi(v); if (nb > st->next_bus_id) st->next_bus_id = nb; }
    else if (strcmp(k, "next_layout_id") == 0) { uint32_t nl = (uint32_t)atoi(v); if (nl > st->next_layout_id) st->next_layout_id = nl; }
    else if (strcmp(k, "next_cam_id") == 0)    { uint32_t nc = (uint32_t)atoi(v); if (nc > st->next_cam_id && nc <= 0xFFFFu) st->next_cam_id = nc; }
    else if (strcmp(k, "next_variant_id") == 0) { uint32_t nv = (uint32_t)atoi(v); if (nv > st->next_variant_id) st->next_variant_id = nv; }
}

/* Every Stream node owns a distinct camera id; nodes from older configs (or a clash) get
   a fresh one, never reusing an id handed out before */
static void assign_camera_ids(RataAppState* st) {
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* nd = &st->nodes[i];
        if (nd->used && nd->kind == RATA_NODE_STREAM && nd->str_cam_id >= st->next_cam_id) st->next_cam_id = nd->str_cam_id + 1u;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* nd = &st->nodes[i];
        if (!nd->used || nd->kind != RATA_NODE_STREAM) continue;
        bool clash = false;
        for (int j = 0; j < i; ++j) {
            const RataNode* o = &st->nodes[j];
            if (o->used && o->kind == RATA_NODE_STREAM && o->str_cam_id == nd->str_cam_id) clash = true;
        }
        if ((nd->str_cam_id == 0 || clash) && st->next_cam_id <= 0xFFFFu) nd->str_cam_id = st->next_cam_id++;
    }
}

/* A value the file never holds unless it was edited by hand or damaged: curves and positions
   go to the engines as they are, so they have to be in order and finite */
static void clean_node(RataNode* nd);
static void clean_curve(RataEqCurve* c) {
    if (c->num_pts < 2 || c->num_pts > RATA_EQ_MAX_PTS) return;   /* never set: the defaults apply */
    if (!isfinite(c->x_min) || !isfinite(c->x_max) || c->x_max <= c->x_min) { c->x_min = 20.0f; c->x_max = 20000.0f; }
    if (!isfinite(c->y_min) || !isfinite(c->y_max) || c->y_max <= c->y_min) { c->y_min = -24.0f; c->y_max = 24.0f; }
    for (int i = 0; i < c->num_pts; ++i) {
        RataEqPoint p = c->pts[i];
        if (!isfinite(p.x_norm)) p.x_norm = 0.0f;
        if (!isfinite(p.y_db))   p.y_db   = 0.0f;
        if (p.x_norm < 0.0f) p.x_norm = 0.0f;
        if (p.x_norm > 1.0f) p.x_norm = 1.0f;
        int j = i - 1;
        while (j >= 0 && c->pts[j].x_norm > p.x_norm) { c->pts[j + 1] = c->pts[j]; --j; }
        c->pts[j + 1] = p;
    }
}

static int in_range(int v, int n) { return v >= 0 && v < n ? v : 0; }
#define END_TEXT(a) (a)[sizeof(a) / sizeof((a)[0]) - 1] = 0

void rata_config_clean_node(RataNode* nd) {
    nd->kind = (RataNodeKind)in_range((int)nd->kind, RATA_NODE_KIND_COUNT);
    nd->proc_type = in_range(nd->proc_type, nd->kind == RATA_NODE_VIDEO_PROC ? RATA_VPROC_COUNT : RATA_APROC_COUNT);
    END_TEXT(nd->name); END_TEXT(nd->dev_id); END_TEXT(nd->at_midi_path); END_TEXT(nd->at_midi_in_name); END_TEXT(nd->vc_lut_path);
    END_TEXT(nd->venc_engine); END_TEXT(nd->exp_dir); END_TEXT(nd->exp_mix_name); END_TEXT(nd->str_server); END_TEXT(nd->str_key);
    nd->audio_mode  = (RataAudioMode)in_range((int)nd->audio_mode, 2);
    if (nd->buf_samples < 32u || nd->buf_samples > 2048u) nd->buf_samples = 64u;
    if (nd->sample_rate > 768000u) nd->sample_rate = 0u;
    nd->at_mode     = (RataAtMode)in_range((int)nd->at_mode, RATA_AT_MODE_COUNT);
    nd->at_key      = in_range(nd->at_key, 12);
    nd->at_scale    = (RataAtScale)in_range((int)nd->at_scale, RATA_SCALE_COUNT);
    nd->at_kbd_oct  = nd->at_kbd_oct < -2 || nd->at_kbd_oct > 2 ? 0 : nd->at_kbd_oct;
    nd->at_midi_ch  = (uint8_t)in_range(nd->at_midi_ch, 17);
    nd->vib_rate_unit = (RataVibRateUnit)in_range((int)nd->vib_rate_unit, 2);
    nd->scr_res     = (RataScreenResPreset)in_range((int)nd->scr_res, RATA_SCR_RES_COUNT);
    if (nd->scr_w < 16u || nd->scr_w > 16384u) nd->scr_w = 1920u;
    if (nd->scr_h < 16u || nd->scr_h > 16384u) nd->scr_h = 1080u;
    nd->scr_aspect  = (RataScreenAspect)in_range((int)nd->scr_aspect, RATA_ASP_COUNT);
    nd->scr_fit     = (RataScreenFit)in_range((int)nd->scr_fit, RATA_SCR_FIT_CNT);
    nd->scr_crop_aspect = (RataScreenAspect)in_range((int)nd->scr_crop_aspect, RATA_ASP_COUNT);
    nd->scr_filter  = (uint8_t)in_range(nd->scr_filter, RATA_SCALER_COUNT);
    if (nd->lay_solo_wire < -1 || nd->lay_solo_wire >= RATA_MAX_WIRES) nd->lay_solo_wire = -1;
    nd->lay_trans   = (uint8_t)in_range(nd->lay_trans, RATA_TRANS_COUNT);
    nd->venc_codec  = (RataVideoCodec)in_range((int)nd->venc_codec, RATA_VCODEC_COUNT);
    nd->venc_jpeg_sub   = (uint8_t)in_range(nd->venc_jpeg_sub, 3);
    nd->venc_gif_dither = (uint8_t)in_range(nd->venc_gif_dither, 3);
    if (nd->venc_gif_colors < 2u || nd->venc_gif_colors > 256u) nd->venc_gif_colors = 256u;
    nd->venc_rc     = (uint8_t)in_range(nd->venc_rc, RATA_VENC_RC_COUNT);
    nd->venc_bframes = (uint8_t)in_range(nd->venc_bframes, 4);
    nd->venc_profile = (uint8_t)in_range(nd->venc_profile, 3);
    nd->venc_color  = (uint8_t)in_range(nd->venc_color, 4);
    nd->img_fmt     = (uint8_t)in_range(nd->img_fmt, RATA_IMAGE_FORMAT_COUNT);
    nd->img_depth   = (uint8_t)in_range(nd->img_depth, RATA_IMAGE_DEPTH_COUNT);
    nd->aenc_codec  = (RataAudioCodec)in_range((int)nd->aenc_codec, RATA_ACODEC_COUNT);
    if (nd->aenc_sample_rate < 8000u || nd->aenc_sample_rate > 192000u) nd->aenc_sample_rate = 48000u;
    nd->aenc_fmt    = (uint8_t)in_range(nd->aenc_fmt, 5);
    nd->aenc_dither = (uint8_t)in_range(nd->aenc_dither, 3);
    nd->aenc_flac_level = (uint8_t)in_range(nd->aenc_flac_level, 9);
    nd->exp_mode    = (RataExportMode)in_range((int)nd->exp_mode, RATA_EXPORT_MODE_COUNT);
    nd->exp_tracks  = (uint8_t)in_range(nd->exp_tracks, RATA_TRACKS_COUNT);
    nd->str_service = (RataStreamService)in_range((int)nd->str_service, RATA_STREAM_SERVICE_COUNT);
    nd->ch_pair     = (uint8_t)in_range(nd->ch_pair, 65);
    nd->med.stop    = nd->med.stop != 0u;
    if (nd->mute_by.kind >= RATA_TRIG_COUNT) memset(&nd->mute_by, 0, sizeof(nd->mute_by));
    nd->mute_while  = nd->mute_while != 0u;
    nd->mute_held   = nd->mute_held != 0u;
    if (!(nd->med_in >= 0.0f && nd->med_in < 1e7f))     nd->med_in = 0.0f;
    if (!(nd->med_out >= 0.0f && nd->med_out < 1e7f))   nd->med_out = 0.0f;
    if (!(nd->med.seek >= 0.0f && nd->med.seek < 1e7f)) nd->med.seek = 0.0f;
    for (int i = 0; i < RATA_EXPORT_MAX_FILES; ++i) if (nd->exp_files[i].enc_node < -1 || nd->exp_files[i].enc_node >= RATA_MAX_NODES) nd->exp_files[i].enc_node = -1;
    const RataFxDef* def = rata_node_fx_def(nd);
    for (int i = 0; def && i < def->n_params; ++i) {
        const RataFxParamDesc* d = &def->params[i];
        if (!isfinite(nd->fx.lo[i]) || !isfinite(nd->fx.hi[i])) { nd->fx.lo[i] = d->lo; nd->fx.hi[i] = d->hi; }
        rata_fx_set_value(&nd->fx, def, i, isfinite(nd->fx.val[i]) ? nd->fx.val[i] : d->def);
    }
    clean_node(nd);
}

static void clean_node(RataNode* nd) {
    float* fin[] = { &nd->x, &nd->y, &nd->w, &nd->h,
                     &nd->norm_target_db, &nd->norm_min_db, &nd->norm_max_db, &nd->gain_db, &nd->gain_min_db, &nd->gain_max_db };
    for (size_t i = 0; i < sizeof(fin) / sizeof(fin[0]); ++i) if (!isfinite(*fin[i])) *fin[i] = 0.0f;
    if (nd->w < 80.0f) nd->w = 168.0f;
    if (nd->h < 40.0f) nd->h = 68.0f;
    clean_curve(&nd->eq);
    clean_curve(&nd->vp_curve);
    const RataFxDef* def = rata_node_fx_def(nd);
    for (int c = 0; def && c < def->n_curves && c < RATA_FX_MAX_CURVES; ++c) clean_curve(&nd->fx.curve[c]);
}

/* Reads one config file into st (defaults already set). `complete`: the file has something in
   it and, when it says it ends with [end], it does. False when it can't be opened. */
static bool read_config(RataAppState* st, const wchar_t* path, int* out_version, bool* complete) {
    *out_version = 0;
    *complete    = false;
    FILE* f = open_text(path);
    if (!f) return false;

    char line[4096];
    int version    = 0;
    int n_lines    = 0;
    bool end_mark  = false, ended = false;
    int cur_bus    = -1;
    int cur_layout = -1;
    int cur_node   = -1;
    int cur_wire   = -1;
    int cur_note   = -1;
    int cur_var    = -1;
    int cur_pw     = -1;
    bool skip_section = false;

    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (!line[0] || line[0] == '#' || line[0] == ';') continue;
        n_lines++;

        if (line[0] == '[') {
            cur_bus = cur_layout = cur_node = cur_wire = cur_note = cur_var = cur_pw = -1;
            skip_section = false;
            if (strcmp(line, "[end]") == 0) { ended = true; break; }
            bool graph_ok = (version >= RATA_CONFIG_VERSION);
            if (strncmp(line, "[bus ", 5) == 0) {
                int i = atoi(line + 5);
                if (i >= 0 && i < RATA_MAX_BUSES) {
                    cur_bus = i;
                    rata_top_raise(&rata_top.buses, i);
                    rata_bus_init(&st->buses[i]);
                    if (i == 0) snprintf(st->buses[0].name, sizeof(st->buses[0].name), "RATA Default");
                }
            } else if (strncmp(line, "[layout ", 8) == 0) {
                int i = atoi(line + 8);
                if (graph_ok && i >= 0 && i < RATA_MAX_LAYOUTS) {
                    cur_layout = i;
                    rata_top_raise(&rata_top.layouts, i);
                    memset(&st->layouts[i], 0, sizeof(RataLayout));
                    st->layouts[i].used = true;
                }
            } else if (strncmp(line, "[node ", 6) == 0) {
                int i = atoi(line + 6);
                if (graph_ok && i >= 0 && i < RATA_MAX_NODES) {
                    cur_node = i;
                    rata_top_raise(&rata_top.nodes, i);
                    RataNode* nd = &st->nodes[i];
                    memset(nd, 0, sizeof(RataNode));
                    nd->used = true;
                    nd->w    = 168.0f;
                    nd->h    = 68.0f;
                    rata_node_init_defaults(nd);
                }
            } else if (strncmp(line, "[wire ", 6) == 0) {
                int i = atoi(line + 6);
                if (graph_ok && i >= 0 && i < RATA_MAX_WIRES) {
                    cur_wire = i;
                    rata_top_raise(&rata_top.wires, i);
                    RataWire* wr = &st->wires[i];
                    memset(wr, 0, sizeof(RataWire));
                    wr->used       = true;
                    wr->vid_w      = 1.0f;
                    wr->vid_h      = 1.0f;
                    wr->vid_aspect = RATA_ASP_FREE;
                    wr->vid_filter = RATA_SCALER_BILINEAR;
                }
            } else if (strncmp(line, "[note ", 6) == 0) {
                int i = atoi(line + 6);
                if (graph_ok && i >= 0 && i < RATA_MAX_NOTES) {
                    cur_note = i;
                    rata_top_raise(&rata_top.notes, i);
                    note_init(&st->notes[i]);
                }
            } else if (strncmp(line, "[variant ", 9) == 0) {
                int i = atoi(line + 9);
                if (graph_ok && i >= 0 && i < RATA_MAX_VARIANTS) { cur_var = i; rata_top_raise(&rata_top.variants, i); variant_init(&st->variants[i]); }
            } else if (strncmp(line, "[pwire ", 7) == 0) {
                int i = atoi(line + 7);
                if (graph_ok && i >= 0 && i < RATA_MAX_PORT_WIRES) { cur_pw = i; rata_top_raise(&rata_top.pwires, i); pwire_init(&st->pwires[i]); }
            }
            skip_section = (cur_bus < 0 && cur_layout < 0 && cur_node < 0 && cur_wire < 0 && cur_note < 0 && cur_var < 0 && cur_pw < 0);
            continue;
        }
        if (skip_section) continue;

        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* k = line;
        const char* v = eq + 1;

        if (cur_bus >= 0) {
            RataBus* b = &st->buses[cur_bus];
            if (strcmp(k, "id") == 0)           b->id = (uint32_t)atoi(v);
            else if (strcmp(k, "name") == 0)    snprintf(b->name, sizeof(b->name), "%s", v);
            else load_bus_key(b, k, v);
            if (b->id >= st->next_bus_id) st->next_bus_id = b->id + 1u;
        } else if (cur_layout >= 0) {
            RataLayout* l = &st->layouts[cur_layout];
            if (strcmp(k, "id") == 0)        l->id = (uint32_t)atoi(v);
            else if (strcmp(k, "name") == 0) snprintf(l->name, sizeof(l->name), "%s", v);
            if (l->id >= st->next_layout_id) st->next_layout_id = l->id + 1u;
        } else if (cur_node >= 0) {
            load_node_key(&st->nodes[cur_node], k, v);
        } else if (cur_wire >= 0) {
            load_wire_key(&st->wires[cur_wire], k, v);
        } else if (cur_note >= 0) {
            load_note_key(&st->notes[cur_note], k, v);
        } else if (cur_var >= 0) {
            load_variant_key(&st->variants[cur_var], k, v);
            if (st->variants[cur_var].id >= st->next_variant_id) st->next_variant_id = st->variants[cur_var].id + 1u;
        } else if (cur_pw >= 0) {
            load_pwire_key(&st->pwires[cur_pw], k, v);
        } else if (strcmp(k, "end_mark") == 0) {
            end_mark = parse_bool(v);
        } else {
            load_view_key(st, k, v, &version);
        }
    }
    bool err = ferror(f) != 0;
    fclose(f);
    *out_version = version;
    *complete    = !err && n_lines > 0 && (ended || !end_mark);
    return true;
}

static RataConfigNotice g_load_notice = RATA_CFG_OK;

RataConfigNotice rata_config_load_notice(void) { return g_load_notice; }

static void ini_sibling(const wchar_t* ini, const wchar_t* suffix, wchar_t* out, size_t cap) {
    swprintf(out, cap, L"%ls%ls", ini, suffix);
}

static void finish_load(RataAppState* st, int version);

void rata_config_load(RataAppState* st) {
    if (!st) return;
    rata_state_init_defaults(st);
    g_load_notice = RATA_CFG_OK;

    wchar_t path[MAX_PATH], other[MAX_PATH + 16];
    rata_get_ini_path(path, MAX_PATH);
    int version = 0;
    bool complete = false;
    bool opened = read_config(st, path, &version, &complete);
    /* In use by another program (a backup, an antivirus): wait a little before giving up on it */
    for (int t = 0; !opened && t < 20 && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES; ++t) {
        Sleep(50);
        opened = read_config(st, path, &version, &complete);
    }
    bool exists = opened || GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES;
    if (!opened || !complete) {
        /* Cut short, empty or unreadable: the last backup if there is a whole one, and the damaged
           file stays next to it */
        if (exists) {
            ini_sibling(path, L".damaged", other, MAX_PATH + 16);
            CopyFileW(path, other, FALSE);
        }
        wchar_t bak[MAX_PATH + 16];
        ini_sibling(path, L".bak", bak, MAX_PATH + 16);
        int bak_version = 0;
        bool bak_complete = false;
        rata_state_init_defaults(st);
        if (read_config(st, bak, &bak_version, &bak_complete) && bak_complete) {
            version = bak_version;
            g_load_notice = RATA_CFG_FROM_BACKUP;
        } else {
            rata_state_init_defaults(st);
            version = RATA_CONFIG_VERSION;
            if (opened) read_config(st, path, &version, &complete);   /* what is left of it */
            if (exists) g_load_notice = RATA_CFG_DAMAGED;
            else        return;   /* first start */
        }
    } else if (version != RATA_CONFIG_VERSION) {
        /* Another version's file: saving drops what this one does not know, so it is kept */
        wchar_t sfx[24];
        swprintf(sfx, 24, L".v%d", version);
        ini_sibling(path, sfx, other, MAX_PATH + 16);
        CopyFileW(path, other, TRUE);
        if (version > RATA_CONFIG_VERSION) g_load_notice = RATA_CFG_NEWER;
    }
    finish_load(st, version);
}

static void finish_load(RataAppState* st, int version) {
    for (int i = 0; i < rata_top.nodes; ++i) if (st->nodes[i].used) clean_node(&st->nodes[i]);
    /* Parked nodes and wires keep their slot out of the engine and the map */
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (st->nodes[i].used && st->nodes[i].parked) st->nodes[i].used = false;
    }
    for (int i = 0; i < rata_top.wires; ++i) {
        if (st->wires[i].used && st->wires[i].parked) st->wires[i].used = false;
    }
    for (int i = 0; i < rata_top.notes; ++i) {
        RataNote* n = &st->notes[i];
        if (n->kind != RATA_NOTE_MAP) { n->variant = 0; n->vpos = 0; n->parked = false; }
        else if (n->used && n->parked) n->used = false;
    }
    for (int v = 0; v < rata_top.variants; ++v) {
        RataVariant* va = &st->variants[v];
        if (va->used && va->active >= va->n_pos) va->active = 0;
    }
    prune_notes(st);


    if (version < RATA_CONFIG_VERSION) {
        /* The old graph is gone; the engine rate goes back to Auto (per-node rates now). */
        st->cfg.sample_rate = 0u;
        st->next_layout_id  = 1u;
    }
    /* A layout with id 0 was the removed "RATA Default" entry */
    for (int i = 0; i < rata_top.layouts; ++i) {
        if (st->layouts[i].used && st->layouts[i].id == 0u) st->layouts[i].used = false;
    }
    rata_graph_prune_invalid(st);
    rata_variant_rebuild(st);
    assign_camera_ids(st);
    rata_config_clamp(&st->cfg);
}

/* ---------------------------------------------------------------------------------------------
   Save
   --------------------------------------------------------------------------------------------- */

static void save_wire_props(FILE* f, const RataWire* wr, bool to_layout) {
    if (wr->variant) fprintf(f, "variant=%u\nvpos=%u\nparked=%d\n", (unsigned)wr->variant, (unsigned)wr->vpos, wr->parked ? 1 : 0);
    if (to_layout) {
        fprintf(f, "vid_filter=%u\n", (unsigned)wr->vid_filter);   /* always: files without it are older and stay bilinear */
        if (wr->vid_blend) fprintf(f, "vid_blend=%u\n", (unsigned)wr->vid_blend);
        fprintf(f, "vid_x=%.4f\nvid_y=%.4f\nvid_w=%.4f\nvid_h=%.4f\nvid_black=%d\nvid_hidden=%d\nvid_z=%d\nvid_aspect=%d\nvid_fit=%d\nvid_lock_pos=%d\nvid_lock_ar=%d\n",
                wr->vid_x, wr->vid_y, wr->vid_w, wr->vid_h, wr->vid_black ? 1 : 0, wr->vid_hidden ? 1 : 0,
                (int)wr->vid_z, (int)wr->vid_aspect, (int)wr->vid_fit, wr->vid_lock_pos ? 1 : 0, wr->vid_lock_ar ? 1 : 0);
        if (wr->vid_hotkey) fprintf(f, "vid_hotkey=%u\n", (unsigned)wr->vid_hotkey);
        if (wr->vid_transp > 0.0005f) fprintf(f, "vid_opacity=%.3f\n", 1.0f - wr->vid_transp);
    }
}

static void save_wire(FILE* f, int i, const RataWire* wr, int src, int dst, bool to_layout) {
    fprintf(f, "[wire %d]\nsrc=%d\nsp=%d\ndst=%d\ndp=%d\nmuted=%d\n",
            i, src, (int)wr->src_pin, dst, (int)wr->dst_pin, wr->muted ? 1 : 0);
    save_wire_props(f, wr, to_layout);
}

/* A port wire with the Layout view settings the map changed on its derived wires */
static void save_pwire(FILE* f, int i, const RataAppState* st, int pi, int node, int variant) {
    const RataPortWire* p = &st->pwires[pi];
    RataWire props = p->props;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (wr->used && wr->derived && wr->pw_owner == pi) {
            bool m = props.muted;
            props = *wr;
            props.muted = m;
            break;
        }
    }
    props.variant = 0;
    fprintf(f, "[pwire %d]\nvariant=%d\npos=%u\nside=%u\ninner=%d\npin=%u\nnode=%d\nnode_pin=%d\nmuted=%d\n", i, variant,
            (unsigned)p->pos, (unsigned)p->side, p->inner ? 1 : 0, (unsigned)p->port_pin, node, (int)p->node_pin, props.muted ? 1 : 0);
    save_wire_props(f, &props, true);
}

/* Preset files: positions relative to the group's corner, node indices local to the preset,
   buses / layouts / devices also named (ids differ between setups), no stream key */
typedef struct NodeSaveCtx {
    const RataAppState* st;
    const int*          remap;   /* config node index -> preset index, -1 = not in the preset */
    float               ox, oy;
} NodeSaveCtx;

static const char* device_name_of(const RataAppState* st, const RataNode* nd) {
    const RataDeviceList* d = &st->devs;
    switch (nd->kind) {
    case RATA_NODE_INPUT:
        for (uint32_t i = 0; i < d->num_inputs; ++i) if (wcscmp(d->inputs[i].id, nd->dev_id) == 0) return d->inputs[i].name;
        break;
    case RATA_NODE_OUTPUT:
    case RATA_NODE_LOOPBACK:
        for (uint32_t i = 0; i < d->num_outputs; ++i) if (wcscmp(d->outputs[i].id, nd->dev_id) == 0) return d->outputs[i].name;
        break;
    case RATA_NODE_SCREEN:
        for (uint32_t i = 0; i < d->num_screens; ++i) if (_wcsicmp(d->screens[i].id, nd->dev_id) == 0) return d->screens[i].name;
        break;
    default: break;
    }
    return NULL;
}

static void save_node(FILE* f, int i, const RataNode* nd, const NodeSaveCtx* cx) {
    char u8[1024];
    float ox = cx ? cx->ox : 0.0f, oy = cx ? cx->oy : 0.0f;
    fprintf(f, "[node %d]\nkind=%d\nproc_type=%d\n", i, (int)nd->kind, (int)nd->proc_type);
    wide_to_utf8(nd->dev_id, u8, sizeof(u8));
    fprintf(f, "name=%s\ndev_id=%s\nbus_id=%u\nlayout_id=%u\nmuted=%d\nx=%.1f\ny=%.1f\nw=%.1f\nh=%.1f\n",
            nd->name, u8, (unsigned)nd->bus_id, (unsigned)nd->layout_id, nd->muted != (nd->mute_held != 0u) ? 1 : 0, nd->x - ox, nd->y - oy, nd->w, nd->h);
    if (nd->bypass && rata_node_can_bypass(nd)) fprintf(f, "bypass=1\n");
    if (nd->advised) fprintf(f, "advised=1\n");
    if (nd->variant) fprintf(f, "variant=%u\nvpos=%u\nparked=%d\n", (unsigned)nd->variant, (unsigned)nd->vpos, nd->parked ? 1 : 0);
    if (nd->var_ref) fprintf(f, "var_ref=%u\n", (unsigned)nd->var_ref);
    if (nd->owner.ip) fprintf(f, "owner=%u,%u\n", (unsigned)nd->owner.ip, (unsigned)nd->owner.no);
    if (nd->hidden)   fprintf(f, "hidden=1\n");
    if (nd->mute_by.kind && !cx) {
        fprintf(f, "mute_by=%u,%u,%u,%u\nmute_own=%u,%u\n", (unsigned)nd->mute_by.kind, (unsigned)nd->mute_by.mods, (unsigned)nd->mute_by.code, (unsigned)nd->mute_by.dev, (unsigned)nd->mute_own.ip, (unsigned)nd->mute_own.no);
    }
    if (nd->mute_while) fprintf(f, "mute_while=1\n");
    if (rata_node_is_media(nd)) fprintf(f, "med_once=%d\nmed_stop=%u\nmed_in=%.3f\nmed_out=%.3f\n", nd->med_once ? 1 : 0, (unsigned)nd->med.stop, nd->med_in, nd->med_out);
    if (cx) {
        if (nd->kind == RATA_NODE_BUS) {
            for (int b = 0; b < rata_top.buses; ++b) {
                const RataBus* bs = &cx->st->buses[b];
                if (!bs->used || bs->id != nd->bus_id) continue;
                fprintf(f, "ref_name=%s\n", bs->name);
                save_bus_keys(f, bs, "ref_");
            }
        } else if (nd->kind == RATA_NODE_LAYOUT) {
            for (int l = 0; l < rata_top.layouts; ++l) {
                const RataLayout* ly = &cx->st->layouts[l];
                if (ly->used && ly->id == nd->layout_id) fprintf(f, "ref_name=%s\n", ly->name);
            }
        }
        const char* dn = device_name_of(cx->st, nd);
        if (dn) fprintf(f, "dev_name=%s\n", dn);
    }

    switch (nd->kind) {
    case RATA_NODE_INPUT:
    case RATA_NODE_LOOPBACK:
    case RATA_NODE_APP:
    case RATA_NODE_OUTPUT:
        fprintf(f, "audio_mode=%d\nbuf_samples=%u\nsample_rate=%u\n",
                (int)nd->audio_mode, (unsigned)(nd->buf_samples ? nd->buf_samples : 64u), (unsigned)nd->sample_rate);
        if (nd->ch_pair) fprintf(f, "ch_pair=%u\n", (unsigned)nd->ch_pair);
        if (nd->enh_off) fprintf(f, "enh_off=1\n");
        break;

    case RATA_NODE_AUDIO_PROC:
        switch (nd->proc_type) {
        case RATA_APROC_TUNER:
            fprintf(f, "tuner_on=%d\ntuner_ref=%.2f\n", nd->tuner_on ? 1 : 0, nd->tuner_ref);
            break;
        case RATA_APROC_AUTOTUNE:
        case RATA_APROC_VOCODER:
            save_fx(f, nd);
            fprintf(f, "at_mode=%d\nat_key=%d\nat_scale=%d\nat_mask=%u\n", (int)nd->at_mode, nd->at_key, (int)nd->at_scale, (unsigned)nd->at_note_mask);
            wide_to_utf8(nd->at_midi_path, u8, sizeof(u8));
            fprintf(f, "at_midi_path=%s\nat_midi_trig=%.2f\nat_midi_wait=%.2f\nat_midi_in=%s\nat_kbd_oct=%d\n",
                    u8, nd->at_midi_trig_db, nd->at_midi_wait_s, nd->at_midi_in_name, nd->at_kbd_oct);
            if (nd->at_midi_ch) fprintf(f, "at_midi_ch=%u\n", (unsigned)nd->at_midi_ch);
            break;
        case RATA_APROC_VIBRATO:
            fprintf(f, "vib_on=%d\nvib_min=%.2f\nvib_max=%.2f\nvib_unit=%d\nvib_ms=%.1f\nvib_bpm=%.1f\nvib_trig_on=%d\nvib_trig=%.2f\nvib_wait=%.2f\nvib_mix=%.3f\nvib_delay=%.3f\n",
                    nd->vib_on ? 1 : 0, nd->vib_min_st, nd->vib_max_st, (int)nd->vib_rate_unit, nd->vib_rate_ms,
                    nd->vib_rate_bpm, nd->vib_trig_on ? 1 : 0, nd->vib_trig_db, nd->vib_wait_s, nd->vib_mix, nd->vib_delay_ms);
            break;
        default:
            save_fx(f, nd);
            break;
        }
        break;

    case RATA_NODE_SCREEN:
        fprintf(f, "scr_cursor=%d\nscr_crop_x=%.4f\nscr_crop_y=%.4f\nscr_crop_w=%.4f\nscr_crop_h=%.4f\nscr_crop_lock_ar=%d\nscr_crop_aspect=%d\n",
                nd->scr_cursor ? 1 : 0, nd->scr_crop_x, nd->scr_crop_y, nd->scr_crop_w, nd->scr_crop_h,
                nd->scr_crop_lock_ar ? 1 : 0, (int)nd->scr_crop_aspect);
        fprintf(f, "scr_rotate=%.2f\nscr_flip_h=%d\nscr_flip_v=%d\n", nd->scr_rotate, nd->scr_flip_h ? 1 : 0, nd->scr_flip_v ? 1 : 0);
        save_fx(f, nd);      /* camera settings */
        break;

    case RATA_NODE_LAYOUT:
        fprintf(f, "lay_fade_ms=%u\nlay_trans=%u\nlay_trans_variant=%d\n", (unsigned)nd->lay_fade_ms, (unsigned)nd->lay_trans, nd->lay_trans_variant ? 1 : 0);
        fprintf(f, "scr_res=%d\nscr_w=%u\nscr_h=%u\nscr_aspect=%d\n",
                (int)nd->scr_res, (unsigned)nd->scr_w, (unsigned)nd->scr_h, (int)nd->scr_aspect);
        break;

    case RATA_NODE_VIDEO_PROC:
        if (nd->proc_type == RATA_VPROC_HSL) {
            fprintf(f, "vp_hsl_on=%d\nvp_hue=%.2f\nvp_sat=%.2f\nvp_light=%.2f\n",
                    nd->vp_hsl_on ? 1 : 0, nd->vp_hue, nd->vp_sat, nd->vp_light);
        } else if (nd->proc_type == RATA_VPROC_CURVE) {
            save_curve(f, "vp_curve_", &nd->vp_curve);
        } else {
            save_fx(f, nd);
            if (nd->vc_lut_path[0]) {
                char lu[780];
                wide_to_utf8(nd->vc_lut_path, lu, sizeof(lu));
                fprintf(f, "vc_lut=%s\n", lu);
            }
        }
        break;

    case RATA_NODE_VIDEO_ENC:
        fprintf(f, "venc_codec=%d\nscr_res=%d\nscr_w=%u\nscr_h=%u\nscr_aspect=%d\nscr_fit=%d\nscr_fps=%u\nscr_fps_lock=%d\nscr_bitrate=%u\n",
                (int)nd->venc_codec, (int)nd->scr_res, (unsigned)nd->scr_w, (unsigned)nd->scr_h, (int)nd->scr_aspect,
                (int)nd->scr_fit, (unsigned)nd->scr_fps, nd->scr_fps_lock ? 1 : 0, (unsigned)nd->scr_bitrate_kbps);
        fprintf(f, "scr_filter=%u\n", (unsigned)nd->scr_filter);   /* always, like vid_filter */
        fprintf(f, "venc_jpeg_q=%u\nvenc_jpeg_sub=%u\n", (unsigned)nd->venc_jpeg_q, (unsigned)nd->venc_jpeg_sub);
        fprintf(f, "venc_gif_q=%u\nvenc_gif_colors=%u\nvenc_gif_dither=%u\nvenc_gif_once=%d\n",
                (unsigned)nd->venc_gif_q, (unsigned)nd->venc_gif_colors, (unsigned)nd->venc_gif_dither, nd->venc_gif_once ? 1 : 0);
        fprintf(f, "scr_fps_den=%d\nvenc_rc=%u\nvenc_quality=%u\nvenc_max_kbps=%u\nvenc_keyint=%u\nvenc_bframes=%u\nvenc_profile=%u\nvenc_speed=%u\nvenc_engine=%s\n",
                nd->scr_fps_den == 1001 ? 1001 : 1, (unsigned)nd->venc_rc, (unsigned)nd->venc_quality, (unsigned)nd->venc_max_kbps,
                (unsigned)nd->venc_keyint_ds, (unsigned)nd->venc_bframes, (unsigned)nd->venc_profile, (unsigned)nd->venc_speed,
                nd->venc_engine);
        fprintf(f, "venc_color=%u\n", (unsigned)nd->venc_color);
        break;

    case RATA_NODE_IMAGE_ENC:
        fprintf(f, "img_fmt=%u\nimg_depth=%u\nvenc_jpeg_q=%u\nvenc_jpeg_sub=%u\nscr_res=%d\nscr_w=%u\nscr_h=%u\nscr_aspect=%d\nscr_fit=%d\nscr_filter=%u\n",
                (unsigned)nd->img_fmt, (unsigned)nd->img_depth, (unsigned)nd->venc_jpeg_q, (unsigned)nd->venc_jpeg_sub, (int)nd->scr_res,
                (unsigned)nd->scr_w, (unsigned)nd->scr_h, (int)nd->scr_aspect, (int)nd->scr_fit, (unsigned)nd->scr_filter);
        break;

    case RATA_NODE_AUDIO_ENC:
        fprintf(f, "aenc_codec=%d\naenc_sr=%u\naenc_kbps=%u\naenc_fmt=%u\naenc_dither=%u\naenc_flac=%u\n",
                (int)nd->aenc_codec, (unsigned)nd->aenc_sample_rate, (unsigned)nd->aenc_bitrate_kbps, (unsigned)nd->aenc_fmt,
                (unsigned)nd->aenc_dither, (unsigned)nd->aenc_flac_level);
        fprintf(f, "aenc_offset=%d\n", (int)nd->aenc_offset_ms);
        break;

    case RATA_NODE_EXPORT:
        wide_to_utf8(nd->exp_dir, u8, sizeof(u8));
        fprintf(f, "exp_mode=%d\nexp_same_dir=%d\nexp_dir=%s\nexp_mix_name=%s\n",
                (int)nd->exp_mode, nd->exp_same_dir ? 1 : 0, u8, nd->exp_mix_name);
        fprintf(f, "exp_tracks=%d\nexp_split_min=%u\nexp_split_mb=%u\n", (int)nd->exp_tracks, (unsigned)nd->exp_split_min, (unsigned)nd->exp_split_mb);
        for (int fi = 0; fi < RATA_EXPORT_MAX_FILES; ++fi) {
            const RataExportFile* ef = &nd->exp_files[fi];
            if (ef->enc_node < 0) continue;
            int enc = ef->enc_node;
            if (cx) {
                enc = (enc < RATA_MAX_NODES) ? cx->remap[enc] : -1;
                if (enc < 0) continue;
            }
            wide_to_utf8(rata_text_w_get(ef->dir), u8, sizeof(u8));
            fprintf(f, "exp_file%d_enc=%d\nexp_file%d_dir=%s\nexp_file%d_name=%s\n",
                    fi, enc, fi, u8, fi, rata_text_get(ef->name));
        }
        break;

    case RATA_NODE_STREAM: {
        char key_hex[2048];
        if (cx) key_hex[0] = '\0';   /* a preset never carries the stream key */
        else    secret_encrypt(nd->str_key, key_hex, sizeof(key_hex));
        fprintf(f, "str_vcam=%d\nstr_rtmp=%d\nstr_service=%d\nstr_server=%s\nstr_key=%s\nstr_cam_id=%u\n",
                nd->str_vcam ? 1 : 0, nd->str_rtmp ? 1 : 0, (int)nd->str_service, nd->str_server, key_hex,
                (unsigned)nd->str_cam_id);
        fprintf(f, "str_dyn=%d\nstr_min_kbps=%u\n", nd->str_dyn ? 1 : 0, (unsigned)nd->str_min_kbps);
        break;
    }

    default:
        break;
    }
}

static bool write_config(const RataAppState* st, const wchar_t* path) {
    const RataViewConfig* cfg = &st->cfg;
    FILE* f = _wfopen(path, L"wb");
    if (!f) return false;
    setvbuf(f, NULL, _IOFBF, 1u << 16);

    char u8[1024];
    fprintf(f, "config_version=%d\nend_mark=1\n", RATA_CONFIG_VERSION);
    fprintf(f, "theme=%d\n",          (int)cfg->theme);
    fprintf(f, "buffer_samples=%u\n", (unsigned)cfg->buffer_samples);
    fprintf(f, "audio_mode=%d\n",     (int)cfg->audio_mode);
    fprintf(f, "sample_rate=%u\n",    (unsigned)cfg->sample_rate);
    /* While a variant's inside is open, cfg holds its view and the main map's waits in main_* */
    bool inside = st->map_scope != 0;
    fprintf(f, "zoom=%.4f\n",         inside ? st->main_zoom  : cfg->zoom);
    fprintf(f, "pan_x=%.2f\n",        inside ? st->main_pan_x : cfg->pan_x);
    fprintf(f, "pan_y=%.2f\n",        inside ? st->main_pan_y : cfg->pan_y);
    fprintf(f, "show_dots=%d\n",      cfg->show_dots ? 1 : 0);
    fprintf(f, "show_grid=%d\n",      cfg->show_grid ? 1 : 0);
    wide_to_utf8(cfg->bg_image_path, u8, sizeof(u8));
    fprintf(f, "bg_image=%s\n",       u8);
    fprintf(f, "bg_opacity=%.3f\n",   cfg->bg_opacity);
    fprintf(f, "win_x=%d\n",          (int)cfg->win_x);
    fprintf(f, "win_y=%d\n",          (int)cfg->win_y);
    fprintf(f, "win_w=%d\n",          (int)cfg->win_w);
    fprintf(f, "insp_w=%d\n",         (int)cfg->insp_w);
    fprintf(f, "perf_change=%u\nperf_cores=%u\nperf_detail=%u\nperf_fps=%u\n", (unsigned)(RATA_PERF_O2 ^ cfg->perf),
            (unsigned)cfg->perf_cores, (unsigned)cfg->perf_detail, (unsigned)cfg->perf_fps);
    fprintf(f, "hdr_white=%u\nhdr_peak=%u\n", (unsigned)cfg->hdr_white, (unsigned)cfg->hdr_peak);
    fprintf(f, "win_h=%d\n",          (int)cfg->win_h);
    fprintf(f, "win_max=%d\n",        cfg->win_max ? 1 : 0);
    fprintf(f, "next_bus_id=%u\n",    (unsigned)st->next_bus_id);
    fprintf(f, "next_layout_id=%u\n", (unsigned)st->next_layout_id);
    fprintf(f, "next_cam_id=%u\n",    (unsigned)st->next_cam_id);
    fprintf(f, "next_variant_id=%u\n", (unsigned)st->next_variant_id);

    for (int i = 0; i < rata_top.buses; ++i) {
        const RataBus* b = &st->buses[i];
        if (!b->used) continue;
        fprintf(f, "[bus %d]\nid=%u\nname=%s\n", i, (unsigned)b->id, b->name);
        save_bus_keys(f, b, "");
    }
    for (int i = 0; i < rata_top.layouts; ++i) {
        const RataLayout* l = &st->layouts[i];
        if (!l->used) continue;
        fprintf(f, "[layout %d]\nid=%u\nname=%s\n", i, (unsigned)l->id, l->name);
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (st->nodes[i].used || st->nodes[i].parked) save_node(f, i, &st->nodes[i], NULL);
    }
    for (int i = 0; i < rata_top.variants; ++i) {
        if (!st->variants[i].used) continue;
        RataVariant va = st->variants[i];
        if (st->map_scope == (uint8_t)(i + 1)) { va.view_zoom = cfg->zoom; va.view_pan_x = cfg->pan_x; va.view_pan_y = cfg->pan_y; }
        save_variant(f, i, &va, true);
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (st->pwires[i].used) save_pwire(f, i, st, i, st->pwires[i].node, st->pwires[i].variant);
    }
    for (int i = 0; i < rata_top.wires; ++i) {
        const RataWire* wr = &st->wires[i];
        if ((!wr->used && !wr->parked) || wr->derived) continue;   /* derived wires come from the port wires */
        bool to_layout = wr->dst_node >= 0 && wr->dst_node < RATA_MAX_NODES && st->nodes[wr->dst_node].kind == RATA_NODE_LAYOUT;
        save_wire(f, i, wr, wr->src_node, wr->dst_node, to_layout);
    }
    for (int i = 0; i < rata_top.notes; ++i) {
        const RataNote* n = &st->notes[i];
        if (n->used || n->parked) save_note(f, i, n, n->node, 0.0f, 0.0f);
    }
    fputs("[end]\n", f);   /* a file without it was cut short */
    bool ok = fflush(f) == 0 && !ferror(f);
    if (fclose(f) != 0) ok = false;
    return ok;
}

/* Saving: edits only mark the state as changed. The window's timer writes the file once the
   edits pause (rata_config_flush): to rata.ini.tmp on the UI thread, and a pool thread waits for
   the disk and swaps it in, so rata.ini is always a whole file and the UI never waits. */
#define SAVE_PAUSE_MS   300u    /* this long without another edit */
#define SAVE_MAX_MS     2000u   /* or this long after the first one */
#define SAVE_RETRY_MS   5000u
#define BACKUP_AGE_S    300u

static bool          g_dirty = false;
static bool          g_hold = false;
static uint32_t      g_edits = 0;
static DWORD         g_dirty_first = 0, g_dirty_last = 0;
static volatile LONG g_commit_busy = 0;
static volatile LONG g_commit_fail = 0;     /* the last swap failed */
static bool          g_write_fail = false;  /* the last .tmp could not be written */
static wchar_t       g_commit_path[MAX_PATH];

static bool backup_is_due(const wchar_t* bak) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(bak, GetFileExInfoStandard, &a)) return true;
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    ULONGLONG t0 = ((ULONGLONG)a.ftLastWriteTime.dwHighDateTime << 32) | a.ftLastWriteTime.dwLowDateTime;
    ULONGLONG t1 = ((ULONGLONG)now.dwHighDateTime << 32) | now.dwLowDateTime;
    return t1 < t0 || (t1 - t0) / 10000000ull >= BACKUP_AGE_S;
}

/* .tmp on the disk for good, then in the place of the old file */
static bool commit_file(const wchar_t* path, bool with_backup) {
    wchar_t tmp[MAX_PATH + 16], bak[MAX_PATH + 16];
    ini_sibling(path, L".tmp", tmp, MAX_PATH + 16);
    ini_sibling(path, L".bak", bak, MAX_PATH + 16);
    HANDLE h = CreateFileW(tmp, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    BOOL on_disk = FlushFileBuffers(h);
    CloseHandle(h);
    if (!on_disk) return false;
    /* The backup is a copy made aside and renamed, so it is whole too at every moment */
    if (with_backup && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES && backup_is_due(bak)) {
        wchar_t bt[MAX_PATH + 16];
        ini_sibling(path, L".bak.tmp", bt, MAX_PATH + 16);
        if (CopyFileW(path, bt, FALSE)) {
            HANDLE b = CreateFileW(bt, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
            if (b != INVALID_HANDLE_VALUE) {
                FILETIME now;
                GetSystemTimeAsFileTime(&now);
                SetFileTime(b, NULL, NULL, &now);   /* a copy keeps the old date */
                bool bok = FlushFileBuffers(b) != 0;
                CloseHandle(b);
                if (bok) MoveFileExW(bt, bak, MOVEFILE_REPLACE_EXISTING);
            }
        }
    }
    /* Another program may hold the file for a moment */
    for (int t = 0; t < 10; ++t) {
        if (MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        DWORD e = GetLastError();
        if (e != ERROR_SHARING_VIOLATION && e != ERROR_ACCESS_DENIED) break;
        Sleep(30);
    }
    return false;
}

static DWORD WINAPI commit_proc(LPVOID p) {
    (void)p;
    bool ok = commit_file(g_commit_path, true);
    InterlockedExchange(&g_commit_fail, ok ? 0 : 1);
    InterlockedExchange(&g_commit_busy, 0);
    return 0;
}

void     rata_config_hold(bool on) { g_hold = on; }
uint32_t rata_config_edits(void)   { return g_edits; }

void rata_config_save(const RataAppState* st) {
    if (!st) return;
    g_edits++;
    DWORD now = GetTickCount();
    if (!g_dirty) g_dirty_first = now;
    g_dirty_last = now;
    g_dirty = true;
}

bool rata_config_flush(const RataAppState* st, bool at_once) {
    if (!st) return false;
    if (g_hold) return true;
    if (at_once) {
        while (g_commit_busy) Sleep(1);
    } else if (g_commit_busy) {
        return !g_write_fail && !g_commit_fail;
    }
    DWORD now = GetTickCount();
    if (g_commit_fail && !g_dirty) {   /* the swap failed after the edits were taken: once more */
        g_dirty = true;
        g_dirty_first = g_dirty_last = now;
    }
    if (!g_dirty) return true;
    bool failed = g_write_fail || g_commit_fail;
    if (!at_once) {
        bool due = now - g_dirty_last >= SAVE_PAUSE_MS || now - g_dirty_first >= SAVE_MAX_MS;
        if (failed) due = now - g_dirty_first >= SAVE_RETRY_MS;
        if (!due) return !failed;
    }
    wchar_t tmp[MAX_PATH + 16];
    rata_get_ini_path(g_commit_path, MAX_PATH);
    ini_sibling(g_commit_path, L".tmp", tmp, MAX_PATH + 16);
    g_write_fail = !write_config(st, tmp);
    if (g_write_fail) { g_dirty_first = now; return false; }
    g_dirty = false;
    g_dirty_first = now;
    InterlockedExchange(&g_commit_fail, 0);
    if (!at_once) {
        InterlockedExchange(&g_commit_busy, 1);
        if (QueueUserWorkItem(commit_proc, NULL, WT_EXECUTELONGFUNCTION)) return true;
        InterlockedExchange(&g_commit_busy, 0);
    }
    bool ok = commit_file(g_commit_path, true);
    InterlockedExchange(&g_commit_fail, ok ? 0 : 1);
    return ok;
}

bool rata_config_save_as(const RataAppState* st, const wchar_t* path) {
    if (!st || !path || !path[0] || wcslen(path) >= MAX_PATH) return false;
    wchar_t tmp[MAX_PATH + 16];
    ini_sibling(path, L".tmp", tmp, MAX_PATH + 16);
    if (write_config(st, tmp) && commit_file(path, false)) return true;
    DeleteFileW(tmp);   /* our own temporary file */
    return false;
}

bool rata_config_open(RataAppState* st, const wchar_t* path) {
    if (!st || !path) return false;
    int version = 0;
    bool complete = false;
    rata_state_init_defaults(st);
    if (!read_config(st, path, &version, &complete) || !complete || version < RATA_CONFIG_VERSION) return false;
    finish_load(st, version);
    return true;
}

/* ---------------------------------------------------------------------------------------------
   Presets: a saved group of nodes with their wires and notes, one file each in
   %APPDATA%\RATA\Presets (file name = preset name)
   --------------------------------------------------------------------------------------------- */

void rata_preset_dir(wchar_t* out, size_t cap) {
    wchar_t appdata[MAX_PATH] = L"";
    DWORD n = GetEnvironmentVariableW(L"APPDATA", appdata, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 40) {
        swprintf(out, cap, L"%ls\\RATA", appdata);
        CreateDirectoryW(out, NULL);
        swprintf(out, cap, L"%ls\\RATA\\Presets", appdata);
    } else {
        swprintf(out, cap, L"Presets");
    }
    CreateDirectoryW(out, NULL);
}

static const struct { const char* key; const char* name; } kPresetCat[RATA_PCAT_COUNT] = {
    { "voice",        "Voice" },
    { "guitar_clean", "Guitar: clean & crunch" },
    { "guitar_gain",  "Guitar: high gain & fuzz" },
    { "bass",         "Bass" },
    { "studio",       "Studio & creative" },
    { "record",       "Record" },
    { "looks",        "Camera & looks" },
    { "stream",       "Stream" },
    { "production",   "Full productions" }
};

const char* rata_preset_cat_name(int cat) { return (cat >= 0 && cat < RATA_PCAT_COUNT) ? kPresetCat[cat].name : ""; }

bool rata_preset_cat_is_video(int cat) { return cat >= RATA_PCAT_RECORD; }

/* One line before the first node: category and tags */
static void preset_header_line(const char* line, int8_t* cat, char* tags, size_t cap) {
    int n = (int)strcspn(line, "\r\n");
    if (strncmp(line, "category=", 9) == 0) {
        *cat = -1;
        for (int c = 0; c < RATA_PCAT_COUNT; ++c) {
            if ((int)strlen(kPresetCat[c].key) == n - 9 && strncmp(kPresetCat[c].key, line + 9, (size_t)(n - 9)) == 0) *cat = (int8_t)c;
        }
    } else if (strncmp(line, "tags=", 5) == 0) {
        snprintf(tags, cap, "%.*s", n - 5, line + 5);
    }
}

void rata_preset_install(void) {
    wchar_t src[MAX_PATH], dir[MAX_PATH], pat[MAX_PATH + 16], log[MAX_PATH + 32];
    DWORD n = GetModuleFileNameW(NULL, src, MAX_PATH);
    wchar_t* cut = (n > 0 && n < MAX_PATH - 16) ? wcsrchr(src, L'\\') : NULL;
    if (!cut) return;
    wcscpy(cut, L"\\Presets");
    rata_preset_dir(dir, MAX_PATH);
    if (_wcsicmp(src, dir) == 0) return;
    swprintf(pat, MAX_PATH + 16, L"%ls\\*.rpreset", src);
    swprintf(log, MAX_PATH + 32, L"%ls\\installed.txt", dir);

    /* The names copied before, one per line */
    char* done = NULL;
    size_t len = 0;
    FILE* f = _wfopen(log, L"rb");
    if (f) {
        fseek(f, 0, SEEK_END);
        long sz = ftell(f);
        fseek(f, 0, SEEK_SET);
        done = (sz >= 0) ? (char*)malloc((size_t)sz + 2u) : NULL;
        if (!done) { fclose(f); return; }
        done[0] = '\n';
        len = 1u + fread(done + 1, 1, (size_t)sz, f);
        done[len] = '\0';
        fclose(f);
    }
    f = NULL;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            char nm[MAX_PATH * 3], key[MAX_PATH * 3 + 4];
            wide_to_utf8(fd.cFileName, nm, sizeof(nm));
            snprintf(key, sizeof(key), "\n%s\n", nm);
            if (done && strstr(done, key)) continue;
            if (!f) f = _wfopen(log, L"ab");
            if (!f) break;   /* without the list a deleted preset would come back */
            wchar_t from[MAX_PATH * 2], to[MAX_PATH * 2];
            swprintf(from, MAX_PATH * 2, L"%ls\\%ls", src, fd.cFileName);
            swprintf(to, MAX_PATH * 2, L"%ls\\%ls", dir, fd.cFileName);
            /* A preset of the user's with the same name stays */
            if (CopyFileW(from, to, TRUE) || GetLastError() == ERROR_FILE_EXISTS) fprintf(f, "%s\n", nm);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (f) fclose(f);
    free(done);
}

bool rata_preset_set_category(const wchar_t* path, int cat) {
    wchar_t tmp[MAX_PATH + 8];
    swprintf(tmp, MAX_PATH + 8, L"%ls.tmp", path);
    FILE* in = open_text(path);
    if (!in) return false;
    FILE* out = _wfopen(tmp, L"wb");
    if (!out) { fclose(in); return false; }
    char line[4096];
    bool header = true, ok = false;
    while (fgets(line, sizeof(line), in)) {
        if (line[0] == '[') header = false;
        if (header && strncmp(line, "category=", 9) == 0) continue;
        fputs(line, out);
        if (header && strncmp(line, "rata_preset=", 12) == 0) {
            ok = true;
            if (cat >= 0 && cat < RATA_PCAT_COUNT) fprintf(out, "category=%s\n", kPresetCat[cat].key);
        }
    }
    if (ferror(in) || fflush(out) != 0 || ferror(out)) ok = false;
    fclose(in);
    fclose(out);
    if (!ok || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp);   /* our own temporary file */
        return false;
    }
    return true;
}

bool rata_preset_path_for(const char* name, wchar_t* out, size_t cap) {
    wchar_t wn[96];
    utf8_to_wide(name, wn, 96);
    size_t len = wcslen(wn);
    while (len > 0 && (wn[len - 1] == L' ' || wn[len - 1] == L'.')) wn[--len] = L'\0';
    const wchar_t* s = wn;
    while (*s == L' ') ++s;
    if (!*s) return false;
    for (const wchar_t* p = s; *p; ++p) {
        if (*p < 32 || wcschr(L"<>:\"/\\|?*", *p)) return false;
    }
    wchar_t dir[MAX_PATH];
    rata_preset_dir(dir, MAX_PATH);
    swprintf(out, cap, L"%ls\\%ls.rpreset", dir, s);
    return true;
}

/* A selected Variant node brings its whole variant: every position, Variant In and Out.
   Other selected nodes come alone (taken out of the variant whose inside is open). */
int rata_preset_numbers(const RataAppState* st, const bool* sel_nodes, int* num, bool* var_in) {
    int n = 0;
    memset(var_in, 0, RATA_MAX_VARIANTS * sizeof(bool));
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        int v = (int)nd->var_ref - 1;
        if (nd->used && sel_nodes && sel_nodes[i] && nd->kind == RATA_NODE_VARIANT &&
            v >= 0 && v < RATA_MAX_VARIANTS && st->variants[v].used) var_in[v] = true;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        num[i] = -1;
        const RataNode* nd = &st->nodes[i];
        if (!nd->used && !nd->parked) continue;
        int v = (int)nd->variant - 1, r = (int)nd->var_ref - 1;
        bool whole = (v >= 0 && v < RATA_MAX_VARIANTS && var_in[v]) || (r >= 0 && r < RATA_MAX_VARIANTS && var_in[r]);
        bool alone = !whole && nd->used && sel_nodes && sel_nodes[i] && !rata_variant_is_special(nd->kind) && nd->kind != RATA_NODE_VOICE;
        if (whole || alone) num[i] = n++;
    }
    return n;
}

bool rata_preset_save(const RataAppState* st, const bool* sel_nodes, const bool* sel_notes, const wchar_t* path) {
    if (!st || !path) return false;
    int remap[RATA_MAX_NODES];
    int n_nodes = 0;
    float ox = 1e30f, oy = 1e30f;
    bool var_in[RATA_MAX_VARIANTS];
    bool strip[RATA_MAX_NODES];
    memset(strip, 0, sizeof(strip));
    n_nodes = rata_preset_numbers(st, sel_nodes, remap, var_in);
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (remap[i] < 0) continue;
        strip[i] = nd->variant != 0 && !var_in[nd->variant - 1];
        if (nd->variant != 0 && !strip[i]) continue;   /* inside a variant: moves with it, not the corner */
        if (nd->x < ox) ox = nd->x;
        if (nd->y < oy) oy = nd->y;
    }
    int n_map = 0;
    for (int i = 0; i < rata_top.notes; ++i) {
        const RataNote* n = &st->notes[i];
        if (!n->used || n->kind != RATA_NOTE_MAP || !sel_notes || !sel_notes[i]) continue;
        n_map++;
        if (n->x < ox) ox = n->x;
        if (n->y < oy) oy = n->y;
    }
    if (n_nodes == 0 && n_map == 0) return false;

    /* An overwritten preset stays in its category and is found by the same words */
    int8_t cat = -1;
    char tags[112] = "";
    FILE* f = open_text(path);
    if (f) {
        char line[512];
        while (fgets(line, sizeof(line), f) && line[0] != '[') preset_header_line(line, &cat, tags, sizeof(tags));
        fclose(f);
    }
    /* Written next to the target first, then swapped in, so a failed write keeps the old file */
    wchar_t tmp[MAX_PATH + 8];
    swprintf(tmp, MAX_PATH + 8, L"%ls.tmp", path);
    f = _wfopen(tmp, L"wb");
    if (!f) return false;
    NodeSaveCtx cx = { st, remap, ox, oy };
    fprintf(f, "rata_preset=1\n");
    if (cat >= 0) fprintf(f, "category=%s\n", kPresetCat[cat].key);
    if (tags[0])  fprintf(f, "tags=%s\n", tags);
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (remap[i] < 0) continue;
        RataNode nd = st->nodes[i];
        if (strip[i]) { nd.variant = 0; nd.vpos = 0; nd.parked = false; }
        save_node(f, remap[i], &nd, &cx);
    }
    for (int v = 0; v < rata_top.variants; ++v) {
        if (var_in[v]) save_variant(f, v, &st->variants[v], false);
    }
    int pi = 0;
    for (int i = 0; i < rata_top.pwires; ++i) {
        const RataPortWire* p = &st->pwires[i];
        if (!p->used || p->variant >= RATA_MAX_VARIANTS || !var_in[p->variant]) continue;
        int node = -1;
        if (p->node >= 0) {
            node = (p->node < RATA_MAX_NODES) ? remap[p->node] : -1;
            if (node < 0) continue;   /* an outside node left out of the preset */
        }
        save_pwire(f, pi++, st, i, node, p->variant);
    }
    int wi = 0;
    for (int i = 0; i < rata_top.wires; ++i) {
        const RataWire* wr = &st->wires[i];
        if ((!wr->used && !wr->parked) || wr->derived) continue;
        if (wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES || wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) continue;
        if (remap[wr->src_node] < 0 || remap[wr->dst_node] < 0) continue;
        RataWire c = *wr;
        if (strip[wr->src_node] || strip[wr->dst_node]) { c.variant = 0; c.vpos = 0; c.parked = false; }
        save_wire(f, wi++, &c, remap[wr->src_node], remap[wr->dst_node], st->nodes[wr->dst_node].kind == RATA_NODE_LAYOUT);
    }
    int ni = 0;
    for (int i = 0; i < rata_top.notes; ++i) {
        const RataNote* n = &st->notes[i];
        if (n->kind == RATA_NOTE_MAP) {
            /* Map notes of a variant that comes along go with it, every position's */
            int v = (int)n->variant - 1;
            bool with_var = (n->used || n->parked) && v >= 0 && v < RATA_MAX_VARIANTS && var_in[v];
            if (with_var) {
                save_note(f, ni++, n, -1, ox, oy);
            } else if (n->used && sel_notes && sel_notes[i]) {
                RataNote c = *n;
                c.variant = 0; c.vpos = 0; c.parked = false;
                save_note(f, ni++, &c, -1, ox, oy);
            }
            continue;
        }
        if (!n->used) continue;
        if (n->node >= 0 && n->node < RATA_MAX_NODES && remap[n->node] >= 0) {
            save_note(f, ni++, n, remap[n->node], 0.0f, 0.0f);
        }
    }
    bool ok = (fflush(f) == 0);
    fclose(f);
    if (!ok || !MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(tmp);   /* our own temporary file */
        return false;
    }
    return true;
}

RataPreset* rata_preset_load(const wchar_t* path) {
    FILE* f = open_text(path);
    if (!f) return NULL;
    RataPreset* p = (RataPreset*)calloc(1, sizeof(RataPreset));
    if (!p) { fclose(f); return NULL; }
    char line[4096];
    int cur_node = -1, cur_wire = -1, cur_note = -1, cur_var = -1, cur_pw = -1;
    bool is_preset = false;
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (!line[0] || line[0] == '#' || line[0] == ';') continue;
        if (line[0] == '[') {
            cur_node = cur_wire = cur_note = cur_var = cur_pw = -1;
            if (strncmp(line, "[variant ", 9) == 0) {
                int i = atoi(line + 9);
                if (i >= 0 && i < RATA_MAX_VARIANTS) { cur_var = i; rata_top_raise(&rata_top.variants, i); variant_init(&p->variants[i]); }
            } else if (strncmp(line, "[pwire ", 7) == 0) {
                int i = atoi(line + 7);
                if (i >= 0 && i < RATA_MAX_PORT_WIRES) { cur_pw = i; rata_top_raise(&rata_top.pwires, i); pwire_init(&p->pwires[i]); }
            } else if (strncmp(line, "[node ", 6) == 0) {
                int i = atoi(line + 6);
                if (i >= 0 && i < RATA_MAX_NODES) {
                    cur_node = i;
                    rata_top_raise(&rata_top.nodes, i);
                    RataNode* nd = &p->nodes[i];
                    memset(nd, 0, sizeof(*nd));
                    nd->used = true;
                    nd->w = 168.0f;
                    nd->h = 68.0f;
                    rata_node_init_defaults(nd);
                    if (i + 1 > p->n_nodes) p->n_nodes = i + 1;
                }
            } else if (strncmp(line, "[wire ", 6) == 0) {
                int i = atoi(line + 6);
                if (i >= 0 && i < RATA_MAX_WIRES) {
                    cur_wire = i;
                    rata_top_raise(&rata_top.wires, i);
                    RataWire* wr = &p->wires[i];
                    memset(wr, 0, sizeof(*wr));
                    wr->used = true;
                    wr->vid_w = 1.0f;
                    wr->vid_h = 1.0f;
                    wr->vid_aspect = RATA_ASP_FREE;
                    wr->vid_filter = RATA_SCALER_BILINEAR;
                    if (i + 1 > p->n_wires) p->n_wires = i + 1;
                }
            } else if (strncmp(line, "[note ", 6) == 0) {
                int i = atoi(line + 6);
                if (i >= 0 && i < RATA_MAX_NOTES) {
                    cur_note = i;
                    rata_top_raise(&rata_top.notes, i);
                    note_init(&p->notes[i]);
                    if (i + 1 > p->n_notes) p->n_notes = i + 1;
                }
            }
            continue;
        }
        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* k = line;
        const char* v = eq + 1;
        if (cur_node >= 0) {
            if (strcmp(k, "ref_name") == 0)      snprintf(p->ref_name[cur_node], sizeof(p->ref_name[0]), "%s", v);
            else if (strncmp(k, "ref_", 4) == 0) load_bus_key(&p->ref_bus[cur_node], k + 4, v);
            else if (strcmp(k, "dev_name") == 0) snprintf(p->dev_name[cur_node], sizeof(p->dev_name[0]), "%s", v);
            else                                 load_node_key(&p->nodes[cur_node], k, v);
        } else if (cur_wire >= 0) {
            load_wire_key(&p->wires[cur_wire], k, v);
        } else if (cur_note >= 0) {
            load_note_key(&p->notes[cur_note], k, v);
        } else if (cur_var >= 0) {
            load_variant_key(&p->variants[cur_var], k, v);
        } else if (cur_pw >= 0) {
            load_pwire_key(&p->pwires[cur_pw], k, v);
        } else if (strcmp(k, "rata_preset") == 0) {
            is_preset = true;
        } else if (strcmp(k, "new_layouts") == 0) {
            p->new_layouts = parse_bool(v);
        }
    }
    fclose(f);
    if (!is_preset) { free(p); return NULL; }
    for (int i = 0; i < p->n_nodes; ++i) if (p->nodes[i].used) clean_node(&p->nodes[i]);
    /* Drop references to nodes the file does not hold */
    for (int i = 0; i < p->n_wires; ++i) {
        RataWire* wr = &p->wires[i];
        if (wr->used && (wr->src_node < 0 || wr->src_node >= p->n_nodes || !p->nodes[wr->src_node].used ||
                         wr->dst_node < 0 || wr->dst_node >= p->n_nodes || !p->nodes[wr->dst_node].used)) wr->used = false;
    }
    for (int i = 0; i < p->n_notes; ++i) {
        RataNote* n = &p->notes[i];
        if (n->used && n->kind != RATA_NOTE_MAP &&
            (n->node < 0 || n->node >= p->n_nodes || !p->nodes[n->node].used)) n->used = false;
    }
    RataAppState* st = (RataAppState*)calloc(1, sizeof(RataAppState));   /* saved when its analyzers were cards: room for them */
    if (st) {
        memcpy(st->nodes, p->nodes, (size_t)p->n_nodes * sizeof(st->nodes[0]));
        memcpy(st->wires, p->wires, (size_t)p->n_wires * sizeof(st->wires[0]));
        memcpy(st->notes, p->notes, (size_t)p->n_notes * sizeof(st->notes[0]));
        if (rata_make_room(st)) {
            memcpy(p->nodes, st->nodes, (size_t)p->n_nodes * sizeof(st->nodes[0]));
            memcpy(p->notes, st->notes, (size_t)p->n_notes * sizeof(st->notes[0]));
        }
        free(st);
    }
    return p;
}

/* Listing: name from the file name, counts from a quick scan */
static RataPresetInfo g_presets[RATA_MAX_PRESETS];
static int            g_n_presets = 0;

static void scan_preset_info(RataPresetInfo* pi) {
    FILE* f = open_text(pi->path);
    if (!f) return;
    char line[512];
    bool in_node = false, header = true;
    while (fgets(line, sizeof(line), f)) {
        if (line[0] == '[') {
            header = false;
            in_node = strncmp(line, "[node ", 6) == 0;
            if (in_node) pi->n_nodes++;
            else if (strncmp(line, "[note ", 6) == 0) pi->n_notes++;
        } else if (header) {
            preset_header_line(line, &pi->cat, pi->tags, sizeof(pi->tags));
        } else if (in_node && strncmp(line, "kind=", 5) == 0) {
            int k = atoi(line + 5);
            if (k == RATA_NODE_SCREEN || k == RATA_NODE_LAYOUT || k == RATA_NODE_VIDEO_PROC || k == RATA_NODE_VIDEO_ENC || k == RATA_NODE_IMAGE_ENC) pi->media |= 2u;
            else if (k != RATA_NODE_EXPORT && k != RATA_NODE_STREAM) pi->media |= 1u;
        }
    }
    fclose(f);
}

void rata_preset_refresh(void) {
    g_n_presets = 0;
    wchar_t dir[MAX_PATH], pat[MAX_PATH + 16];
    rata_preset_dir(dir, MAX_PATH);
    swprintf(pat, MAX_PATH + 16, L"%ls\\*.rpreset", dir);
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat, &fd);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (g_n_presets >= RATA_MAX_PRESETS) break;
        RataPresetInfo* pi = &g_presets[g_n_presets];
        memset(pi, 0, sizeof(*pi));
        pi->cat = -1;
        swprintf(pi->path, MAX_PATH, L"%ls\\%ls", dir, fd.cFileName);
        wchar_t nm[MAX_PATH];
        wcsncpy(nm, fd.cFileName, MAX_PATH - 1);
        nm[MAX_PATH - 1] = L'\0';
        wchar_t* dot = wcsrchr(nm, L'.');
        if (dot) *dot = L'\0';
        wide_to_utf8(nm, pi->name, sizeof(pi->name));
        scan_preset_info(pi);
        g_n_presets++;
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    /* By name, case-insensitive */
    for (int a = 1; a < g_n_presets; ++a) {
        RataPresetInfo v = g_presets[a];
        int b = a - 1;
        while (b >= 0 && _stricmp(g_presets[b].name, v.name) > 0) { g_presets[b + 1] = g_presets[b]; --b; }
        g_presets[b + 1] = v;
    }
}

const RataPresetInfo* rata_preset_list(int* out_n) {
    if (out_n) *out_n = g_n_presets;
    return g_presets;
}
