#include "ui/rata_team.h"
#include "ui/rata_canvas.h"
#include "common/rata_config.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

#define BOX_W      264
#define HEAD_H     34
#define INPUT_H    30
#define LINE_H     17
#define LIT_LINES  11
#define REST_LINES 3
#define LIT_MS     6000u
#define FADE_MS    600.0f

/* ---- the chat ---- */

void rata_team_start(RataTeam* t) {
    memset(t, 0, sizeof(*t));
    rata_te_bind(&t->te, t->buf, (int)(sizeof(t->buf) / sizeof(t->buf[0])), false);
    t->hov_who = -1;
    t->tick = GetTickCount();
    rata_team_wake(t);
    t->lit = 1.0f;
}

void rata_team_end(RataTeam* t) {
    for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) if (t->mouse[i].w) DestroyWindow(t->mouse[i].w);
    memset(t, 0, sizeof(*t));
}

void rata_team_wake(RataTeam* t) { t->last = GetTickCount(); }

void rata_team_alert(RataTeam* t, int no, const char* text, POINT at) {
    MultiByteToWideChar(CP_UTF8, 0, text, -1, t->alert, 120);
    t->alert[119] = L'\0';
    t->alert_no  = no;
    t->alert_at  = at;
    t->alert_end = GetTickCount() + 2200u;
}

void rata_team_draw_alert(const RataTeam* t, RataSurface* s, const RataTheme* th, HFONT f, RECT area) {
    if (!t->alert[0]) return;
    SIZE z;
    HGDIOBJ of = SelectObject(s->hdc, f);
    GetTextExtentPoint32W(s->hdc, t->alert, (int)wcslen(t->alert), &z);
    SelectObject(s->hdc, of);
    int x = t->alert_at.x + 16, y = t->alert_at.y + 20;
    if (x + z.cx + 24 > area.right) x = area.right - z.cx - 24;
    if (x < area.left) x = area.left;
    if (y + 26 > area.bottom) y = t->alert_at.y - 34;
    const RECT r = { x, y, x + z.cx + 24, y + 26 };
    rata_draw_soft_shadow(s, r, 6.0f, 8.0f, 2.0f, 0.3f);
    rata_fill_round_rect(s, r, 6.0f, th->bg_chrome, rata_share_color(t->alert_no), 1.0f);
    rata_fill_round_rect(s, (RECT){ x + 5, y + 6, x + 8, y + 20 }, 1.5f, rata_share_color(t->alert_no), rata_share_color(t->alert_no), 0.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ x + 14, y, r.right, r.bottom }, t->alert, th->text, f, DT_LEFT | DT_VCENTER);
    GdiFlush();
}

bool rata_team_tick(RataTeam* t) {
    const DWORD now = GetTickCount(), dt = now - t->tick;
    t->tick = now;
    bool draw = false;
    if (t->alert[0] && (int32_t)(now - t->alert_end) >= 0) { t->alert[0] = L'\0'; draw = true; }
    if (t->focus || t->over) t->last = now;
    const bool  on   = now - t->last < LIT_MS;
    const float goal = on ? 1.0f : 0.0f;
    if (t->lit == goal) return draw;
    const float d = (float)dt / (on ? 120.0f : FADE_MS);
    t->lit = on ? fminf(1.0f, t->lit + d) : fmaxf(0.0f, t->lit - d);
    if (t->lit == 0.0f) t->scroll = 0;
    return true;
}

static COLORREF mix(COLORREF a, COLORREF b, float k) {
    const float q = 1.0f - k;
    return RGB((int)(q * GetRValue(a) + k * GetRValue(b)), (int)(q * GetGValue(a) + k * GetGValue(b)), (int)(q * GetBValue(a) + k * GetBValue(b)));
}

typedef struct Row { int msg; int from, n; bool first; } Row;
#define MAX_ROWS 1024

/* Lines of a text no wider than width, broken at spaces where there are */
static int break_lines(HDC dc, const wchar_t* s, int width, int first_x, int* from, int* len, int cap) {
    int n = 0, i = 0, total = (int)wcslen(s);
    while (i < total && n < cap) {
        int fit = 0;
        SIZE z;
        const int room = width - (n == 0 ? first_x : 0);
        if (!GetTextExtentExPointW(dc, s + i, total - i, room > 8 ? room : 8, &fit, NULL, &z)) fit = total - i;
        if (fit < 1 && !(n == 0 && first_x > 0)) fit = 1;
        int cut = fit;
        if (i + fit < total) {
            int k = fit;
            while (k > 0 && s[i + k] != L' ') k--;
            if (k > 0) cut = k;
            else if (n == 0 && first_x > 0 && total - i > fit) cut = 0;      /* the whole word on the next line */
        }
        if (cut == 0 && n > 0) cut = fit;
        from[n] = i; len[n] = cut; n++;
        i += cut;
        while (i < total && s[i] == L' ') i++;
        if (cut == 0) first_x = 0;
    }
    return n;
}

static void draw_person(RataSurface* s, const RataShare* sh, int no, RECT r, COLORREF back, float k, HFONT f, bool hov, bool talks) {
    const RataPerson* p = rata_share_person(sh, no);
    const float cx = 0.5f * (float)(r.left + r.right), cy = 0.5f * (float)(r.top + r.bottom), rad = 0.5f * (float)(r.right - r.left);
    const COLORREF col = rata_share_color(no);
    if (talks) { rata_draw_circle_aa(s, cx, cy, rad + 3.0f, RGB(74, 222, 128), 1.0f); rata_draw_circle_aa(s, cx, cy, rad + 1.2f, back, 1.0f); }
    else if (hov) rata_draw_circle_aa(s, cx, cy, rad + 2.0f, col, 0.45f);
    rata_draw_circle_aa(s, cx, cy, rad, mix(back, col, 0.4f + 0.6f * k), 1.0f);
    if (no == 0) {                          /* the host wears a crown */
        const float y = (float)r.top + 1.5f, w = rad * 0.62f;
        const float xy[14] = { cx - w, y, cx - w, y - 6.0f, cx - 0.5f * w, y - 2.5f, cx, y - 7.0f, cx + 0.5f * w, y - 2.5f, cx + w, y - 6.0f, cx + w, y };
        rata_draw_polyline(s, xy, 7, 3.6f, back, 1.0f);
        rata_draw_polyline(s, xy, 7, 1.7f, mix(back, col, 0.4f + 0.6f * k), 1.0f);
    }
    wchar_t w[RATA_LAN_NAME] = L"", a[3] = L"";
    MultiByteToWideChar(CP_UTF8, 0, p ? p->name : "", -1, w, RATA_LAN_NAME);
    a[0] = (wchar_t)towupper(w[0]);
    if (w[0] >= 0xD800 && w[0] <= 0xDBFF) { a[0] = w[0]; a[1] = w[1]; }
    GdiFlush();
    rata_draw_text(s->hdc, r, a, RGB(16, 16, 20), f, DT_CENTER | DT_VCENTER);
}

static void who_text(const RataShare* sh, int no, wchar_t* out, int cap) {
    const RataPerson* p = rata_share_person(sh, no);
    wchar_t name[RATA_LAN_NAME] = L"";
    if (p) MultiByteToWideChar(CP_UTF8, 0, p->name, -1, name, RATA_LAN_NAME);
    const uint8_t* ip = p ? (const uint8_t*)&p->ip : NULL;
    int n = swprintf(out, (size_t)cap, L"%ls%ls%ls", name, no == 0 ? L" · host" : L"", no == rata_share_me(sh) ? L" · you" : L"");
    if (n > 0 && p && p->ip && no != rata_share_me(sh)) n += swprintf(out + n, (size_t)(cap - n), L" · %d.%d.%d.%d", ip[0], ip[1], ip[2], ip[3]);
    if (n > 0 && p && p->ping > 0.0f && no != rata_share_me(sh)) swprintf(out + n, (size_t)(cap - n), L" · %.1f ms", (double)p->ping);
}

void rata_team_draw(RataTeam* t, RataSurface* s, const RataShare* sh, const RataTheme* th, const RataTeamFonts* f, RECT area, POINT mouse) {
    SetRectEmpty(&t->r_box);
    SetRectEmpty(&t->r_input);
    for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) SetRectEmpty(&t->r_who[i]);
    t->hov_who = -1;
    const int aw = area.right - area.left, ah = area.bottom - area.top;
    if (aw < 200 || ah < 160) return;
    const int   w = aw - 24 < BOX_W ? aw - 24 : BOX_W;
    const float k = 0.35f + 0.65f * t->lit;                 /* never gone */
    const COLORREF back = mix(th->bg_canvas, th->bg_surface, k);
    const COLORREF soft = mix(th->bg_canvas, th->text_soft, k), strong = mix(th->bg_canvas, th->text, k);

    /* The lines of the messages, from the last one up */
    static Row rows[MAX_ROWS];
    static wchar_t text[RATA_SHARE_TEXT];
    const RataChatLine* chat;
    const int n_chat = rata_share_chat(sh, &chat);
    int n_rows = 0;
    HGDIOBJ of = SelectObject(s->hdc, f->sm);
    for (int m = 0; m < n_chat; ++m) {
        int from[64], len[64], x = 0;
        wchar_t name[RATA_LAN_NAME + 2] = L"";
        if (chat[m].no >= 0) {
            MultiByteToWideChar(CP_UTF8, 0, chat[m].name, -1, name, RATA_LAN_NAME);
            SelectObject(s->hdc, f->bold);
            SIZE z;
            GetTextExtentPoint32W(s->hdc, name, (int)wcslen(name), &z);
            x = z.cx + 7;
            SelectObject(s->hdc, f->sm);
        }
        MultiByteToWideChar(CP_UTF8, 0, chat[m].text, -1, text, RATA_SHARE_TEXT);
        text[RATA_SHARE_TEXT - 1] = L'\0';
        const int n = break_lines(s->hdc, text, w - 24, x, from, len, 64);
        if (n_rows + n > MAX_ROWS) {                        /* the oldest go */
            const int keep = MAX_ROWS - n < n_rows ? MAX_ROWS - n : n_rows;
            for (int i = 0; i < keep; ++i) rows[i] = rows[n_rows - keep + i];
            n_rows = keep;
        }
        for (int i = 0; i < n; ++i) rows[n_rows++] = (Row){ m, from[i], len[i], i == 0 };
    }
    SelectObject(s->hdc, of);

    const bool lit = t->lit > 0.0f;
    int fit = lit ? LIT_LINES : REST_LINES, most = (ah - HEAD_H - INPUT_H - 40) / LINE_H;
    if (fit > most) fit = most > 0 ? most : 0;
    const int shown = n_rows < fit ? n_rows : fit;
    if (t->scroll > n_rows - shown) t->scroll = n_rows - shown;
    if (t->scroll < 0) t->scroll = 0;
    t->lines = n_rows;
    t->room  = fit;
    const int h = HEAD_H + (shown ? shown * LINE_H + 10 : 0) + (lit ? INPUT_H + 6 : 0);
    const RECT box = { area.right - 12 - w, area.top + 12, area.right - 12, area.top + 12 + h };
    t->r_box = box;
    if (t->lit > 0.3f) rata_draw_soft_shadow(s, box, 9.0f, 12.0f, 3.0f, 0.25f * t->lit);
    if (lit) rata_fill_round_rect(s, box, 9.0f, back, t->focus ? th->accent : th->border, t->focus ? 0.8f : 0.7f * k);
    else {
        rata_fill_rect(s, box, back, 0.35f);
    }

    /* Who is here */
    int px = box.right - 10;
    for (int i = RATA_SHARE_PEOPLE - 1; i >= 0; --i) {
        if (!rata_share_person(sh, i)) continue;
        if (px - 20 < box.left + 70) continue;
        RECT r = { px - 20, box.top + 9, px, box.top + 29 };
        t->r_who[i] = r;
        if (PtInRect(&r, mouse)) t->hov_who = i;
        draw_person(s, sh, i, r, back, k, f->bold, t->hov_who == i, (t->talks >> i & 1u) != 0u);
        px -= 25;
    }
    GdiFlush();
    rata_draw_text_utf8(s->hdc, (RECT){ box.left + 12, box.top + 8, px - 4, box.top + 30 }, rata_share_name(sh), strong, f->bold, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);

    int y = box.top + HEAD_H;
    if (shown) rata_fill_rect(s, (RECT){ box.left + 10, y, box.right - 10, y + 1 }, th->border, 0.8f * k);
    y += 5;
    for (int i = n_rows - shown - t->scroll; i < n_rows - t->scroll; ++i, y += LINE_H) {
        const Row* r = &rows[i];
        const RataChatLine* l = &chat[r->msg];
        int x = box.left + 12;
        GdiFlush();
        if (r->first && l->no >= 0) {
            RECT nr = { x, y, box.right - 12, y + LINE_H };
            rata_draw_text_utf8(s->hdc, nr, l->name, mix(back, rata_share_color(l->no), 0.35f + 0.65f * k), f->bold, DT_LEFT | DT_VCENTER | DT_SINGLELINE);
            wchar_t name[RATA_LAN_NAME] = L"";
            MultiByteToWideChar(CP_UTF8, 0, l->name, -1, name, RATA_LAN_NAME);
            SIZE z;
            of = SelectObject(s->hdc, f->bold);
            GetTextExtentPoint32W(s->hdc, name, (int)wcslen(name), &z);
            SelectObject(s->hdc, of);
            x += z.cx + 7;
        }
        MultiByteToWideChar(CP_UTF8, 0, l->text, -1, text, RATA_SHARE_TEXT);
        text[RATA_SHARE_TEXT - 1] = L'\0';
        text[r->from + r->n] = L'\0';
        rata_draw_text(s->hdc, (RECT){ x, y, box.right - 6, y + LINE_H }, text + r->from, l->no < 0 ? mix(back, th->text_muted, 0.4f + 0.6f * k) : soft, f->sm, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    }
    if (t->scroll > 0) {                                    /* there is more below */
        const float cx = 0.5f * (float)(box.left + box.right), cy = (float)y;
        rata_draw_line_aa(s, cx - 5.0f, cy - 2.0f, cx, cy + 2.0f, 1.6f, th->accent_hi, 0.9f);
        rata_draw_line_aa(s, cx, cy + 2.0f, cx + 5.0f, cy - 2.0f, 1.6f, th->accent_hi, 0.9f);
    }
    if (lit) {
        const RECT in = { box.left + 8, box.bottom - INPUT_H - 2, box.right - 8, box.bottom - 8 };
        t->r_input = in;
        rata_fill_round_rect(s, in, 5.0f, mix(th->bg_canvas, th->bg_input, k), t->focus ? th->accent : th->border, t->focus ? 0.9f : 0.6f * k);
        const RECT tr = { in.left + 8, in.top, in.right - 8, in.bottom };
        if (!t->buf[0] && !t->focus) {
            GdiFlush();
            rata_draw_text(s->hdc, tr, L"Message to everyone (Enter)", mix(back, th->text_muted, 0.4f + 0.6f * k), f->sm, DT_LEFT | DT_VCENTER);
        } else {
            RataTeStyle ts = { 0 };
            ts.font = f->sm; ts.text = strong; ts.sel_bg = th->accent; ts.sel_alpha = 0.38f; ts.caret = th->accent_hi; ts.focused = t->focus;
            rata_te_draw_line(&t->te, s, tr, &ts);
        }
    }
    if (t->hov_who >= 0) {
        wchar_t tip[160];
        who_text(sh, t->hov_who, tip, 160);
        SIZE z;
        of = SelectObject(s->hdc, f->sm);
        GetTextExtentPoint32W(s->hdc, tip, (int)wcslen(tip), &z);
        SelectObject(s->hdc, of);
        RECT r = { box.right - z.cx - 18, box.top + HEAD_H, box.right, box.top + HEAD_H + 24 };
        rata_fill_round_rect(s, r, 5.0f, th->bg_chrome, th->border_strong, 0.95f);
        GdiFlush();
        rata_draw_text(s->hdc, r, tip, th->text, f->sm, DT_CENTER | DT_VCENTER);
    }
    GdiFlush();
}

/* ---- what others hold ---- */

void rata_team_tag(RataSurface* s, const RataShare* sh, int no, HFONT f, int x, int y) {
    const RataPerson* p = rata_share_person(sh, no);
    if (!p) return;
    wchar_t w[RATA_LAN_NAME] = L"";
    MultiByteToWideChar(CP_UTF8, 0, p->name, -1, w, RATA_LAN_NAME);
    SIZE z;
    HGDIOBJ of = SelectObject(s->hdc, f);
    GetTextExtentPoint32W(s->hdc, w, (int)wcslen(w), &z);
    SelectObject(s->hdc, of);
    RECT r = { x - z.cx - 12, y, x, y + 17 };
    rata_fill_round_rect(s, r, 4.0f, rata_share_color(no), rata_share_color(no), 0.0f);
    GdiFlush();
    rata_draw_text(s->hdc, r, w, RGB(16, 16, 20), f, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

void rata_team_draw_holds(RataSurface* s, const RataShare* sh, const RataAppState* st, const RataTheme* th, HFONT f, RECT vp) {
    (void)th;
    for (int p = 0; p < RATA_SHARE_PEOPLE; ++p) {
        if (p == rata_share_me(sh) || !rata_share_person(sh, p)) continue;
        const RataHold* h;
        const int n = rata_share_holds(sh, p, &h);
        for (int i = 0; i < n; ++i) {
            float x, y, w, hh;
            if (h[i].node & 0x8000u) {
                const int k = h[i].node & 0x7FFF;
                if (k >= RATA_MAX_NOTES || !st->notes[k].used || st->notes[k].kind != RATA_NOTE_MAP || st->notes[k].variant != rata_canvas_scope()) continue;
                x = st->notes[k].x; y = st->notes[k].y; w = st->notes[k].w; hh = st->notes[k].h;
            } else {
                const int k = h[i].node;
                if (k >= RATA_MAX_NODES || !rata_canvas_node_shown(st, k)) continue;
                x = st->nodes[k].x; y = st->nodes[k].y; w = st->nodes[k].w; hh = st->nodes[k].h;
            }
            float x0, y0, x1, y1;
            rata_canvas_world_to_screen(&st->cfg, vp, x, y, &x0, &y0);
            rata_canvas_world_to_screen(&st->cfg, vp, x + w, y + hh, &x1, &y1);
            x0 -= 3.0f; y0 -= 3.0f; x1 += 3.0f; y1 += 3.0f;
            if (x1 < (float)vp.left || x0 > (float)vp.right || y1 < (float)vp.top || y0 > (float)vp.bottom) continue;
            const float xy[10] = { x0, y0, x1, y0, x1, y1, x0, y1, x0, y0 };
            rata_draw_polyline(s, xy, 5, 2.2f, rata_share_color(p), 0.95f);
            if (i < 40) rata_team_tag(s, sh, p, f, (int)x1 + 1, (int)y0 - 17);
        }
    }
}

/* ---- the mice ---- */

bool rata_team_mouse_at(const RataPerson* p, const RataAppState* st, float* x, float* y) {
    if (!p || !p->on_map) return false;
    if (p->scope == st->map_scope) { *x = p->x; *y = p->y; return true; }
    if (st->map_scope || p->scope == 0) return false;
    for (int i = 0; i < rata_top.nodes; ++i) {              /* inside a variant: at its node */
        const RataNode* nd = &st->nodes[i];
        if (nd->used && nd->kind == RATA_NODE_VARIANT && nd->var_ref == p->scope) { *x = nd->x + 0.5f * nd->w; *y = nd->y + 0.5f * nd->h; return true; }
    }
    return false;
}

/* An arrow with its name under it, with transparency */
static bool mouse_draw(HWND w, const char* name, uint32_t color, bool host, HFONT f) {
    wchar_t t[RATA_LAN_NAME + 4] = L"";
    MultiByteToWideChar(CP_UTF8, 0, name, -1, t, RATA_LAN_NAME);
    if (host) wcscat(t, L" ★");
    HDC sc = GetDC(NULL), dc = CreateCompatibleDC(sc);
    HGDIOBJ of = SelectObject(dc, f);
    SIZE z;
    GetTextExtentPoint32W(dc, t, (int)wcslen(t), &z);
    const int bw = 16 + z.cx + 14, bh = 18 + z.cy + 6, lx = 13, ly = 18, lw = z.cx + 12, lh = z.cy + 4;
    BITMAPINFO bi = { .bmiHeader = { .biSize = sizeof(BITMAPINFOHEADER), .biWidth = bw, .biHeight = -bh, .biPlanes = 1, .biBitCount = 32 } };
    uint32_t* px = NULL;
    HBITMAP bm = CreateDIBSection(sc, &bi, DIB_RGB_COLORS, (void**)&px, NULL, 0);
    bool ok = false;
    if (bm) {
        HGDIOBJ ob = SelectObject(dc, bm);
        memset(px, 0, (size_t)bw * (size_t)bh * 4u);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, RGB(255, 255, 255));
        RECT tr = { lx + 6, ly + 2, lx + 6 + z.cx + 2, ly + 2 + z.cy };
        DrawTextW(dc, t, -1, &tr, DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX);
        GdiFlush();
        static const float ax[7] = { 1.5f, 1.5f, 5.2f, 8.0f, 10.8f, 8.1f, 13.2f };
        static const float ay[7] = { 1.5f, 17.5f, 14.0f, 19.5f, 18.0f, 12.6f, 12.6f };
        for (int y = 0; y < bh; ++y) {
            for (int x = 0; x < bw; ++x) {
                float in = 0.0f, edge = 0.0f, lab = 0.0f;
                for (int q = 0; q < 16; ++q) {
                    const float fx = (float)x + ((float)(q & 3) + 0.5f) * 0.25f, fy = (float)y + ((float)(q >> 2) + 0.5f) * 0.25f;
                    bool  odd = false;
                    float d2 = 1e9f;
                    for (int i = 0, j = 6; i < 7; j = i++) {
                        if ((ay[i] > fy) != (ay[j] > fy) && fx < (ax[j] - ax[i]) * (fy - ay[i]) / (ay[j] - ay[i]) + ax[i]) odd = !odd;
                        const float ex = ax[j] - ax[i], ey = ay[j] - ay[i];
                        float u = ((fx - ax[i]) * ex + (fy - ay[i]) * ey) / (ex * ex + ey * ey);
                        u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
                        const float dx = fx - ax[i] - u * ex, dy = fy - ay[i] - u * ey;
                        if (dx * dx + dy * dy < d2) d2 = dx * dx + dy * dy;
                    }
                    if (odd) in += 1.0f / 16.0f;
                    if (odd || d2 < 1.2f) edge += 1.0f / 16.0f;
                    const float r = 5.0f, cx = fabsf(fx - ((float)lx + 0.5f * (float)lw)) - 0.5f * (float)lw + r, cy = fabsf(fy - ((float)ly + 0.5f * (float)lh)) - 0.5f * (float)lh + r;
                    const float ox = cx > 0.0f ? cx : 0.0f, oy = cy > 0.0f ? cy : 0.0f;
                    if (ox * ox + oy * oy <= r * r) lab += 1.0f / 16.0f;
                }
                const float txt = (float)((px[y * bw + x] >> 8) & 0xFFu) / 255.0f;
                float c[4] = { 0.0f, 0.0f, 0.0f, 0.0f };    /* b g r a, the colour times the alpha */
                const float col[3] = { (float)GetBValue(color), (float)GetGValue(color), (float)GetRValue(color) };
                const struct { float a; float k[3]; } lay[4] = {
                    { lab, { col[0], col[1], col[2] } }, { txt * lab, { 20.0f, 16.0f, 16.0f } },
                    { edge, { 255.0f, 255.0f, 255.0f } }, { in, { col[0], col[1], col[2] } } };
                for (int l = 0; l < 4; ++l) {
                    for (int b = 0; b < 3; ++b) c[b] += (lay[l].k[b] - c[b]) * lay[l].a;
                    c[3] += (255.0f - c[3]) * lay[l].a;
                }
                /* c holds colour already over black with its alpha: the mix above started from nothing */
                px[y * bw + x] = (uint32_t)(c[3] + 0.5f) << 24 | (uint32_t)fminf(c[2], c[3]) << 16 | (uint32_t)fminf(c[1], c[3]) << 8 | (uint32_t)fminf(c[0], c[3]);
            }
        }
        SIZE  sz = { bw, bh };
        POINT at = { 0, 0 };
        BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        ok = UpdateLayeredWindow(w, sc, NULL, &sz, dc, &at, 0, &bf, ULW_ALPHA) != 0;
        SelectObject(dc, ob);
        DeleteObject(bm);
    }
    SelectObject(dc, of);
    DeleteDC(dc);
    ReleaseDC(NULL, sc);
    return ok;
}

static LRESULT CALLBACK mouse_proc(HWND w, UINT m, WPARAM a, LPARAM b) {
    if (m == WM_NCHITTEST) return HTTRANSPARENT;
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return DefWindowProcW(w, m, a, b);
}

void rata_team_mice(RataTeam* t, HWND hwnd, const RataShare* sh, const RataAppState* st, RECT vp, RECT visible, HFONT f, bool hide) {
    static bool made;
    if (!made) {
        WNDCLASSW wc = { .lpfnWndProc = mouse_proc, .hInstance = GetModuleHandleW(NULL), .lpszClassName = L"RataTeamMouse" };
        RegisterClassW(&wc);
        made = true;
    }
    if (IsIconic(hwnd)) return;                             /* they went with the window */
    POINT org = { 0, 0 };
    ClientToScreen(hwnd, &org);
    for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) {
        RataTeamMouse*    m = &t->mouse[i];
        const RataPerson* p = i == rata_share_me(sh) ? NULL : rata_share_person(sh, i);
        float wx, wy, sx = 0.0f, sy = 0.0f;
        bool on = !hide && p && rata_team_mouse_at(p, st, &wx, &wy);
        if (on) {
            rata_canvas_world_to_screen(&st->cfg, vp, wx, wy, &sx, &sy);
            on = sx >= (float)visible.left && sx < (float)visible.right && sy >= (float)visible.top && sy < (float)visible.bottom;
        }
        if (!on) {
            if (m->shown) { ShowWindow(m->w, SW_HIDE); m->shown = false; }
            continue;
        }
        if (!m->w) {
            m->w = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW, L"RataTeamMouse", L"", WS_POPUP, 0, 0, 1, 1, hwnd, NULL, GetModuleHandleW(NULL), NULL);
            m->name[0] = '\0';
        }
        if (!m->w) continue;
        if (strcmp(m->name, p->name) != 0 || m->color != rata_share_color(i)) {
            if (!mouse_draw(m->w, p->name, rata_share_color(i), i == 0, f)) continue;
            snprintf(m->name, sizeof(m->name), "%s", p->name);
            m->color = rata_share_color(i);
        }
        const int x = org.x + (int)lroundf(sx) - 1, y = org.y + (int)lroundf(sy) - 1;
        if (m->shown && x == m->px && y == m->py) continue;
        SetWindowPos(m->w, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOREDRAW | (m->shown ? 0u : SWP_SHOWWINDOW));
        m->px = x; m->py = y; m->shown = true;
    }
}

/* ---- kept for the next time ---- */

static bool prefs_path(wchar_t* out, size_t cap) {
    wchar_t dir[MAX_PATH];
    const DWORD n = GetEnvironmentVariableW(L"APPDATA", dir, MAX_PATH);
    if (n == 0 || n >= MAX_PATH - 40) return false;
    swprintf(out, cap, L"%ls\\RATA", dir);
    CreateDirectoryW(out, NULL);
    const int me = rata_config_instance();                   /* each RATA of this computer has its own */
    if (me > 1) swprintf(out + wcslen(out), 24, L"\\sharing-%d.txt", me);
    else        wcscat(out, L"\\sharing.txt");
    return true;
}

RataTeamPrefs* rata_team_prefs(void) {
    static RataTeamPrefs p;
    static bool          read;
    if (read) return &p;
    read = true;
    p.pics = 2;
    wchar_t path[MAX_PATH + 32];
    FILE* f = prefs_path(path, MAX_PATH + 32) ? _wfopen(path, L"rb") : NULL;
    char l[256];
    while (f && fgets(l, sizeof(l), f)) {
        l[strcspn(l, "\r\n")] = '\0';
        if (strncmp(l, "workspace=", 10) == 0)  snprintf(p.space, sizeof(p.space), "%.*s", (int)sizeof(p.space) - 1, l + 10);
        else if (strncmp(l, "user=", 5) == 0)   snprintf(p.user, sizeof(p.user), "%.*s", (int)sizeof(p.user) - 1, l + 5);
        else if (strncmp(l, "pictures=", 9) == 0) { p.pics = atoi(l + 9); if (p.pics < 0 || p.pics > 3) p.pics = 2; }
        else if (strncmp(l, "ban=", 4) == 0 && p.n_ban < RATA_LAN_BANS) {
            unsigned a, b, c, d;
            int at = 0;
            if (sscanf(l + 4, "%u.%u.%u.%u%n", &a, &b, &c, &d, &at) != 4 || a > 255u || b > 255u || c > 255u || d > 255u) continue;
            p.ban[p.n_ban] = a | b << 8 | c << 16 | d << 24;
            const char* nm = l + 4 + at;
            while (*nm == ' ') nm++;
            snprintf(p.ban_name[p.n_ban++], RATA_LAN_NAME, "%.*s", RATA_LAN_NAME - 1, nm);
        }
    }
    if (f) fclose(f);
    if (!p.user[0]) {                                       /* the name Windows knows them by */
        wchar_t u[128] = L"";
        GetEnvironmentVariableW(L"USERNAME", u, 128);
        u[RATA_LAN_NAME / 3] = L'\0';
        if (!WideCharToMultiByte(CP_UTF8, 0, u, -1, p.user, (int)sizeof(p.user), NULL, NULL)) p.user[0] = '\0';
    }
    return &p;
}

bool rata_team_prefs_save(void) {
    const RataTeamPrefs* p = rata_team_prefs();
    wchar_t path[MAX_PATH + 32];
    FILE* f = prefs_path(path, MAX_PATH + 32) ? _wfopen(path, L"wb") : NULL;
    if (!f) return false;
    fprintf(f, "workspace=%s\nuser=%s\npictures=%d\n", p->space, p->user, p->pics);
    for (int i = 0; i < p->n_ban; ++i) {
        const uint8_t* a = (const uint8_t*)&p->ban[i];
        fprintf(f, "ban=%d.%d.%d.%d %s\n", a[0], a[1], a[2], a[3], p->ban_name[i]);
    }
    return fclose(f) == 0;
}

void rata_team_ban(uint32_t ip, const char* name) {
    RataTeamPrefs* p = rata_team_prefs();
    for (int i = 0; i < p->n_ban; ++i) if (p->ban[i] == ip) return;
    if (p->n_ban == RATA_LAN_BANS) rata_team_unban(0);
    p->ban[p->n_ban] = ip;
    snprintf(p->ban_name[p->n_ban++], RATA_LAN_NAME, "%s", name);
    rata_team_prefs_save();
}

void rata_team_unban(int i) {
    RataTeamPrefs* p = rata_team_prefs();
    if (i < 0 || i >= p->n_ban) return;
    for (int k = i; k + 1 < p->n_ban; ++k) { p->ban[k] = p->ban[k + 1]; memcpy(p->ban_name[k], p->ban_name[k + 1], RATA_LAN_NAME); }
    p->n_ban--;
    rata_team_prefs_save();
}
