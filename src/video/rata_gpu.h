#ifndef RATA_GPU_H
#define RATA_GPU_H

/* GPU (Direct3D 11) frame compositor used by the Video Encoder producers and by the preview
 * while a video analyzer needs full-size pictures.
 *
 * Views are uploaded from system memory or copied from a texture (only when their content changed), resampled, run
 * through their Video Processors in 16-bit float, dithered into the 8-bit frame (a float one
 * when processors follow) and converted to NV12 on the GPU, so only the readback is left on the
 * CPU side. The pixel math is the same as in rata_vfx.c.
 *
 * Shaders are compiled at run time with d3dcompiler_47.dll, loaded dynamically from
 * System32. rata_gpu_create() returns NULL when there is no usable hardware D3D11 device
 * (feature level 10.0+), the compiler is missing or RATA_GPU=0 is set; any later failure
 * (device removed, driver reset) makes rata_gpu_ok() false. In both cases the caller
 * renders the frame with the CPU path instead. One thread at a time per RataGpu. */

#include "video/rata_screen.h"
#include "media/rata_hdr.h"
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct RataGpu RataGpu;

/* w and h must be even (NV12) */
RataGpu* rata_gpu_create(int w, int h);
void     rata_gpu_destroy(RataGpu* g);
bool     rata_gpu_ok(const RataGpu* g);
/* Frames with more than 8 bits from now on. DEEP: 16-bit float, normal colours. HDR: also light above
   white and BT.2020 colours (media/rata_hdr.h); hlg: what RATA_GPU_OUT_P010 gives, else PQ. The 8-bit
   formats of such a frame are tone mapped. False: this card can't. */
typedef enum RataGpuDepth { RATA_GPU_8 = 0, RATA_GPU_DEEP, RATA_GPU_HDR } RataGpuDepth;
bool     rata_gpu_set_depth(RataGpu* g, RataGpuDepth depth, bool hlg);
/* Its ID3D11Device, for sources whose pictures are textures of it (RataGpuDraw.tex) */
void*    rata_gpu_device(RataGpu* g);

/* What px or tex holds when it is not BGRA */
typedef enum RataGpuSrc {
    RATA_GPU_SRC_BGRA = 0,
    RATA_GPU_SRC_P010,              /* px: src_w x src_h words, then U and V in turns; rows packed, src_w even */
    RATA_GPU_SRC_PQ16,              /* px: RGBA, 16 bits each, BT.2020 PQ, straight alpha */
    RATA_GPU_SRC_SCRGB              /* tex: RGBA half floats, linear light, 1 = 80 nits */
} RataGpuSrc;

/* One view: an area of a BGRA image (src_w x src_h, tightly packed) turned, mirrored and
   resampled into a frame box, then its Video Processors, opacity and blend mode */
typedef struct RataGpuDraw {
    int            slot;            /* upload texture: one per view */
    const uint8_t* px;
    void*          tex;             /* instead of px: an ID3D11Texture2D of rata_gpu_device, the image at its top left */
    int            src;             /* RataGpuSrc */
    uint8_t        trans, matrix, range, prim;   /* P010: as in RataMediaPic */
    float          white;           /* SCRGB: nits of the white of normal programs on that screen */
    int            src_w, src_h;
    uint64_t       content;         /* names the pixels: the same number is not uploaded again; 0 = always upload */
    RECT           patch;           /* px only: part that differs from that content now (the pointer); empty = none */
    int            sx, sy, sw, sh;
    int            q;               /* clockwise quarter turns, then mirrors */
    bool           flip_h, flip_v;
    int            fx, fy, fw, fh;
    int            filter;          /* RataScaleFilter */
    bool           alpha;           /* the image's alpha counts (straight) */
    const RataVideoFx* vfx;
    int            n_fx;
    float          transp;          /* 0 opaque .. 1 invisible */
    int            blend;           /* RataBlendMode */
} RataGpuDraw;

/* Frame building, in painter's order. deep: a 16-bit float frame, needed by rata_gpu_apply_fx */
void rata_gpu_clear(RataGpu* g, bool deep);
void rata_gpu_fill_black(RataGpu* g, int x0, int y0, int x1, int y1);
void rata_gpu_draw(RataGpu* g, const RataGpuDraw* d);
/* Transition: keeps a copy of the frame drawn so far, then mixes it into a later frame
   (type: RataTransition, t: 0 = all the copy .. 1 = none) */
bool rata_gpu_snapshot(RataGpu* g);
void rata_gpu_blend_snapshot(RataGpu* g, int type, float t);
/* Applies Video Processors to an area of the (deep) frame built so far */
void rata_gpu_apply_fx(RataGpu* g, int x, int y, int w, int h, const RataVideoFx* fx, int n_fx);

/* Readback: NV12 (w*h*3/2 bytes, BT.709 limited range, same math as the CPU converter)
   or BGRA (w*h*4 bytes) of the current frame, now. False on failure. */
bool rata_gpu_read_nv12(RataGpu* g, uint8_t* nv12);
bool rata_gpu_read_bgra(RataGpu* g, uint8_t* bgra);

/* Pipelined readback (two slots): submit queues the current frame in the wanted formats,
   fetch reads the oldest queued one. Submitting frame N and fetching frame N-1 a frame later
   means the CPU does not wait for the GPU. Submit fails while both slots are queued; formats
   whose buffer is NULL in fetch (dst[i]: format 1 << i), or not queued, are skipped (*got says which were written). */
#define RATA_GPU_OUT_NV12 1u
#define RATA_GPU_OUT_BGRA 2u
#define RATA_GPU_OUT_P010 4u       /* w*h*3 bytes, 10 bits limited range: BT.709, of an HDR frame BT.2020 PQ or HLG */
#define RATA_GPU_OUT_F16  8u       /* w*h*8 bytes, RGBA half floats: the frame as it is. Both need rata_gpu_set_depth */
#define RATA_GPU_OUTS     4
bool rata_gpu_submit(RataGpu* g, unsigned formats);
bool rata_gpu_fetch(RataGpu* g, uint8_t* const dst[RATA_GPU_OUTS], unsigned* got);
bool rata_gpu_pending(const RataGpu* g);
/* True when the oldest queued frame should be fetched now: it is finished, or both slots are in use */
bool rata_gpu_ready(RataGpu* g);

/* Why the last rata_gpu_create() returned NULL (diagnostics); "" when it did not */
const char* rata_gpu_last_error(void);

#endif
