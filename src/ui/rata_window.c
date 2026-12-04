#include "ui/rata_window.h"
#include "common/rata_config.h"
#include "ui/rata_theme.h"
#include "ui/rata_draw.h"
#include "ui/rata_svg_icons.h"
#include "ui/rata_logo_data.h"
#include "ui/rata_canvas.h"
#include "ui/rata_menu.h"

#include <windowsx.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RATA_TB_H       34
#define RATA_SB_H       26
#define RATA_TIMER_ANIM 1

typedef struct RataWinState {
    RataAppState*  app;
    RataSurface    surf;
    RataCanvasAnim anim;
    RataMenuState  menu;

    HFONT          f_title;
    HFONT          f_reg;
    HFONT          f_sm;
    HFONT          f_bold;

    int            w;
    int            h;
    int            mouse_x;
    int            mouse_y;

    bool           panning;
    int            pan_btn; /* 1=L, 2=M */
    int            pan_last_x;
    int            pan_last_y;

    /* Custom Zoom Modal ("Set value...") */
    bool           modal_open;
    char           modal_buf[16];
    RECT           r_modal_box;
    RECT           r_modal_input;
    RECT           r_modal_cancel;
    RECT           r_modal_ok;

    /* Hitboxes */
    RECT           r_tb_buf;
    RECT           r_tb_mode;
    RECT           r_tb_theme;
    RECT           r_tb_min;
    RECT           r_tb_max;
    RECT           r_tb_close;
    RECT           r_sb_zoom;
    RECT           r_sb_theme;

    wchar_t        toast[128];
    DWORD          toast_until;
} RataWinState;

static void set_toast(RataWinState* ws, const wchar_t* msg, DWORD ms) {
    if (!ws || !msg) return;
    wcsncpy(ws->toast, msg, 127);
    ws->toast[127] = L'\0';
    ws->toast_until = GetTickCount() + ms;
}

static RECT get_canvas_vp(const RataWinState* ws) {
    int bottom = ws->h - RATA_SB_H;
    if (bottom < RATA_TB_H) bottom = RATA_TB_H;
    return (RECT){ 0, RATA_TB_H, ws->w, bottom };
}

static void save_window_placement(HWND hwnd, RataViewConfig* cfg) {
    if (!hwnd || !cfg) return;
    WINDOWPLACEMENT wp;
    memset(&wp, 0, sizeof(wp));
    wp.length = sizeof(wp);
    if (GetWindowPlacement(hwnd, &wp)) {
        cfg->win_max = (wp.showCmd == SW_SHOWMAXIMIZED);
        cfg->win_x   = wp.rcNormalPosition.left;
        cfg->win_y   = wp.rcNormalPosition.top;
        cfg->win_w   = wp.rcNormalPosition.right  - wp.rcNormalPosition.left;
        cfg->win_h   = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
        cfg->win_pos_valid = true;
    }
    rata_config_clamp(cfg);
    rata_config_save(cfg);
}

static void open_zoom_modal(RataWinState* ws) {
    ws->modal_open = true;
    int pct = (int)roundf(ws->app->cfg.zoom * 100.0f);
    snprintf(ws->modal_buf, sizeof(ws->modal_buf), "%d", pct);
}

static void commit_zoom_modal(RataWinState* ws) {
    if (!ws->modal_open) return;
    float pct = (float)atof(ws->modal_buf);
    if (pct >= 1.0f) {
        if (pct < RATA_ZOOM_MIN * 100.0f) pct = RATA_ZOOM_MIN * 100.0f;
        if (pct > RATA_ZOOM_MAX * 100.0f) pct = RATA_ZOOM_MAX * 100.0f;
        rata_canvas_animate_to(&ws->app->cfg, &ws->anim, pct / 100.0f,
                               ws->app->cfg.pan_x, ws->app->cfg.pan_y);
        wchar_t msg[64];
        swprintf(msg, 64, L"Zoom: %d%%", (int)roundf(pct));
        set_toast(ws, msg, 1400);
        rata_config_save(&ws->app->cfg);
    }
    ws->modal_open = false;
}

static void apply_menu_action(HWND hwnd, RataWinState* ws, RataMenuAction act) {
    RataViewConfig* cfg = &ws->app->cfg;
    switch (act) {
        case RATA_ACT_ZOOM_20:  case RATA_ACT_ZOOM_40:  case RATA_ACT_ZOOM_60:
        case RATA_ACT_ZOOM_80:  case RATA_ACT_ZOOM_100: case RATA_ACT_ZOOM_120:
        case RATA_ACT_ZOOM_140: case RATA_ACT_ZOOM_160: case RATA_ACT_ZOOM_180:
        case RATA_ACT_ZOOM_200: {
            int pct = ((int)(act - RATA_ACT_ZOOM_20) + 1) * 20;
            rata_canvas_animate_to(cfg, &ws->anim, (float)pct / 100.0f, cfg->pan_x, cfg->pan_y);
            wchar_t msg[48];
            swprintf(msg, 48, L"Zoom: %d%%", pct);
            set_toast(ws, msg, 1200);
            rata_config_save(cfg);
            break;
        }
        case RATA_ACT_ZOOM_SET_VALUE:
            open_zoom_modal(ws);
            break;
        case RATA_ACT_LOCATE_CENTER:
        case RATA_ACT_LOCATE_LEFT:
        case RATA_ACT_LOCATE_RIGHT:
        case RATA_ACT_LOCATE_TOP:
        case RATA_ACT_LOCATE_BOTTOM: {
            RataLocateTarget tgt = RATA_LOCATE_CENTER;
            if (act == RATA_ACT_LOCATE_LEFT)        tgt = RATA_LOCATE_LEFT;
            else if (act == RATA_ACT_LOCATE_RIGHT)  tgt = RATA_LOCATE_RIGHT;
            else if (act == RATA_ACT_LOCATE_TOP)    tgt = RATA_LOCATE_TOP;
            else if (act == RATA_ACT_LOCATE_BOTTOM) tgt = RATA_LOCATE_BOTTOM;
            bool had_nodes = rata_canvas_locate(cfg, &ws->anim, ws->app->nodes, RATA_MAX_NODES, tgt);
            if (!had_nodes) {
                set_toast(ws, L"No nodes on map \u2014 centering origin (0, 0)", 2200);
            }
            rata_config_save(cfg);
            break;
        }
        case RATA_ACT_VIEW_DOTS:
            cfg->show_dots = !cfg->show_dots;
            rata_config_save(cfg);
            break;
        case RATA_ACT_VIEW_GRID:
            cfg->show_grid = !cfg->show_grid;
            rata_config_save(cfg);
            break;
        case RATA_ACT_BUF_32:   case RATA_ACT_BUF_64:  case RATA_ACT_BUF_128:
        case RATA_ACT_BUF_256:  case RATA_ACT_BUF_512: case RATA_ACT_BUF_1024: {
            static const uint32_t kBufs[6] = { 32u, 64u, 128u, 256u, 512u, 1024u };
            int idx = (int)(act - RATA_ACT_BUF_32);
            if (idx >= 0 && idx < 6) {
                cfg->buffer_samples = kBufs[idx];
                wchar_t msg[48];
                swprintf(msg, 48, L"Buffer: %u samples", (unsigned)cfg->buffer_samples);
                set_toast(ws, msg, 1400);
                rata_config_save(cfg);
            }
            break;
        }
        case RATA_ACT_MODE_SHARED:
            cfg->audio_mode = RATA_MODE_SHARED;
            set_toast(ws, L"Mode: Shared", 1400);
            rata_config_save(cfg);
            break;
        case RATA_ACT_MODE_EXCLUSIVE:
            cfg->audio_mode = RATA_MODE_EXCLUSIVE;
            set_toast(ws, L"Mode: Exclusive", 1400);
            rata_config_save(cfg);
            break;
        default:
            break;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void draw_tb_logo(RataSurface* s, int dx, int dy) {
    if (!s || !s->px) return;
    for (int sy = 0; sy < RATA_TB_LOGO_SIZE; ++sy) {
        int py = dy + sy;
        if (py < 0 || py >= s->h) continue;
        for (int sx = 0; sx < RATA_TB_LOGO_SIZE; ++sx) {
            int px = dx + sx;
            if (px < 0 || px >= s->w) continue;
            uint32_t c = kRataTbLogoARGB[sy * RATA_TB_LOGO_SIZE + sx];
            uint32_t a = (c >> 24) & 0xFFu;
            if (a == 0) continue;
            COLORREF col = RGB((c >> 16) & 0xFFu, (c >> 8) & 0xFFu, c & 0xFFu);
            rata_blend_px(s, px, py, col, (float)a / 255.0f);
        }
    }
}

static void render_titlebar(RataWinState* ws, HWND hwnd, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    RECT tb = { 0, 0, ws->w, RATA_TB_H };
    rata_fill_rect(s, tb, th->bg_chrome, 1.0f);
    rata_fill_rect(s, (RECT){ 0, RATA_TB_H - 1, ws->w, RATA_TB_H }, th->border, 0.9f);

    /* Left: RATA Logo + Title + Buffer & Mode dropdown pills */
    draw_tb_logo(s, 10, (RATA_TB_H - RATA_TB_LOGO_SIZE) / 2);

    ws->r_tb_buf  = (RECT){ 96,  4, 198, RATA_TB_H - 5 };
    ws->r_tb_mode = (RECT){ 206, 4, 330, RATA_TB_H - 5 };

    bool h_buf   = PtInRect(&ws->r_tb_buf,  mpt) || (ws->menu.open && ws->menu.root_group == RATA_GRP_BUFFER);
    bool h_mode  = PtInRect(&ws->r_tb_mode, mpt) || (ws->menu.open && ws->menu.root_group == RATA_GRP_MODE);

    rata_fill_round_rect(s, ws->r_tb_buf, 6.0f, h_buf ? th->accent_soft : th->bg_surface,
                         h_buf ? th->accent : th->border, h_buf ? 0.85f : 0.70f);
    rata_fill_round_rect(s, ws->r_tb_mode, 6.0f, h_mode ? th->accent_soft : th->bg_surface,
                         h_mode ? th->accent : th->border, h_mode ? 0.85f : 0.70f);

    rata_draw_svg_icon(s, RATA_ICON_CHEVRON_DOWN,
                       (RECT){ ws->r_tb_buf.right - 20, ws->r_tb_buf.top, ws->r_tb_buf.right - 4, ws->r_tb_buf.bottom },
                       12.0f, h_buf ? th->accent_hi : th->text_muted, 1.0f);
    rata_draw_svg_icon(s, RATA_ICON_CHEVRON_DOWN,
                       (RECT){ ws->r_tb_mode.right - 20, ws->r_tb_mode.top, ws->r_tb_mode.right - 4, ws->r_tb_mode.bottom },
                       12.0f, h_mode ? th->accent_hi : th->text_muted, 1.0f);

    /* Right: Theme toggle + Min / Max / Close */
    int bw = 38;
    ws->r_tb_close = (RECT){ ws->w - bw,     0, ws->w,          RATA_TB_H - 1 };
    ws->r_tb_max   = (RECT){ ws->w - bw * 2, 0, ws->w - bw,     RATA_TB_H - 1 };
    ws->r_tb_min   = (RECT){ ws->w - bw * 3, 0, ws->w - bw * 2, RATA_TB_H - 1 };
    ws->r_tb_theme = (RECT){ ws->w - bw * 3 - 42, 4, ws->w - bw * 3 - 6, RATA_TB_H - 5 };

    bool h_theme = PtInRect(&ws->r_tb_theme, mpt);
    bool h_min   = PtInRect(&ws->r_tb_min,   mpt);
    bool h_max   = PtInRect(&ws->r_tb_max,   mpt);
    bool h_close = PtInRect(&ws->r_tb_close, mpt);

    rata_fill_round_rect(s, ws->r_tb_theme, 6.0f, h_theme ? th->accent_soft : th->bg_surface,
                         h_theme ? th->accent : th->border, h_theme ? 0.8f : 0.7f);
    rata_draw_svg_icon(s,
                       ws->app->cfg.theme == RATA_THEME_DARK ? RATA_ICON_MOON : RATA_ICON_SUN,
                       ws->r_tb_theme, 15.0f, th->accent_hi, 1.0f);

    if (h_min)   rata_fill_rect(s, ws->r_tb_min,   th->bg_hover, 1.0f);
    if (h_max)   rata_fill_rect(s, ws->r_tb_max,   th->bg_hover, 1.0f);
    if (h_close) rata_fill_rect(s, ws->r_tb_close, th->danger,   1.0f);

    rata_draw_svg_icon(s, RATA_ICON_MINIMIZE, ws->r_tb_min, 14.0f,
                       h_min ? th->text : th->text_muted, 1.0f);
    rata_draw_svg_icon(s, IsZoomed(hwnd) ? RATA_ICON_RESTORE : RATA_ICON_MAXIMIZE,
                       ws->r_tb_max, 13.0f, h_max ? th->text : th->text_muted, 1.0f);
    rata_draw_svg_icon(s, RATA_ICON_CLOSE, ws->r_tb_close, 14.0f,
                       h_close ? RGB(255, 255, 255) : th->text_muted, 1.0f);

    wchar_t btxt[32], mtxt[32];
    swprintf(btxt, 32, L"Buffer: %u", (unsigned)ws->app->cfg.buffer_samples);
    swprintf(mtxt, 32, L"Mode: %ls", (ws->app->cfg.audio_mode == RATA_MODE_EXCLUSIVE) ? L"Exclusive" : L"Shared");

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ 40, 0, 92, RATA_TB_H }, L"RATA", th->text, ws->f_title, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ ws->r_tb_buf.left + 9, ws->r_tb_buf.top, ws->r_tb_buf.right - 18, ws->r_tb_buf.bottom },
                   btxt, h_buf ? th->accent_hi : th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ ws->r_tb_mode.left + 9, ws->r_tb_mode.top, ws->r_tb_mode.right - 18, ws->r_tb_mode.bottom },
                   mtxt, h_mode ? th->accent_hi : th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
    GdiFlush();
}

static void render_statusbar(RataWinState* ws, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    RataViewConfig* cfg = &ws->app->cfg;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    int top = ws->h - RATA_SB_H;
    RECT sb = { 0, top, ws->w, ws->h };
    rata_fill_rect(s, sb, th->bg_chrome, 1.0f);
    rata_fill_rect(s, (RECT){ 0, top, ws->w, top + 1 }, th->border, 0.9f);

    ws->r_sb_zoom  = (RECT){ ws->w - 74,  top + 3, ws->w - 10,  ws->h - 3 };
    ws->r_sb_theme = (RECT){ ws->w - 150, top + 3, ws->w - 82,  ws->h - 3 };

    bool hz = PtInRect(&ws->r_sb_zoom, mpt);
    bool ht = PtInRect(&ws->r_sb_theme, mpt);
    if (hz) rata_fill_round_rect(s, ws->r_sb_zoom,  4.0f, th->accent_soft, th->accent, 0.4f);
    if (ht) rata_fill_round_rect(s, ws->r_sb_theme, 4.0f, th->bg_hover,    th->border, 0.5f);

    GdiFlush();

    wchar_t left_msg[128];
    if (ws->toast[0] && GetTickCount() < ws->toast_until) {
        wcsncpy(left_msg, ws->toast, 127);
        left_msg[127] = L'\0';
    } else {
        swprintf(left_msg, 128, L"Drag: pan map  \u00B7  Wheel: zoom  \u00B7  Right-click: options");
    }

    RECT vp = get_canvas_vp(ws);
    float wx = 0.0f, wy = 0.0f;
    if (PtInRect(&vp, mpt)) {
        rata_canvas_screen_to_world(cfg, vp, (float)mpt.x, (float)mpt.y, &wx, &wy);
    } else {
        wx = cfg->pan_x;
        wy = cfg->pan_y;
    }

    wchar_t coords[64];
    swprintf(coords, 64, L"X %+.0f  Y %+.0f", wx, wy);
    wchar_t ztxt[24];
    swprintf(ztxt, 24, L"%d%%", (int)roundf(cfg->zoom * 100.0f));
    const wchar_t* ttxt = (cfg->theme == RATA_THEME_DARK) ? L"Dark" : L"Light";

    rata_draw_text(s->hdc, (RECT){ 12, top, ws->w - 300, ws->h }, left_msg,
                   (ws->toast[0] && GetTickCount() < ws->toast_until) ? th->accent_hi : th->text_muted,
                   ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ ws->w - 280, top, ws->w - 158, ws->h }, coords,
                   th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_sb_theme, ttxt, ht ? th->text : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_sb_zoom,  ztxt, th->accent_hi, ws->f_bold, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

static void render_modal(RataWinState* ws, const RataTheme* th) {
    if (!ws->modal_open) return;
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    /* Backdrop veil */
    rata_fill_rect(s, (RECT){ 0, RATA_TB_H, ws->w, ws->h - RATA_SB_H }, RGB(0, 0, 0),
                   (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.45f : 0.25f);

    int mw = 276, mh = 138;
    int mx = (ws->w - mw) / 2;
    int my = (ws->h - mh) / 2;
    ws->r_modal_box    = (RECT){ mx, my, mx + mw, my + mh };
    ws->r_modal_input  = (RECT){ mx + 18, my + 48, mx + mw - 18, my + 80 };
    ws->r_modal_cancel = (RECT){ mx + 18, my + 92, mx + 132, my + 120 };
    ws->r_modal_ok     = (RECT){ mx + 144, my + 92, mx + mw - 18, my + 120 };

    RECT sh = { mx + 2, my + 4, mx + mw + 4, my + mh + 7 };
    rata_fill_round_rect(s, sh, 11.0f, RGB(0, 0, 0), RGB(0, 0, 0), 0.0f);
    rata_fill_round_rect(s, ws->r_modal_box, 10.0f, th->bg_surface, th->border, 0.95f);
    rata_fill_round_rect(s, ws->r_modal_input, 6.0f, th->bg_input, th->accent, 0.85f);

    bool hc = PtInRect(&ws->r_modal_cancel, mpt);
    bool ho = PtInRect(&ws->r_modal_ok,     mpt);
    rata_fill_round_rect(s, ws->r_modal_cancel, 6.0f, hc ? th->bg_hover : th->bg_chrome, th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_modal_ok,     6.0f, ho ? th->accent_hi : th->accent, th->accent, 0.0f);

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 14, mx + mw - 18, my + 38 },
                   L"Scale map (20% \u2013 200%)", th->text, ws->f_bold, DT_LEFT | DT_VCENTER);

    wchar_t ibuf[32];
    MultiByteToWideChar(CP_UTF8, 0, ws->modal_buf, -1, ibuf, 24);
    wcscat(ibuf, L"%");
    rata_draw_text(s->hdc, ws->r_modal_input, ibuf, th->text, ws->f_bold, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_cancel, L"Cancel", th->text_soft, ws->f_reg, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_ok,     L"Apply",  th->accent_text, ws->f_bold, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

static void paint_window(HWND hwnd, RataWinState* ws) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT cr;
    GetClientRect(hwnd, &cr);
    ws->w = cr.right - cr.left;
    ws->h = cr.bottom - cr.top;
    if (ws->w <= 0 || ws->h <= 0) { EndPaint(hwnd, &ps); return; }

    rata_surface_resize(&ws->surf, hdc, ws->w, ws->h);
    if (!ws->surf.px) { EndPaint(hwnd, &ps); return; }

    RataTheme th = rata_get_theme(ws->app->cfg.theme);
    RECT vp = get_canvas_vp(ws);

    rata_canvas_render(&ws->surf, vp, &ws->app->cfg, &th);
    render_titlebar(ws, hwnd, &th);
    render_statusbar(ws, &th);
    rata_menu_render(&ws->menu, &ws->surf, &ws->app->cfg, &th, ws->f_reg);
    render_modal(ws, &th);

    BitBlt(hdc, 0, 0, ws->w, ws->h, ws->surf.hdc, 0, 0, SRCCOPY);
    EndPaint(hwnd, &ps);
}

static LRESULT CALLBACK rata_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    RataWinState* ws = (RataWinState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
            ws = (RataWinState*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)ws);
            ws->f_title = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_bold  = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_reg   = CreateFontW(14, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_sm    = CreateFontW(13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            SetTimer(hwnd, RATA_TIMER_ANIM, 16, NULL);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mmi = (MINMAXINFO*)lp;
            mmi->ptMinTrackSize.x = 640;
            mmi->ptMinTrackSize.y = 420;
            HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hm, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top  - mi.rcMonitor.top;
                mmi->ptMaxSize.x     = mi.rcWork.right  - mi.rcWork.left;
                mmi->ptMaxSize.y     = mi.rcWork.bottom - mi.rcWork.top;
            }
            return 0;
        }
        case WM_NCHITTEST: {
            if (!ws) break;
            POINT spt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            RECT wr;
            GetWindowRect(hwnd, &wr);

            if (!IsZoomed(hwnd)) {
                const int bw = 6;
                bool L = spt.x < wr.left + bw, R = spt.x >= wr.right - bw;
                bool T = spt.y < wr.top  + bw, B = spt.y >= wr.bottom - bw;
                if (T && L) return HTTOPLEFT;
                if (T && R) return HTTOPRIGHT;
                if (B && L) return HTBOTTOMLEFT;
                if (B && R) return HTBOTTOMRIGHT;
                if (L) return HTLEFT;
                if (R) return HTRIGHT;
                if (T) return HTTOP;
                if (B) return HTBOTTOM;
            }

            POINT cpt = spt;
            ScreenToClient(hwnd, &cpt);
            if (cpt.y >= 0 && cpt.y < RATA_TB_H) {
                if (!PtInRect(&ws->r_tb_buf,   cpt) &&
                    !PtInRect(&ws->r_tb_mode,  cpt) &&
                    !PtInRect(&ws->r_tb_theme, cpt) &&
                    !PtInRect(&ws->r_tb_min,   cpt) &&
                    !PtInRect(&ws->r_tb_max,   cpt) &&
                    !PtInRect(&ws->r_tb_close, cpt)) {
                    return HTCAPTION;
                }
            }
            return HTCLIENT;
        }
        case WM_NCLBUTTONDBLCLK:
            if (wp == HTCAPTION) {
                ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                return 0;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            if (ws) paint_window(hwnd, ws);
            return 0;
        case WM_SIZE:
            if (ws) InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_TIMER:
            if (ws && wp == RATA_TIMER_ANIM) {
                bool redraw = rata_canvas_tick_anim(&ws->app->cfg, &ws->anim);
                if (ws->toast[0] && GetTickCount() >= ws->toast_until) {
                    ws->toast[0] = L'\0';
                    redraw = true;
                }
                if (redraw) InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (ws && LOWORD(lp) == HTCLIENT) {
                SetCursor(LoadCursor(NULL, ws->panning ? IDC_SIZEALL : IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            ws->mouse_x = x;
            ws->mouse_y = y;

            if (ws->panning) {
                float dx = (float)(x - ws->pan_last_x);
                float dy = (float)(y - ws->pan_last_y);
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                rata_canvas_pan_by_pixels(&ws->app->cfg, &ws->anim, dx, dy);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->menu.open) {
                if (rata_menu_on_move(&ws->menu, x, y)) {
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };

            if (ws->modal_open) {
                if (PtInRect(&ws->r_modal_ok, pt)) {
                    commit_zoom_modal(ws);
                } else if (PtInRect(&ws->r_modal_cancel, pt) || !PtInRect(&ws->r_modal_box, pt)) {
                    ws->modal_open = false;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->menu.open) {
                int prev_grp = ws->menu.root_group;
                bool consumed = false;
                RataMenuAction act = rata_menu_on_click(&ws->menu, x, y, &consumed);
                if (act != RATA_ACT_NONE) {
                    apply_menu_action(hwnd, ws, act);
                    return 0;
                }
                if (PtInRect(&ws->r_tb_buf, pt)) {
                    if (prev_grp != RATA_GRP_BUFFER) {
                        rata_menu_open_dropdown(&ws->menu, RATA_GRP_BUFFER, ws->r_tb_buf, ws->w, ws->h - RATA_SB_H);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_tb_mode, pt)) {
                    if (prev_grp != RATA_GRP_MODE) {
                        rata_menu_open_dropdown(&ws->menu, RATA_GRP_MODE, ws->r_tb_mode, ws->w, ws->h - RATA_SB_H);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                if (consumed) return 0;
            }

            if (PtInRect(&ws->r_tb_buf, pt)) {
                rata_menu_open_dropdown(&ws->menu, RATA_GRP_BUFFER, ws->r_tb_buf, ws->w, ws->h - RATA_SB_H);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_tb_mode, pt)) {
                rata_menu_open_dropdown(&ws->menu, RATA_GRP_MODE, ws->r_tb_mode, ws->w, ws->h - RATA_SB_H);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (PtInRect(&ws->r_tb_close, pt)) { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
            if (PtInRect(&ws->r_tb_min,   pt)) { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_max,   pt)) { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_theme, pt) || PtInRect(&ws->r_sb_theme, pt)) {
                ws->app->cfg.theme = (ws->app->cfg.theme == RATA_THEME_DARK) ? RATA_THEME_LIGHT : RATA_THEME_DARK;
                rata_config_save(&ws->app->cfg);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_sb_zoom, pt)) {
                open_zoom_modal(ws);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                ws->panning    = true;
                ws->pan_btn    = 1;
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                SetCapture(hwnd);
                SetCursor(LoadCursor(NULL, IDC_SIZEALL));
            }
            return 0;
        }
        case WM_MBUTTONDOWN: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            if (ws->menu.open) rata_menu_close(&ws->menu);
            RECT vp = get_canvas_vp(ws);
            if (!ws->modal_open && PtInRect(&vp, pt)) {
                ws->panning    = true;
                ws->pan_btn    = 2;
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                SetCapture(hwnd);
                SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONUP:
        case WM_MBUTTONUP: {
            if (!ws) break;
            if (ws->panning) {
                ws->panning = false;
                ws->pan_btn = 0;
                ReleaseCapture();
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(&ws->app->cfg);
            }
            return 0;
        }
        case WM_RBUTTONDOWN: {
            if (!ws || ws->modal_open || ws->panning) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, (POINT){ x, y })) {
                rata_menu_open(&ws->menu, x, y, ws->w, ws->h - RATA_SB_H);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (!ws || ws->modal_open) break;
            if (ws->menu.open) rata_menu_close(&ws->menu);

            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            RECT vp = get_canvas_vp(ws);
            if (!PtInRect(&vp, pt)) {
                pt.x = (vp.left + vp.right) / 2;
                pt.y = (vp.top  + vp.bottom) / 2;
            }

            short delta = GET_WHEEL_DELTA_WPARAM(wp);
            float step = (GetKeyState(VK_SHIFT) & 0x8000) ? 0.05f : 0.10f;
            float new_z = ws->app->cfg.zoom + ((delta > 0) ? step : -step);
            /* Snap nicely to nearest 5% / 10% so wheel lands squarely on presets like 100%, 80%, 60% */
            new_z = roundf(new_z / step) * step;
            rata_canvas_zoom_at_screen(&ws->app->cfg, &ws->anim, vp, (float)pt.x, (float)pt.y, new_z);
            rata_config_save(&ws->app->cfg);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_CHAR: {
            if (!ws) break;
            wchar_t ch = (wchar_t)wp;
            if (ws->modal_open) {
                size_t len = strlen(ws->modal_buf);
                if (ch == L'\r') {
                    commit_zoom_modal(ws);
                } else if (ch == 27) {
                    ws->modal_open = false;
                } else if (ch == L'\b') {
                    if (len > 0) ws->modal_buf[len - 1] = '\0';
                } else if (ch >= L'0' && ch <= L'9') {
                    if (len < 3) {
                        ws->modal_buf[len]     = (char)ch;
                        ws->modal_buf[len + 1] = '\0';
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ch == 27 && ws->menu.open) {
                rata_menu_close(&ws->menu);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_CLOSE:
            if (ws) save_window_placement(hwnd, &ws->app->cfg);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (ws) {
                KillTimer(hwnd, RATA_TIMER_ANIM);
                rata_config_save(&ws->app->cfg);
                rata_surface_free(&ws->surf);
                if (ws->f_title) DeleteObject(ws->f_title);
                if (ws->f_bold)  DeleteObject(ws->f_bold);
                if (ws->f_reg)   DeleteObject(ws->f_reg);
                if (ws->f_sm)    DeleteObject(ws->f_sm);
                free(ws);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int rata_run_app(RataAppState* state, HINSTANCE hinst, int nCmdShow) {
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = rata_wnd_proc;
    wc.hInstance     = hinst;
    wc.hIcon         = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    wc.hIconSm       = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"RataMainWndClass";
    if (!RegisterClassExW(&wc)) return 1;

    RataWinState* ws = (RataWinState*)calloc(1, sizeof(RataWinState));
    if (!ws) return 1;
    ws->app = state;

    int x = state->cfg.win_pos_valid ? state->cfg.win_x : CW_USEDEFAULT;
    int y = state->cfg.win_pos_valid ? state->cfg.win_y : CW_USEDEFAULT;
    int w = state->cfg.win_w;
    int h = state->cfg.win_h;

    if (state->cfg.win_pos_valid) {
        RECT r = { x, y, x + w, y + h };
        HMONITOR hm = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hm, &mi)) {
            if (x > mi.rcWork.right - 120) x = mi.rcWork.left + 80;
            if (y > mi.rcWork.bottom - 80) y = mi.rcWork.top  + 60;
            if (x + w < mi.rcWork.left + 120) x = mi.rcWork.left + 80;
            if (y + h < mi.rcWork.top  + 80)  y = mi.rcWork.top  + 60;
        }
    }

    HWND hwnd = CreateWindowExW(
        0,
        L"RataMainWndClass",
        L"RATA",
        WS_POPUP | WS_MINIMIZEBOX | WS_MAXIMIZEBOX | WS_SYSMENU,
        x, y, w, h,
        NULL, NULL, hinst, ws
    );
    if (!hwnd) {
        free(ws);
        return 1;
    }

    if (state->cfg.win_max) {
        ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    } else {
        ShowWindow(hwnd, (nCmdShow == SW_HIDE) ? SW_SHOW : nCmdShow);
    }
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
