#ifndef RATA_DRAW_H
#define RATA_DRAW_H

#include <windows.h>
#include <stdint.h>
#include <stdbool.h>

typedef struct RataSurface {
    uint32_t* px;
    int       w;
    int       h;
    HDC       hdc;
    HBITMAP   bmp;
    HBITMAP   old_bmp;
    bool      has_clip;
    RECT      clip;
    int       gdi_clip_save;
    int       scale;             /* > 1: every unit of the drawing is that many pixels of px (w, h and clip are in units) */
    struct RataUiGpu* gpu;       /* set while a frame is being drawn by the GPU: px is not used then */
    struct RataUiGpu* gpu_dev;
    bool      gpu_tried;
    bool      gpu_was;           /* who drew the last frame */
    bool      drawn;
    int       told;              /* what the window property RATA_UI_PATH says: 1 CPU, 2 GPU */
    HWND      told_to;
    struct { uint32_t* px; RECT r; bool valid; } keep[2];
} RataSurface;

static inline uint32_t rata_col_to_bgra(COLORREF c) {
    uint32_t r = GetRValue(c);
    uint32_t g = GetGValue(c);
    uint32_t b = GetBValue(c);
    return (r << 16) | (g << 8) | b;
}

void rata_surface_resize(RataSurface* s, HDC ref_dc, int w, int h);
void rata_surface_free(RataSurface* s);
/* A surface of w x h units with scale x scale pixels each, to draw a picture finer than the screen: the
   same calls, by the CPU, with grey text edges. One at a time; false: not enough memory. */
bool rata_surface_open_fine(RataSurface* s, int w, int h, int scale);
/* For code that works pixel by pixel: *f is s in pixels (its own clip, w, h). Returns the pixels per unit. */
int  rata_surface_fine(const RataSurface* s, RataSurface* f);
void rata_surface_set_clip(RataSurface* s, RECT r);
void rata_surface_clear_clip(RataSurface* s);

/* A frame on a window: begin, draw, show. With a GPU the drawing is recorded and done by it, without
   one it is done in px; the calls and the picture are the same. Code that reads or writes px or draws
   with GDI on hdc must not do so while gpu is set. */
/* False: what earlier frames drew is gone, all of it must be drawn again */
bool rata_surface_begin(RataSurface* s, HWND hwnd);
/* Puts r on the window (hdc: from BeginPaint) */
void rata_surface_show(RataSurface* s, HWND hwnd, HDC hdc, RECT r);
/* Keeps a copy of r as drawn so far (two slots) and puts it back; the copy is lost when begin returns false */
bool rata_surface_keep(RataSurface* s, int slot, RECT r);
bool rata_surface_restore(RataSurface* s, int slot);
/* A block of r's size to fill with opaque 0x00RRGGBB pixels, *stride pixels per row; then draw it, or not */
uint32_t* rata_surface_pixels(RataSurface* s, RECT r, int* stride);
void      rata_surface_pixels_draw(RataSurface* s, RECT r);
/* A coverage picture (0..1) that is drawn often: kept under key (never 0) */
bool rata_draw_kept_mask(RataSurface* s, uint64_t key, int x, int y, COLORREF col, float alpha);
void rata_draw_mask(RataSurface* s, uint64_t key, const float* cov, int w, int h, int x, int y, COLORREF col, float alpha);
/* A BGRA picture covering vp; version: change it when the pixels change */
void rata_draw_picture(RataSurface* s, RECT vp, const uint32_t* px, int w, int h, uint32_t version,
                       float ox, float oy, float step, float opacity);

/* Between begin and end everything above and below is in units of z pixels with (0, 0) at (ox, oy): the same drawing at
   another zoom, texts with a font of that size, pictures resampled. Lines never get thinner than a pixel. Clips stay
   within the one there was. Not for icons, masks or rata_draw_picture. */
void rata_view_begin(RataSurface* s, float ox, float oy, float z);
void rata_view_end(RataSurface* s);
/* A thin line as a rectangle, never less than a pixel (rata_fill_rect may drop a column of one unit: there are others by it) */
void rata_draw_rule(RataSurface* s, RECT r, COLORREF col, float alpha);
/* Pixels of the screen per unit: how fine a picture is worth making */
float rata_view_scale(void);
/* A w x h block of opaque pixels over r, resampled when r is another size on the screen */
void rata_draw_block(RataSurface* s, RECT r, const uint32_t* px, int w, int h);
/* One 0xAARRGGBB pixel (straight alpha) for each unit of r, rows packed */
void rata_draw_dots(RataSurface* s, RECT r, const uint32_t* argb);

void rata_blend_px(RataSurface* s, int x, int y, COLORREF col, float alpha);
void rata_fill_rect(RataSurface* s, RECT r, COLORREF col, float alpha);
void rata_fill_round_rect(RataSurface* s, RECT r, float radius, COLORREF fill, COLORREF border, float border_alpha);
void rata_draw_soft_shadow(RataSurface* s, RECT r, float radius, float spread, float offset_y, float max_alpha);
void rata_draw_circle_aa(RataSurface* s, float cx, float cy, float radius, COLORREF col, float alpha);
void rata_draw_line_aa(RataSurface* s, float x0, float y0, float x1, float y1, float thickness, COLORREF col, float alpha);
/* One stroke through n points (x, y pairs): round joints, the same alpha everywhere. The way to draw
   a curve; separate lines show their joints. */
void rata_draw_polyline(RataSurface* s, const float* xy, int n, float thickness, COLORREF col, float alpha);
/* The same point by point, while other things are drawn: the stroke is drawn, on top of them, by stroke() */
void rata_path_start(void);
void rata_path_to(float x, float y);
void rata_path_stroke(RataSurface* s, float thickness, COLORREF col, float alpha);
void rata_draw_text(HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt);
void rata_draw_text_utf8(HDC hdc, RECT r, const char* txt, COLORREF col, HFONT font, UINT fmt);
void rata_draw_text_wrap(HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font);
int  rata_measure_text_wrap(HDC hdc, const wchar_t* txt, HFONT font, int width);

/* ExtTextOutW with the font, colour and world transform selected in hdc; clip may be NULL */
void rata_text_out(HDC hdc, int x, int y, const RECT* clip, const wchar_t* txt, int n);

/* Called by rata_draw_text before drawing, while set (single-line texts only) */
typedef void (*RataTextHook)(void* ctx, HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt);
extern RataTextHook rata_text_hook;
extern void*        rata_text_hook_ctx;

#endif
