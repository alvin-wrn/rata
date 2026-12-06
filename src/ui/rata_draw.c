#include "ui/rata_draw.h"

#include <math.h>
#include <string.h>

void rata_surface_resize(RataSurface* s, HDC ref_dc, int w, int h) {
    if (!s || w <= 0 || h <= 0) return;
    if (s->hdc && s->w == w && s->h == h) return;

    rata_surface_free(s);

    BITMAPINFO bmi;
    memset(&bmi, 0, sizeof(bmi));
    bmi.bmiHeader.biSize        = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth       = w;
    bmi.bmiHeader.biHeight      = -h; /* top-down */
    bmi.bmiHeader.biPlanes      = 1;
    bmi.bmiHeader.biBitCount    = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    s->hdc = CreateCompatibleDC(ref_dc);
    void* bits = NULL;
    s->bmp = CreateDIBSection(s->hdc, &bmi, DIB_RGB_COLORS, &bits, NULL, 0);
    if (s->bmp && bits) {
        s->old_bmp = (HBITMAP)SelectObject(s->hdc, s->bmp);
        s->px = (uint32_t*)bits;
        s->w = w;
        s->h = h;
    } else {
        rata_surface_free(s);
    }
}

void rata_surface_free(RataSurface* s) {
    if (!s) return;
    rata_surface_clear_clip(s);
    if (s->hdc) {
        if (s->old_bmp) SelectObject(s->hdc, s->old_bmp);
        if (s->bmp) DeleteObject(s->bmp);
        DeleteDC(s->hdc);
    }
    memset(s, 0, sizeof(*s));
}

void rata_surface_set_clip(RataSurface* s, RECT r) {
    if (!s) return;
    if (r.left   < 0)    r.left   = 0;
    if (r.top    < 0)    r.top    = 0;
    if (r.right  > s->w) r.right  = s->w;
    if (r.bottom > s->h) r.bottom = s->h;
    if (s->gdi_clip_save != 0 && s->hdc) {
        RestoreDC(s->hdc, s->gdi_clip_save);
        s->gdi_clip_save = 0;
    }
    s->has_clip = true;
    s->clip     = r;
    if (s->hdc) {
        s->gdi_clip_save = SaveDC(s->hdc);
        IntersectClipRect(s->hdc, r.left, r.top, r.right, r.bottom);
    }
}

void rata_surface_clear_clip(RataSurface* s) {
    if (!s) return;
    s->has_clip = false;
    if (s->gdi_clip_save != 0 && s->hdc) {
        RestoreDC(s->hdc, s->gdi_clip_save);
        s->gdi_clip_save = 0;
    }
}

static inline void get_clip_bounds(const RataSurface* s, int* cx0, int* cy0, int* cx1, int* cy1) {
    if (s->has_clip) {
        *cx0 = s->clip.left;
        *cy0 = s->clip.top;
        *cx1 = s->clip.right;
        *cy1 = s->clip.bottom;
    } else {
        *cx0 = 0;
        *cy0 = 0;
        *cx1 = s->w;
        *cy1 = s->h;
    }
}

static inline uint32_t blend_rgb(uint32_t dst, uint32_t src_rgb, int a255) {
    if (a255 <= 0) return dst;
    if (a255 >= 255) return src_rgb;
    uint32_t ia = (uint32_t)(255 - a255);
    uint32_t sr = (src_rgb >> 16) & 0xFFu;
    uint32_t sg = (src_rgb >> 8)  & 0xFFu;
    uint32_t sb =  src_rgb        & 0xFFu;
    uint32_t dr = (dst >> 16) & 0xFFu;
    uint32_t dg = (dst >> 8)  & 0xFFu;
    uint32_t db =  dst        & 0xFFu;
    uint32_t rr = (sr * (uint32_t)a255 + dr * ia + 127u) / 255u;
    uint32_t rg = (sg * (uint32_t)a255 + dg * ia + 127u) / 255u;
    uint32_t rb = (sb * (uint32_t)a255 + db * ia + 127u) / 255u;
    return (rr << 16) | (rg << 8) | rb;
}

void rata_blend_px(RataSurface* s, int x, int y, COLORREF col, float alpha) {
    if (!s || !s->px) return;
    int cx0, cy0, cx1, cy1;
    get_clip_bounds(s, &cx0, &cy0, &cx1, &cy1);
    if (x < cx0 || y < cy0 || x >= cx1 || y >= cy1) return;
    if (alpha <= 0.0f) return;
    if (alpha > 1.0f) alpha = 1.0f;
    int a = (int)(alpha * 255.0f + 0.5f);
    s->px[y * s->w + x] = blend_rgb(s->px[y * s->w + x], rata_col_to_bgra(col), a);
}

void rata_fill_rect(RataSurface* s, RECT r, COLORREF col, float alpha) {
    if (!s || !s->px || alpha <= 0.0f) return;
    int cx0, cy0, cx1, cy1;
    get_clip_bounds(s, &cx0, &cy0, &cx1, &cy1);
    int x0 = (r.left < cx0) ? cx0 : r.left;
    int y0 = (r.top  < cy0) ? cy0 : r.top;
    int x1 = (r.right  > cx1) ? cx1 : r.right;
    int y1 = (r.bottom > cy1) ? cy1 : r.bottom;
    if (x0 >= x1 || y0 >= y1) return;

    uint32_t rgb = rata_col_to_bgra(col);
    if (alpha >= 0.999f) {
        for (int y = y0; y < y1; ++y) {
            uint32_t* row = &s->px[y * s->w];
            for (int x = x0; x < x1; ++x) row[x] = rgb;
        }
    } else {
        int a = (int)(alpha * 255.0f + 0.5f);
        for (int y = y0; y < y1; ++y) {
            uint32_t* row = &s->px[y * s->w];
            for (int x = x0; x < x1; ++x) row[x] = blend_rgb(row[x], rgb, a);
        }
    }
}

void rata_fill_round_rect(RataSurface* s, RECT r, float radius, COLORREF fill, COLORREF border, float border_alpha) {
    if (!s || !s->px) return;
    int w = r.right - r.left;
    int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;

    float max_r = 0.5f * (float)(w < h ? w : h);
    if (radius > max_r) radius = max_r;
    if (radius < 0.0f)  radius = 0.0f;

    float cx = 0.5f * (float)(r.left + r.right);
    float cy = 0.5f * (float)(r.top  + r.bottom);
    float hx = 0.5f * (float)w - radius;
    float hy = 0.5f * (float)h - radius;

    int cx0, cy0, cx1, cy1;
    get_clip_bounds(s, &cx0, &cy0, &cx1, &cy1);
    int x0 = (r.left - 1 < cx0) ? cx0 : (r.left - 1);
    int y0 = (r.top  - 1 < cy0) ? cy0 : (r.top  - 1);
    int x1 = (r.right  + 1 > cx1) ? cx1 : (r.right  + 1);
    int y1 = (r.bottom + 1 > cy1) ? cy1 : (r.bottom + 1);
    if (x0 >= x1 || y0 >= y1) return;

    uint32_t fill_rgb   = rata_col_to_bgra(fill);
    uint32_t border_rgb = rata_col_to_bgra(border);
    bool has_border = (border_alpha > 0.001f);

    for (int y = y0; y < y1; ++y) {
        uint32_t* row = &s->px[y * s->w];
        float dy = fabsf(((float)y + 0.5f) - cy) - hy;
        for (int x = x0; x < x1; ++x) {
            float dx = fabsf(((float)x + 0.5f) - cx) - hx;
            float qx = (dx > 0.0f) ? dx : 0.0f;
            float qy = (dy > 0.0f) ? dy : 0.0f;
            float inside = (dx > dy) ? dx : dy;
            if (inside > 0.0f) inside = 0.0f;
            float sd = sqrtf(qx * qx + qy * qy) + inside - radius;

            float fill_cov = 0.5f - sd;
            if (fill_cov <= 0.0f) continue;
            if (fill_cov > 1.0f) fill_cov = 1.0f;

            uint32_t px_col = blend_rgb(row[x], fill_rgb, (int)(fill_cov * 255.0f + 0.5f));
            if (has_border) {
                /* Crisp 1px inner border band: sd in [-1.25, +0.25] */
                float b_cov = (1.0f - fabsf(sd + 0.5f)) * fill_cov * border_alpha;
                if (b_cov > 0.0f) {
                    if (b_cov > 1.0f) b_cov = 1.0f;
                    px_col = blend_rgb(px_col, border_rgb, (int)(b_cov * 255.0f + 0.5f));
                }
            }
            row[x] = px_col;
        }
    }
}

void rata_draw_soft_shadow(RataSurface* s, RECT r, float radius, float spread, float offset_y, float max_alpha) {
    if (!s || !s->px || spread <= 0.5f || max_alpha <= 0.0f) return;
    float w = (float)(r.right - r.left);
    float h = (float)(r.bottom - r.top);
    if (w <= 0.0f || h <= 0.0f) return;

    float max_r = 0.5f * (w < h ? w : h);
    if (radius > max_r) radius = max_r;
    if (radius < 0.0f)  radius = 0.0f;

    float cx = 0.5f * (float)(r.left + r.right);
    float cy = 0.5f * (float)(r.top  + r.bottom) + offset_y;
    float hx = 0.5f * w - radius;
    float hy = 0.5f * h - radius;

    int cx0, cy0, cx1, cy1;
    get_clip_bounds(s, &cx0, &cy0, &cx1, &cy1);
    int pad = (int)ceilf(spread) + 1;
    int x0 = r.left - pad; if (x0 < cx0) x0 = cx0;
    int y0 = r.top + (int)floorf(offset_y) - pad; if (y0 < cy0) y0 = cy0;
    int x1 = r.right + pad; if (x1 > cx1) x1 = cx1;
    int y1 = r.bottom + (int)ceilf(offset_y) + pad; if (y1 > cy1) y1 = cy1;

    for (int y = y0; y < y1; ++y) {
        uint32_t* row = &s->px[y * s->w];
        float dy = fabsf(((float)y + 0.5f) - cy) - hy;
        for (int x = x0; x < x1; ++x) {
            float dx = fabsf(((float)x + 0.5f) - cx) - hx;
            float qx = (dx > 0.0f) ? dx : 0.0f;
            float qy = (dy > 0.0f) ? dy : 0.0f;
            float inside = (dx > dy) ? dx : dy;
            if (inside > 0.0f) inside = 0.0f;
            float sd = sqrtf(qx * qx + qy * qy) + inside - radius;
            if (sd >= spread) continue;
            float a;
            if (sd <= 0.0f) {
                a = max_alpha;
            } else {
                float t = 1.0f - (sd / spread);
                a = max_alpha * t * t * t; /* Smooth cubic falloff */
            }
            if (a > 0.004f) {
                row[x] = blend_rgb(row[x], 0u, (int)(a * 255.0f + 0.5f));
            }
        }
    }
}

void rata_draw_circle_aa(RataSurface* s, float cx, float cy, float radius, COLORREF col, float alpha) {
    if (!s || !s->px || radius <= 0.0f || alpha <= 0.0f) return;
    int cx0, cy0, cx1, cy1;
    get_clip_bounds(s, &cx0, &cy0, &cx1, &cy1);
    int x0 = (int)floorf(cx - radius - 1.5f);
    int y0 = (int)floorf(cy - radius - 1.5f);
    int x1 = (int)ceilf(cx + radius + 1.5f);
    int y1 = (int)ceilf(cy + radius + 1.5f);
    if (x0 < cx0) x0 = cx0;
    if (y0 < cy0) y0 = cy0;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;

    uint32_t rgb = rata_col_to_bgra(col);
    for (int y = y0; y < y1; ++y) {
        float dy = ((float)y + 0.5f) - cy;
        uint32_t* row = &s->px[y * s->w];
        for (int x = x0; x < x1; ++x) {
            float dx = ((float)x + 0.5f) - cx;
            float d = sqrtf(dx * dx + dy * dy) - radius;
            float cov = 0.5f - d;
            if (cov <= 0.0f) continue;
            if (cov > 1.0f) cov = 1.0f;
            int a = (int)(cov * alpha * 255.0f + 0.5f);
            row[x] = blend_rgb(row[x], rgb, a);
        }
    }
}

void rata_draw_line_aa(RataSurface* s, float x0, float y0, float x1, float y1, float thickness, COLORREF col, float alpha) {
    if (!s || !s->px || alpha <= 0.0f || thickness <= 0.0f) return;
    int cx0, cy0, cx1, cy1;
    get_clip_bounds(s, &cx0, &cy0, &cx1, &cy1);
    float half_w = 0.5f * thickness;
    int bx0 = (int)floorf(((x0 < x1) ? x0 : x1) - half_w - 1.5f);
    int by0 = (int)floorf(((y0 < y1) ? y0 : y1) - half_w - 1.5f);
    int bx1 = (int)ceilf(((x0 > x1) ? x0 : x1) + half_w + 1.5f);
    int by1 = (int)ceilf(((y0 > y1) ? y0 : y1) + half_w + 1.5f);
    if (bx0 < cx0) bx0 = cx0;
    if (by0 < cy0) by0 = cy0;
    if (bx1 > cx1) bx1 = cx1;
    if (by1 > cy1) by1 = cy1;
    if (bx0 >= bx1 || by0 >= by1) return;

    float vx = x1 - x0;
    float vy = y1 - y0;
    float l2 = vx * vx + vy * vy;
    uint32_t rgb = rata_col_to_bgra(col);

    for (int y = by0; y < by1; ++y) {
        float py = (float)y + 0.5f;
        uint32_t* row = &s->px[y * s->w];
        for (int x = bx0; x < bx1; ++x) {
            float px = (float)x + 0.5f;
            float d;
            if (l2 < 1e-6f) {
                float dx = px - x0, dy = py - y0;
                d = sqrtf(dx * dx + dy * dy);
            } else {
                float t = ((px - x0) * vx + (py - y0) * vy) / l2;
                if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
                float dx = px - (x0 + t * vx);
                float dy = py - (y0 + t * vy);
                d = sqrtf(dx * dx + dy * dy);
            }
            float cov = 0.5f + half_w - d;
            if (cov <= 0.0f) continue;
            if (cov > 1.0f) cov = 1.0f;
            int a = (int)(cov * alpha * 255.0f + 0.5f);
            row[x] = blend_rgb(row[x], rgb, a);
        }
    }
}

void rata_draw_text(HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt) {
    if (!hdc || !txt) return;
    if (rata_text_hook) rata_text_hook(rata_text_hook_ctx, hdc, r, txt, col, font, fmt);
    HGDIOBJ of = SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, col);
    DrawTextW(hdc, txt, -1, &r, fmt | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
    SelectObject(hdc, of);
}

void rata_draw_text_utf8(HDC hdc, RECT r, const char* txt, COLORREF col, HFONT font, UINT fmt) {
    if (!hdc || !txt) return;
    wchar_t wbuf[256];
    MultiByteToWideChar(CP_UTF8, 0, txt, -1, wbuf, 256);
    rata_draw_text(hdc, r, wbuf, col, font, fmt);
}

/* Word-wrapped text, clipped to r; a line that does not fit fully is not drawn */
void rata_draw_text_wrap(HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font) {
    if (!hdc || !txt || r.right <= r.left || r.bottom <= r.top) return;
    HGDIOBJ of = SelectObject(hdc, font);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, col);
    DrawTextW(hdc, txt, -1, &r, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    SelectObject(hdc, of);
}

/* Height the wrapped text takes at the given width */
int rata_measure_text_wrap(HDC hdc, const wchar_t* txt, HFONT font, int width) {
    if (!hdc || !txt || width <= 0) return 0;
    RECT r = { 0, 0, width, 0 };
    HGDIOBJ of = SelectObject(hdc, font);
    DrawTextW(hdc, txt[0] ? txt : L" ", -1, &r, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_CALCRECT);
    SelectObject(hdc, of);
    return (int)(r.bottom - r.top);
}

/* Optional observer of every text drawn (the inspector uses it to find setting labels) */
RataTextHook rata_text_hook = NULL;
void*        rata_text_hook_ctx = NULL;
