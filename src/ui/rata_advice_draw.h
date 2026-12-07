#ifndef RATA_ADVICE_DRAW_H
#define RATA_ADVICE_DRAW_H

/* Small pieces the analyzers that give advice (Diagnosis, Match) draw with */

#include <stdio.h>
#include <wchar.h>
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

static const COLORREF kOk = RGB(86, 200, 128), kWarn = RGB(240, 170, 60), kBlue = RGB(92, 176, 255);

static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : v > hi ? hi : v; }

static inline void text(RataSurface* s, RECT r, const wchar_t* t, COLORREF c, HFONT f, UINT fmt)
{
    GdiFlush();
    rata_draw_text(s->hdc, r, t, c, f, fmt);
    GdiFlush();
}

static inline int para(RataSurface* s, int x0, int x1, int y, const wchar_t* t, COLORREF c, HFONT f)
{
    GdiFlush();
    int h = rata_measure_text_wrap(s->hdc, t, f, x1 - x0);
    rata_draw_text_wrap(s->hdc, (RECT){ x0, y, x1, y + h + 2 }, t, c, f);
    GdiFlush();
    return y + h;
}

/* A title and what it means, under each other while they all fit above bottom; otherwise one line each */
typedef struct AdviceItem { const wchar_t *title, *text; COLORREF dot, col; bool has_dot; } AdviceItem;

static inline int advice_list(RataSurface* s, const RataTheme* th, HFONT f, const AdviceItem* it, int n, int x0, int x1, int y, int bottom)
{
    int in = n && it[0].has_dot ? 16 : 0, need = 0;
    GdiFlush();
    for (int i = 0; i < n; ++i) need += 17 + rata_measure_text_wrap(s->hdc, it[i].text, f, x1 - x0 - 16) + 6;
    const bool room = y + need <= bottom + 6;
    for (int i = 0; i < n; ++i) {
        if (!room && y + 18 > bottom - (i + 1 < n ? 18 : 0)) {
            wchar_t t[32];
            swprintf(t, 32, L"+ %d more", n - i);
            text(s, (RECT){ x0 + in, y, x1, y + 17 }, t, th->text_muted, f, DT_LEFT | DT_VCENTER);
            return y + 18;
        }
        if (it[i].has_dot) rata_draw_circle_aa(s, (float)x0 + 4.0f, (float)y + 8.5f, 4.0f, it[i].dot, 1.0f);
        text(s, (RECT){ x0 + in, y, x1, y + 17 }, it[i].title, it[i].col, f, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 18;
        if (room) y = para(s, x0 + 16, x1, y - 1, it[i].text, th->text_soft, f) + 6;
    }
    return y;
}

static inline void button(RataSurface* s, const RataTheme* th, HFONT f, RECT r, const wchar_t* t, bool on, POINT m)
{
    bool hov = PtInRect(&r, m) != 0;
    rata_fill_round_rect(s, r, 5.0f, on ? (hov ? th->accent_hi : th->accent) : hov ? th->bg_hover : th->bg_chrome, th->border, on ? 0.0f : 0.7f);
    text(s, r, t, on ? th->accent_text : th->text_soft, f, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
}

static inline void caption(RataSurface* s, const RataTheme* th, HFONT f, int x0, int x1, int y, const wchar_t* l, const wchar_t* r)
{
    text(s, (RECT){ x0, y, x1, y + 16 }, l, th->text_muted, f, DT_LEFT | DT_VCENTER);
    if (r) text(s, (RECT){ x0, y, x1, y + 16 }, r, th->text_muted, f, DT_RIGHT | DT_VCENTER);
}

#endif
