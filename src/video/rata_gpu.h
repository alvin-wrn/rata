#ifndef RATA_GPU_H
#define RATA_GPU_H

/* GPU (Direct3D 11) frame compositor used by the Video Encoder producers.
 *
 * Views are uploaded from system memory, scaled and run through their Video Processors in
 * a pixel shader, the cursor is blended on top and the finished frame is converted to NV12
 * on the GPU, so only one readback per frame is left on the CPU side.
 *
 * Shaders are compiled at run time with d3dcompiler_47.dll, loaded dynamically from
 * System32. rata_gpu_create() returns NULL when there is no usable hardware D3D11 device
 * (feature level 10.0+), the compiler is missing or RATA_GPU=0 is set; any later failure
 * (device removed, driver reset) makes rata_gpu_ok() false. In both cases the caller
 * renders the frame with the CPU path instead. One RataGpu per thread. */

#include "video/rata_screen.h"
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct RataGpu RataGpu;

/* w and h must be even (NV12) */
RataGpu* rata_gpu_create(int w, int h);
void     rata_gpu_destroy(RataGpu* g);
bool     rata_gpu_ok(const RataGpu* g);

/* Frame building, in painter's order */
void rata_gpu_clear(RataGpu* g);
void rata_gpu_fill_black(RataGpu* g, int x0, int y0, int x1, int y1);
/* Draws the (sx, sy, sw, sh) area of a BGRA image (src_w x src_h, tightly packed) into the
   frame box (fx, fy, fw, fh), bilinear, then applies its Video Processors. `slot` picks the
   upload texture (one per view keeps uploads of different sizes from thrashing). */
/* transp: 0 opaque .. 1 invisible (the view's Layout transparency) */
void rata_gpu_draw(RataGpu* g, int slot, const uint8_t* src_px, int src_w, int src_h,
                   int sx, int sy, int sw, int sh, int fx, int fy, int fw, int fh,
                   const RataVideoFx* vfx, int n_fx, float transp);
/* Blends a cursor drawn at (x, y, w, h), clipped to `clip` */
void rata_gpu_draw_cursor(RataGpu* g, HCURSOR cur, int x, int y, int w, int h, RECT clip);
/* Transition: keeps a copy of the frame drawn so far, then blends it over a later frame
   (keep 1 = all the copy .. 0 = none) */
bool rata_gpu_snapshot(RataGpu* g);
void rata_gpu_blend_snapshot(RataGpu* g, float keep);
/* Applies Video Processors to an area of the frame built so far */
void rata_gpu_apply_fx(RataGpu* g, int x, int y, int w, int h, const RataVideoFx* fx, int n_fx);

/* Readback: NV12 (w*h*3/2 bytes, BT.709 limited range, same math as the CPU converter)
   or BGRA (w*h*4 bytes). False on failure. */
bool rata_gpu_read_nv12(RataGpu* g, uint8_t* nv12);
bool rata_gpu_read_bgra(RataGpu* g, uint8_t* bgra);

/* Pipelined NV12 readback (two slots): submit queues the current frame, fetch reads the
   oldest queued one. Submitting frame N and fetching frame N-1 a frame later means the
   CPU does not wait for the GPU. Submit fails while both slots are queued; fetch with a
   NULL buffer discards the frame. */
bool rata_gpu_submit_nv12(RataGpu* g);
bool rata_gpu_fetch_nv12(RataGpu* g, uint8_t* nv12);
bool rata_gpu_nv12_pending(const RataGpu* g);

/* Why the last rata_gpu_create() returned NULL (diagnostics); "" when it did not */
const char* rata_gpu_last_error(void);

#endif
