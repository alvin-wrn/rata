#include "ui/rata_menu.h"
#include "ui/rata_svg_icons.h"

#include <math.h>
#include <string.h>

typedef struct MenuItemDef {
    const wchar_t* label;
    RataIconId     icon;
    bool           has_icon;
    bool           is_sep;
    int            sub_group; /* -1 if leaf */
    RataMenuAction action;
    int            zoom_pct;  /* >0 if zoom preset */
    uint32_t       buf_val;   /* >0 if buffer size preset */
    int            mode_val;  /* >=0 if audio mode preset */
} MenuItemDef;

static const MenuItemDef kRootItems[] = {
    { L"Organization", RATA_ICON_LAYERS, true, false, RATA_GRP_ORG, RATA_ACT_NONE, 0, 0, -1 }
};

static const MenuItemDef kOrgItems[] = {
    { L"Scale",  RATA_ICON_ZOOM,   true, false, RATA_GRP_ZOOM,   RATA_ACT_NONE, 0, 0, -1 },
    { L"Locate", RATA_ICON_LOCATE, true, false, RATA_GRP_LOCATE, RATA_ACT_NONE, 0, 0, -1 },
    { L"View",   RATA_ICON_DOTS,   true, false, RATA_GRP_VIEW,   RATA_ACT_NONE, 0, 0, -1 }
};

static const MenuItemDef kZoomItems[] = {
    { L"20%",          0, false, false, -1, RATA_ACT_ZOOM_20,         20, 0, -1 },
    { L"40%",          0, false, false, -1, RATA_ACT_ZOOM_40,         40, 0, -1 },
    { L"60%",          0, false, false, -1, RATA_ACT_ZOOM_60,         60, 0, -1 },
    { L"80%",          0, false, false, -1, RATA_ACT_ZOOM_80,         80, 0, -1 },
    { L"100%",         0, false, false, -1, RATA_ACT_ZOOM_100,       100, 0, -1 },
    { L"120%",         0, false, false, -1, RATA_ACT_ZOOM_120,       120, 0, -1 },
    { L"140%",         0, false, false, -1, RATA_ACT_ZOOM_140,       140, 0, -1 },
    { L"160%",         0, false, false, -1, RATA_ACT_ZOOM_160,       160, 0, -1 },
    { L"180%",         0, false, false, -1, RATA_ACT_ZOOM_180,       180, 0, -1 },
    { L"200%",         0, false, false, -1, RATA_ACT_ZOOM_200,       200, 0, -1 },
    { NULL,            0, false, true,  -1, RATA_ACT_NONE,             0, 0, -1 },
    { L"Set value...", 0, false, false, -1, RATA_ACT_ZOOM_SET_VALUE,   0, 0, -1 }
};

static const MenuItemDef kLocateItems[] = {
    { L"Center", 0, false, false, -1, RATA_ACT_LOCATE_CENTER, 0, 0, -1 },
    { L"Left",   0, false, false, -1, RATA_ACT_LOCATE_LEFT,   0, 0, -1 },
    { L"Right",  0, false, false, -1, RATA_ACT_LOCATE_RIGHT,  0, 0, -1 },
    { L"Top",    0, false, false, -1, RATA_ACT_LOCATE_TOP,    0, 0, -1 },
    { L"Bottom", 0, false, false, -1, RATA_ACT_LOCATE_BOTTOM, 0, 0, -1 }
};

static const MenuItemDef kViewItems[] = {
    { L"Dots", RATA_ICON_DOTS, true, false, -1, RATA_ACT_VIEW_DOTS, 0, 0, -1 },
    { L"Grid", RATA_ICON_GRID, true, false, -1, RATA_ACT_VIEW_GRID, 0, 0, -1 }
};

static const MenuItemDef kBufferItems[] = {
    { L"32 samples",   0, false, false, -1, RATA_ACT_BUF_32,   0,   32u, -1 },
    { L"64 samples",   0, false, false, -1, RATA_ACT_BUF_64,   0,   64u, -1 },
    { L"128 samples",  0, false, false, -1, RATA_ACT_BUF_128,  0,  128u, -1 },
    { L"256 samples",  0, false, false, -1, RATA_ACT_BUF_256,  0,  256u, -1 },
    { L"512 samples",  0, false, false, -1, RATA_ACT_BUF_512,  0,  512u, -1 },
    { L"1024 samples", 0, false, false, -1, RATA_ACT_BUF_1024, 0, 1024u, -1 }
};

static const MenuItemDef kModeItems[] = {
    { L"Shared",    0, false, false, -1, RATA_ACT_MODE_SHARED,    0, 0, RATA_MODE_SHARED },
    { L"Exclusive", 0, false, false, -1, RATA_ACT_MODE_EXCLUSIVE, 0, 0, RATA_MODE_EXCLUSIVE }
};

static void get_group_items(int grp, const MenuItemDef** out_items, int* out_cnt, int* out_w) {
    switch (grp) {
        case RATA_GRP_ROOT:
            *out_items = kRootItems;
            *out_cnt = (int)(sizeof(kRootItems) / sizeof(kRootItems[0]));
            *out_w = 176;
            break;
        case RATA_GRP_ORG:
            *out_items = kOrgItems;
            *out_cnt = (int)(sizeof(kOrgItems) / sizeof(kOrgItems[0]));
            *out_w = 162;
            break;
        case RATA_GRP_ZOOM:
            *out_items = kZoomItems;
            *out_cnt = (int)(sizeof(kZoomItems) / sizeof(kZoomItems[0]));
            *out_w = 148;
            break;
        case RATA_GRP_LOCATE:
            *out_items = kLocateItems;
            *out_cnt = (int)(sizeof(kLocateItems) / sizeof(kLocateItems[0]));
            *out_w = 140;
            break;
        case RATA_GRP_VIEW:
            *out_items = kViewItems;
            *out_cnt = (int)(sizeof(kViewItems) / sizeof(kViewItems[0]));
            *out_w = 152;
            break;
        case RATA_GRP_BUFFER:
            *out_items = kBufferItems;
            *out_cnt = (int)(sizeof(kBufferItems) / sizeof(kBufferItems[0]));
            *out_w = 148;
            break;
        case RATA_GRP_MODE:
            *out_items = kModeItems;
            *out_cnt = (int)(sizeof(kModeItems) / sizeof(kModeItems[0]));
            *out_w = 136;
            break;
        default:
            *out_items = NULL;
            *out_cnt = 0;
            *out_w = 140;
            break;
    }
}

#define MENU_PAD_Y  5
#define MENU_ROW_H  28
#define MENU_SEP_H  9

static int calc_panel_h(const MenuItemDef* items, int cnt) {
    int h = MENU_PAD_Y * 2;
    for (int i = 0; i < cnt; ++i) {
        h += items[i].is_sep ? MENU_SEP_H : MENU_ROW_H;
    }
    return h;
}

static RECT calc_row_rect(RECT panel, const MenuItemDef* items, int cnt, int row_idx) {
    int y = panel.top + MENU_PAD_Y;
    for (int i = 0; i < cnt; ++i) {
        int rh = items[i].is_sep ? MENU_SEP_H : MENU_ROW_H;
        if (i == row_idx) {
            return (RECT){ panel.left + 4, y + 1, panel.right - 4, y + rh - 1 };
        }
        y += rh;
    }
    return (RECT){ 0, 0, 0, 0 };
}

static int hit_panel_row(RECT panel, const MenuItemDef* items, int cnt, int px, int py) {
    POINT pt = { px, py };
    if (!PtInRect(&panel, pt)) return -1;
    for (int i = 0; i < cnt; ++i) {
        if (items[i].is_sep) continue;
        RECT rr = calc_row_rect(panel, items, cnt, i);
        if (PtInRect(&rr, pt)) return i;
    }
    return -1;
}

static RECT place_panel(int x, int y, int w, int h, int cw, int ch, const RECT* parent_rc) {
    int px = x, py = y;
    if (parent_rc) {
        px = parent_rc->right - 3;
        if (px + w > cw - 8) px = parent_rc->left - w + 3;
    } else {
        if (px + w > cw - 8) px = cw - w - 8;
    }
    if (px < 8) px = 8;
    if (py + h > ch - 8) py = ch - h - 8;
    if (py < 38) py = 38;
    return (RECT){ px, py, px + w, py + h };
}

static void relayout_panels(RataMenuState* m) {
    if (!m->open) return;
    memset(m->panel_vis, 0, sizeof(m->panel_vis));

    const MenuItemDef* items0 = NULL; int cnt0 = 0, w0 = 0;
    get_group_items(m->root_group, &items0, &cnt0, &w0);
    int h0 = calc_panel_h(items0, cnt0);
    m->panel_rc[0]  = place_panel(m->anchor_x, m->anchor_y, w0, h0, m->client_w, m->client_h, NULL);
    m->panel_vis[0] = true;

    if (m->open_sub[0] >= 0) {
        const MenuItemDef* items1 = NULL; int cnt1 = 0, w1 = 0;
        get_group_items(m->open_sub[0], &items1, &cnt1, &w1);
        int h1 = calc_panel_h(items1, cnt1);
        int row_y = m->panel_rc[0].top;
        for (int i = 0; i < cnt0; ++i) {
            if (items0[i].sub_group == m->open_sub[0]) {
                row_y = calc_row_rect(m->panel_rc[0], items0, cnt0, i).top - MENU_PAD_Y;
                break;
            }
        }
        m->panel_rc[1]  = place_panel(m->panel_rc[0].right, row_y, w1, h1, m->client_w, m->client_h, &m->panel_rc[0]);
        m->panel_vis[1] = true;

        if (m->open_sub[1] >= 0) {
            const MenuItemDef* items2 = NULL; int cnt2 = 0, w2 = 0;
            get_group_items(m->open_sub[1], &items2, &cnt2, &w2);
            int h2 = calc_panel_h(items2, cnt2);
            int row_y2 = m->panel_rc[1].top;
            for (int i = 0; i < cnt1; ++i) {
                if (items1[i].sub_group == m->open_sub[1]) {
                    row_y2 = calc_row_rect(m->panel_rc[1], items1, cnt1, i).top - MENU_PAD_Y;
                    break;
                }
            }
            m->panel_rc[2]  = place_panel(m->panel_rc[1].right, row_y2, w2, h2, m->client_w, m->client_h, &m->panel_rc[1]);
            m->panel_vis[2] = true;
        }
    }
}

void rata_menu_open(RataMenuState* m, int x, int y, int client_w, int client_h) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->open       = true;
    m->root_group = RATA_GRP_ROOT;
    m->anchor_x   = x;
    m->anchor_y   = y;
    m->client_w   = client_w;
    m->client_h   = client_h;
    m->hov_row[0] = 0;
    m->hov_row[1] = -1;
    m->hov_row[2] = -1;
    m->open_sub[0]= RATA_GRP_ORG; /* Open "Organization" directly so navigation feels instant */
    m->open_sub[1]= -1;
    relayout_panels(m);
}

void rata_menu_open_dropdown(RataMenuState* m, int group, RECT anchor, int client_w, int client_h) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->open       = true;
    m->root_group = group;
    m->anchor_x   = anchor.left;
    m->anchor_y   = anchor.bottom + 4;
    m->client_w   = client_w;
    m->client_h   = client_h;
    m->hov_row[0] = -1;
    m->hov_row[1] = -1;
    m->hov_row[2] = -1;
    m->open_sub[0]= -1;
    m->open_sub[1]= -1;
    relayout_panels(m);
}

void rata_menu_close(RataMenuState* m) {
    if (!m) return;
    m->open = false;
    memset(m->panel_vis, 0, sizeof(m->panel_vis));
}

bool rata_menu_on_move(RataMenuState* m, int x, int y) {
    if (!m || !m->open) return false;
    bool changed = false;

    for (int lvl = 2; lvl >= 0; --lvl) {
        if (!m->panel_vis[lvl]) continue;
        int grp = (lvl == 0) ? m->root_group : m->open_sub[lvl - 1];
        const MenuItemDef* items = NULL; int cnt = 0, w = 0;
        get_group_items(grp, &items, &cnt, &w);
        int row = hit_panel_row(m->panel_rc[lvl], items, cnt, x, y);
        if (row >= 0) {
            if (m->hov_row[lvl] != row) {
                m->hov_row[lvl] = row;
                changed = true;
            }
            if (lvl < 2) {
                int sg = items[row].sub_group;
                if (m->open_sub[lvl] != sg) {
                    m->open_sub[lvl] = sg;
                    if (lvl == 0) m->open_sub[1] = -1;
                    m->hov_row[lvl + 1] = -1;
                    if (lvl == 0) m->hov_row[2] = -1;
                    relayout_panels(m);
                    changed = true;
                }
            }
            return changed;
        }
    }
    return changed;
}

RataMenuAction rata_menu_on_click(RataMenuState* m, int x, int y, bool* out_consumed) {
    if (out_consumed) *out_consumed = false;
    if (!m || !m->open) return RATA_ACT_NONE;

    for (int lvl = 2; lvl >= 0; --lvl) {
        if (!m->panel_vis[lvl]) continue;
        POINT pt = { x, y };
        if (!PtInRect(&m->panel_rc[lvl], pt)) continue;

        if (out_consumed) *out_consumed = true;
        int grp = (lvl == 0) ? m->root_group : m->open_sub[lvl - 1];
        const MenuItemDef* items = NULL; int cnt = 0, w = 0;
        get_group_items(grp, &items, &cnt, &w);
        int row = hit_panel_row(m->panel_rc[lvl], items, cnt, x, y);
        if (row >= 0) {
            if (items[row].sub_group >= 0 && lvl < 2) {
                m->open_sub[lvl] = items[row].sub_group;
                if (lvl == 0) m->open_sub[1] = -1;
                relayout_panels(m);
                return RATA_ACT_NONE;
            }
            if (items[row].action != RATA_ACT_NONE) {
                RataMenuAction act = items[row].action;
                rata_menu_close(m);
                return act;
            }
        }
        return RATA_ACT_NONE;
    }

    rata_menu_close(m);
    if (out_consumed) *out_consumed = true;
    return RATA_ACT_NONE;
}

static bool item_is_checked(const MenuItemDef* it, const RataViewConfig* cfg) {
    if (!it || !cfg) return false;
    if (it->action == RATA_ACT_VIEW_DOTS) return cfg->show_dots;
    if (it->action == RATA_ACT_VIEW_GRID) return cfg->show_grid;
    if (it->zoom_pct > 0) {
        int cur_pct = (int)roundf(cfg->zoom * 100.0f);
        return (cur_pct == it->zoom_pct);
    }
    if (it->buf_val > 0)  return (cfg->buffer_samples == it->buf_val);
    if (it->mode_val >= 0) return ((int)cfg->audio_mode == it->mode_val);
    return false;
}

void rata_menu_render(RataMenuState* m, RataSurface* s, const RataViewConfig* cfg, const RataTheme* th, HFONT font) {
    if (!m || !m->open || !s || !th) return;
    int cur_grp[3] = { m->root_group, m->open_sub[0], m->open_sub[1] };

    for (int lvl = 0; lvl < 3; ++lvl) {
        if (!m->panel_vis[lvl]) continue;
        RECT pr = m->panel_rc[lvl];
        const MenuItemDef* items = NULL; int cnt = 0, w = 0;
        get_group_items(cur_grp[lvl], &items, &cnt, &w);

        /* Subtle drop shadow + rounded elevated surface */
        RECT sh = { pr.left + 2, pr.top + 3, pr.right + 4, pr.bottom + 6 };
        rata_fill_round_rect(s, sh, 9.0f, RGB(0, 0, 0), RGB(0, 0, 0), 0.0f);
        rata_fill_round_rect(s, pr, 8.0f, th->bg_surface, th->border, 0.90f);

        for (int i = 0; i < cnt; ++i) {
            RECT rr = calc_row_rect(pr, items, cnt, i);
            if (items[i].is_sep) {
                int sy = (rr.top + rr.bottom) / 2;
                rata_fill_rect(s, (RECT){ pr.left + 10, sy, pr.right - 10, sy + 1 }, th->border, 0.85f);
                continue;
            }

            bool hov = (m->hov_row[lvl] == i) ||
                       (lvl < 2 && items[i].sub_group >= 0 && m->open_sub[lvl] == items[i].sub_group);
            bool chk = item_is_checked(&items[i], cfg);

            if (hov) {
                rata_fill_round_rect(s, rr, 5.0f, th->accent_soft, th->accent, 0.35f);
            }

            COLORREF fg = hov ? th->accent_hi : th->text;
            COLORREF ic = (chk || hov) ? th->accent_hi : th->text_muted;

            if (chk) {
                RECT cr = { rr.left + 6, rr.top, rr.left + 24, rr.bottom };
                rata_draw_svg_icon(s, RATA_ICON_CHECK, cr, 13.0f, th->accent_hi, 1.0f);
            } else if (items[i].has_icon) {
                RECT ir = { rr.left + 6, rr.top, rr.left + 24, rr.bottom };
                rata_draw_svg_icon(s, items[i].icon, ir, 13.5f, ic, 1.0f);
            }

            if (items[i].sub_group >= 0) {
                RECT ar = { rr.right - 20, rr.top, rr.right - 4, rr.bottom };
                rata_draw_svg_icon(s, RATA_ICON_CHEVRON_RIGHT, ar, 13.0f, hov ? th->accent_hi : th->text_muted, 1.0f);
            }

            GdiFlush();
            RECT tr = { rr.left + 28, rr.top, rr.right - 22, rr.bottom };
            rata_draw_text(s->hdc, tr, items[i].label, fg, font, DT_LEFT | DT_VCENTER);
            GdiFlush();
        }
    }
}
