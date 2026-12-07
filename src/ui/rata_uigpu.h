#ifndef RATA_UIGPU_H
#define RATA_UIGPU_H

#include <windows.h>
#include <stdint.h>
#include <stdbool.h>

/* The GPU side of rata_draw: what the screens draw is recorded and drawn by one shader.
   Only rata_draw.c, rata_svg_icons.c and rata_notes.c call it; everyone else uses rata_draw.h,
   which looks the same with and without a GPU. UI thread only. */
typedef struct RataUiGpu RataUiGpu;

/* Never waits: the device is made in the background, the window is repainted when it is ready */
RataUiGpu* rata_uigpu_open(HWND hwnd);
void       rata_uigpu_close(RataUiGpu* g);

/* False: draw this frame with the CPU (no GPU, not ready, lost, remote session).
   *fresh: what earlier frames drew is gone. */
bool rata_uigpu_begin(RataUiGpu* g, int w, int h, bool* fresh);
/* Draws what was recorded and shows `dirty`. False: the device was lost, the frame was not shown. */
bool rata_uigpu_end(RataUiGpu* g, RECT dirty);

/* clip: what may be touched, within the surface */
void rata_uigpu_fill(RataUiGpu* g, RECT clip, RECT r, COLORREF col, float alpha);
void rata_uigpu_round_rect(RataUiGpu* g, RECT clip, RECT r, float radius, COLORREF fill, COLORREF border, float border_alpha);
void rata_uigpu_shadow(RataUiGpu* g, RECT clip, RECT r, float radius, float spread, float offset_y, float max_alpha);
void rata_uigpu_circle(RataUiGpu* g, RECT clip, float cx, float cy, float radius, COLORREF col, float alpha);
void rata_uigpu_stroke(RataUiGpu* g, RECT clip, const float* xy, int n, float thickness, COLORREF col, float alpha);
void rata_uigpu_px(RataUiGpu* g, RECT clip, int x, int y, COLORREF col, int a255);
/* Sticky note paper: see draw_paper in rata_notes.c. shadow: its darkest alpha */
void rata_uigpu_paper(RataUiGpu* g, RECT clip, float cx, float cy, float hw, float hh, float ang, float z,
                      COLORREF paper, bool sel, COLORREF sel_col, float shadow);
/* DrawTextW / TextOutW as GDI would put them on the surface */
void rata_uigpu_text(RataUiGpu* g, RECT clip, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt);
void rata_uigpu_text_out(RataUiGpu* g, RECT clip, int x, int y, const wchar_t* txt, int n, COLORREF col, HFONT font);
/* The same through the world transform m */
void rata_uigpu_text_turned(RataUiGpu* g, RECT clip, const XFORM* m, int x, int y, const wchar_t* txt, int n, COLORREF col, HFONT font);

/* A coverage picture kept on the GPU under `key` (never 0). Draw returns false when it is not
   there (any more): put it and draw again. */
bool rata_uigpu_mask_draw(RataUiGpu* g, RECT clip, uint64_t key, int x, int y, COLORREF col, float alpha);
bool rata_uigpu_mask_put(RataUiGpu* g, uint64_t key, const float* cov, int w, int h);

/* Opaque pixels for r, valid until the next call into this file: fill all of them, then draw.
   Not drawn: forgotten. */
uint32_t* rata_uigpu_pixels(RataUiGpu* g, RECT r);
void      rata_uigpu_pixels_draw(RataUiGpu* g, RECT clip, RECT r);

/* A picture (BGRA, straight alpha) scaled over vp: pixel x takes column (int)(ox + (x - vp.left) * step).
   Uploaded when px, the size or `version` change. */
void rata_uigpu_picture(RataUiGpu* g, RECT clip, RECT vp, const uint32_t* px, int w, int h, uint32_t version,
                        float ox, float oy, float step, int a255);

/* Keeps a copy of a piece of the surface as drawn so far, and puts it back */
#define RATA_UIGPU_KEEP 2
bool rata_uigpu_keep(RataUiGpu* g, int slot, RECT r);
bool rata_uigpu_restore(RataUiGpu* g, int slot);

#endif
