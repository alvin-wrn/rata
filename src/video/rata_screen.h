#ifndef RATA_SCREEN_H
#define RATA_SCREEN_H

#include "common/rata_types.h"
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

#define RATA_MAX_LAYOUT_LAYERS 16

typedef struct RataLayoutLayer {
    wchar_t          dev_id[256];
    RataScreenAspect aspect;
    RataScreenFit    fit;
    bool             cursor;
    float            x;
    float            y;
    float            w;
    float            h;
    bool             black;
    bool             hidden;
    float            crop_x;
    float            crop_y;
    float            crop_w;
    float            crop_h;
    bool             outline_on;
    uint32_t         outline_px;
    uint32_t         outline_rgb;
    bool             hsl_on;
    float            hue;
    float            sat;
    float            light;
    RataEqCurve      curve;
} RataLayoutLayer;

bool rata_screen_get_cached_cam_dims(const wchar_t* dev_id, uint32_t* out_w, uint32_t* out_h);
void rata_screen_set_cached_cam_dims(const wchar_t* dev_id, uint32_t w, uint32_t h);
/* Returns true only the first time it is called for a camera, and never while RATA is
 * capturing from it: opening a camera just to read its size is expensive (Wi-Fi/virtual
 * cameras such as iVCam renegotiate with the phone) and must not be repeated on every
 * device-list refresh. */
bool rata_screen_cam_probe_claim(const wchar_t* dev_id);

void rata_screen_eval_light_curve_lut(const RataEqCurve* curve, uint8_t out_lut[256]);
float rata_screen_get_aspect_float(const RataNode* screen_nd, RataScreenAspect asp);

typedef struct RataScreenStatus {
    bool     recording;
    bool     has_error;
    uint32_t out_w;
    uint32_t out_h;
    uint32_t fps;
    uint32_t actual_fps;
    uint64_t elapsed_ms;
    uint64_t frames_written;
    wchar_t  last_file[260];
    char     status_text[96];
} RataScreenStatus;

void rata_screen_init_all(void);
void rata_screen_shutdown_all(void);

/* Resolve video output dimensions (always even, clamped safely for H.264). */
void rata_screen_resolve_dims(const RataNode* nd, uint32_t* out_w, uint32_t* out_h);

/* Resolve active save directory into `out` (node custom dir or %USERPROFILE%\Videos\RATA). */
void rata_screen_get_save_dir(const RataNode* nd, wchar_t* out, size_t cap);

/* Collect connected Screen -> Layout video wires sorted by z-order. */
int rata_screen_collect_layout_layers(const RataAppState* st, int layout_node_idx,
                                      int* out_wire_idxs, RataLayoutLayer* out_layers, int max_layers);

bool rata_screen_start(int node_idx, const RataAppState* st, uint32_t engine_sr);
void rata_screen_stop(int node_idx);
bool rata_screen_is_recording(int node_idx);
void rata_screen_get_status(int node_idx, RataScreenStatus* out);
void rata_screen_update_layout_live(int node_idx, const RataAppState* st);

/* Live source frame rate of each view (layer, in z-order) of a node, measured over the
 * last second while that node is previewed or recorded. `out_peak` is the highest rate
 * seen since the view's source was connected. Returns the number of views, 0 if stale. */
int rata_screen_get_view_fps(int node_idx, uint32_t* out_cur, uint32_t* out_peak, int max_views);

/* Last camera open failure (HRESULT), 0 while frames are flowing / no failure. */
long rata_screen_get_cam_error(void);
/* True when RATA.exe runs from a drive Windows' camera service rejects (Google Drive,
 * network shares): cameras then fail to open with ERROR_NOT_FOUND. */
bool rata_screen_running_from_virtual_drive(void);

/* Lock-free real-time push called from rata_audio.c audio thread (never blocks). */
void rata_screen_push_audio(int node_idx, const float* interleaved_lr, uint32_t frames,
                            uint32_t sr, bool muted);

/* Live inspector preview for both RATA_NODE_SCREEN and RATA_NODE_LAYOUT. */
void rata_screen_preview_sync(int node_idx, const RataAppState* st);
bool rata_screen_preview_blit(uint32_t* dst_px, int dst_w, int dst_h, RECT box,
                              uint32_t bg_rgb, uint32_t* out_pw, uint32_t* out_ph);
uint32_t rata_screen_preview_seq(void);

#endif
