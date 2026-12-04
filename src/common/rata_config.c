#include "common/rata_config.h"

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
    cfg->zoom           = 1.00f;
    cfg->pan_x          = 0.0f;
    cfg->pan_y          = 0.0f;
    cfg->show_dots      = true;
    cfg->show_grid      = false;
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
    if (!isfinite(cfg->zoom) || cfg->zoom < RATA_ZOOM_MIN) cfg->zoom = RATA_ZOOM_MIN;
    if (cfg->zoom > RATA_ZOOM_MAX) cfg->zoom = RATA_ZOOM_MAX;
    if (!isfinite(cfg->pan_x)) cfg->pan_x = 0.0f;
    if (!isfinite(cfg->pan_y)) cfg->pan_y = 0.0f;
    if (cfg->win_w < 640)  cfg->win_w = 640;
    if (cfg->win_h < 420)  cfg->win_h = 420;
    if (cfg->win_w > 7680) cfg->win_w = 7680;
    if (cfg->win_h > 4320) cfg->win_h = 4320;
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

void rata_config_load(RataViewConfig* cfg) {
    if (!cfg) return;
    rata_config_init_defaults(cfg);

    wchar_t path[MAX_PATH];
    rata_get_ini_path(path, MAX_PATH);
    FILE* f = _wfopen(path, L"rb");
    if (!f) return;

    char line[512];
    while (fgets(line, sizeof(line), f)) {
        size_t len = strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = '\0';
        if (!line[0] || line[0] == '#' || line[0] == ';') continue;

        char* eq = strchr(line, '=');
        if (!eq) continue;
        *eq = '\0';
        const char* k = line;
        const char* v = eq + 1;

        if (strcmp(k, "theme") == 0)               cfg->theme = (atoi(v) == 1) ? RATA_THEME_LIGHT : RATA_THEME_DARK;
        else if (strcmp(k, "buffer_samples") == 0) cfg->buffer_samples = (uint32_t)atoi(v);
        else if (strcmp(k, "audio_mode") == 0)     cfg->audio_mode = (atoi(v) == 1) ? RATA_MODE_EXCLUSIVE : RATA_MODE_SHARED;
        else if (strcmp(k, "zoom") == 0)           cfg->zoom  = (float)atof(v);
        else if (strcmp(k, "pan_x") == 0)     cfg->pan_x = (float)atof(v);
        else if (strcmp(k, "pan_y") == 0)     cfg->pan_y = (float)atof(v);
        else if (strcmp(k, "show_dots") == 0) cfg->show_dots = (atoi(v) != 0);
        else if (strcmp(k, "show_grid") == 0) cfg->show_grid = (atoi(v) != 0);
        else if (strcmp(k, "win_x") == 0)     { cfg->win_x = atoi(v); cfg->win_pos_valid = true; }
        else if (strcmp(k, "win_y") == 0)     { cfg->win_y = atoi(v); cfg->win_pos_valid = true; }
        else if (strcmp(k, "win_w") == 0)     cfg->win_w = atoi(v);
        else if (strcmp(k, "win_h") == 0)     cfg->win_h = atoi(v);
        else if (strcmp(k, "win_max") == 0)   cfg->win_max = (atoi(v) != 0);
    }

    fclose(f);
    rata_config_clamp(cfg);
}

void rata_config_save(const RataViewConfig* cfg) {
    if (!cfg) return;
    wchar_t path[MAX_PATH];
    rata_get_ini_path(path, MAX_PATH);
    FILE* f = _wfopen(path, L"wb");
    if (!f) return;

    fprintf(f, "theme=%d\n",          (int)cfg->theme);
    fprintf(f, "buffer_samples=%u\n", (unsigned)cfg->buffer_samples);
    fprintf(f, "audio_mode=%d\n",     (int)cfg->audio_mode);
    fprintf(f, "zoom=%.4f\n",         cfg->zoom);
    fprintf(f, "pan_x=%.2f\n",   cfg->pan_x);
    fprintf(f, "pan_y=%.2f\n",   cfg->pan_y);
    fprintf(f, "show_dots=%d\n", cfg->show_dots ? 1 : 0);
    fprintf(f, "show_grid=%d\n", cfg->show_grid ? 1 : 0);
    fprintf(f, "win_x=%d\n",     (int)cfg->win_x);
    fprintf(f, "win_y=%d\n",     (int)cfg->win_y);
    fprintf(f, "win_w=%d\n",     (int)cfg->win_w);
    fprintf(f, "win_h=%d\n",     (int)cfg->win_h);
    fprintf(f, "win_max=%d\n",   cfg->win_max ? 1 : 0);
    fclose(f);
}
