#ifndef RATA_VFX_H
#define RATA_VFX_H

/* Pixel math of the Video Processors, shared by both renderers.

   rata_vfx_prepare() turns a node's settings into a RataVideoFx (values and curves only).
   rata_vfx_tables() and rata_vfx_consts() derive what the pixel math reads from it: float tables
   of the tone stage and the curves, and the shader constants. The same numbers drive
   rata_vfx_cpu() here (inspector preview, CPU fallback) and the GPU passes in rata_gpu.c, with
   the same formulas.

   Pictures are float RGBA 0..1 with straight alpha; nothing is rounded to 8 bits before
   rata_vfx_put() / the GPU output pass, which dither. Pixel sizes in the parameters are
   given for a 1080-line picture and scale with the height of the view's box. The keyer and the
   transparent edge of Transform write alpha; everything else keeps it. */

#include "video/rata_screen.h"
#include <stdbool.h>
#include <stdint.h>

/* ---- Tables ------------------------------------------------------------------------------- */

#define RATA_VFX_TAB_N 1024
enum {
    RATA_VFX_TAB_R = 0, RATA_VFX_TAB_G, RATA_VFX_TAB_B,                   /* tone stage, 0..1 -> 0..1 */
    RATA_VFX_TAB_HUE_SAT, RATA_VFX_TAB_HUE_HUE, RATA_VFX_TAB_LUMA_SAT,    /* fractions, 0 = neutral */
    RATA_VFX_TAB_HUE_LUMA, RATA_VFX_TAB_SAT_SAT, RATA_VFX_TAB_LUMA_LUMA,
    RATA_VFX_TAB_LUT_R, RATA_VFX_TAB_LUT_G, RATA_VFX_TAB_LUT_B,           /* 1D .cube */
    RATA_VFX_TAB_CAM_R, RATA_VFX_TAB_CAM_G, RATA_VFX_TAB_CAM_B,           /* camera log to scene light, with exposure */
    RATA_VFX_TAB_CAM_OUT,                                                  /* scene light into the frame, at rata_camlog_u */
    RATA_VFX_TAB_CAM_TONE_R, RATA_VFX_TAB_CAM_TONE_G, RATA_VFX_TAB_CAM_TONE_B,   /* the same and then the tone stage */
    RATA_VFX_TABS
};
typedef struct RataVfxTab {
    uint32_t id;                                   /* unique per content, never 0 */
    float    t[RATA_VFX_TABS][RATA_VFX_TAB_N];     /* hue rows are periodic */
} RataVfxTab;

/* Tables of a Color or Light Curve processor, cached per thread. NULL: out of memory. The signal they work on is
   sRGB; with pq, PQ (the processors of an HDR frame), for the light Exposure and White Balance multiply */
const RataVfxTab* rata_vfx_tables(const RataVideoFx* fx);
const RataVfxTab* rata_vfx_tables_pq(const RataVideoFx* fx, bool pq);

/* ---- .cube LUTs --------------------------------------------------------------------------- */

typedef struct RataLut {
    int      n;              /* 3D: n^3 entries, red fastest; 1D: n entries */
    bool     is_1d;
    float    lo[3], hi[3];   /* input domain */
    float*   rgb;            /* 3 floats per entry */
    wchar_t  title[64];
} RataLut;

/* Loads a .cube file once and returns its number (0: cannot be read); later calls with the same
   path return it at once. A changed file is read again after rata_lut_refresh(). Loaded LUTs stay
   in memory, so a number stays valid in every thread. */
uint32_t       rata_lut_load(const wchar_t* path);
void           rata_lut_refresh(const wchar_t* path);
const RataLut* rata_lut_get(uint32_t id);
/* Parser, also used by the tests. The result is freed with rata_lut_free */
bool           rata_lut_parse(const char* text, size_t len, RataLut* out);
void           rata_lut_free(RataLut* l);

/* ---- Processors --------------------------------------------------------------------------- */

#define RATA_VFX_K 10
typedef struct RataVfxK { float k[RATA_VFX_K][4]; } RataVfxK;

/* False when the processor would not change the picture (off, or every control neutral) */
bool rata_vfx_prepare(RataVideoFx* fx, const RataNode* nd);
/* Constants of the processor's own pixel pass for a box of bw x bh pixels (layouts are listed in
   rata_vfx.c, next to each formula) */
void rata_vfx_consts(const RataVideoFx* fx, float bw, float bh, RataVfxK* out);
/* Of a Color processor with a camera's log: its colours into BT.709, or BT.2020 (HDR frames); rata_vfx_consts
   gives the BT.709 ones */
void rata_vfx_cam_consts(const RataVideoFx* fx, bool bt2020, RataVfxK* out);
/* True when the processor can write transparency */
bool rata_vfx_writes_alpha(const RataVideoFx* fx);

/* Where a w x h buffer sits: its top left pixel is pixel (ox, oy) of the view's box */
typedef struct RataVfxArea { int w, h, ox, oy, bw, bh; } RataVfxArea;

/* Runs one processor in place on a packed float RGBA buffer. alpha: the picture has transparent
   parts (colours are weighted by alpha wherever neighbours are averaged) */
void rata_vfx_cpu(const RataVideoFx* fx, const RataVfxArea* a, float* px, bool alpha, uint32_t frame);
/* Leading Transform on the CPU: draws `src` (sw x sh, the whole box resampled to any size) into px */
void rata_vfx_transform_from(const RataVideoFx* fx, const RataVfxArea* a, const float* src, int sw, int sh,
                             bool alpha, float* px);
/* Size the picture of a bw x bh box is worth resampling to before a leading Transform, from a
   source of sw x sh: what the zoom will show, never more than the source has */
void rata_vfx_transform_presize(const RataVideoFx* fx, int bw, int bh, int sw, int sh, int* pw, int* ph);
/* Inverse 2x2 map of Transform for an area of aspect w / h: source = M * (dst - t), in units of
   half the area height around its centre */
void rata_vfx_transform_matrix(const RataVideoFx* fx, float aspect, float m[4], float t[2]);

/* ---- Scaling ------------------------------------------------------------------------------ */

/* Kernel of a scaling filter: weight of a texel at distance x (texels of the coarser grid) */
float rata_vfx_kernel(int filter, float x);
float rata_vfx_kernel_radius(int filter);
/* The filter Auto stands for at a ratio of source to output size */
int   rata_vfx_filter_for(int filter, float ratio);

/* Weights of one axis: output pixel i of n_out (box of f pixels, first one o0) reads the returned
   number of texels from first[i] on (the reader clamps them to 0..n_src-1). wgt NULL: only the
   number; cap: texels per pixel wgt has room for */
int   rata_vfx_axis(int filter, int n_src, int f, int o0, int n_out, int* first, float* wgt, int cap);

/* A source area and how it lands in the box (fx, fy, fw, fh) */
typedef struct RataVfxScale {
    const uint8_t* px;              /* BGRA, stride src_w pixels */
    int            src_w;
    int            sx, sy, sw, sh;
    int            q;               /* clockwise quarter turns, then mirrors */
    bool           flip_h, flip_v;
    int            filter;          /* RataScaleFilter */
    bool           alpha;           /* the source's alpha counts (straight) */
} RataVfxScale;
/* Resamples into out (packed float RGBA): the part x0, y0, w, h of a fw x fh box */
bool rata_vfx_scale(const RataVfxScale* s, int fw, int fh, int x0, int y0, int w, int h, float* out);

/* ---- Output ------------------------------------------------------------------------------- */

/* Dither of a frame pixel, in 8-bit steps, -0.37 .. 0.37: with what a 16-bit float
   target may cut off (1/8 step) still below half a step, so pictures that already are 8-bit come
   out unchanged */
static inline float rata_vfx_dither(uint32_t x, uint32_t y) {
    return ((float)((x * 12664745u + y * 9560333u) & 0xFFFFFFu) * (1.0f / 16777216.0f) - 0.5f) * 0.74f;
}
/* Puts a packed float RGBA buffer into a BGRA frame at (x0, y0), already inside it, with its alpha
   and a blend mode (RataBlendMode); over_black: the area underneath counts as black */
void rata_vfx_put(uint8_t* frame, int frame_w, int x0, int y0, const float* src, int w, int h,
                  float opacity, int mode, bool over_black);
/* BGRA rows to float RGBA with alpha 1 */
void rata_vfx_load(const uint8_t* bgra, int stride_px, int w, int h, float* out);
/* Transition between two pictures at progress t (0 = all old .. 1 = all new): shares of the old
   and the new one at (u, v), 0..1 across the frame. Wipes move with a soft edge */
#define RATA_WIPE_SOFT 0.04f
static inline void rata_vfx_transition(int type, float t, float u, float v, float* old_k, float* new_k) {
    if (type == RATA_TRANS_DIP) {
        *old_k = t < 0.5f ? 1.0f - 2.0f * t : 0.0f;
        *new_k = t < 0.5f ? 0.0f : 2.0f * t - 1.0f;
        return;
    }
    float n = t;
    if (type == RATA_TRANS_WIPE_H || type == RATA_TRANS_WIPE_V) {
        n = (t * (1.0f + RATA_WIPE_SOFT) - (type == RATA_TRANS_WIPE_H ? u : v)) * (1.0f / RATA_WIPE_SOFT);
        n = n < 0.0f ? 0.0f : (n > 1.0f ? 1.0f : n);
    }
    *old_k = 1.0f - n;
    *new_k = n;
}

/* Frame counter for animated grain: 25 per second, shared by every renderer */
uint32_t rata_vfx_frame_now(void);
/* Frees the scratch buffers of the calling thread (call before a render thread exits) */
void rata_vfx_thread_cleanup(void);

#endif
