#include "ui/rata_draw.h"
#include "ui/rata_uigpu.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

static RataSurface* g_rec;      /* the surface whose frame the GPU draws: texts come with its hdc only */

static HDC          g_fine;     /* the hdc of the fine surface, while there is one */

/* Coverage of a stroke being drawn (rata_draw_polyline): kept between calls, always left at zero */
static float* g_cov;
static int*   g_span;           /* first and past-last touched pixel of each row */
static int    g_cov_cap, g_span_cap;

/* The fonts of the screen without ClearType: its colours are for one screen only, and large
   letters come out smoother */
static struct { HFONT of, grey; int k; } g_grey[96];
static int g_grey_n;

/* k: times the size */
static HFONT grey_font(HFONT font, int k) {
    for (int i = 0; i < g_grey_n; ++i) if (g_grey[i].of == font && g_grey[i].k == k) return g_grey[i].grey;
    LOGFONTW lf;
    if (g_grey_n == 96 || !GetObjectW(font, sizeof(lf), &lf)) return font;
    lf.lfQuality = ANTIALIASED_QUALITY;
    if (lf.lfWeight == FW_SEMIBOLD) lf.lfWeight = FW_BOLD;    /* Windows makes it from the normal one, a pixel wider: nothing at this size */
    lf.lfHeight *= k;
    lf.lfWidth  *= k;
    HFONT g = CreateFontIndirectW(&lf);
    if (!g) return font;
    g_grey[g_grey_n].of = font;
    g_grey[g_grey_n].k  = k;
    g_grey[g_grey_n++].grey = g;
    return g;
}

static HFONT text_font(HDC hdc, HFONT font) { return g_fine && hdc == g_fine ? grey_font(font, 1) : font; }

/* On the fine surface each letter goes to its own pixel, not to the nearest one of the screen. The text
   is cut or broken where the screen does it: false when it needs more room than there. */
static bool text_fine(HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt) {
    SIZE e;
    if (!g_fine || hdc != g_fine || GetMapMode(hdc) != MM_ANISOTROPIC || GetGraphicsMode(hdc) == GM_ADVANCED || !GetViewportExtEx(hdc, &e)) return false;
    const int k = e.cx;
    RECT      unit = r, fine = { r.left * k, r.top * k, r.right * k, r.bottom * k }, need = fine;
    bool      wrap = (fmt & DT_WORDBREAK) != 0, ok;
    HFONT     big  = grey_font(font, k);
    if (big == font) return false;
    UINT      ask  = (fmt & ~(UINT)(DT_END_ELLIPSIS | DT_VCENTER | DT_BOTTOM | DT_CENTER | DT_RIGHT)) | DT_CALCRECT;
    HGDIOBJ   of   = SelectObject(hdc, font);
    DrawTextW(hdc, txt, -1, &unit, ask);
    SelectObject(hdc, big);
    SetMapMode(hdc, MM_TEXT);
    DrawTextW(hdc, txt, -1, &need, ask);
    if (wrap) ok = need.bottom - need.top <= (unit.bottom - unit.top) * k + k;
    else      ok = unit.right - unit.left > r.right - r.left || need.right - need.left <= fine.right - fine.left;
    if (ok) {
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, col);
        DrawTextW(hdc, txt, -1, &fine, fmt);
    }
    SetMapMode(hdc, MM_ANISOTROPIC);
    SetWindowExtEx(hdc, 1, 1, NULL);
    SetViewportExtEx(hdc, k, k, NULL);
    SelectObject(hdc, of);
    return ok;
}

static void surface_drop(RataSurface* s);

void rata_surface_resize(RataSurface* s, HDC ref_dc, int w, int h) {
    if (!s || w <= 0 || h <= 0) return;
    if (s->hdc && s->w == w && s->h == h) return;

    surface_drop(s);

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
        surface_drop(s);
    }
}

/* Who put the last frame on the window, for anyone who asks from outside (GetPropW): 1 CPU, 2 GPU.
   The environment variable RATA_UIGPU=0 forces the CPU. */
static const wchar_t kPathProp[] = L"RATA_UI_PATH";

static void tell_path(RataSurface* s, HWND hwnd, int path) {
    if (s->told == path) return;
    s->told    = path;
    s->told_to = hwnd;
    SetPropW(hwnd, kPathProp, (HANDLE)(INT_PTR)path);
}

void rata_surface_free(RataSurface* s) {
    if (!s) return;
    if (s->told) RemovePropW(s->told_to, kPathProp);
    surface_drop(s);
    rata_uigpu_close(s->gpu_dev);
    for (int i = 0; i < 2; ++i) free(s->keep[i].px);
    memset(s, 0, sizeof(*s));
}

bool rata_surface_open_fine(RataSurface* s, int w, int h, int scale) {
    memset(s, 0, sizeof(*s));
    if (w <= 0 || h <= 0 || scale < 1) return false;
    rata_surface_resize(s, NULL, w * scale, h * scale);
    if (!s->px) return false;
    s->w = w;
    s->h = h;
    s->scale = scale;
    SetMapMode(s->hdc, MM_ANISOTROPIC);          /* what is written with hdc, in units too */
    SetWindowExtEx(s->hdc, 1, 1, NULL);
    SetViewportExtEx(s->hdc, scale, scale, NULL);
    g_fine = s->hdc;
    return true;
}

int rata_surface_fine(const RataSurface* s, RataSurface* f) {
    *f = *s;
    if (s->scale <= 1) return 1;
    int k = s->scale;
    GdiFlush();
    f->scale = 0;
    f->w *= k;
    f->h *= k;
    f->clip = (RECT){ s->clip.left * k, s->clip.top * k, s->clip.right * k, s->clip.bottom * k };
    return k;
}

static inline RECT rect_mul(RECT r, int k) { return (RECT){ r.left * k, r.top * k, r.right * k, r.bottom * k }; }

/* The bitmap alone; the device goes on */
static void surface_drop(RataSurface* s) {
    if (g_rec == s) g_rec = NULL;
    s->gpu = NULL;
    rata_surface_clear_clip(s);
    if (s->hdc && s->hdc == g_fine) {
        g_fine = NULL;
        while (g_grey_n > 0) DeleteObject(g_grey[--g_grey_n].grey);
        free(g_cov);                             /* far larger than the screen needs */
        g_cov = NULL;
        g_cov_cap = 0;
    }
    if (s->hdc) {
        if (s->old_bmp) SelectObject(s->hdc, s->old_bmp);
        if (s->bmp) DeleteObject(s->bmp);
        DeleteDC(s->hdc);
    }
    s->px = NULL;
    s->hdc = NULL;
    s->bmp = s->old_bmp = NULL;
    s->w = s->h = 0;
    s->drawn = false;
    s->keep[0].valid = s->keep[1].valid = false;
}

bool rata_surface_begin(RataSurface* s, HWND hwnd) {
    if (!s->gpu_tried) { s->gpu_tried = true; s->gpu_dev = rata_uigpu_open(hwnd); }
    bool fresh = false;
    bool on = s->gpu_dev && rata_uigpu_begin(s->gpu_dev, s->w, s->h, &fresh);
    s->gpu = on ? s->gpu_dev : NULL;
    g_rec  = on ? s : NULL;
    bool holds = s->drawn && on == s->gpu_was && !fresh;
    if (!holds) s->keep[0].valid = s->keep[1].valid = false;
    s->gpu_was = on;
    s->drawn   = true;
    return holds;
}

void rata_surface_show(RataSurface* s, HWND hwnd, HDC hdc, RECT r) {
    g_rec = NULL;
    if (!s->gpu) {
        BitBlt(hdc, r.left, r.top, r.right - r.left, r.bottom - r.top, s->hdc, r.left, r.top, SRCCOPY);
        tell_path(s, hwnd, 1);
        return;
    }
    s->gpu = NULL;
    if (!rata_uigpu_end(s->gpu_dev, r)) {
        s->drawn = false;                       /* the device is gone: once more, by the CPU */
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    tell_path(s, hwnd, 2);
}

bool rata_surface_keep(RataSurface* s, int slot, RECT r) {
    if (s->gpu) return s->keep[slot].valid = rata_uigpu_keep(s->gpu, slot, r);
    s->keep[slot].valid = false;
    if (s->scale > 1) return false;
    if (r.left < 0) r.left = 0;
    if (r.top < 0) r.top = 0;
    if (r.right > s->w) r.right = s->w;
    if (r.bottom > s->h) r.bottom = s->h;
    int w = r.right - r.left, h = r.bottom - r.top;
    if (w <= 0 || h <= 0 || !s->px) return false;
    const RECT* k = &s->keep[slot].r;
    if (!s->keep[slot].px || k->right - k->left != w || k->bottom - k->top != h) {
        free(s->keep[slot].px);
        s->keep[slot].px = (uint32_t*)malloc((size_t)w * (size_t)h * 4u);
        if (!s->keep[slot].px) return false;
    }
    GdiFlush();
    for (int y = 0; y < h; ++y) memcpy(s->keep[slot].px + (size_t)y * (size_t)w, s->px + (size_t)(r.top + y) * (size_t)s->w + r.left, (size_t)w * 4u);
    s->keep[slot].r = r;
    return s->keep[slot].valid = true;
}

bool rata_surface_restore(RataSurface* s, int slot) {
    if (!s->keep[slot].valid) return false;
    if (s->gpu) return rata_uigpu_restore(s->gpu, slot);
    RECT r = s->keep[slot].r;
    int w = r.right - r.left, h = r.bottom - r.top;
    GdiFlush();
    for (int y = 0; y < h; ++y) memcpy(s->px + (size_t)(r.top + y) * (size_t)s->w + r.left, s->keep[slot].px + (size_t)y * (size_t)w, (size_t)w * 4u);
    return true;
}


/* ---- Drawing at another scale ------------------------------------------------------------- */

static struct { bool on; float z; int ox, oy; bool had_clip; RECT outer; } V;

static struct { LOGFONTW of; HFONT font; } g_vfont[400];       /* never deleted: the GPU keeps letters by font */
static int g_vfont_n;

static inline float vx(float x) { return (float)V.ox + x * V.z; }
static inline float vy(float y) { return (float)V.oy + y * V.z; }
static inline int   vxi(int x) { return V.ox + (int)floorf((float)x * V.z + 0.5f); }
static inline int   vyi(int y) { return V.oy + (int)floorf((float)y * V.z + 0.5f); }
static inline RECT  vrect(RECT r) { return (RECT){ vxi(r.left), vyi(r.top), vxi(r.right), vyi(r.bottom) }; }
static inline float vthick(float t) { t *= V.z; return t < 0.9f ? 0.9f : t; }

static HFONT vfont(HFONT font, int* px) {
    LOGFONTW lf;
    if (!GetObjectW(font, sizeof(lf), &lf)) { *px = 99; return font; }
    int h = (int)lf.lfHeight, a = (int)floorf((float)(h < 0 ? -h : h) * V.z + 0.5f);
    *px = a;
    if (V.z == 1.0f || a < 1) return font;
    lf.lfHeight = h < 0 ? -a : a;
    if (lf.lfWidth) lf.lfWidth = (LONG)floorf((float)lf.lfWidth * V.z + 0.5f);
    for (int i = 0; i < g_vfont_n; ++i) if (memcmp(&g_vfont[i].of, &lf, sizeof(lf)) == 0) return g_vfont[i].font;
    if (g_vfont_n == (int)(sizeof(g_vfont) / sizeof(g_vfont[0]))) return font;
    HFONT f = CreateFontIndirectW(&lf);
    if (!f) return font;
    g_vfont[g_vfont_n].of = lf;
    g_vfont[g_vfont_n++].font = f;
    return f;
}

#define VIEW_TEXT_MIN 4          /* letters lower than this many pixels say nothing */

void rata_view_begin(RataSurface* s, float ox, float oy, float z) {
    V.z  = z;
    V.ox = (int)floorf(ox + 0.5f);
    V.oy = (int)floorf(oy + 0.5f);
    V.had_clip = s->has_clip;
    V.outer    = s->has_clip ? s->clip : (RECT){ 0, 0, s->w, s->h };
    V.on = true;
}

void rata_view_end(RataSurface* s) {
    if (!V.on) return;
    V.on = false;
    if (V.had_clip) rata_surface_set_clip(s, V.outer);
    else            rata_surface_clear_clip(s);
}

float rata_view_scale(void) { return V.on ? V.z : 1.0f; }

void rata_draw_rule(RataSurface* s, RECT r, COLORREF col, float alpha) {
    if (!V.on) { rata_fill_rect(s, r, col, alpha); return; }
    int w = (int)floorf((float)(r.right - r.left) * V.z + 0.5f), h = (int)floorf((float)(r.bottom - r.top) * V.z + 0.5f);
    RECT d = vrect(r);
    if (r.right - r.left < 3) d.right  = d.left + (w < 1 ? 1 : w);
    if (r.bottom - r.top < 3) d.bottom = d.top + (h < 1 ? 1 : h);
    V.on = false;
    rata_fill_rect(s, d, col, alpha);
    V.on = true;
}

/* ---- Pictures at another scale: a triangle as wide as a source or a target pixel, the wider of both ---- */

typedef struct { int first, n; float w[40]; } ScaleTaps;

static int scale_axis(ScaleTaps* t, int src, int dst) {
    float step = (float)src / (float)dst, rad = step > 1.0f ? step : 1.0f;
    int   most = 0;
    if (rad > 18.0f) rad = 18.0f;
    for (int i = 0; i < dst; ++i) {
        float c = ((float)i + 0.5f) * step, sum = 0.0f;
        int   a = (int)ceilf(c - rad - 0.5f), b = (int)floorf(c + rad - 0.5f);
        if (a < 0) a = 0;
        if (b > src - 1) b = src - 1;
        if (b - a > 39) b = a + 39;
        t[i].first = a;
        t[i].n     = b - a + 1;
        for (int k = a; k <= b; ++k) {
            float v = 1.0f - fabsf((float)k + 0.5f - c) / rad;
            t[i].w[k - a] = v < 0.0f ? 0.0f : v;
            sum += t[i].w[k - a];
        }
        if (sum <= 0.0f) { t[i].n = 1; t[i].first = a > src - 1 ? src - 1 : a; t[i].w[0] = 1.0f; sum = 1.0f; }
        for (int k = 0; k < t[i].n; ++k) t[i].w[k] /= sum;
        if (t[i].n > most) most = t[i].n;
    }
    return most;
}

/* BGRA, straight alpha when alpha is set (else it is taken as opaque) */
static bool scale_block(const uint32_t* src, int sw, int sh, uint32_t* dst, int dw, int dh, int stride, bool alpha) {
    static float* buf;
    static size_t cap;
    size_t need = ((size_t)dw * (size_t)sh + (size_t)sw + (size_t)dw) * 4u * sizeof(float) + (size_t)(dw + dh) * sizeof(ScaleTaps);
    if (need > cap) {
        free(buf);
        buf = (float*)malloc(need);
        cap = buf ? need : 0;
        if (!buf) return false;
    }
    float*     mid = buf;
    float*     line = mid + (size_t)dw * (size_t)sh * 4u;
    float*     sum = line + (size_t)sw * 4u;
    ScaleTaps* tx = (ScaleTaps*)(void*)(sum + (size_t)dw * 4u);
    ScaleTaps* ty = tx + dw;
    scale_axis(tx, sw, dw);
    scale_axis(ty, sh, dh);
    for (int y = 0; y < sh; ++y) {
        const uint32_t* p = src + (size_t)y * (size_t)sw;
        for (int x = 0; x < sw; ++x) {
            float a = alpha ? (float)(p[x] >> 24) : 255.0f, k = a / 255.0f;
            line[4 * x]     = (float)(p[x] & 255u) * k;
            line[4 * x + 1] = (float)((p[x] >> 8) & 255u) * k;
            line[4 * x + 2] = (float)((p[x] >> 16) & 255u) * k;
            line[4 * x + 3] = a;
        }
        float* o = mid + (size_t)y * (size_t)dw * 4u;
        for (int x = 0; x < dw; ++x, o += 4) {
            const float* q = line + 4 * tx[x].first;
            float c0 = 0.0f, c1 = 0.0f, c2 = 0.0f, c3 = 0.0f;
            for (int k = 0; k < tx[x].n; ++k, q += 4) {
                float w = tx[x].w[k];
                c0 += q[0] * w; c1 += q[1] * w; c2 += q[2] * w; c3 += q[3] * w;
            }
            o[0] = c0; o[1] = c1; o[2] = c2; o[3] = c3;
        }
    }
    for (int y = 0; y < dh; ++y) {
        memset(sum, 0, (size_t)dw * 4u * sizeof(float));
        for (int k = 0; k < ty[y].n; ++k) {
            const float* q = mid + (size_t)(ty[y].first + k) * (size_t)dw * 4u;
            float w = ty[y].w[k];
            for (int i = 0; i < dw * 4; ++i) sum[i] += q[i] * w;
        }
        uint32_t* d = dst + (size_t)y * (size_t)stride;
        for (int x = 0; x < dw; ++x) {
            const float* q = sum + 4 * x;
            float k = q[3] > 0.01f ? 255.0f / q[3] : 0.0f;
            uint32_t b = (uint32_t)(q[0] * k + 0.5f), g = (uint32_t)(q[1] * k + 0.5f), r = (uint32_t)(q[2] * k + 0.5f), a = (uint32_t)(q[3] + 0.5f);
            d[x] = (a > 255u ? 255u : a) << 24 | (r > 255u ? 255u : r) << 16 | (g > 255u ? 255u : g) << 8 | (b > 255u ? 255u : b);
        }
    }
    return true;
}

static uint32_t* g_vblock;       /* a block at the drawing's own scale */
static int       g_vblock_cap;

void rata_surface_set_clip(RataSurface* s, RECT r) {
    if (!s) return;
    if (V.on) {
        r = vrect(r);
        if (!IntersectRect(&r, &r, &V.outer)) r = (RECT){ V.outer.left, V.outer.top, V.outer.left, V.outer.top };
    }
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
    if (s->hdc && !s->gpu) {
        s->gdi_clip_save = SaveDC(s->hdc);
        IntersectClipRect(s->hdc, r.left, r.top, r.right, r.bottom);
    }
}

void rata_surface_clear_clip(RataSurface* s) {
    if (!s) return;
    if (V.on) {
        V.on = false;
        rata_surface_set_clip(s, V.outer);
        V.on = true;
        return;
    }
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

static inline RECT clip_rect(const RataSurface* s) {
    RECT r = { 0, 0, s->w, s->h };
    return s->has_clip ? s->clip : r;
}

/* (x + 1 + (x >> 8)) >> 8 is x / 255 for every x a blend can give; red and blue go together */
static inline uint32_t mix_rgb(uint32_t dst, uint32_t s_rb, uint32_t s_g, uint32_t ia) {
    uint32_t rb = s_rb + (dst & 0xFF00FFu) * ia;
    uint32_t g  = s_g + ((dst >> 8) & 0xFFu) * ia;
    rb = ((rb + 0x10001u + ((rb >> 8) & 0xFF00FFu)) >> 8) & 0xFF00FFu;
    return rb | ((g + 1u + (g >> 8)) & 0xFF00u);
}

static inline uint32_t blend_rgb(uint32_t dst, uint32_t src_rgb, int a255) {
    if (a255 <= 0) return dst;
    if (a255 >= 255) return src_rgb;
    uint32_t a = (uint32_t)a255;
    return mix_rgb(dst, (src_rgb & 0xFF00FFu) * a + 0x7F007Fu, ((src_rgb >> 8) & 0xFFu) * a + 127u, 255u - a);
}

void rata_blend_px(RataSurface* s, int x, int y, COLORREF col, float alpha) {
    if (!s || !s->px) return;
    if (V.on) { rata_fill_rect(s, (RECT){ x, y, x + 1, y + 1 }, col, alpha); return; }
    int cx0, cy0, cx1, cy1;
    get_clip_bounds(s, &cx0, &cy0, &cx1, &cy1);
    if (x < cx0 || y < cy0 || x >= cx1 || y >= cy1) return;
    if (alpha <= 0.0f) return;
    if (alpha > 1.0f) alpha = 1.0f;
    int a = (int)(alpha * 255.0f + 0.5f);
    if (s->gpu) { rata_uigpu_px(s->gpu, clip_rect(s), x, y, col, a); return; }
    if (s->scale > 1) { rata_fill_rect(s, (RECT){ x, y, x + 1, y + 1 }, col, alpha); return; }
    s->px[y * s->w + x] = blend_rgb(s->px[y * s->w + x], rata_col_to_bgra(col), a);
}

void rata_draw_dots(RataSurface* s, RECT r, const uint32_t* argb) {
    int w = r.right - r.left, h = r.bottom - r.top;
    if (!s || !s->px || w <= 0 || h <= 0) return;
    RECT d = r;
    if (V.on) {
        d = vrect(r);
        int dw = d.right - d.left, dh = d.bottom - d.top;
        if (dw <= 0 || dh <= 0) return;
        if (dw != w || dh != h) {
            static uint32_t* out;
            static int       cap;
            if (dw * dh > cap) {
                free(out);
                out = (uint32_t*)malloc((size_t)dw * (size_t)dh * 4u);
                cap = out ? dw * dh : 0;
            }
            if (!out || !scale_block(argb, w, h, out, dw, dh, dw, true)) return;
            argb = out;
            w = dw;
        }
    }
    RECT c = clip_rect(s), e;
    if (!IntersectRect(&e, &c, &d)) return;
    for (int y = e.top; y < e.bottom; ++y) {
        const uint32_t* p = argb + (size_t)(y - d.top) * (size_t)w - d.left;
        if (s->gpu || s->scale > 1) {
            for (int x = e.left; x < e.right; ++x) {
                uint32_t v = p[x];
                if (!(v >> 24)) continue;
                if (s->gpu) rata_uigpu_px(s->gpu, c, x, y, RGB((v >> 16) & 255u, (v >> 8) & 255u, v & 255u), (int)(v >> 24));
                else {
                    bool on = V.on;
                    V.on = false;
                    rata_fill_rect(s, (RECT){ x, y, x + 1, y + 1 }, RGB((v >> 16) & 255u, (v >> 8) & 255u, v & 255u), (float)(v >> 24) / 255.0f);
                    V.on = on;
                }
            }
        } else {
            uint32_t* row = s->px + (size_t)y * (size_t)s->w;
            for (int x = e.left; x < e.right; ++x) row[x] = blend_rgb(row[x], p[x] & 0xFFFFFFu, (int)(p[x] >> 24));
        }
    }
}

void rata_fill_rect(RataSurface* s, RECT r, COLORREF col, float alpha) {
    if (!s || !s->px || alpha <= 0.0f) return;
    if (V.on) {
        if (r.right <= r.left || r.bottom <= r.top) return;
        RECT d = vrect(r);                       /* neighbours stay neighbours: a thin one may vanish, unless it would be missed */
        if (d.bottom <= d.top) d.bottom = d.top + 1;
        if (d.right <= d.left && r.right - r.left >= 2) d.right = d.left + 1;
        V.on = false;
        rata_fill_rect(s, d, col, alpha);
        V.on = true;
        return;
    }
    int cx0, cy0, cx1, cy1;
    get_clip_bounds(s, &cx0, &cy0, &cx1, &cy1);
    int x0 = (r.left < cx0) ? cx0 : r.left;
    int y0 = (r.top  < cy0) ? cy0 : r.top;
    int x1 = (r.right  > cx1) ? cx1 : r.right;
    int y1 = (r.bottom > cy1) ? cy1 : r.bottom;
    if (x0 >= x1 || y0 >= y1) return;
    if (s->gpu) { rata_uigpu_fill(s->gpu, clip_rect(s), r, col, alpha); return; }
    RataSurface f;
    if (s->scale > 1) {
        int k = rata_surface_fine(s, &f);
        s = &f;
        x0 *= k; y0 *= k; x1 *= k; y1 *= k;
    }

    uint32_t rgb = rata_col_to_bgra(col);
    if (alpha >= 0.999f) {
        for (int y = y0; y < y1; ++y) {
            uint32_t* row = &s->px[y * s->w];
            for (int x = x0; x < x1; ++x) row[x] = rgb;
        }
    } else {
        uint32_t a = (uint32_t)(int)(alpha * 255.0f + 0.5f), ia = 255u - a;
        if (a == 0u) return;
        uint32_t s_rb = (rgb & 0xFF00FFu) * a + 0x7F007Fu, s_g = ((rgb >> 8) & 0xFFu) * a + 127u;
        for (int y = y0; y < y1; ++y) {
            uint32_t* row = &s->px[y * s->w];
            for (int x = x0; x < x1; ++x) row[x] = mix_rgb(row[x], s_rb, s_g, ia);
        }
    }
}

/* Pixels x (within x0 .. x1) whose centre is closer than half to cx, less one at each end */
static inline void inner_span(float cx, float half, int x0, int x1, int* m0, int* m1) {
    int a = (int)ceilf(cx - half) + 1, b = (int)floorf(cx + half) - 1;
    if (a < x0) a = x0;
    if (b > x1) b = x1;
    if (b > a) { *m0 = a; *m1 = b; }
}

void rata_fill_round_rect(RataSurface* s, RECT r, float radius, COLORREF fill, COLORREF border, float border_alpha) {
    if (!s || !s->px) return;
    if (V.on) {
        RECT d = vrect(r);
        if (d.right <= d.left) d.right = d.left + 1;
        if (d.bottom <= d.top) d.bottom = d.top + 1;
        V.on = false;
        rata_fill_round_rect(s, d, radius * V.z, fill, border, border_alpha);
        V.on = true;
        return;
    }
    int w = r.right - r.left;
    int h = r.bottom - r.top;
    if (w <= 0 || h <= 0) return;

    float max_r = 0.5f * (float)(w < h ? w : h);
    if (radius > max_r) radius = max_r;
    if (radius < 0.0f)  radius = 0.0f;
    if (s->gpu) { rata_uigpu_round_rect(s->gpu, clip_rect(s), r, radius, fill, border, border_alpha); return; }
    float line = 1.0f;           /* the border */
    RataSurface f;
    if (s->scale > 1) {
        int k = rata_surface_fine(s, &f);
        s = &f;
        r = rect_mul(r, k);
        w *= k; h *= k;
        radius *= (float)k;
        line = (float)k;
    }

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
        /* Further inside the edge than the border only the fill counts: written without measuring */
        int m0 = x1, m1 = x1;
        float in = line + 0.6f;
        if (dy <= radius - in) {
            float half = (dy > 0.0f) ? hx : hx + radius - in;
            if (half > 1.0f) inner_span(cx, half, x0, x1, &m0, &m1);
        }
        for (int x = x0; x < x1; ++x) {
            if (x == m0 && m1 > m0) {
                for (; x < m1; ++x) row[x] = fill_rgb;
                if (x >= x1) break;
            }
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
                /* Crisp inner border band: sd in [-line, 0], softened by half a pixel */
                float b_cov = fminf(0.5f + 0.5f * line - fabsf(sd + 0.5f * line), 1.0f) * fill_cov * border_alpha;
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
    if (V.on) {
        V.on = false;
        rata_draw_soft_shadow(s, vrect(r), radius * V.z, spread * V.z, offset_y * V.z, max_alpha);
        V.on = true;
        return;
    }
    float w = (float)(r.right - r.left);
    float h = (float)(r.bottom - r.top);
    if (w <= 0.0f || h <= 0.0f) return;

    float max_r = 0.5f * (w < h ? w : h);
    if (radius > max_r) radius = max_r;
    if (radius < 0.0f)  radius = 0.0f;
    if (s->gpu) { rata_uigpu_shadow(s->gpu, clip_rect(s), r, radius, spread, offset_y, max_alpha); return; }
    if (s->scale > 1) {
        RataSurface f;
        float k = (float)rata_surface_fine(s, &f);
        rata_draw_soft_shadow(&f, rect_mul(r, s->scale), radius * k, spread * k, offset_y * k, max_alpha);
        return;
    }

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

    /* Under the shape itself the shadow is even: one table instead of a distance for each pixel */
    uint8_t flat[256];
    int fa = (int)(max_alpha * 255.0f + 0.5f);
    for (int v = 0; v < 256; ++v) flat[v] = (uint8_t)(blend_rgb((uint32_t)v, 0u, fa) & 0xFFu);

    for (int y = y0; y < y1; ++y) {
        uint32_t* row = &s->px[y * s->w];
        float dy = fabsf(((float)y + 0.5f) - cy) - hy;
        int m0 = x1, m1 = x1;
        if (dy <= radius - 0.1f && max_alpha > 0.004f) {
            float half = (dy > 0.0f) ? hx : hx + radius - 0.1f;
            if (half > 1.0f) inner_span(cx, half, x0, x1, &m0, &m1);
        }
        for (int x = x0; x < x1; ++x) {
            if (x == m0 && m1 > m0) {
                for (; x < m1; ++x) {
                    uint32_t d = row[x];
                    row[x] = ((uint32_t)flat[(d >> 16) & 0xFFu] << 16) | ((uint32_t)flat[(d >> 8) & 0xFFu] << 8) | flat[d & 0xFFu];
                }
                if (x >= x1) break;
            }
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
    if (V.on) {
        V.on = false;
        rata_draw_circle_aa(s, vx(cx), vy(cy), fmaxf(radius * V.z, 0.6f), col, alpha);
        V.on = true;
        return;
    }
    if (s->gpu) { rata_uigpu_circle(s->gpu, clip_rect(s), cx, cy, radius, col, alpha); return; }
    if (s->scale > 1) {
        RataSurface f;
        float k = (float)rata_surface_fine(s, &f);
        rata_draw_circle_aa(&f, cx * k, cy * k, radius * k, col, alpha);
        return;
    }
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
    if (V.on) {
        V.on = false;
        rata_draw_line_aa(s, vx(x0), vy(y0), vx(x1), vy(y1), vthick(thickness), col, alpha);
        V.on = true;
        return;
    }
    if (s->gpu) {
        float xy[4] = { x0, y0, x1, y1 };
        rata_uigpu_stroke(s->gpu, clip_rect(s), xy, 2, thickness, col, alpha);
        return;
    }
    if (s->scale > 1) {
        RataSurface f;
        float k = (float)rata_surface_fine(s, &f);
        rata_draw_line_aa(&f, x0 * k, y0 * k, x1 * k, y1 * k, thickness * k, col, alpha);
        return;
    }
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
    /* On each row only what lies within reach of the line is measured */
    bool  steep = fabsf(vy) > 0.01f;
    float slope = steep ? vx / vy : 0.0f;
    float reach = steep ? (half_w + 0.5f) * sqrtf(l2) / fabsf(vy) + 1.5f : 0.0f;

    for (int y = by0; y < by1; ++y) {
        float py = (float)y + 0.5f;
        uint32_t* row = &s->px[y * s->w];
        int rx0 = bx0, rx1 = bx1;
        if (steep) {
            float mid = x0 + (py - y0) * slope;
            if (mid - reach > (float)bx0) rx0 = (mid - reach < (float)bx1) ? (int)(mid - reach) : bx1;
            if (mid + reach < (float)bx1) rx1 = (mid + reach > (float)bx0) ? (int)(mid + reach) + 1 : bx0;
            if (rx1 > bx1) rx1 = bx1;
        }
        for (int x = rx0; x < rx1; ++x) {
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

/* The coverage of the whole stroke first (the nearest piece wins), then one blend per pixel */
void rata_draw_polyline(RataSurface* s, const float* xy, int n, float thickness, COLORREF col, float alpha) {
    if (!s || !s->px || !xy || n < 1 || alpha <= 0.0f || thickness <= 0.0f) return;
    if (alpha > 1.0f) alpha = 1.0f;
    if (V.on) {
        static float* q;
        static int    cap;
        if (n > cap) {
            free(q);
            q   = (float*)malloc((size_t)n * 2u * sizeof(float));
            cap = q ? n : 0;
            if (!q) return;
        }
        for (int i = 0; i < n; ++i) { q[2 * i] = vx(xy[2 * i]); q[2 * i + 1] = vy(xy[2 * i + 1]); }
        V.on = false;
        rata_draw_polyline(s, q, n, vthick(thickness), col, alpha);
        V.on = true;
        return;
    }
    if (s->gpu) { rata_uigpu_stroke(s->gpu, clip_rect(s), xy, n, thickness, col, alpha); return; }
    if (s->scale > 1) {
        RataSurface f;
        float  k = (float)rata_surface_fine(s, &f);
        float* p = (float*)malloc((size_t)n * 2u * sizeof(float));
        if (!p) return;
        for (int i = 0; i < 2 * n; ++i) p[i] = xy[i] * k;
        rata_draw_polyline(&f, p, n, thickness * k, col, alpha);
        free(p);
        return;
    }
    RECT  c  = clip_rect(s);
    float hw = 0.5f * thickness, reach = hw + 0.5f;
    /* Only the part of the surface the stroke can touch */
    float lx = xy[0], ly = xy[1], ux = lx, uy = ly;
    for (int i = 1; i < n; ++i) { lx = fminf(lx, xy[2 * i]); ux = fmaxf(ux, xy[2 * i]); ly = fminf(ly, xy[2 * i + 1]); uy = fmaxf(uy, xy[2 * i + 1]); }
    if (lx - reach > (float)c.left)         c.left   = (lx - reach < (float)c.right)  ? (LONG)(lx - reach) : c.right;
    if (ly - reach > (float)c.top)          c.top    = (ly - reach < (float)c.bottom) ? (LONG)(ly - reach) : c.bottom;
    if (ux + reach + 1.0f < (float)c.right)  c.right  = (ux + reach > (float)c.left) ? (LONG)(ux + reach) + 1 : c.left;
    if (uy + reach + 1.0f < (float)c.bottom) c.bottom = (uy + reach > (float)c.top)  ? (LONG)(uy + reach) + 1 : c.top;
    int   cw = c.right - c.left, ch = c.bottom - c.top;
    if (cw <= 0 || ch <= 0) return;
    if (cw * ch > g_cov_cap) { free(g_cov);  g_cov  = (float*)calloc((size_t)cw * (size_t)ch, sizeof(float)); g_cov_cap = g_cov ? cw * ch : 0; }
    if (ch > g_span_cap)     { free(g_span); g_span = (int*)malloc((size_t)ch * 2u * sizeof(int)); g_span_cap = g_span ? ch : 0; }
    if (!g_cov || !g_span) return;
    float* cov  = g_cov;
    int*   span = g_span;
    int top = ch, bot = 0;
    for (int k = 0; k == 0 || k + 1 < n; ++k) {
        float x0 = xy[2 * k] - (float)c.left, y0 = xy[2 * k + 1] - (float)c.top;
        float x1 = n > 1 ? xy[2 * k + 2] - (float)c.left : x0, y1 = n > 1 ? xy[2 * k + 3] - (float)c.top : y0;
        float bx0 = fmaxf(fminf(x0, x1) - reach, 0.0f), bx1 = fminf(fmaxf(x0, x1) + reach, (float)cw);
        float by0 = fmaxf(fminf(y0, y1) - reach, 0.0f), by1 = fminf(fmaxf(y0, y1) + reach, (float)ch);
        if (!(bx0 < bx1) || !(by0 < by1)) continue;
        int ix0 = (int)bx0, ix1 = (int)ceilf(bx1), iy0 = (int)by0, iy1 = (int)ceilf(by1);
        if (iy0 < top || bot == 0) { for (int y = iy0; y < (bot ? top : iy1); ++y) { span[2 * y] = cw; span[2 * y + 1] = 0; } }
        if (bot && iy1 > bot)      { for (int y = bot; y < iy1; ++y) { span[2 * y] = cw; span[2 * y + 1] = 0; } }
        if (iy0 < top) top = iy0;
        if (iy1 > bot) bot = iy1;
        float vx = x1 - x0, vy = y1 - y0, l2 = vx * vx + vy * vy;
        bool  dot = l2 < 1e-6f, steep = fabsf(vy) > 0.01f;
        float inv = dot ? 0.0f : 1.0f / l2, slope = steep ? vx / vy : 0.0f;
        float out = steep ? reach * sqrtf(l2) / fabsf(vy) + 1.5f : 0.0f;
        for (int y = iy0; y < iy1; ++y) {
            float py = (float)y + 0.5f - y0;
            int   a = ix0, b = ix1;
            if (steep) {
                float mid = x0 + py * slope;
                if (mid - out > (float)a) a = mid - out < (float)b ? (int)(mid - out) : b;
                if (mid + out < (float)b) b = mid + out > (float)a ? (int)(mid + out) + 1 : a;
                if (b > ix1) b = ix1;
            }
            if (a >= b) continue;
            if (a < span[2 * y])     span[2 * y] = a;
            if (b > span[2 * y + 1]) span[2 * y + 1] = b;
            float* m = cov + (size_t)y * (size_t)cw;
            for (int x = a; x < b; ++x) {
                float px = (float)x + 0.5f - x0;
                float t = (px * vx + py * vy) * inv;
                t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
                float dx = px - t * vx, dy = py - t * vy;
                float v = reach - sqrtf(dx * dx + dy * dy);
                m[x] = v > m[x] ? v : m[x];
            }
        }
    }
    uint32_t rgb = rata_col_to_bgra(col);
    for (int y = top; y < bot; ++y) {
        uint32_t* row = s->px + (size_t)(c.top + y) * (size_t)s->w + c.left;
        float*    m   = cov + (size_t)y * (size_t)cw;
        for (int x = span[2 * y]; x < span[2 * y + 1]; ++x) {
            float v = m[x] > 1.0f ? 1.0f : m[x];
            m[x] = 0.0f;
            if (v > 0.0f) row[x] = blend_rgb(row[x], rgb, (int)(v * alpha * 255.0f + 0.5f));
        }
    }
}

static float* g_path;
static int    g_path_n, g_path_cap;

void rata_path_start(void) { g_path_n = 0; }

void rata_path_to(float x, float y) {
    if (g_path_n == g_path_cap) {
        int    cap = g_path_cap * 2 + 512;
        float* p = (float*)realloc(g_path, (size_t)cap * 2u * sizeof(float));
        if (!p) return;
        g_path = p;
        g_path_cap = cap;
    }
    g_path[2 * g_path_n] = x;
    g_path[2 * g_path_n++ + 1] = y;
}

void rata_path_stroke(RataSurface* s, float thickness, COLORREF col, float alpha) {
    rata_draw_polyline(s, g_path, g_path_n, thickness, col, alpha);
    g_path_n = 0;
}

static uint32_t* g_block;      /* CPU path: the pixels being filled */
static int       g_block_cap;

uint32_t* rata_surface_pixels(RataSurface* s, RECT r, int* stride) {
    int w = r.right - r.left, h = r.bottom - r.top;
    if (!s || !s->px || w <= 0 || h <= 0) return NULL;
    *stride = w;
    if (V.on) {
        if (w * h > g_vblock_cap) {
            free(g_vblock);
            g_vblock = (uint32_t*)malloc((size_t)w * (size_t)h * 4u);
            g_vblock_cap = g_vblock ? w * h : 0;
        }
        return g_vblock;
    }
    if (s->gpu) return rata_uigpu_pixels(s->gpu, r);
    if (w * h > g_block_cap) {
        free(g_block);
        g_block = (uint32_t*)malloc((size_t)w * (size_t)h * 4u);
        g_block_cap = g_block ? w * h : 0;
    }
    return g_block;
}

void rata_draw_block(RataSurface* s, RECT r, const uint32_t* px, int w, int h) {
    bool on = V.on;
    int  stride;
    RECT d = on ? vrect(r) : r, c = clip_rect(s), e;
    if (!px || w <= 0 || h <= 0 || !IntersectRect(&e, &c, &d)) return;
    V.on = false;
    uint32_t* p = rata_surface_pixels(s, d, &stride);
    if (p) {
        int  dw = d.right - d.left, dh = d.bottom - d.top;
        bool ok = true;
        if (dw == w && dh == h) for (int y = 0; y < h; ++y) memcpy(p + (size_t)y * (size_t)stride, px + (size_t)y * (size_t)w, (size_t)w * 4u);
        else ok = scale_block(px, w, h, p, dw, dh, stride, false);
        if (ok) rata_surface_pixels_draw(s, d);
    }
    V.on = on;
}

void rata_surface_pixels_draw(RataSurface* s, RECT r) {
    if (V.on) {
        rata_draw_block(s, r, g_vblock, r.right - r.left, r.bottom - r.top);
        return;
    }
    RECT c = clip_rect(s), d;
    if (s->gpu) { rata_uigpu_pixels_draw(s->gpu, c, r); return; }
    if (!g_block || !IntersectRect(&d, &c, &r)) return;
    if (s->scale > 1) {                          /* a picture made for the screen: smoothly enlarged */
        RataSurface f;
        int k = rata_surface_fine(s, &f), w = r.right - r.left, h = r.bottom - r.top;
        d = rect_mul(d, k);
        for (int y = d.top; y < d.bottom; ++y) {
            int fy = (2 * (y - r.top * k) + 1) * 128 / k - 128;
            fy = fy < 0 ? 0 : fy;
            int y0 = fy >> 8, y1 = y0 + 1 < h ? y0 + 1 : y0, ty = fy & 255;
            const uint32_t *a = g_block + (size_t)y0 * (size_t)w, *b = g_block + (size_t)y1 * (size_t)w;
            uint32_t* row = f.px + (size_t)y * (size_t)f.w;
            for (int x = d.left; x < d.right; ++x) {
                int fx = (2 * (x - r.left * k) + 1) * 128 / k - 128;
                fx = fx < 0 ? 0 : fx;
                int x0 = fx >> 8, x1 = x0 + 1 < w ? x0 + 1 : x0, tx = fx & 255;
                uint32_t v = 0;
                for (int sh = 0; sh < 24; sh += 8) {
                    int t = (int)((a[x0] >> sh) & 255u) * (256 - tx) + (int)((a[x1] >> sh) & 255u) * tx;
                    int u = (int)((b[x0] >> sh) & 255u) * (256 - tx) + (int)((b[x1] >> sh) & 255u) * tx;
                    v |= (uint32_t)((t * (256 - ty) + u * ty + 32768) >> 16) << sh;
                }
                row[x] = v;
            }
        }
        return;
    }
    for (int y = d.top; y < d.bottom; ++y)
        memcpy(s->px + (size_t)y * (size_t)s->w + d.left, g_block + (size_t)(y - r.top) * (size_t)(r.right - r.left) + (d.left - r.left), (size_t)(d.right - d.left) * 4u);
}

/* CPU path: the masks drawn lately. A slot is taken by whoever comes next with the same hash. */
typedef struct KeptMask { uint64_t key; int w, h; float* cov; } KeptMask;
static KeptMask g_masks[512];

static KeptMask* mask_slot(uint64_t key) { return &g_masks[(key * 0x9E3779B97F4A7C15ull) >> 55]; }

static void mask_blend(RataSurface* s, const float* cov, int w, int h, int x, int y, COLORREF col, float alpha) {
    RECT c = clip_rect(s), b = { x, y, x + w, y + h }, d;
    if (!IntersectRect(&d, &c, &b)) return;
    uint32_t rgb = rata_col_to_bgra(col);
    for (int yy = d.top; yy < d.bottom; ++yy) {
        uint32_t*    row = s->px + (size_t)yy * (size_t)s->w;
        const float* m   = cov + (size_t)(yy - y) * (size_t)w - x;
        for (int xx = d.left; xx < d.right; ++xx) {
            if (m[xx] > 0.0f) row[xx] = blend_rgb(row[xx], rgb, (int)(fminf(m[xx] * alpha, 1.0f) * 255.0f + 0.5f));
        }
    }
}

bool rata_draw_kept_mask(RataSurface* s, uint64_t key, int x, int y, COLORREF col, float alpha) {
    if (!s || !s->px) return true;
    if (s->gpu) return rata_uigpu_mask_draw(s->gpu, clip_rect(s), key, x, y, col, alpha);
    const KeptMask* m = mask_slot(key);
    if (m->key != key || !m->cov) return false;
    mask_blend(s, m->cov, m->w, m->h, x, y, col, alpha);
    return true;
}

void rata_draw_mask(RataSurface* s, uint64_t key, const float* cov, int w, int h, int x, int y, COLORREF col, float alpha) {
    if (!s || !s->px || w <= 0 || h <= 0) return;
    if (s->gpu) {
        if (rata_uigpu_mask_put(s->gpu, key, cov, w, h)) rata_uigpu_mask_draw(s->gpu, clip_rect(s), key, x, y, col, alpha);
        return;
    }
    KeptMask* m = mask_slot(key);
    float* p = (float*)realloc(m->cov, (size_t)w * (size_t)h * sizeof(float));
    if (p) {
        memcpy(p, cov, (size_t)w * (size_t)h * sizeof(float));
        m->cov = p; m->w = w; m->h = h; m->key = key;
    }
    mask_blend(s, cov, w, h, x, y, col, alpha);
}

void rata_draw_picture(RataSurface* s, RECT vp, const uint32_t* px, int w, int h, uint32_t version,
                       float ox, float oy, float step, float opacity) {
    if (!s || !s->px || !px || w <= 0 || h <= 0 || opacity <= 0.001f) return;
    uint32_t op = (uint32_t)((opacity > 1.0f ? 1.0f : opacity) * 255.0f + 0.5f);
    RECT c = clip_rect(s), d;
    if (!IntersectRect(&d, &c, &vp)) return;
    if (s->gpu) { rata_uigpu_picture(s->gpu, c, vp, px, w, h, version, ox, oy, step, (int)op); return; }
    if (s->scale > 1) {
        RataSurface f;
        int k = rata_surface_fine(s, &f);
        rata_draw_picture(&f, rect_mul(vp, k), px, w, h, version, ox, oy, step / (float)k, opacity);
        return;
    }
    bool same = (step == 1.0f && ox == 0.0f && oy == 0.0f && w >= vp.right - vp.left && h >= vp.bottom - vp.top);
    for (int y = d.top; y < d.bottom; ++y) {
        int sy = (int)(oy + (float)(y - vp.top) * step);
        sy = sy < 0 ? 0 : (sy >= h ? h - 1 : sy);
        const uint32_t* src = px + (size_t)sy * (size_t)w;
        uint32_t*       dst = s->px + (size_t)y * (size_t)s->w;
        for (int x = d.left; x < d.right; ++x) {
            int sx = x - vp.left;
            if (!same) {
                sx = (int)(ox + (float)sx * step);
                sx = sx < 0 ? 0 : (sx >= w ? w - 1 : sx);
            }
            uint32_t p = src[sx];
            dst[x] = blend_rgb(dst[x], p & 0xFFFFFFu, (int)(((p >> 24) * op + 127u) / 255u));
        }
    }
}

void rata_text_out(HDC hdc, int x, int y, const RECT* clip, const wchar_t* txt, int n) {
    if (!hdc || !txt || n <= 0) return;
    if (!g_rec || g_rec->hdc != hdc) {
        HFONT   cur = (HFONT)GetCurrentObject(hdc, OBJ_FONT);
        HGDIOBJ of  = SelectObject(hdc, text_font(hdc, cur));
        ExtTextOutW(hdc, x, y, clip ? ETO_CLIPPED : 0u, clip, txt, (UINT)n, NULL);
        SelectObject(hdc, of);
        return;
    }
    RECT c = clip_rect(g_rec);
    HFONT font = (HFONT)GetCurrentObject(hdc, OBJ_FONT);
    if (GetGraphicsMode(hdc) == GM_ADVANCED) {
        XFORM m;
        if (!GetWorldTransform(hdc, &m)) return;
        rata_uigpu_text_turned(g_rec->gpu, c, &m, x, y, txt, n, GetTextColor(hdc), font);
        return;
    }
    if (clip && !IntersectRect(&c, &c, clip)) return;
    rata_uigpu_text_out(g_rec->gpu, c, x, y, txt, n, GetTextColor(hdc), font);
}

void rata_draw_text(HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT font, UINT fmt) {
    if (!hdc || !txt) return;
    if (V.on) {
        int px;
        font = vfont(font, &px);
        if (px < VIEW_TEXT_MIN) return;
        RECT d = vrect(r);
        if (V.z != 1.0f) {                       /* letters are not exactly as wide as asked: room for that, not "..." */
            int more = (d.right - d.left) / 16 + 2;
            if (fmt & DT_CENTER)     { d.left -= more; d.right += more; }
            else if (fmt & DT_RIGHT) d.left -= more;
            else                     d.right += more;
            if (fmt & DT_VCENTER)    { d.top -= 2; d.bottom += 2; }
        }
        V.on = false;
        rata_draw_text(hdc, d, txt, col, font, fmt);
        V.on = true;
        return;
    }
    if (rata_text_hook) rata_text_hook(rata_text_hook_ctx, hdc, r, txt, col, font, fmt);
    if (g_rec && g_rec->hdc == hdc) {
        rata_uigpu_text(g_rec->gpu, clip_rect(g_rec), r, txt, col, font, fmt | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
        return;
    }
    if (text_fine(hdc, r, txt, col, font, fmt | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX)) return;
    HGDIOBJ of = SelectObject(hdc, text_font(hdc, font));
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
    if (V.on) {
        int px;
        font = vfont(font, &px);
        if (px < VIEW_TEXT_MIN) return;
        RECT d = vrect(r);
        if (V.z != 1.0f) d.bottom += 2;
        V.on = false;
        rata_draw_text_wrap(hdc, d, txt, col, font);
        V.on = true;
        return;
    }
    if (g_rec && g_rec->hdc == hdc) {
        rata_uigpu_text(g_rec->gpu, clip_rect(g_rec), r, txt, col, font, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
        return;
    }
    if (text_fine(hdc, r, txt, col, font, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX)) return;
    HGDIOBJ of = SelectObject(hdc, text_font(hdc, font));
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, col);
    DrawTextW(hdc, txt, -1, &r, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX);
    SelectObject(hdc, of);
}

/* Height the wrapped text takes at the given width */
int rata_measure_text_wrap(HDC hdc, const wchar_t* txt, HFONT font, int width) {
    if (!hdc || !txt || width <= 0) return 0;
    float z = 1.0f;
    if (V.on && V.z != 1.0f) {
        int px;
        font  = vfont(font, &px);
        z     = V.z;
        width = (int)floorf((float)width * z + 0.5f);
        if (px < VIEW_TEXT_MIN || width < 1) return 0;
    }
    RECT r = { 0, 0, width, 0 };
    HGDIOBJ of = SelectObject(hdc, font);
    DrawTextW(hdc, txt[0] ? txt : L" ", -1, &r, DT_LEFT | DT_TOP | DT_WORDBREAK | DT_EDITCONTROL | DT_NOPREFIX | DT_CALCRECT);
    SelectObject(hdc, of);
    return (int)ceilf((float)(r.bottom - r.top) / z);
}

/* Optional observer of every text drawn (the inspector uses it to find setting labels) */
RataTextHook rata_text_hook = NULL;
void*        rata_text_hook_ctx = NULL;
