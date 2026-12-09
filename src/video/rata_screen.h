#ifndef RATA_SCREEN_H
#define RATA_SCREEN_H

/* Video sources (monitors, windows, cameras), composition of video chains
   (Screen -> Video Processors -> Layout -> Video Processors), the inspector preview and the
   frame producer of each running Video Encoder. Files are written by rata_export. */

#include "common/rata_types.h"
#include "common/rata_fx.h"
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

#define RATA_MAX_LAYOUT_LAYERS 64
#define RATA_MAX_VFX           32

/* One Video Processor resolved for rendering */
typedef struct RataVideoFx {
    RataVideoProcType type;
    uint32_t          lut;       /* Color: number of its .cube LUT (video/rata_vfx.h), 0 = none */
    float             v[RATA_FX_MAX_PARAMS];       /* HSL: hue (deg), saturation (%), lightness (%) */
    RataEqCurve       curve[RATA_FX_MAX_CURVES];   /* Light Curve: curve[0] */
} RataVideoFx;

/* One view drawn into a frame. x/y/w/h are normalized to the output frame. */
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
    float            transp;               /* 0 opaque .. 1 invisible */
    uint8_t          filter;               /* RataScaleFilter */
    uint8_t          blend;                /* RataBlendMode */
    float            crop_x;
    float            crop_y;
    float            crop_w;
    float            crop_h;
    uint8_t          orient_q;             /* Source turned clockwise by orient_q quarter turns, */
    bool             flip_h, flip_v;       /* then mirrored */
    float            src_v[RATA_SRC_V];    /* Settings of the source (rata_fx_def_source) */
    float            level;                /* Residual rotation (deg) done by fx[0] (Transform) */
    int              n_fx;                 /* Video Processors between the Screen and the Layout */
    RataVideoFx      fx[RATA_MAX_VFX];
} RataLayoutLayer;

/* Everything needed to render the output of one video node into a frame */
typedef struct RataVideoJob {
    RataLayoutLayer layers[RATA_MAX_LAYOUT_LAYERS];
    int             num_layers;            /* from here on it is cleared and copied whole: job_clear, job_copy */
    int             n_post;                /* Video Processors after the root (Layout or Screen) */
    RataVideoFx     post[RATA_MAX_VFX];
    float           post_x, post_y, post_w, post_h; /* Frame area the root occupies (normalized) */
    uint32_t        solo_sig;              /* Layout: which picture it shows (view in fullscreen, active Variants) */
    bool            skip_covered;          /* Views under an opaque one are not drawn */
    float           fade_ms;               /* Layout: transition when solo_sig changes (0 cut) */
    uint8_t         trans;                 /* RataTransition */
} RataVideoJob;

bool rata_screen_get_cached_cam_dims(const wchar_t* dev_id, uint32_t* out_w, uint32_t* out_h);
void rata_screen_set_cached_cam_dims(const wchar_t* dev_id, uint32_t w, uint32_t h);
/* What is known of a camera: its modes and controls once RATA has opened it, and the mode it runs in. Text for the
 * inspector, up to three lines; false when it has not been opened yet. */
bool rata_screen_cam_info(const wchar_t* dev_id, wchar_t out[3][160]);
/* Sources RATA draws itself, with transparency: an image file ("IMG:path"), a color ("COL:"), a text
 * ("TXT:font|text"). Size of the picture of such a Screen node; false when an image cannot be read. */
bool rata_screen_is_drawn(const wchar_t* dev_id);
bool rata_screen_drawn_size(const RataNode* nd, uint32_t* out_w, uint32_t* out_h);
/* Returns true only the first time it is called for a camera, and never while RATA is
 * capturing from it: opening a camera just to read its size is expensive (Wi-Fi/virtual
 * cameras such as iVCam renegotiate with the phone) and must not be repeated on every
 * device-list refresh. */
bool rata_screen_cam_probe_claim(const wchar_t* dev_id);

void  rata_screen_eval_light_curve_lut(const RataEqCurve* curve, uint8_t out_lut[256]);
float rata_screen_get_aspect_float(const RataNode* screen_nd, RataScreenAspect asp);

void rata_screen_init_all(void);
void rata_screen_shutdown_all(void);

/* Frame size of a node: Layout canvas, Video Encoder output or Screen native size
   (always even, at most 3840 on the long side). */
void rata_screen_resolve_dims(const RataNode* nd, uint32_t* out_w, uint32_t* out_h);

/* What a Screen node shows, without what its settings do to it; even, at most 3840 on the long side */
void rata_screen_source_size(const RataNode* nd, uint32_t* out_w, uint32_t* out_h);

/* %USERPROFILE%\Videos\RATA */
void rata_screen_default_save_dir(wchar_t* out, size_t cap);

/* Views of a Layout (its input wires sorted by z-order), each traced back through its
   Video Processors to the Screen. Coordinates are normalized to the Layout canvas. */
int rata_screen_collect_layout_layers(const RataAppState* st, int layout_node_idx,
                                      int* out_wire_idxs, RataLayoutLayer* out_layers, int max_layers);

/* Builds the render job of a video node (Screen, Layout, Video Processor or Video Encoder)
   for an out_w x out_h frame; `fit` places the root inside the frame. False when the node
   has no video source. */
bool rata_screen_build_job(const RataAppState* st, int node_idx, uint32_t out_w, uint32_t out_h,
                           RataScreenFit fit, RataVideoJob* out_job);

/* ---- Video Encoder frame producer -------------------------------------------------- */

/* Pixels a subscriber receives */
typedef enum RataVencPix {
    RATA_VENC_NV12 = 0,   /* BT.709 limited range, w*h*3/2 bytes */
    RATA_VENC_BGRA,       /* 8-bit full range, alpha 255, w*h*4 bytes, top row first */
    RATA_VENC_P010,       /* 10 bits limited range, w*h*3 bytes: colours as rata_venc_color says */
    RATA_VENC_F16,        /* RGBA half floats, w*h*8 bytes: the frame itself (media/rata_hdr.h for HDR) */
    RATA_VENC_PIXES
} RataVencPix;

/* What the frames of an encoder are made of. The 8-bit formats are there always, tone mapped when the frame is HDR */
typedef enum RataVencColor { RATA_VCOLOR_SDR = 0, RATA_VCOLOR_SDR10, RATA_VCOLOR_PQ, RATA_VCOLOR_HLG, RATA_VCOLOR_COUNT } RataVencColor;
RataVencColor rata_venc_color(const RataNode* enc);
/* The size of the frames of a Video or Image Encoder */
void rata_venc_size(const RataAppState* st, int enc_node, uint32_t* out_w, uint32_t* out_h);

/* Called on the encoder's thread for every frame: `mf_buffer` is an IMFMediaBuffer* with the
   picture (AddRef it to keep it, never write to it), pts in 100 ns units since the shared start
   time. */
typedef void (*RataVencFrameFn)(void* user, void* mf_buffer, int64_t pts_hns, int64_t now_hns);

typedef struct RataVencRun RataVencRun;

RataVencRun* rata_venc_start(int enc_node, const RataAppState* st, int64_t t0_qpc,
                             RataVencFrameFn fn, void* user);
/* The same with a choice of pixels (rata_venc_start delivers NV12) */
RataVencRun* rata_venc_start_ex(int enc_node, const RataAppState* st, int64_t t0_qpc, RataVencPix pix,
                                RataVencFrameFn fn, void* user);
/* A Screen node as its source gives it, w x h, NV12, a frame whenever there is a new one */
RataVencRun* rata_venc_start_source(int node, const RataAppState* st, int64_t t0_qpc, uint32_t w, uint32_t h, uint32_t fps,
                                    RataVencFrameFn fn, void* user);
void rata_venc_stop(RataVencRun* run);
void rata_venc_update_live(RataVencRun* run, const RataAppState* st);
void rata_venc_get_info(RataVencRun* run, uint32_t* out_w, uint32_t* out_h, uint32_t* out_fps,
                        bool* out_lock, uint32_t* out_actual_fps);
/* True while the encoder composes its frames on the GPU (false: CPU path) */
bool rata_venc_uses_gpu(RataVencRun* run);

/* ---- Diagnostics ------------------------------------------------------------------- */

/* Live source frame rate of each view (layer, in z-order) of a node, measured over the
 * last second while that node is previewed or encoded. `out_peak` is the highest rate
 * seen since the view's source was connected. Returns the number of views, 0 if stale. */
int rata_screen_get_view_fps(int node_idx, uint32_t* out_cur, uint32_t* out_peak, int max_views);

/* Last camera open failure (HRESULT), 0 while frames are flowing / no failure. */
long rata_screen_get_cam_error(void);
/* True when RATA.exe runs from a drive Windows' camera service rejects (Google Drive,
 * network shares): cameras then fail to open with ERROR_NOT_FOUND. */
bool rata_screen_running_from_virtual_drive(void);

/* ---- Inspector preview (any video node) -------------------------------------------- */

void rata_screen_preview_sync(int node_idx, const RataAppState* st);
bool rata_screen_preview_blit(uint32_t* dst_px, int dst_w, int dst_h, RECT box,
                              uint32_t bg_rgb, uint32_t* out_pw, uint32_t* out_ph);
/* Copies the preview picture (BGRA, rows packed at its width, at most cap_w x cap_h) */
bool rata_screen_preview_copy(uint32_t* dst, uint32_t cap_w, uint32_t cap_h, uint32_t* out_w, uint32_t* out_h);
#define RATA_SCREEN_PREVIEW_MAX_W 320u
#define RATA_SCREEN_PREVIEW_MAX_H 180u
uint32_t rata_screen_preview_seq(void);

/* Pictures for the video analyzers: what each node shows, at output resolution up to 1920x1080 on the long x short
 * side. All of them come from the same capture of every source, so they are of the same moment. UI thread, once per paint:
 * want says which nodes need theirs (they are drawn until 600 ms after the last call; not calling it keeps the pictures
 * there are), latch makes the newest ones current, get gives a node's: BGRA, rows packed, alpha undefined, NULL while there
 * is none. The pointer is good until the next latch or want; *seq is another number when the picture is another one. */
#define RATA_SCREEN_ANALYSIS_MAX_PX (1920u * 1080u)
void            rata_screen_analysis_want(const RataAppState* st, const int* nodes, int n);
bool            rata_screen_analysis_new(void);    /* latch would bring one; also keeps them coming without a want */
void            rata_screen_analysis_latch(void);
const uint32_t* rata_screen_analysis_get(int node_idx, uint32_t* seq, uint32_t* w, uint32_t* h);

#endif
