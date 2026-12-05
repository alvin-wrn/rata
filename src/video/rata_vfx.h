#ifndef RATA_VFX_H
#define RATA_VFX_H

/* Table-driven Video Processors (Color, Detail, Keyer, Stylize, Transform).

   rata_vfx_prepare() turns a node's settings into a RataVideoFx: the parameter values plus the
   8-bit tables the pixel math reads (the per-channel tone stage of Color, its hue / luma curves).
   The same values drive both renderers: rata_vfx_cpu() here (inspector preview, CPU fallback)
   and the GPU passes in rata_gpu.c, with the same formulas.

   Pixel sizes in the parameters are given for a 1080-line picture and scale with the height of
   the area being processed. The keyer and the transparent edge of Transform write alpha
   (255 = opaque); everything else keeps it. */

#include "video/rata_screen.h"
#include <stdbool.h>
#include <stdint.h>

/* Rows of RataVideoFx.tab used by Color */
enum { RATA_VFX_TAB_R = 0, RATA_VFX_TAB_G, RATA_VFX_TAB_B, RATA_VFX_TAB_HUE_SAT, RATA_VFX_TAB_HUE_HUE, RATA_VFX_TAB_LUMA_SAT };

/* Curve rows store -200 % .. +200 % as 0..255 */
static inline float rata_vfx_tab_pct(uint8_t q) { return ((float)q * (1.0f / 255.0f) - 0.5f) * 4.0f; }

bool rata_vfx_is_table(int vproc_type);
/* False when the processor would not change the picture (off, or every control neutral) */
bool rata_vfx_prepare(RataVideoFx* fx, const RataNode* nd);
/* True when a chain needs the multi-pass path (any table-driven processor) */
bool rata_vfx_chain_has_table(const RataVideoFx* fx, int n);

/* Runs one table-driven processor in place on a BGRA area (w x h, stride in pixels) */
void rata_vfx_cpu(const RataVideoFx* fx, uint8_t* px, int w, int h, int stride, uint32_t frame);
/* Frame counter for animated grain: 25 per second, shared by every renderer */
uint32_t rata_vfx_frame_now(void);
/* Frees the scratch buffers of the calling thread (call before a render thread exits) */
void rata_vfx_thread_cleanup(void);

/* Inverse 2x2 map of Transform for an area of aspect w / h: source = M * (dst - t), in units of
   half the area height around its centre. Shared with the GPU path. */
void rata_vfx_transform_matrix(const RataVideoFx* fx, float aspect, float m[4], float t[2]);

#endif
