#include "ui/rata_window.h"
#include "common/rata_config.h"
#include "common/rata_asio_reg.h"
#include "audio/rata_devices.h"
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

#define RATA_TB_H           34
#define RATA_SB_H           26
#define RATA_TIMER_ANIM     1
#define RATA_MSG_DEV_CHANGE (WM_APP + 10)

typedef enum RataModalMode {
    MODAL_NONE = 0,
    MODAL_ZOOM,
    MODAL_NEW_BUS,
    MODAL_RENAME_BUS
} RataModalMode;

typedef struct RataWinState {
    RataAppState*      app;
    RataSurface        surf;
    RataCanvasAnim     anim;
    RataMenuState      menu;
    RataDeviceWatcher* watcher;

    HFONT              f_title;
    HFONT              f_reg;
    HFONT              f_sm;
    HFONT              f_bold;

    int                w;
    int                h;
    int                mouse_x;
    int                mouse_y;

    bool               panning;
    int                pan_btn;
    int                pan_last_x;
    int                pan_last_y;

    int                sel_node;
    int                drag_node;
    float              drag_node_ox;
    float              drag_node_oy;
    int                ctx_menu_x;
    int                ctx_menu_y;

    /* Modal input ("Set value...", "New Bus", "Rename Bus") */
    RataModalMode      modal_mode;
    int                modal_bus_idx;
    char               modal_buf[48];
    bool               modal_select_all;
    RECT               r_modal_box;
    RECT               r_modal_input;
    RECT               r_modal_cancel;
    RECT               r_modal_ok;

    /* Floating right panel: Registered Buses */
    RECT               r_bus_panel;
    RECT               r_bus_rows[RATA_MAX_BUSES];
    int                bus_row_idx[RATA_MAX_BUSES];
    int                bus_row_cnt;

    /* Hitboxes */
    RECT               r_tb_buf;
    RECT               r_tb_mode;
    RECT               r_tb_reg;
    RECT               r_tb_min;
    RECT               r_tb_max;
    RECT               r_tb_close;
    RECT               r_sb_zoom;
    RECT               r_sb_theme;

    wchar_t            toast[128];
    DWORD              toast_until;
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

static void save_window_placement(HWND hwnd, RataAppState* st) {
    if (!hwnd || !st) return;
    WINDOWPLACEMENT wp;
    memset(&wp, 0, sizeof(wp));
    wp.length = sizeof(wp);
    if (GetWindowPlacement(hwnd, &wp)) {
        st->cfg.win_max = (wp.showCmd == SW_SHOWMAXIMIZED);
        st->cfg.win_x   = wp.rcNormalPosition.left;
        st->cfg.win_y   = wp.rcNormalPosition.top;
        st->cfg.win_w   = wp.rcNormalPosition.right  - wp.rcNormalPosition.left;
        st->cfg.win_h   = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
        st->cfg.win_pos_valid = true;
    }
    rata_config_clamp(&st->cfg);
    rata_config_save(st);
}

static int find_free_node_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        if (!st->nodes[i].used) return i;
    }
    return -1;
}

static void add_node_at_screen(RataWinState* ws, RataNodeKind kind, const char* name, const wchar_t* dev_id, uint32_t bus_id, int sx, int sy) {
    RataAppState* st = ws->app;
    int slot = find_free_node_slot(st);
    if (slot < 0) {
        set_toast(ws, L"Maximum number of nodes reached", 2000);
        return;
    }
    RECT vp = get_canvas_vp(ws);
    float wx = 0.0f, wy = 0.0f;
    rata_canvas_screen_to_world(&st->cfg, vp, (float)sx, (float)sy, &wx, &wy);

    RataNode* nd = &st->nodes[slot];
    memset(nd, 0, sizeof(*nd));
    nd->used   = true;
    nd->kind   = kind;
    nd->w      = 168.0f;
    nd->h      = 68.0f;
    nd->x      = wx - 0.5f * nd->w;
    nd->y      = wy - 0.5f * nd->h;
    nd->bus_id = bus_id;
    snprintf(nd->name, sizeof(nd->name), "%s", (name && name[0]) ? name : "Node");
    if (dev_id && dev_id[0]) wcsncpy(nd->dev_id, dev_id, 255);

    ws->sel_node = slot;
    rata_config_save(st);
}

static void open_modal(RataWinState* ws, RataModalMode mode, int bus_idx, const char* init_txt) {
    ws->modal_mode       = mode;
    ws->modal_bus_idx    = bus_idx;
    ws->modal_select_all = true;
    snprintf(ws->modal_buf, sizeof(ws->modal_buf), "%s", init_txt ? init_txt : "");
}

static void commit_modal(HWND hwnd, RataWinState* ws) {
    if (ws->modal_mode == MODAL_NONE) return;
    RataAppState* st = ws->app;

    if (ws->modal_mode == MODAL_ZOOM) {
        float pct = (float)atof(ws->modal_buf);
        if (pct >= 1.0f) {
            if (pct < RATA_ZOOM_MIN * 100.0f) pct = RATA_ZOOM_MIN * 100.0f;
            if (pct > RATA_ZOOM_MAX * 100.0f) pct = RATA_ZOOM_MAX * 100.0f;
            rata_canvas_animate_to(&st->cfg, &ws->anim, pct / 100.0f, st->cfg.pan_x, st->cfg.pan_y);
            wchar_t msg[64];
            swprintf(msg, 64, L"Zoom: %d%%", (int)roundf(pct));
            set_toast(ws, msg, 1400);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_NEW_BUS) {
        char name[48];
        snprintf(name, sizeof(name), "%s", ws->modal_buf);
        /* Trim trailing spaces */
        size_t l = strlen(name);
        while (l > 0 && name[l - 1] == ' ') name[--l] = '\0';
        if (name[0]) {
            int slot = -1;
            for (int i = 1; i < RATA_MAX_BUSES; ++i) {
                if (!st->buses[i].used) { slot = i; break; }
            }
            if (slot < 0) {
                set_toast(ws, L"Maximum number of buses reached", 2200);
            } else {
                RataBus* b = &st->buses[slot];
                memset(b, 0, sizeof(*b));
                b->used    = true;
                b->id      = st->next_bus_id++;
                b->routing = RATA_ROUTING_STEREO;
                snprintf(b->name, sizeof(b->name), "%s", name);
                b->registered = rata_asio_register_bus(hwnd, b);
                add_node_at_screen(ws, RATA_NODE_BUS, b->name, NULL, b->id, ws->ctx_menu_x, ws->ctx_menu_y);
                if (b->registered) {
                    set_toast(ws, L"Created and registered new ASIO bus", 2000);
                } else {
                    set_toast(ws, L"Bus added (admin approval required to register in ASIO)", 2800);
                }
                rata_config_save(st);
            }
        }
    } else if (ws->modal_mode == MODAL_RENAME_BUS) {
        int idx = ws->modal_bus_idx;
        if (idx >= 0 && idx < RATA_MAX_BUSES && st->buses[idx].used) {
            RataBus* b = &st->buses[idx];
            char new_name[48];
            snprintf(new_name, sizeof(new_name), "%s", ws->modal_buf);
            size_t l = strlen(new_name);
            while (l > 0 && new_name[l - 1] == ' ') new_name[--l] = '\0';
            if (new_name[0] && strcmp(new_name, b->name) != 0) {
                bool ok = true;
                if (b->registered) {
                    ok = rata_asio_rename_bus(hwnd, b->id, b->name, new_name);
                }
                if (ok) {
                    snprintf(b->name, sizeof(b->name), "%s", new_name);
                    for (int n = 0; n < RATA_MAX_NODES; ++n) {
                        if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_BUS && st->nodes[n].bus_id == b->id) {
                            snprintf(st->nodes[n].name, sizeof(st->nodes[n].name), "%s", new_name);
                        }
                    }
                    rata_asio_sync_registry(st);
                    rata_config_save(st);
                    set_toast(ws, L"Bus renamed", 1600);
                } else {
                    set_toast(ws, L"Rename cancelled or missing permissions", 2400);
                }
            }
        }
    }

    ws->modal_mode = MODAL_NONE;
}

static void toggle_default_registration(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    RataBus* def_bus = &st->buses[0];
    if (def_bus->registered) {
        if (rata_asio_unregister_bus(hwnd, def_bus)) {
            def_bus->registered = false;
            set_toast(ws, L"RATA Default unregistered from ASIO", 2000);
        } else {
            set_toast(ws, L"Could not unregister RATA Default (permissions)", 2400);
        }
    } else {
        if (rata_asio_register_bus(hwnd, def_bus)) {
            def_bus->registered = true;
            set_toast(ws, L"RATA Default registered in Windows ASIO", 2000);
        } else {
            set_toast(ws, L"Registration requires Administrator approval", 2400);
        }
    }
    rata_asio_sync_registry(st);
    rata_config_save(st);
}

static void apply_menu_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int target_idx) {
    RataAppState* st = ws->app;
    RataViewConfig* cfg = &st->cfg;

    switch (res.action) {
        case RATA_ACT_ZOOM_20:  case RATA_ACT_ZOOM_40:  case RATA_ACT_ZOOM_60:
        case RATA_ACT_ZOOM_80:  case RATA_ACT_ZOOM_100: case RATA_ACT_ZOOM_120:
        case RATA_ACT_ZOOM_140: case RATA_ACT_ZOOM_160: case RATA_ACT_ZOOM_180:
        case RATA_ACT_ZOOM_200: {
            int pct = ((int)(res.action - RATA_ACT_ZOOM_20) + 1) * 20;
            rata_canvas_animate_to(cfg, &ws->anim, (float)pct / 100.0f, cfg->pan_x, cfg->pan_y);
            wchar_t msg[48];
            swprintf(msg, 48, L"Zoom: %d%%", pct);
            set_toast(ws, msg, 1200);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_ZOOM_SET_VALUE: {
            char init[16];
            snprintf(init, sizeof(init), "%d", (int)roundf(cfg->zoom * 100.0f));
            open_modal(ws, MODAL_ZOOM, -1, init);
            break;
        }
        case RATA_ACT_LOCATE_CENTER:
        case RATA_ACT_LOCATE_LEFT:
        case RATA_ACT_LOCATE_RIGHT:
        case RATA_ACT_LOCATE_TOP:
        case RATA_ACT_LOCATE_BOTTOM: {
            RataLocateTarget tgt = RATA_LOCATE_CENTER;
            if (res.action == RATA_ACT_LOCATE_LEFT)        tgt = RATA_LOCATE_LEFT;
            else if (res.action == RATA_ACT_LOCATE_RIGHT)  tgt = RATA_LOCATE_RIGHT;
            else if (res.action == RATA_ACT_LOCATE_TOP)    tgt = RATA_LOCATE_TOP;
            else if (res.action == RATA_ACT_LOCATE_BOTTOM) tgt = RATA_LOCATE_BOTTOM;
            if (!rata_canvas_locate(cfg, &ws->anim, st->nodes, RATA_MAX_NODES, tgt)) {
                set_toast(ws, L"No nodes on map \u2014 centering origin (0, 0)", 2200);
            }
            rata_config_save(st);
            break;
        }
        case RATA_ACT_VIEW_DOTS:
            cfg->show_dots = !cfg->show_dots;
            rata_config_save(st);
            break;
        case RATA_ACT_VIEW_GRID:
            cfg->show_grid = !cfg->show_grid;
            rata_config_save(st);
            break;
        case RATA_ACT_BUF_32:   case RATA_ACT_BUF_64:  case RATA_ACT_BUF_128:
        case RATA_ACT_BUF_256:  case RATA_ACT_BUF_512: case RATA_ACT_BUF_1024: {
            static const uint32_t kBufs[6] = { 32u, 64u, 128u, 256u, 512u, 1024u };
            int idx = (int)(res.action - RATA_ACT_BUF_32);
            if (idx >= 0 && idx < 6) {
                cfg->buffer_samples = kBufs[idx];
                wchar_t msg[48];
                swprintf(msg, 48, L"Buffer: %u samples", (unsigned)cfg->buffer_samples);
                set_toast(ws, msg, 1400);
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_MODE_SHARED:
            cfg->audio_mode = RATA_MODE_SHARED;
            set_toast(ws, L"Mode: Shared", 1400);
            rata_config_save(st);
            break;
        case RATA_ACT_MODE_EXCLUSIVE:
            cfg->audio_mode = RATA_MODE_EXCLUSIVE;
            set_toast(ws, L"Mode: Exclusive", 1400);
            rata_config_save(st);
            break;
        case RATA_ACT_ADD_INPUT: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_inputs) {
                add_node_at_screen(ws, RATA_NODE_INPUT, st->devs.inputs[i].name, st->devs.inputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_LOOPBACK_SYS:
            add_node_at_screen(ws, RATA_NODE_LOOPBACK, "System Loopback", L"SYSTEM_LOOPBACK", 0, ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        case RATA_ACT_ADD_LOOPBACK_DEV: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_outputs) {
                char nm[64];
                snprintf(nm, sizeof(nm), "LB: %s", st->devs.outputs[i].name);
                add_node_at_screen(ws, RATA_NODE_LOOPBACK, nm, st->devs.outputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_BUS: {
            int bi = (int)res.param;
            if (bi >= 0 && bi < RATA_MAX_BUSES && st->buses[bi].used) {
                add_node_at_screen(ws, RATA_NODE_BUS, st->buses[bi].name, NULL, st->buses[bi].id, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_BUS_NEW: {
            char def_name[32];
            snprintf(def_name, sizeof(def_name), "RATA App %u", (unsigned)st->next_bus_id);
            open_modal(ws, MODAL_NEW_BUS, -1, def_name);
            break;
        }
        case RATA_ACT_ADD_OUTPUT: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_outputs) {
                add_node_at_screen(ws, RATA_NODE_OUTPUT, st->devs.outputs[i].name, st->devs.outputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_BUS_ROUTING_STEREO:
        case RATA_ACT_BUS_ROUTING_MONO:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                st->buses[target_idx].routing = (res.action == RATA_ACT_BUS_ROUTING_MONO) ? RATA_ROUTING_MONO : RATA_ROUTING_STEREO;
                set_toast(ws, st->buses[target_idx].routing == RATA_ROUTING_MONO ? L"Bus routing: Mono" : L"Bus routing: Stereo", 1500);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_RENAME:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                open_modal(ws, MODAL_RENAME_BUS, target_idx, st->buses[target_idx].name);
            }
            break;
        case RATA_ACT_BUS_UNREGISTER:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                if (rata_asio_unregister_bus(hwnd, &st->buses[target_idx])) {
                    st->buses[target_idx].registered = false;
                    set_toast(ws, L"Bus unregistered from ASIO", 1800);
                    rata_asio_sync_registry(st);
                    rata_config_save(st);
                } else {
                    set_toast(ws, L"Could not unregister bus (permissions)", 2400);
                }
            }
            break;
        case RATA_ACT_NODE_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                st->nodes[target_idx].used = false;
                if (ws->sel_node == target_idx) ws->sel_node = -1;
                rata_config_save(st);
            }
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

    draw_tb_logo(s, 10, (RATA_TB_H - RATA_TB_LOGO_SIZE) / 2);

    ws->r_tb_buf  = (RECT){ 96,  4, 198, RATA_TB_H - 5 };
    ws->r_tb_mode = (RECT){ 206, 4, 330, RATA_TB_H - 5 };
    bool def_reg  = ws->app->buses[0].used && ws->app->buses[0].registered;
    ws->r_tb_reg  = (RECT){ 338, 4, def_reg ? 474 : 464, RATA_TB_H - 5 };

    bool h_buf  = PtInRect(&ws->r_tb_buf,  mpt) || (ws->menu.open && ws->menu.root_group == RATA_GRP_BUFFER);
    bool h_mode = PtInRect(&ws->r_tb_mode, mpt) || (ws->menu.open && ws->menu.root_group == RATA_GRP_MODE);
    bool h_reg  = PtInRect(&ws->r_tb_reg,  mpt);

    rata_fill_round_rect(s, ws->r_tb_buf, 6.0f, h_buf ? th->accent_soft : th->bg_surface,
                         h_buf ? th->accent : th->border, h_buf ? 0.85f : 0.70f);
    rata_fill_round_rect(s, ws->r_tb_mode, 6.0f, h_mode ? th->accent_soft : th->bg_surface,
                         h_mode ? th->accent : th->border, h_mode ? 0.85f : 0.70f);

    if (def_reg) {
        rata_fill_round_rect(s, ws->r_tb_reg, 6.0f, th->accent_soft, th->accent, h_reg ? 0.95f : 0.65f);
    } else {
        rata_fill_round_rect(s, ws->r_tb_reg, 6.0f, h_reg ? th->accent_soft : th->bg_surface,
                             h_reg ? th->accent : th->border, h_reg ? 0.85f : 0.70f);
    }

    rata_draw_svg_icon(s, RATA_ICON_CHEVRON_DOWN,
                       (RECT){ ws->r_tb_buf.right - 20, ws->r_tb_buf.top, ws->r_tb_buf.right - 4, ws->r_tb_buf.bottom },
                       12.0f, h_buf ? th->accent_hi : th->text_muted, 1.0f);
    rata_draw_svg_icon(s, RATA_ICON_CHEVRON_DOWN,
                       (RECT){ ws->r_tb_mode.right - 20, ws->r_tb_mode.top, ws->r_tb_mode.right - 4, ws->r_tb_mode.bottom },
                       12.0f, h_mode ? th->accent_hi : th->text_muted, 1.0f);

    /* Right: Min / Max / Close (no theme button here since bottom bar holds Dark/Light) */
    int bw = 38;
    ws->r_tb_close = (RECT){ ws->w - bw,     0, ws->w,          RATA_TB_H - 1 };
    ws->r_tb_max   = (RECT){ ws->w - bw * 2, 0, ws->w - bw,     RATA_TB_H - 1 };
    ws->r_tb_min   = (RECT){ ws->w - bw * 3, 0, ws->w - bw * 2, RATA_TB_H - 1 };
    memset(&ws->r_sb_theme, 0, sizeof(RECT)); /* Updated in render_statusbar */

    bool h_min   = PtInRect(&ws->r_tb_min,   mpt);
    bool h_max   = PtInRect(&ws->r_tb_max,   mpt);
    bool h_close = PtInRect(&ws->r_tb_close, mpt);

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
    const wchar_t* rtxt = def_reg ? (h_reg ? L"Unregister Default" : L"Default: Registered") : L"Register Default";

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ 40, 0, 92, RATA_TB_H }, L"RATA", th->text, ws->f_title, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ ws->r_tb_buf.left + 9, ws->r_tb_buf.top, ws->r_tb_buf.right - 18, ws->r_tb_buf.bottom },
                   btxt, h_buf ? th->accent_hi : th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ ws->r_tb_mode.left + 9, ws->r_tb_mode.top, ws->r_tb_mode.right - 18, ws->r_tb_mode.bottom },
                   mtxt, h_mode ? th->accent_hi : th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_tb_reg, rtxt,
                   (def_reg || h_reg) ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

static void render_bus_panel(RataWinState* ws, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    const RataAppState* st = ws->app;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    float sh_alpha = (st->cfg.theme == RATA_THEME_DARK) ? 0.42f : 0.16f;

    ws->bus_row_cnt = 0;
    for (int i = 0; i < RATA_MAX_BUSES; ++i) {
        if (st->buses[i].used && st->buses[i].registered) {
            ws->bus_row_idx[ws->bus_row_cnt++] = i;
        }
    }

    int pw = 228;
    int hdr_h = 32;
    int row_h = 30;
    int body_h = (ws->bus_row_cnt > 0) ? (ws->bus_row_cnt * row_h + 6) : 44;
    int ph = hdr_h + body_h;
    int px = ws->w - pw - 14;
    int py = RATA_TB_H + 14;
    if (px < 12) px = 12;

    ws->r_bus_panel = (RECT){ px, py, px + pw, py + ph };
    rata_draw_soft_shadow(s, ws->r_bus_panel, 10.0f, 16.0f, 4.0f, sh_alpha);
    rata_fill_round_rect(s, ws->r_bus_panel, 10.0f, th->bg_surface, th->border, 0.90f);
    rata_fill_rect(s, (RECT){ px + 10, py + hdr_h - 1, px + pw - 10, py + hdr_h }, th->border, 0.70f);

    rata_draw_svg_icon(s, RATA_ICON_BUS, (RECT){ px + 10, py + 4, px + 28, py + hdr_h - 4 },
                       14.0f, th->accent_hi, 1.0f);

    int ry = py + hdr_h + 4;
    for (int r = 0; r < ws->bus_row_cnt; ++r) {
        int bi = ws->bus_row_idx[r];
        const RataBus* b = &st->buses[bi];
        RECT rr = { px + 6, ry, px + pw - 6, ry + row_h - 2 };
        ws->r_bus_rows[r] = rr;

        bool hov = PtInRect(&rr, mpt) || (ws->menu.open && ws->menu.root_group == RATA_GRP_BUS_CTX && ws->menu.target_idx == bi);
        if (hov) {
            rata_fill_round_rect(s, rr, 6.0f, th->accent_soft, th->accent, 0.40f);
        }
        rata_draw_circle_aa(s, (float)(rr.left + 11), 0.5f * (float)(rr.top + rr.bottom), 3.0f, th->accent_hi, 1.0f);

        RECT badge = { rr.right - 52, rr.top + 5, rr.right - 5, rr.bottom - 5 };
        rata_fill_round_rect(s, badge, 4.0f, th->bg_chrome, th->border, 0.7f);

        GdiFlush();
        rata_draw_text_utf8(s->hdc, (RECT){ rr.left + 20, rr.top, badge.left - 4, rr.bottom },
                            b->name, hov ? th->accent_hi : th->text, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, badge, (b->routing == RATA_ROUTING_MONO) ? L"Mono" : L"Stereo",
                       th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        GdiFlush();
        ry += row_h;
    }

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 32, py + 2, px + pw - 12, py + hdr_h },
                   L"Registered Buses", th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    if (ws->bus_row_cnt == 0) {
        rata_draw_text(s->hdc, (RECT){ px + 10, py + hdr_h + 2, px + pw - 10, py + ph - 4 },
                       L"None registered yet", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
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

    ws->r_sb_zoom  = (RECT){ ws->w - 74,  top + 3, ws->w - 10, top + RATA_SB_H - 3 };
    ws->r_sb_theme = (RECT){ ws->w - 154, top + 3, ws->w - 82, top + RATA_SB_H - 3 };

    bool hz = PtInRect(&ws->r_sb_zoom,  mpt);
    bool ht = PtInRect(&ws->r_sb_theme, mpt);
    if (hz) rata_fill_round_rect(s, ws->r_sb_zoom,  4.0f, th->accent_soft, th->accent, 0.4f);
    if (ht) rata_fill_round_rect(s, ws->r_sb_theme, 4.0f, th->bg_hover,    th->border, 0.5f);

    rata_draw_svg_icon(s, (cfg->theme == RATA_THEME_DARK) ? RATA_ICON_MOON : RATA_ICON_SUN,
                       (RECT){ ws->r_sb_theme.left + 4, ws->r_sb_theme.top, ws->r_sb_theme.left + 20, ws->r_sb_theme.bottom },
                       12.0f, ht ? th->accent_hi : th->text_muted, 1.0f);

    GdiFlush();

    wchar_t left_msg[128];
    if (ws->toast[0] && GetTickCount() < ws->toast_until) {
        wcsncpy(left_msg, ws->toast, 127);
        left_msg[127] = L'\0';
    } else {
        swprintf(left_msg, 128, L"Drag: pan map  \u00B7  Wheel: zoom  \u00B7  Right-click: add & options  \u00B7  %u In / %u Out",
                 (unsigned)ws->app->devs.num_inputs, (unsigned)ws->app->devs.num_outputs);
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
    rata_draw_text(s->hdc, (RECT){ ws->w - 284, top, ws->w - 162, ws->h }, coords,
                   th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ ws->r_sb_theme.left + 22, ws->r_sb_theme.top, ws->r_sb_theme.right - 4, ws->r_sb_theme.bottom },
                   ttxt, ht ? th->text : th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_sb_zoom, ztxt, th->accent_hi, ws->f_bold, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

static void render_modal(RataWinState* ws, const RataTheme* th) {
    if (ws->modal_mode == MODAL_NONE) return;
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    float sh_alpha = (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.50f : 0.22f;

    rata_fill_rect(s, (RECT){ 0, RATA_TB_H, ws->w, ws->h - RATA_SB_H }, RGB(0, 0, 0),
                   (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.45f : 0.25f);

    int mw = 296, mh = 142;
    int mx = (ws->w - mw) / 2;
    int my = (ws->h - mh) / 2;
    ws->r_modal_box    = (RECT){ mx, my, mx + mw, my + mh };
    ws->r_modal_input  = (RECT){ mx + 18, my + 48, mx + mw - 18, my + 82 };
    ws->r_modal_cancel = (RECT){ mx + 18, my + 96, mx + 142, my + 124 };
    ws->r_modal_ok     = (RECT){ mx + 154, my + 96, mx + mw - 18, my + 124 };

    rata_draw_soft_shadow(s, ws->r_modal_box, 10.0f, 18.0f, 6.0f, sh_alpha);
    rata_fill_round_rect(s, ws->r_modal_box,   10.0f, th->bg_surface, th->border, 0.95f);
    rata_fill_round_rect(s, ws->r_modal_input,  6.0f, th->bg_input,   th->accent, 0.90f);

    if (ws->modal_select_all && ws->modal_buf[0]) {
        RECT sel_rc = { ws->r_modal_input.left + 8, ws->r_modal_input.top + 4,
                        ws->r_modal_input.right - 8, ws->r_modal_input.bottom - 4 };
        rata_fill_round_rect(s, sel_rc, 4.0f, th->accent_soft, th->accent, 0.45f);
    }

    bool hc = PtInRect(&ws->r_modal_cancel, mpt);
    bool ho = PtInRect(&ws->r_modal_ok,     mpt);
    rata_fill_round_rect(s, ws->r_modal_cancel, 6.0f, hc ? th->bg_hover : th->bg_chrome, th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_modal_ok,     6.0f, ho ? th->accent_hi : th->accent, th->accent, 0.0f);

    const wchar_t* title = L"Scale map (20% \u2013 200%)";
    const wchar_t* ok_lbl = L"Apply";
    if (ws->modal_mode == MODAL_NEW_BUS) {
        title  = L"New ASIO Bus";
        ok_lbl = L"Create";
    } else if (ws->modal_mode == MODAL_RENAME_BUS) {
        title  = L"Rename ASIO Bus";
        ok_lbl = L"Save";
    }

    wchar_t ibuf[64] = L"";
    MultiByteToWideChar(CP_UTF8, 0, ws->modal_buf, -1, ibuf, 56);
    if (ws->modal_mode == MODAL_ZOOM) wcscat(ibuf, L"%");

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 14, mx + mw - 18, my + 38 }, title, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_input, ibuf, th->text, ws->f_bold, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_cancel, L"Cancel", th->text_soft, ws->f_reg, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_ok,     ok_lbl,    th->accent_text, ws->f_bold, DT_CENTER | DT_VCENTER);

    /* Measure text width cleanly to place blinking vertical text caret */
    if (!ws->modal_select_all && ((GetTickCount() / 480u) & 1u) == 0u) {
        SIZE sz = { 0, 0 };
        HGDIOBJ of = SelectObject(s->hdc, ws->f_bold);
        int txt_len = (int)wcslen(ibuf);
        if (ws->modal_mode == MODAL_ZOOM && txt_len > 0) txt_len--; /* Put caret before '%' */
        GetTextExtentPoint32W(s->hdc, ibuf, txt_len, &sz);
        SIZE full_sz = { 0, 0 };
        GetTextExtentPoint32W(s->hdc, ibuf, (int)wcslen(ibuf), &full_sz);
        SelectObject(s->hdc, of);
        GdiFlush();

        int in_cx = (ws->r_modal_input.left + ws->r_modal_input.right) / 2;
        int caret_x = in_cx - full_sz.cx / 2 + sz.cx + 1;
        rata_fill_rect(s, (RECT){ caret_x, ws->r_modal_input.top + 7, caret_x + 2, ws->r_modal_input.bottom - 7 },
                       th->accent_hi, 1.0f);
    } else {
        GdiFlush();
    }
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

    rata_canvas_render(&ws->surf, vp, ws->app, &th, ws->sel_node, ws->f_bold, ws->f_sm);
    render_bus_panel(ws, &th);
    render_titlebar(ws, hwnd, &th);
    render_statusbar(ws, &th);
    rata_menu_render(&ws->menu, &ws->surf, ws->app, &th, ws->f_reg);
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
            ws->sel_node  = -1;
            ws->drag_node = -1;
            ws->f_title = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_bold  = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_reg   = CreateFontW(14, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_sm    = CreateFontW(13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->watcher = rata_devices_watch_start(hwnd, RATA_MSG_DEV_CHANGE);
            SetTimer(hwnd, RATA_TIMER_ANIM, 16, NULL);
            return 0;
        }
        case RATA_MSG_DEV_CHANGE:
        case WM_DEVICECHANGE: {
            if (ws) {
                rata_devices_enum(&ws->app->devs);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return TRUE;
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
                    !PtInRect(&ws->r_tb_reg,   cpt) &&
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
                if (ws->modal_mode != MODAL_NONE && !ws->modal_select_all) redraw = true; /* caret blink */
                if (redraw) InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case WM_SETCURSOR:
            if (ws && LOWORD(lp) == HTCLIENT) {
                POINT pt = { ws->mouse_x, ws->mouse_y };
                if (ws->modal_mode != MODAL_NONE && PtInRect(&ws->r_modal_input, pt)) {
                    SetCursor(LoadCursor(NULL, IDC_IBEAM));
                } else {
                    SetCursor(LoadCursor(NULL, (ws->panning || ws->drag_node >= 0) ? IDC_SIZEALL : IDC_ARROW));
                }
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            ws->mouse_x = x;
            ws->mouse_y = y;

            if (ws->drag_node >= 0 && ws->drag_node < RATA_MAX_NODES && ws->app->nodes[ws->drag_node].used) {
                RECT vp = get_canvas_vp(ws);
                float wx = 0.0f, wy = 0.0f;
                rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &wx, &wy);
                ws->app->nodes[ws->drag_node].x = wx - ws->drag_node_ox;
                ws->app->nodes[ws->drag_node].y = wy - ws->drag_node_oy;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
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
                if (rata_menu_on_move(&ws->menu, x, y, ws->app)) {
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (!ws) break;
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            if (ws->modal_mode != MODAL_NONE && PtInRect(&ws->r_modal_input, pt)) {
                ws->modal_select_all = true;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            break;
        }
        case WM_LBUTTONDOWN: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };

            if (ws->modal_mode != MODAL_NONE) {
                if (PtInRect(&ws->r_modal_ok, pt)) {
                    commit_modal(hwnd, ws);
                } else if (PtInRect(&ws->r_modal_input, pt)) {
                    ws->modal_select_all = false;
                } else if (PtInRect(&ws->r_modal_cancel, pt) || !PtInRect(&ws->r_modal_box, pt)) {
                    ws->modal_mode = MODAL_NONE;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->menu.open) {
                int prev_grp = ws->menu.root_group;
                int target_idx = ws->menu.target_idx;
                bool consumed = false;
                RataMenuResult res = rata_menu_on_click(&ws->menu, x, y, ws->app, &consumed);
                if (res.action != RATA_ACT_NONE) {
                    apply_menu_action(hwnd, ws, res, target_idx);
                    return 0;
                }
                if (PtInRect(&ws->r_tb_buf, pt)) {
                    if (prev_grp != RATA_GRP_BUFFER) {
                        rata_menu_open_dropdown(&ws->menu, RATA_GRP_BUFFER, ws->r_tb_buf, ws->w, ws->h - RATA_SB_H, ws->app);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_tb_mode, pt)) {
                    if (prev_grp != RATA_GRP_MODE) {
                        rata_menu_open_dropdown(&ws->menu, RATA_GRP_MODE, ws->r_tb_mode, ws->w, ws->h - RATA_SB_H, ws->app);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                if (consumed) return 0;
            }

            if (PtInRect(&ws->r_tb_close, pt)) { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
            if (PtInRect(&ws->r_tb_min,   pt)) { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_max,   pt)) { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_buf,   pt)) {
                rata_menu_open_dropdown(&ws->menu, RATA_GRP_BUFFER, ws->r_tb_buf, ws->w, ws->h - RATA_SB_H, ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_tb_mode,  pt)) {
                rata_menu_open_dropdown(&ws->menu, RATA_GRP_MODE, ws->r_tb_mode, ws->w, ws->h - RATA_SB_H, ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_tb_reg,   pt)) {
                toggle_default_registration(hwnd, ws);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_sb_theme, pt)) {
                ws->app->cfg.theme = (ws->app->cfg.theme == RATA_THEME_DARK) ? RATA_THEME_LIGHT : RATA_THEME_DARK;
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_sb_zoom, pt)) {
                char init[16];
                snprintf(init, sizeof(init), "%d", (int)roundf(ws->app->cfg.zoom * 100.0f));
                open_modal(ws, MODAL_ZOOM, -1, init);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            /* Ignore click inside floating Registered Buses panel for canvas panning */
            if (PtInRect(&ws->r_bus_panel, pt)) {
                return 0;
            }

            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                if (hit_n >= 0) {
                    ws->sel_node  = hit_n;
                    ws->drag_node = hit_n;
                    float wx = 0.0f, wy = 0.0f;
                    rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &wx, &wy);
                    ws->drag_node_ox = wx - ws->app->nodes[hit_n].x;
                    ws->drag_node_oy = wy - ws->app->nodes[hit_n].y;
                    SetCapture(hwnd);
                    SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                ws->sel_node   = -1;
                ws->panning    = true;
                ws->pan_btn    = 1;
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                SetCapture(hwnd);
                SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MBUTTONDOWN: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            if (ws->menu.open) rata_menu_close(&ws->menu);
            RECT vp = get_canvas_vp(ws);
            if (ws->modal_mode == MODAL_NONE && PtInRect(&vp, pt) && !PtInRect(&ws->r_bus_panel, pt)) {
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
            if (ws->drag_node >= 0) {
                ws->drag_node = -1;
                ReleaseCapture();
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
            }
            if (ws->panning) {
                ws->panning = false;
                ws->pan_btn = 0;
                ReleaseCapture();
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
            }
            return 0;
        }
        case WM_RBUTTONDOWN: {
            if (!ws || ws->modal_mode != MODAL_NONE || ws->panning || ws->drag_node >= 0) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            ws->ctx_menu_x = x;
            ws->ctx_menu_y = y;

            /* 1) Right-click on a Registered Bus row */
            if (PtInRect(&ws->r_bus_panel, pt)) {
                for (int r = 0; r < ws->bus_row_cnt; ++r) {
                    if (PtInRect(&ws->r_bus_rows[r], pt)) {
                        int bi = ws->bus_row_idx[r];
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_BUS_CTX, bi, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }
                return 0;
            }

            /* 2) Right-click on a Node or on Canvas background */
            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                if (hit_n >= 0) {
                    ws->sel_node = hit_n;
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_NODE_CTX, hit_n, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                } else {
                    rata_devices_enum(&ws->app->devs);
                    rata_menu_open(&ws->menu, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (!ws || ws->modal_mode != MODAL_NONE) break;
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
            new_z = roundf(new_z / step) * step;
            rata_canvas_zoom_at_screen(&ws->app->cfg, &ws->anim, vp, (float)pt.x, (float)pt.y, new_z);
            rata_config_save(ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_KEYDOWN: {
            if (!ws) break;
            if (ws->modal_mode != MODAL_NONE) {
                if ((GetKeyState(VK_CONTROL) & 0x8000) && wp == 'A') {
                    ws->modal_select_all = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (wp == VK_DELETE) {
                    if (ws->modal_select_all) {
                        ws->modal_buf[0] = '\0';
                        ws->modal_select_all = false;
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    ws->modal_mode = MODAL_NONE;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            } else {
                if (wp == VK_DELETE && ws->sel_node >= 0 && ws->sel_node < RATA_MAX_NODES && ws->app->nodes[ws->sel_node].used) {
                    ws->app->nodes[ws->sel_node].used = false;
                    ws->sel_node = -1;
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (wp == VK_ESCAPE && ws->menu.open) {
                    rata_menu_close(&ws->menu);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            break;
        }
        case WM_CHAR: {
            if (!ws) break;
            wchar_t ch = (wchar_t)wp;
            if (ws->modal_mode != MODAL_NONE) {
                if (ch == 1) { /* Ctrl+A */
                    ws->modal_select_all = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (ch == L'\r') {
                    commit_modal(hwnd, ws);
                } else if (ch == 27) {
                    ws->modal_mode = MODAL_NONE;
                } else if (ch == L'\b') {
                    if (ws->modal_select_all) {
                        ws->modal_buf[0] = '\0';
                        ws->modal_select_all = false;
                    } else {
                        size_t len = strlen(ws->modal_buf);
                        if (len > 0) ws->modal_buf[len - 1] = '\0';
                    }
                } else if (ch >= 32 && ch < 127) {
                    bool allow = (ws->modal_mode == MODAL_ZOOM)
                               ? (ch >= L'0' && ch <= L'9')
                               : (ch != L'=' && ch != L'[' && ch != L']');
                    if (allow) {
                        if (ws->modal_select_all) {
                            ws->modal_buf[0] = '\0';
                            ws->modal_select_all = false;
                        }
                        size_t max_len = (ws->modal_mode == MODAL_ZOOM) ? 3u : 44u;
                        size_t len = strlen(ws->modal_buf);
                        if (len < max_len) {
                            ws->modal_buf[len]     = (char)ch;
                            ws->modal_buf[len + 1] = '\0';
                        }
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_CLOSE:
            if (ws) save_window_placement(hwnd, ws->app);
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            if (ws) {
                KillTimer(hwnd, RATA_TIMER_ANIM);
                if (ws->watcher) { rata_devices_watch_stop(ws->watcher); ws->watcher = NULL; }
                rata_config_save(ws->app);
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
