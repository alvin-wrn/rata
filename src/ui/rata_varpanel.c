#include "ui/rata_varpanel.h"
#include "ui/rata_svg_icons.h"
#include "ui/rata_hotkeys.h"
#include "common/rata_variant.h"

#include <stdio.h>
#include <string.h>

#define VP_HEADER_H  44
#define VP_BAR_H     56
#define VP_CHIP_H    32
#define VP_CHIP_GAP  8
#define VP_RADIUS    10.0f

static const wchar_t* const KEY_NONE = L"Set key";
static const wchar_t* const KEY_WAIT = L"Press a key\x2026";

static int text_w(HDC hdc, HFONT f, const wchar_t* t) {
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, t, (int)wcslen(t), &sz);
    SelectObject(hdc, of);
    return sz.cx;
}

static void pos_label_w(const RataVariant* va, int k, wchar_t* out, int cap) {
    char lbl[RATA_VARIANT_POS_NAME];
    rata_variant_pos_label(va, k, lbl, (int)sizeof(lbl));
    out[0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, lbl, -1, out, cap);
}

static void key_text(const RataVariant* va, int k, wchar_t* out, int cap) {
    if (va->hotkey[k]) rata_hotkey_name(va->hotkey[k], out, cap);
    else               swprintf(out, (size_t)cap, L"%ls", KEY_NONE);
}

void rata_varpanel_layout(RataVarPanel* p, RECT canvas, const RataVariant* va, HDC hdc, HFONT f_label, HFONT f_key) {
    memset(p, 0, sizeof(*p));
    int cw = canvas.right - canvas.left, ch = canvas.bottom - canvas.top;
    int mx = cw / 16, my = ch / 14;
    if (mx < 16) mx = 16;
    if (mx > 72) mx = 72;
    if (my < 12) my = 12;
    if (my > 48) my = 48;
    p->frame  = (RECT){ canvas.left + mx, canvas.top + my, canvas.right - mx, canvas.bottom - my };
    p->header = (RECT){ p->frame.left, p->frame.top, p->frame.right, p->frame.top + VP_HEADER_H };
    p->bar    = (RECT){ p->frame.left, p->frame.bottom - VP_BAR_H, p->frame.right, p->frame.bottom };
    p->map    = (RECT){ p->frame.left + 1, p->header.bottom, p->frame.right - 1, p->bar.top };
    p->close  = (RECT){ p->header.right - 40, p->header.top + 8, p->header.right - 12, p->header.bottom - 8 };
    p->name   = (RECT){ p->header.left + 44, p->header.top + 6, p->close.left - 12, p->header.bottom - 6 };
    if (!va) return;

    /* Chips: name part + key part, the + chip last; names shrink (with an ellipsis) when the
       row does not fit */
    int n = va->n_pos < RATA_VARIANT_MAX_POS ? va->n_pos : RATA_VARIANT_MAX_POS;
    int lw[RATA_VARIANT_MAX_POS], kw[RATA_VARIANT_MAX_POS], total = 0;
    for (int k = 0; k < n; ++k) {
        wchar_t t[64];
        pos_label_w(va, k, t, 64);
        lw[k] = text_w(hdc, f_label, t) + 22;
        if (lw[k] < 34) lw[k] = 34;
        key_text(va, k, t, 64);
        kw[k] = text_w(hdc, f_key, t) + 18;
        int kw_wait = text_w(hdc, f_key, KEY_WAIT) + 18;
        if (kw[k] < kw_wait) kw[k] = kw_wait;
        total += lw[k] + kw[k] + VP_CHIP_GAP;
    }
    int x0 = p->bar.left + 104;   /* after the "POSITIONS" label */
    int avail = (p->bar.right - 16) - x0 - VP_CHIP_H;
    if (total > avail && n > 0) {
        int fixed = 0, names = 0;
        for (int k = 0; k < n; ++k) { fixed += kw[k] + VP_CHIP_GAP; names += lw[k]; }
        int room = avail - fixed;
        for (int k = 0; k < n; ++k) {
            int w = (names > 0) ? (int)((long long)lw[k] * (room > 0 ? room : 0) / names) : 0;
            lw[k] = (w < 28) ? 28 : w;
        }
    }
    int cy = (p->bar.top + p->bar.bottom) / 2;
    int x = x0;
    for (int k = 0; k < n; ++k) {
        p->chip[k] = (RECT){ x, cy - VP_CHIP_H / 2, x + lw[k] + kw[k], cy + VP_CHIP_H / 2 };
        p->key[k]  = (RECT){ x + lw[k], p->chip[k].top, p->chip[k].right, p->chip[k].bottom };
        x = p->chip[k].right + VP_CHIP_GAP;
    }
    p->n_chips = n;
    p->add = (RECT){ x, cy - VP_CHIP_H / 2, x + VP_CHIP_H, cy + VP_CHIP_H / 2 };
    if (va->n_pos >= RATA_VARIANT_MAX_POS) p->add = (RECT){ 0, 0, 0, 0 };
}

RataVarPanelHit rata_varpanel_hit(const RataVarPanel* p, POINT pt) {
    RataVarPanelHit h = { RATA_VP_NONE, -1 };
    if (!PtInRect(&p->frame, pt)) { h.part = RATA_VP_OUTSIDE; return h; }
    if (PtInRect(&p->close, pt)) { h.part = RATA_VP_CLOSE; return h; }
    if (PtInRect(&p->name, pt))  { h.part = RATA_VP_NAME; return h; }
    for (int k = 0; k < p->n_chips; ++k) {
        if (!PtInRect(&p->chip[k], pt)) continue;
        h.part = PtInRect(&p->key[k], pt) ? RATA_VP_KEY : RATA_VP_CHIP;
        h.pos  = k;
        return h;
    }
    if (PtInRect(&p->add, pt)) { h.part = RATA_VP_ADD; return h; }
    h.part = PtInRect(&p->map, pt) ? RATA_VP_MAP : RATA_VP_FRAME;
    return h;
}

void rata_varpanel_render_back(RataSurface* s, const RataVarPanel* p, RECT canvas, const RataTheme* th) {
    rata_fill_rect(s, canvas, th->bg_chrome, 0.62f);
    rata_draw_soft_shadow(s, p->frame, VP_RADIUS, 22.0f, 6.0f, 0.45f);
    rata_fill_round_rect(s, p->frame, VP_RADIUS, th->bg_surface, th->border_strong, 1.0f);
}

void rata_varpanel_render_chrome(RataSurface* s, const RataVarPanel* p, const RataVariant* va,
                                 const RataTheme* th, HFONT f_bold, HFONT f_sm, HFONT f_reg,
                                 RataVarPanelHit hov, int capture_pos) {
    if (!va) return;
    /* Header: icon, kind, name (double-click renames), close */
    RECT hb = { p->header.left + 1, p->header.top + 1, p->header.right - 1, p->header.bottom };
    rata_fill_rect(s, (RECT){ hb.left + 6, hb.top, hb.right - 6, hb.bottom }, th->bg_surface, 1.0f);
    rata_fill_rect(s, (RECT){ p->frame.left + 1, p->header.bottom - 1, p->frame.right - 1, p->header.bottom }, th->border, 1.0f);
    RECT ir = { p->header.left + 14, p->header.top + 10, p->header.left + 38, p->header.bottom - 10 };
    rata_draw_svg_icon(s, RATA_ICON_VARIANT, ir, 18.0f, th->accent_hi, 1.0f);
    bool hname = hov.part == RATA_VP_NAME;
    if (hname) rata_fill_round_rect(s, p->name, 6.0f, th->bg_hover, th->bg_hover, 0.0f);
    GdiFlush();
    RECT nr = { p->name.left + 8, p->name.top, p->name.right - 8, p->name.bottom };
    rata_draw_text(s->hdc, (RECT){ nr.left, nr.top, nr.left + 70, nr.bottom }, L"VARIANT", th->text_muted, f_sm,
                   DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    nr.left += 70;
    rata_draw_text_utf8(s->hdc, nr, va->name, th->text, f_bold, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    GdiFlush();
    bool hclose = hov.part == RATA_VP_CLOSE;
    if (hclose) rata_fill_round_rect(s, p->close, 6.0f, th->bg_hover, th->bg_hover, 0.0f);
    rata_draw_svg_icon(s, RATA_ICON_CLOSE, p->close, 14.0f, hclose ? th->text : th->text_soft, 1.0f);

    /* Positions bar */
    rata_fill_rect(s, (RECT){ p->frame.left + 1, p->bar.top, p->frame.right - 1, p->bar.top + 1 }, th->border, 1.0f);
    rata_fill_rect(s, (RECT){ p->frame.left + 6, p->bar.top + 1, p->frame.right - 6, p->bar.bottom - 1 }, th->bg_surface, 1.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ p->bar.left + 18, p->bar.top, p->bar.left + 100, p->bar.bottom }, L"POSITIONS",
                   th->text_muted, f_sm, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
    GdiFlush();
    for (int k = 0; k < p->n_chips; ++k) {
        RECT cr = p->chip[k], kr = p->key[k];
        bool act  = (k == va->active);
        bool hchip = hov.pos == k && hov.part == RATA_VP_CHIP;
        bool hkey  = hov.pos == k && hov.part == RATA_VP_KEY;
        bool cap   = (k == capture_pos);
        COLORREF fill = act ? th->accent : (hchip ? th->bg_hover : th->bg_chrome);
        rata_fill_round_rect(s, cr, 7.0f, fill, act ? th->accent : th->border, act ? 0.0f : 1.0f);
        /* key part: a softer well inside the chip */
        RECT kw = { kr.left, kr.top + 4, kr.right - 4, kr.bottom - 4 };
        COLORREF kfill = cap ? th->accent_soft : (hkey ? th->bg_hover : (act ? th->accent_hi : th->bg_surface));
        rata_fill_round_rect(s, kw, 5.0f, kfill, cap ? th->accent_hi : kfill, cap ? 1.0f : 0.0f);
        wchar_t lbl[64], kt[64];
        pos_label_w(va, k, lbl, 64);
        if (cap) swprintf(kt, 64, L"%ls", KEY_WAIT);
        else     key_text(va, k, kt, 64);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ cr.left + 10, cr.top, kr.left - 6, cr.bottom }, lbl,
                       act ? th->accent_text : th->text, f_bold, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        COLORREF kc = cap ? th->accent_hi : (va->hotkey[k] ? (act ? th->accent_text : th->text_soft) : (act ? th->accent_text : th->text_muted));
        rata_draw_text(s->hdc, kw, kt, kc, f_reg, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        GdiFlush();
    }
    if (p->add.right > p->add.left) {
        bool hadd = hov.part == RATA_VP_ADD;
        rata_fill_round_rect(s, p->add, 7.0f, hadd ? th->accent_soft : th->bg_chrome, hadd ? th->accent : th->border, 1.0f);
        rata_draw_svg_icon(s, RATA_ICON_PLUS, p->add, 14.0f, hadd ? th->accent_hi : th->text_soft, 1.0f);
    }
}
