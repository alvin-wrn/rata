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
} RataSurface;

static inline uint32_t rata_col_to_bgra(COLORREF c) {
    uint32_t r = GetRValue(c);
    uint32_t g = GetGValue(c);
    uint32_t b = GetBValue(c);
    return (r << 16) | (g << 8) | b;
}

void rata_surface_resize(RataSurface* s, HDC ref_dc, int w, int h);
void rata_surface_free(RataSurface* s);
void rata_surface_set_clip(RataSurface* s, RECT r);
void rata_surface_clear_clip(RataSurface* s);

void rata_blend_px(RataSurface* s, int x, int y, COLORREF col, float alpha);
void rata_fill_rect(RataSurface* s, RECT r, COLORREF col, float alpha);
void rata_fill_round_rect(RataSurface* s, RECT r, float radius, COLORREF fill, COLORREF border, float border_alpha);
void rata_draw_soft_shadow(RataSurface* s, RECT r, float radius, float spread, float offset_y, float max_alpha);
void rata_draw_circle_aa(RataSurface* s, float cx, float cy, float radius, COLORREF col, float alpha);
void rata_draw_line_aa(RataSurface* s, float x0, float y0, float x1, float y1, float thickness, COLORREF col, float alpha);
void rata_draw_text(HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt);
void rata_draw_text_utf8(HDC hdc, RECT r, const char* txt, COLORREF col, HFONT font, UINT fmt);
void rata_draw_text_wrap(HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font);
int  rata_measure_text_wrap(HDC hdc, const wchar_t* txt, HFONT font, int width);

/* Called by rata_draw_text before drawing, while set (single-line texts only) */
typedef void (*RataTextHook)(void* ctx, HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt);
extern RataTextHook rata_text_hook;
extern void*        rata_text_hook_ctx;

#endif
