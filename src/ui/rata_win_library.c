/* The Library panel, notes on the map and their editor, and presets: inserting, saving, renaming, deleting. */
#include "ui/rata_win.h"

/* Middle of the map area left visible by the side panels */
void visible_map_center(const RataWinState* ws, int* out_x, int* out_y) {
    RECT vp = get_canvas_vp(ws);
    int l = vp.left, r = vp.right;
    if (ws->left_open && !IsRectEmpty(&ws->r_bus_panel)) l = ws->r_bus_panel.right;
    if (get_active_insp_node(ws) >= 0 && !IsRectEmpty(&ws->r_insp_panel)) r = ws->r_insp_panel.left;
    if (r - l < 80) { l = vp.left; r = vp.right; }
    *out_x = (l + r) / 2;
    *out_y = (vp.top + vp.bottom) / 2;
}

void render_library(RataWinState* ws, const RataTheme* th) {
    ws->lib.open = ws->left_open;
    if (!ws->menu.open) ws->lib.ctx_item = -1;
    if (!ws->left_open) ws->lib.search_focus = false;
    RECT r = { 0, RATA_TB_H, RATA_LEFT_W, ws->h - RATA_SB_H };
    RataLibFonts f = { ws->f_title, ws->f_bold, ws->f_reg, ws->f_sm, ws->f_xs };
    rata_library_render(&ws->lib, &ws->surf, r, ws->app, th, &f, (POINT){ ws->mouse_x, ws->mouse_y });
    ws->r_bus_panel = ws->lib.r_panel;
}

/* Apps and windows come and go: polled while the library shows them */
bool lib_poll_sources(HWND hwnd, RataWinState* ws, bool now) {
    if (!ws->left_open || !rata_library_shows_sources(&ws->lib)) return false;
    DWORD t = GetTickCount();
    if (!now && (uint32_t)(t - ws->last_apps_poll) < 1500u) return false;
    ws->last_apps_poll = t;
    start_async_dev_enum(hwnd, ws, RATA_ENUM_SOURCES);   /* RATA_MSG_DEV_READY shows them */
    return false;
}

/* A library entry made into its node at (sx, sy). Device entries are found again by id, so a
   device list that changed meanwhile still adds the device that was picked. */
void lib_add_item(HWND hwnd, RataWinState* ws, const RataLibItem* it, int sx, int sy) {
    RataAppState* st = ws->app;
    RataMenuResult res = it->act;
    if (it->dev_id[0]) {
        int found = -1;
        const RataDeviceList* d = &st->devs;
        switch (res.action) {
        case RATA_ACT_ADD_INPUT:
            for (uint32_t i = 0; i < d->num_inputs; ++i) if (wcscmp(d->inputs[i].id, it->dev_id) == 0) { found = (int)i; break; }
            break;
        case RATA_ACT_ADD_OUTPUT:
        case RATA_ACT_ADD_LOOPBACK_DEV:
            for (uint32_t i = 0; i < d->num_outputs; ++i) if (wcscmp(d->outputs[i].id, it->dev_id) == 0) { found = (int)i; break; }
            break;
        case RATA_ACT_ADD_APP:
            for (uint32_t i = 0; i < d->num_apps; ++i) {
                wchar_t key[256];
                swprintf(key, 256, L"APP:%ls", d->apps[i].exe);
                if (_wcsicmp(key, it->dev_id) == 0) { found = (int)i; break; }
            }
            break;
        case RATA_ACT_ADD_SCREEN:
            for (uint32_t i = 0; i < d->num_screens; ++i) if (_wcsicmp(d->screens[i].id, it->dev_id) == 0) { found = (int)i; break; }
            break;
        default:
            found = res.param;
            break;
        }
        if (found < 0) {
            set_toast(ws, L"That source is no longer available", 2000);
            InvalidateRect(hwnd, NULL, FALSE);
            return;
        }
        res.param = found;
    }
    ws->ctx_menu_x   = sx;
    ws->ctx_menu_y   = sy;
    ws->replace_node = -1;
    apply_menu_action(hwnd, ws, res, it->ctx_idx);
    InvalidateRect(hwnd, NULL, FALSE);
}

static const char* lib_kind_label(RataNodeKind k, int proc_type) {
    if (k == RATA_NODE_AUDIO_PROC && rata_aproc_is_analyzer(proc_type)) return "AUDIO ANALYZER";
    if (k == RATA_NODE_VIDEO_PROC && rata_vproc_is_analyzer(proc_type)) return "VIDEO ANALYZER";
    switch (k) {
    case RATA_NODE_INPUT:      return "INPUT";
    case RATA_NODE_LOOPBACK:   return "LOOPBACK";
    case RATA_NODE_APP:        return "APP";
    case RATA_NODE_BUS:        return "APP BUS";
    case RATA_NODE_OUTPUT:     return "OUTPUT";
    case RATA_NODE_SCREEN:     return "SCREEN";
    case RATA_NODE_LAYOUT:     return "LAYOUT";
    case RATA_NODE_AUDIO_PROC: return "AUDIO PROCESSOR";
    case RATA_NODE_VIDEO_PROC: return "VIDEO PROCESSOR";
    case RATA_NODE_AUDIO_ENC:  return "AUDIO ENCODER";
    case RATA_NODE_VIDEO_ENC:  return "VIDEO ENCODER";
    case RATA_NODE_IMAGE_ENC:  return "IMAGE ENCODER";
    case RATA_NODE_EXPORT:     return "FILE EXPORT";
    case RATA_NODE_STREAM:     return "STREAM EXPORT";
    case RATA_NODE_VOICE:      return "GROUP VOICE";
    default:                   return "PRESET";
    }
}

/* Left click in the library; false when pt is not on it */
bool lib_lbutton(HWND hwnd, RataWinState* ws, POINT pt) {
    RataLibrary* lib = &ws->lib;
    if (!ws->left_open || !PtInRect(&lib->r_panel, pt)) {
        if (lib->search_focus) { lib->search_focus = false; InvalidateRect(hwnd, NULL, FALSE); }
        return false;
    }
    InvalidateRect(hwnd, NULL, FALSE);
    if (PtInRect(&lib->r_close, pt)) {
        ws->left_open = false;
        lib->search_focus = false;
        return true;
    }
    if (PtInRect(&lib->r_search_clear, pt)) {
        lib->search[0] = L'\0';
        rata_te_reset(&lib->search_te, false);
        lib->search_focus = true;
        return true;
    }
    if (PtInRect(&lib->r_search, pt)) {
        bool was = lib->search_focus;
        lib->search_focus = true;
        rata_te_mouse_down(&lib->search_te, ws->surf.hdc, pt.x, was && (GetKeyState(VK_SHIFT) & 0x8000) != 0, false);
        SetCapture(hwnd);
        lib_poll_sources(hwnd, ws, true);
        return true;
    }
    lib->search_focus = false;
    for (int t = 0; t < RATA_LIB_SECTION_COUNT; ++t) {
        if (!PtInRect(&lib->r_tabs[t], pt)) continue;
        lib->section   = t;
        lib->search[0] = L'\0';
        rata_te_reset(&lib->search_te, false);
        if (t == RATA_LIB_PRESETS) rata_preset_refresh();
        lib_poll_sources(hwnd, ws, true);
        return true;
    }
    int g = rata_library_header_at(lib, pt);
    if (g >= 0) {
        rata_library_toggle_group(lib, g);
        return true;
    }
    const RataLibItem* it = rata_library_item_at(lib, pt);
    if (!it) return true;
    if (it->action_row) {
        int cx, cy;
        visible_map_center(ws, &cx, &cy);
        lib_add_item(hwnd, ws, it, cx, cy);
        return true;
    }
    ws->panel_drag_item    = *it;
    ws->panel_drag_pending = true;
    ws->panel_dragging     = false;
    ws->panel_drag_start_x = pt.x;
    ws->panel_drag_start_y = pt.y;
    SetCapture(hwnd);
    return true;
}

bool lib_rbutton(HWND hwnd, RataWinState* ws, POINT pt) {
    RataLibrary* lib = &ws->lib;
    if (!ws->left_open || !PtInRect(&lib->r_panel, pt)) return false;
    const RataLibItem* it = rata_library_item_at(lib, pt);
    if (it && !it->action_row && it->ctx != RATA_LIB_CTX_NONE) {
        int grp = (it->ctx == RATA_LIB_CTX_BUS) ? RATA_GRP_BUS_CTX : (it->ctx == RATA_LIB_CTX_LAYOUT) ? RATA_GRP_LAYOUT_CTX : RATA_GRP_PRESET_CTX;
        lib->ctx_item = (int)(it - lib->items);
        rata_menu_open_ctx(&ws->menu, grp, it->ctx_idx, pt.x, pt.y, ws->w, ws->h - RATA_SB_H, ws->app);
    }
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

void render_drag_ghost(RataWinState* ws, const RataTheme* th) {
    if (!ws->panel_dragging) return;
    RataSurface* s = &ws->surf;
    const RataLibItem* it = &ws->panel_drag_item;
    const int gw = 168, gh = 68;
    int gx = ws->mouse_x - gw / 2;
    int gy = ws->mouse_y - gh / 2;
    RECT rc = { gx, gy, gx + gw, gy + gh };
    rata_draw_soft_shadow(s, rc, 9.0f, 14.0f, 4.0f, 0.45f);
    rata_fill_round_rect(s, rc, 9.0f, th->accent_soft, th->accent_hi, 0.92f);
    RECT ir = { rc.left + 10, rc.top + 10, rc.left + 30, rc.top + 30 };
    rata_draw_svg_icon(s, it->icon, ir, 16.0f, it->col, 1.0f);
    GdiFlush();
    rata_draw_text_utf8(s->hdc, (RECT){ ir.right + 4, rc.top + 10, rc.right - 10, rc.top + 30 },
                        lib_kind_label(it->kind, (int)it->act.param), it->col, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text_utf8(s->hdc, (RECT){ rc.left + 10, rc.top + 34, rc.right - 10, rc.bottom - 8 },
                        it->name, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    GdiFlush();
}

/* ---- Notes ---------------------------------------------------------------------------------- */

int notes_selected_count(const RataWinState* ws) {
    int c = 0;
    for (int n = 0; n < rata_top.notes; ++n) if (ws->app->notes[n].used && ws->sel_notes[n]) c++;
    return c;
}

void note_editor_open(RataWinState* ws, int note, bool is_new) {
    if (note < 0 || note >= RATA_MAX_NOTES || !ws->app->notes[note].used) return;
    const RataNote* n = &ws->app->notes[note];
    ws->note_edit     = note;
    ws->note_new      = is_new;
    ws->note_color    = n->color;
    ws->note_buf[0]   = L'\0';
    ws->note_title[0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, n->text, -1, ws->note_buf, RATA_NOTE_TEXT);
    MultiByteToWideChar(CP_UTF8, 0, n->title, -1, ws->note_title, RATA_NOTE_TITLE);
    ws->note_buf[RATA_NOTE_TEXT - 1]    = L'\0';
    ws->note_title[RATA_NOTE_TITLE - 1] = L'\0';
    rata_te_bind(&ws->note_te, ws->note_buf, RATA_NOTE_TEXT, true);
    rata_te_bind(&ws->note_title_te, ws->note_title, RATA_NOTE_TITLE, false);
    ws->note_focus     = 0;
    ws->note_mouse_sel = false;
    ws->note_scroll    = 0;
    ws->modal_mode     = MODAL_NOTE;
}

/* A new note of (kind, node, key) or a map note at screen (sx, sy), opened for writing */
void note_add(RataWinState* ws, int kind, int node, const char* key, int sx, int sy) {
    RataAppState* st = ws->app;
    int slot = rata_take_note_slot(st);
    if (slot < 0) { set_toast(ws, L"Maximum number of notes reached", 2000); return; }
    RataNote* n = &st->notes[slot];
    memset(n, 0, sizeof(*n));
    n->used = true;
    n->kind = (uint8_t)kind;
    n->node = node;
    n->w = 200.0f;
    n->h = 130.0f;
    /* Same color as the notes already on that node / setting, else the next one around */
    int first = (kind == RATA_NOTE_MAP) ? -1 : rata_notes_first(st, kind, node, key);
    if (first >= 0 && first != slot) n->color = st->notes[first].color;
    else {
        int used = 0;
        for (int i = 0; i < rata_top.notes; ++i) if (i != slot && st->notes[i].used) used++;
        n->color = (uint8_t)(used % RATA_NOTE_COLORS);
    }
    if (key) snprintf(n->key, sizeof(n->key), "%s", key);
    if (kind == RATA_NOTE_MAP) {
        RECT vp = get_canvas_vp(ws);
        float wx = 0.0f, wy = 0.0f;
        rata_canvas_screen_to_world(&st->cfg, vp, (float)sx, (float)sy, &wx, &wy);
        n->x = wx;
        n->y = wy;
        if (st->map_scope) {
            /* inside a variant: the note belongs to the shown position */
            n->variant = st->map_scope;
            n->vpos    = st->variants[st->map_scope - 1].active;
        }
    } else if (kind == RATA_NOTE_NODE) {
        ws->notes_ui.open_node = node;
    } else {
        ws->notes_ui.open_param_node = node;
        snprintf(ws->notes_ui.open_param_key, sizeof(ws->notes_ui.open_param_key), "%s", key ? key : "");
    }
    note_editor_open(ws, slot, true);
}

void note_delete(RataWinState* ws, int note) {
    RataAppState* st = ws->app;
    if (note < 0 || note >= RATA_MAX_NOTES || !st->notes[note].used) return;
    RataNote* n = &st->notes[note];
    int kind = n->kind, node = n->node;
    char key[RATA_NOTE_KEY];
    snprintf(key, sizeof(key), "%s", n->key);
    n->used = false;
    ws->sel_notes[note] = false;
    if (kind == RATA_NOTE_NODE && ws->notes_ui.open_node == node && rata_notes_count(st, kind, node, NULL) == 0) ws->notes_ui.open_node = -1;
    if (kind == RATA_NOTE_PARAM && ws->notes_ui.open_param_node == node && rata_notes_count(st, kind, node, key) == 0) ws->notes_ui.open_param_node = -1;
    rata_config_save(st);
}

static void note_editor_close(RataWinState* ws, bool save) {
    RataAppState* st = ws->app;
    int ni = ws->note_edit;
    ws->modal_mode = MODAL_NONE;
    ws->note_edit  = -1;
    if (ni < 0 || ni >= RATA_MAX_NOTES || !st->notes[ni].used) return;
    RataNote* n = &st->notes[ni];
    if (!save) {
        if (ws->note_new) note_delete(ws, ni);
        return;
    }
    /* Trailing blank lines dropped; the text kept whole up to what the note holds */
    size_t len = wcslen(ws->note_buf);
    while (len > 0 && (ws->note_buf[len - 1] == L'\n' || ws->note_buf[len - 1] == L' ')) ws->note_buf[--len] = L'\0';
    size_t tl = wcslen(ws->note_title);
    while (tl > 0 && ws->note_title[tl - 1] == L' ') ws->note_title[--tl] = L'\0';
    const wchar_t* tp = ws->note_title;
    while (*tp == L' ') { ++tp; --tl; }
    if (len == 0 && tl == 0 && ws->note_new && n->kind != RATA_NOTE_MAP) {
        note_delete(ws, ni);
        return;
    }
    int bytes = WideCharToMultiByte(CP_UTF8, 0, ws->note_buf, (int)len, n->text, RATA_NOTE_TEXT - 1, NULL, NULL);
    if (bytes < 0) bytes = 0;
    n->text[bytes] = '\0';
    bytes = WideCharToMultiByte(CP_UTF8, 0, tp, (int)tl, n->title, RATA_NOTE_TITLE - 1, NULL, NULL);
    if (bytes < 0) bytes = 0;
    n->title[bytes] = '\0';
    n->color = (uint8_t)ws->note_color;
    rata_config_save(st);
}

/* Room for text: the note keeps its text and title as UTF-8 */
static bool note_room_text(void* ctx, const wchar_t* t) {
    (void)ctx;
    return WideCharToMultiByte(CP_UTF8, 0, t, -1, NULL, 0, NULL, NULL) - 1 <= RATA_NOTE_TEXT - 1;
}
static bool note_room_title(void* ctx, const wchar_t* t) {
    (void)ctx;
    return WideCharToMultiByte(CP_UTF8, 0, t, -1, NULL, 0, NULL, NULL) - 1 <= RATA_NOTE_TITLE - 1;
}
static const RataTeRules g_note_text_rules  = { NULL, note_room_text, NULL };
static const RataTeRules g_note_title_rules = { NULL, note_room_title, NULL };

/* Wrapped lines of the note text: starts[i] is the first character of line i */
static int note_layout(HDC hdc, HFONT f, const wchar_t* t, int width, int* starts, int max_lines) {
    HGDIOBJ of = SelectObject(hdc, f);
    int n = 0, s = 0, len = (int)wcslen(t);
    for (;;) {
        if (n >= max_lines) break;
        starts[n++] = s;
        int e = s;
        while (e < len && t[e] != L'\n') ++e;
        int seg = e - s;
        int fit = seg;
        SIZE sz;
        if (seg > 0) GetTextExtentExPointW(hdc, t + s, seg, width, &fit, NULL, &sz);
        if (fit >= seg) {
            if (e >= len) break;
            s = e + 1;           /* past the line break */
            continue;
        }
        if (fit < 1) fit = 1;
        int brk = -1;
        for (int k = s + fit; k > s; --k) if (t[k - 1] == L' ') { brk = k; break; }
        s = (brk > s) ? brk : s + fit;
    }
    SelectObject(hdc, of);
    return n;
}

static int note_line_of(const int* starts, int n, int caret) {
    int l = 0;
    for (int i = 0; i < n; ++i) if (starts[i] <= caret) l = i;
    return l;
}

static int note_text_w(HDC hdc, HFONT f, const wchar_t* t, int n) {
    if (n <= 0) return 0;
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, t, n, &sz);
    SelectObject(hdc, of);
    return (int)sz.cx;
}

/* Character of line `l` nearest to x (relative to the text left) */
static int note_hit_line(HDC hdc, HFONT f, const wchar_t* t, const int* starts, int n, int l, int x) {
    int len = (int)wcslen(t);
    int s = starts[l];
    int e = (l + 1 < n) ? starts[l + 1] : len;
    if (e > s && (t[e - 1] == L'\n' || (l + 1 < n && t[e - 1] == L' '))) --e;
    int best = s, best_d = 1 << 30;
    for (int k = s; k <= e; ++k) {
        int d = abs(note_text_w(hdc, f, t + s, k - s) - x);
        if (d < best_d) { best_d = d; best = k; }
    }
    return best;
}

#define NOTE_ED_W   460
#define NOTE_ED_H   372
#define NOTE_MAX_LINES 160
#define NOTE_INK    RGB(40, 34, 20)
#define NOTE_SOFT   RGB(120, 108, 80)
#define NOTE_SEL    RGB(40, 100, 230)   /* selection on paper: the accent vanishes on yellow */

static void note_editor_rects(RataWinState* ws) {
    int mx = (ws->w - NOTE_ED_W) / 2, my = (ws->h - NOTE_ED_H) / 2;
    ws->r_modal_box    = (RECT){ mx, my, mx + NOTE_ED_W, my + NOTE_ED_H };
    ws->r_modal_input  = (RECT){ mx + 18, my + 50, mx + NOTE_ED_W - 18, my + NOTE_ED_H - 60 };
    ws->r_note_title   = (RECT){ ws->r_modal_input.left + 14, ws->r_modal_input.top + 16,
                                 ws->r_modal_input.right - 14, ws->r_modal_input.top + 44 };
    ws->r_modal_cancel = (RECT){ mx + NOTE_ED_W - 248, my + NOTE_ED_H - 44, mx + NOTE_ED_W - 140, my + NOTE_ED_H - 16 };
    ws->r_modal_ok     = (RECT){ mx + NOTE_ED_W - 130, my + NOTE_ED_H - 44, mx + NOTE_ED_W - 18, my + NOTE_ED_H - 16 };
    for (int c = 0; c < RATA_NOTE_COLORS; ++c) {
        int x = mx + 18 + c * 28;
        ws->r_note_sw[c] = (RECT){ x, my + NOTE_ED_H - 42, x + 22, my + NOTE_ED_H - 20 };
    }
}

/* The text area of the editor (below the title) */
static RECT note_text_rect(const RataWinState* ws) {
    RECT tr = ws->r_modal_input;
    return (RECT){ tr.left + 14, ws->r_note_title.bottom + 8, tr.right - 14, tr.bottom - 26 };
}

static int note_line_h(HDC hdc, HFONT f) {
    HGDIOBJ of = SelectObject(hdc, f);
    TEXTMETRICW tm;
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, of);
    return (int)tm.tmHeight + 2;
}

/* End of line l without its line break / wrapping space */
static int note_line_end(const wchar_t* t, const int* starts, int n, int l) {
    int len = (int)wcslen(t);
    int e = (l + 1 < n) ? starts[l + 1] : len;
    if (e > starts[l] && l + 1 < n && (t[e - 1] == L'\n' || t[e - 1] == L' ')) --e;
    return e;
}

void render_note_editor(RataWinState* ws, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    const RataAppState* st = ws->app;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    bool dark = (st->cfg.theme == RATA_THEME_DARK);
    rata_fill_rect(s, (RECT){ 0, RATA_TB_H, ws->w, ws->h - RATA_SB_H }, RGB(0, 0, 0), dark ? 0.45f : 0.25f);
    note_editor_rects(ws);
    rata_draw_soft_shadow(s, ws->r_modal_box, 10.0f, 18.0f, 6.0f, dark ? 0.50f : 0.22f);
    rata_fill_round_rect(s, ws->r_modal_box, 10.0f, th->bg_surface, th->border, 0.95f);

    /* The note itself: square paper of its color, adhesive strip on top */
    COLORREF paper = rata_note_color(ws->note_color);
    RECT tr = ws->r_modal_input;
    rata_draw_soft_shadow(s, tr, 1.0f, 8.0f, 3.0f, dark ? 0.35f : 0.15f);
    rata_fill_rect(s, tr, paper, 1.0f);
    rata_fill_rect(s, (RECT){ tr.left, tr.top, tr.right, tr.top + 9 },
                   RGB(GetRValue(paper) * 94 / 100, GetGValue(paper) * 94 / 100, GetBValue(paper) * 94 / 100), 1.0f);
    RECT tl = ws->r_note_title;
    rata_fill_rect(s, (RECT){ tl.left, tl.bottom + 1, tl.right, tl.bottom + 2 }, NOTE_SOFT, ws->note_focus == 1 ? 0.75f : 0.30f);

    for (int c = 0; c < RATA_NOTE_COLORS; ++c) {
        RECT r = ws->r_note_sw[c];
        bool on = (c == ws->note_color), hv = PtInRect(&r, mpt);
        if (on) rata_fill_round_rect(s, (RECT){ r.left - 3, r.top - 3, r.right + 3, r.bottom + 3 }, 7.0f, th->accent, th->accent, 0.0f);
        rata_fill_round_rect(s, r, 5.0f, rata_note_color(c), hv ? th->text : th->border_strong, hv ? 1.2f : 0.6f);
    }
    bool hc = PtInRect(&ws->r_modal_cancel, mpt), ho = PtInRect(&ws->r_modal_ok, mpt);
    rata_fill_round_rect(s, ws->r_modal_cancel, 6.0f, hc ? th->bg_hover : th->bg_chrome, th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_modal_ok,     6.0f, ho ? th->accent_hi : th->accent, th->accent, 0.0f);

    /* Header */
    wchar_t title[160] = L"Note";
    if (ws->note_edit >= 0 && ws->note_edit < RATA_MAX_NOTES) {
        const RataNote* n = &st->notes[ws->note_edit];
        wchar_t w[96] = L"";
        if (n->kind == RATA_NOTE_MAP) {
            wcscpy(title, L"Map note");
        } else if (n->kind == RATA_NOTE_NODE && n->node >= 0 && n->node < RATA_MAX_NODES) {
            MultiByteToWideChar(CP_UTF8, 0, st->nodes[n->node].name, -1, w, 96);
            swprintf(title, 160, L"Node note · %ls", w);
        } else {
            MultiByteToWideChar(CP_UTF8, 0, rata_note_key_label(n->key), -1, w, 96);
            swprintf(title, 160, L"Note · %ls", w);
        }
    }
    GdiFlush();
    int mx = ws->r_modal_box.left, my = ws->r_modal_box.top;
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 12, mx + NOTE_ED_W - 18, my + 40 }, title, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 12, mx + NOTE_ED_W - 18, my + 40 }, L"Tab: title / text · Ctrl+Enter to save",
                   th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_cancel, L"Cancel", th->text_soft, ws->f_reg, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_ok, L"Save", th->accent_text, ws->f_bold, DT_CENTER | DT_VCENTER);

    /* Title field */
    if (!ws->note_title[0]) {
        rata_draw_text(s->hdc, tl, L"Title (optional)", NOTE_SOFT, ws->f_note_title, DT_LEFT | DT_VCENTER);
    }
    {
        RataTeStyle ts = { 0 };
        ts.font      = ws->f_note_title;
        ts.text      = NOTE_INK;
        ts.sel_bg    = NOTE_SEL;
        ts.sel_alpha = 0.32f;
        ts.caret     = NOTE_INK;
        ts.focused   = (ws->note_focus == 1);
        rata_te_draw_line(&ws->note_title_te, s, (RECT){ tl.left - 8, tl.top, tl.right + 8, tl.bottom }, &ts);
    }

    /* Text, wrapped by hand so the caret and the selection can be placed */
    static int starts[NOTE_MAX_LINES];
    RECT in = note_text_rect(ws);
    HFONT f = ws->f_note;
    int n = note_layout(s->hdc, f, ws->note_buf, in.right - in.left, starts, NOTE_MAX_LINES);
    int lh = note_line_h(s->hdc, f);
    int vis = (in.bottom - in.top) / lh;
    if (vis < 1) vis = 1;
    RataTextEdit* te = &ws->note_te;
    int cl = note_line_of(starts, n, te->caret);
    if (cl < ws->note_scroll) ws->note_scroll = cl;
    if (cl >= ws->note_scroll + vis) ws->note_scroll = cl - vis + 1;
    if (ws->note_scroll > n - 1) ws->note_scroll = (n > 0) ? n - 1 : 0;
    if (ws->note_scroll < 0) ws->note_scroll = 0;
    int len = (int)wcslen(ws->note_buf);
    if (len == 0) {
        rata_draw_text(s->hdc, (RECT){ in.left, in.top, in.right, in.top + lh }, L"Why this setup, what to remember…",
                       NOTE_SOFT, f, DT_LEFT | DT_TOP);
    }
    int sa, sb;
    rata_te_sel(te, &sa, &sb);
    bool focus_text = (ws->note_focus == 0);
    if (focus_text && sb > sa) {
        GdiFlush();
        for (int l = ws->note_scroll; l < n && l < ws->note_scroll + vis; ++l) {
            int a = starts[l], e = note_line_end(ws->note_buf, starts, n, l);
            int next = (l + 1 < n) ? starts[l + 1] : len;
            int s0 = sa > a ? sa : a, s1 = sb < e ? sb : e;
            bool past = (sb > e && sa < next && next > e);   /* the line break is selected too */
            if (s1 < s0 && !past) continue;
            if (s1 < s0) s1 = s0 = e;
            int x0 = in.left + note_text_w(s->hdc, f, ws->note_buf + a, s0 - a);
            int x1 = in.left + note_text_w(s->hdc, f, ws->note_buf + a, s1 - a) + (past ? 5 : 0);
            int y = in.top + (l - ws->note_scroll) * lh;
            if (x1 > x0) rata_fill_rect(s, (RECT){ x0, y, x1, y + lh }, NOTE_SEL, 0.32f);
        }
    }
    GdiFlush();
    for (int l = ws->note_scroll; l < n && l < ws->note_scroll + vis; ++l) {
        int a = starts[l], b = (l + 1 < n) ? starts[l + 1] : len;
        while (b > a && ws->note_buf[b - 1] == L'\n') --b;
        if (b <= a) continue;
        int y = in.top + (l - ws->note_scroll) * lh;
        HGDIOBJ of = SelectObject(s->hdc, f);
        SetBkMode(s->hdc, TRANSPARENT);
        SetTextColor(s->hdc, NOTE_INK);
        RECT clip = { in.left - 2, in.top, in.right + 4, in.bottom };
        rata_text_out(s->hdc, in.left, y, &clip, ws->note_buf + a, b - a);
        SelectObject(s->hdc, of);
    }
    GdiFlush();
    if (focus_text && sb == sa && ((GetTickCount() / 500u) & 1u) == 0u) {
        int cx = in.left + note_text_w(s->hdc, f, ws->note_buf + starts[cl], te->caret - starts[cl]);
        int cy = in.top + (cl - ws->note_scroll) * lh;
        rata_fill_rect(s, (RECT){ cx, cy + 1, cx + 2, cy + lh - 1 }, NOTE_INK, 1.0f);
    }
    wchar_t cnt[32];
    int bytes = WideCharToMultiByte(CP_UTF8, 0, ws->note_buf, -1, NULL, 0, NULL, NULL) - 1;
    swprintf(cnt, 32, L"%d / %d", bytes, RATA_NOTE_TEXT - 1);
    rata_draw_text(s->hdc, (RECT){ tr.left, tr.bottom - 22, tr.right - 10, tr.bottom - 4 },
                   cnt, NOTE_SOFT, ws->f_sm, DT_RIGHT | DT_VCENTER);
    GdiFlush();
}

/* Caret moves by line: dir 2 up, 3 down, 4 line start, 5 line end. Returns false when Up
   leaves the first line (the title is above). */
static bool note_move_caret(RataWinState* ws, int dir, bool extend) {
    RataTextEdit* te = &ws->note_te;
    int len = (int)wcslen(ws->note_buf);
    static int starts[NOTE_MAX_LINES];
    RECT in = note_text_rect(ws);
    HDC hdc = ws->surf.hdc;
    HFONT f = ws->f_note;
    int n = note_layout(hdc, f, ws->note_buf, in.right - in.left, starts, NOTE_MAX_LINES);
    int cl = note_line_of(starts, n, te->caret);
    if (dir == 4) { rata_te_move(te, starts[cl], extend); return true; }
    if (dir == 5) { rata_te_move(te, note_line_end(ws->note_buf, starts, n, cl), extend); return true; }
    int x = note_text_w(hdc, f, ws->note_buf + starts[cl], te->caret - starts[cl]);
    int tl = cl + (dir == 3 ? 1 : -1);
    if (tl < 0) {
        if (!extend) return false;
        rata_te_move(te, 0, true);
        return true;
    }
    if (tl >= n) { rata_te_move(te, len, extend); return true; }
    rata_te_move(te, note_hit_line(hdc, f, ws->note_buf, starts, n, tl, x), extend);
    return true;
}

/* Character of the text under pt */
static int note_hit_point(RataWinState* ws, POINT pt) {
    static int starts[NOTE_MAX_LINES];
    RECT in = note_text_rect(ws);
    HDC hdc = ws->surf.hdc;
    HFONT f = ws->f_note;
    int n = note_layout(hdc, f, ws->note_buf, in.right - in.left, starts, NOTE_MAX_LINES);
    int lh = note_line_h(hdc, f);
    int dy = pt.y - in.top;
    int l = ws->note_scroll + (dy < 0 ? -1 : dy / lh);
    if (l < 0) return 0;
    if (l >= n) return (int)wcslen(ws->note_buf);
    return note_hit_line(hdc, f, ws->note_buf, starts, n, l, pt.x - in.left);
}

/* Keys of the note editor (WM_KEYDOWN); true when used */
bool note_editor_key(HWND hwnd, RataWinState* ws, WPARAM vk) {
    bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (vk == VK_ESCAPE) {
        note_editor_close(ws, false);
    } else if (vk == VK_TAB) {
        ws->note_focus ^= 1;
    } else if (ws->note_focus == 1) {
        if (vk == VK_DOWN) ws->note_focus = 0;
        else if (!rata_te_key(&ws->note_title_te, hwnd, (UINT)vk, &g_note_title_rules, NULL)) return false;
    } else {
        switch (vk) {
        case VK_UP:   if (!note_move_caret(ws, 2, shift)) ws->note_focus = 1; break;
        case VK_DOWN: note_move_caret(ws, 3, shift); break;
        case VK_HOME: if (ctrl) rata_te_key(&ws->note_te, hwnd, (UINT)vk, &g_note_text_rules, NULL); else note_move_caret(ws, 4, shift); break;
        case VK_END:  if (ctrl) rata_te_key(&ws->note_te, hwnd, (UINT)vk, &g_note_text_rules, NULL); else note_move_caret(ws, 5, shift); break;
        default:
            if (!rata_te_key(&ws->note_te, hwnd, (UINT)vk, &g_note_text_rules, NULL)) return false;
        }
    }
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

/* Characters of the note editor (WM_CHAR) */
void note_editor_char(HWND hwnd, RataWinState* ws, wchar_t ch) {
    if (ch == L'\n') {                      /* Ctrl+Enter */
        note_editor_close(ws, true);
    } else if (ws->note_focus == 1) {
        if (ch == L'\r') ws->note_focus = 0;   /* Enter in the title: on to the text */
        else rata_te_char(&ws->note_title_te, ch, &g_note_title_rules);
    } else {
        rata_te_char(&ws->note_te, ch, &g_note_text_rules);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

void note_editor_click(HWND hwnd, RataWinState* ws, POINT pt, bool dbl) {
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (PtInRect(&ws->r_modal_ok, pt))          note_editor_close(ws, true);
    else if (PtInRect(&ws->r_modal_cancel, pt)) note_editor_close(ws, false);
    else if (PtInRect(&ws->r_note_title, pt)) {
        bool was = (ws->note_focus == 1);
        ws->note_focus = 1;
        rata_te_mouse_down(&ws->note_title_te, ws->surf.hdc, pt.x, shift && was, dbl);
        if (!dbl) SetCapture(hwnd);
    } else if (PtInRect(&ws->r_modal_input, pt)) {
        bool was = (ws->note_focus == 0);
        ws->note_focus = 0;
        int p = note_hit_point(ws, pt);
        if (dbl) {
            rata_te_select_word(&ws->note_te, p);
        } else {
            rata_te_move(&ws->note_te, p, shift && was);
            ws->note_mouse_sel = true;
            SetCapture(hwnd);
        }
    } else {
        for (int c = 0; c < RATA_NOTE_COLORS; ++c) if (PtInRect(&ws->r_note_sw[c], pt)) ws->note_color = c;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Mouse selection in the text fields: drag (true when one is selecting) and release */
bool text_fields_drag(RataWinState* ws, int x, int y) {
    HDC hdc = ws->surf.hdc;
    if (ws->modal_mode == MODAL_NOTE) {
        if (ws->note_title_te.mouse_sel) { rata_te_mouse_move(&ws->note_title_te, hdc, x); return true; }
        if (ws->note_mouse_sel) { rata_te_move(&ws->note_te, note_hit_point(ws, (POINT){ x, y }), true); return true; }
        return false;
    }
    if (ws->modal_mode != MODAL_NONE) {
        if (ws->modal_te.mouse_sel) { rata_te_mouse_move(&ws->modal_te, hdc, x); return true; }
        return false;
    }
    if (ws->lib.search_te.mouse_sel) { rata_te_mouse_move(&ws->lib.search_te, hdc, x); return true; }
    return false;
}

bool text_fields_release(HWND hwnd, RataWinState* ws) {
    bool any = ws->note_title_te.mouse_sel || ws->note_mouse_sel || ws->modal_te.mouse_sel || ws->lib.search_te.mouse_sel;
    ws->note_title_te.mouse_sel = false;
    ws->note_mouse_sel          = false;
    ws->modal_te.mouse_sel      = false;
    ws->lib.search_te.mouse_sel = false;
    if (any) {
        release_mouse(ws);
        InvalidateRect(hwnd, NULL, FALSE);
    }
    return any;
}

/* Opens a web link of a note in the browser (only http / https addresses are ever detected) */
static void note_open_link(HWND hwnd, RataWinState* ws, const RataNoteHit* h) {
    if (h->note < 0 || h->note >= RATA_MAX_NOTES || !ws->app->notes[h->note].used) return;
    wchar_t t[RATA_NOTE_TEXT];
    t[0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, ws->app->notes[h->note].text, -1, t, RATA_NOTE_TEXT);
    int tl = (int)wcslen(t);
    if (h->off < 0 || h->off >= tl) return;
    /* The whole link the clicked piece belongs to */
    int a = h->off;
    while (a > 0 && rata_note_link_len(t, a) == 0) --a;
    int ll = rata_note_link_len(t, a);
    if (ll <= 0 || a + ll < h->off) return;
    wchar_t url[RATA_NOTE_TEXT + 16];
    int k = 0;
    if (towlower(t[a]) == L'w') { wcscpy(url, L"https://"); k = 8; }
    memcpy(url + k, t + a, (size_t)ll * sizeof(wchar_t));
    url[k + ll] = L'\0';
    ShellExecuteW(hwnd, L"open", url, NULL, NULL, SW_SHOWNORMAL);
}
NoteHookCtx g_note_hook;
bool        g_note_right;   /* the next label is a setting's too, though at the right edge */

void note_text_hook(void* ctx, HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT f, UINT fmt) {
    NoteHookCtx* c = (NoteHookCtx*)ctx;
    RataNotesUi* ui = &c->ws->notes_ui;
    if (!g_note_right) {
        if (fmt & (DT_CENTER | DT_RIGHT)) return;
        if (r.left < ui->insp_left + 8 || r.left > ui->insp_left + 16) return;
    }
    bool is_title = (col == c->title);
    if (col != c->soft && col != c->muted && !is_title) return;
    size_t n = wcslen(txt);
    if (n < 2 || n > 40) return;
    for (size_t i = 0; i < n; ++i) if (iswdigit(txt[i]) || txt[i] == L'%') return;
    if (ui->n_anchors >= RATA_NOTE_MAX_ANCHORS) return;
    char key[RATA_NOTE_KEY];
    int off = 0;
    if (is_title) { key[0] = '#'; key[1] = ' '; off = 2; }
    int b = WideCharToMultiByte(CP_UTF8, 0, txt, (int)n, key + off, RATA_NOTE_KEY - 1 - off, NULL, NULL);
    if (b <= 0) return;
    key[off + b] = '\0';
    if (rata_notes_anchor_find(ui, key)) return;
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, txt, (int)n, &sz);
    SelectObject(hdc, of);
    int top = (fmt & DT_VCENTER) ? (r.top + r.bottom - (int)sz.cy) / 2 : r.top;
    if (fmt & DT_RIGHT) r.left = r.right - (int)sz.cx;
    RataNoteAnchor* a = &ui->anchors[ui->n_anchors++];
    a->r = (RECT){ r.left - 2, top - 2, r.left + (int)sz.cx + 4, top + (int)sz.cy + 2 };
    snprintf(a->key, sizeof(a->key), "%s", key);
}

/* A click on a note tab / card (layer 0: on the map, 1: by the inspector) */
void notes_click(HWND hwnd, RataWinState* ws, const RataNoteHit* h) {
    RataNotesUi* ui = &ws->notes_ui;
    switch (h->type) {
    case RATA_NH_NODE_TAB:
        ui->open_node = (ui->open_node == h->node) ? -1 : h->node;
        break;
    case RATA_NH_PARAM_TAB:
        if (ui->open_param_node == h->node && strcmp(ui->open_param_key, h->key) == 0) {
            ui->open_param_node = -1;
        } else {
            ui->open_param_node = h->node;
            snprintf(ui->open_param_key, sizeof(ui->open_param_key), "%s", h->key);
        }
        break;
    case RATA_NH_CARD:
        note_editor_open(ws, h->note, false);
        break;
    case RATA_NH_CARD_DEL:
        note_delete(ws, h->note);
        break;
    case RATA_NH_CARD_ADD:
        note_add(ws, h->key[0] ? RATA_NOTE_PARAM : RATA_NOTE_NODE, h->node, h->key[0] ? h->key : NULL, 0, 0);
        break;
    case RATA_NH_LINK:
        note_open_link(hwnd, ws, h);
        break;
    default:
        break;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Kind of note element under pt (cursor shapes), RATA_NH_NONE when none */
int note_hit_type_at(RataWinState* ws, POINT pt) {
    const RataNoteHit* h = rata_notes_hit(&ws->notes_ui, pt, 1);
    if (h) return h->type;
    RECT vp = get_canvas_vp(ws);
    if (!PtInRect(&vp, pt)) return RATA_NH_NONE;
    if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt)) return RATA_NH_NONE;
    if (ws->left_open && PtInRect(&ws->lib.r_panel, pt)) return RATA_NH_NONE;
    h = rata_notes_hit(&ws->notes_ui, pt, 0);
    if (!h) return RATA_NH_NONE;
    if (rata_canvas_hit_node(ws->app, vp, pt.x, pt.y) >= 0) return RATA_NH_NONE;
    return h->type;
}

/* ---- Presets -------------------------------------------------------------------------------- */

static int find_bus_by_name(const RataAppState* st, const char* name) {
    for (int b = 0; b < rata_top.buses; ++b) if (st->buses[b].used && strcmp(st->buses[b].name, name) == 0) return b;
    return -1;
}

static int find_layout_by_name(const RataAppState* st, const char* name) {
    for (int l = 0; l < rata_top.layouts; ++l) if (st->layouts[l].used && strcmp(st->layouts[l].name, name) == 0) return l;
    return -1;
}

/* The preset's device node matched to this machine: same id, else same name. False: missing. */
static bool preset_resolve_device(const RataAppState* st, RataNode* nd, const char* dev_name) {
    const RataDeviceList* d = &st->devs;
    switch (nd->kind) {
    case RATA_NODE_INPUT:
        for (uint32_t i = 0; i < d->num_inputs; ++i) if (wcscmp(d->inputs[i].id, nd->dev_id) == 0) return true;
        for (uint32_t i = 0; dev_name[0] && i < d->num_inputs; ++i) {
            if (strcmp(d->inputs[i].name, dev_name) == 0) { wcsncpy(nd->dev_id, d->inputs[i].id, 255); return true; }
        }
        return d->num_inputs + d->num_outputs == 0;
    case RATA_NODE_OUTPUT:
    case RATA_NODE_LOOPBACK:
        if (nd->kind == RATA_NODE_LOOPBACK && (!nd->dev_id[0] || wcscmp(nd->dev_id, L"SYSTEM_LOOPBACK") == 0)) return true;
        for (uint32_t i = 0; i < d->num_outputs; ++i) if (wcscmp(d->outputs[i].id, nd->dev_id) == 0) return true;
        for (uint32_t i = 0; dev_name[0] && i < d->num_outputs; ++i) {
            if (strcmp(d->outputs[i].name, dev_name) == 0) { wcsncpy(nd->dev_id, d->outputs[i].id, 255); return true; }
        }
        return d->num_inputs + d->num_outputs == 0;
    case RATA_NODE_SCREEN:
        if (wcsncmp(nd->dev_id, L"MON:", 4) != 0 && wcsncmp(nd->dev_id, L"CAM:", 4) != 0) return true;
        for (uint32_t i = 0; i < d->num_screens; ++i) if (_wcsicmp(d->screens[i].id, nd->dev_id) == 0) return true;
        for (uint32_t i = 0; dev_name[0] && i < d->num_screens; ++i) {
            if (strcmp(d->screens[i].name, dev_name) == 0 && wcsncmp(d->screens[i].id, nd->dev_id, 4) == 0) {
                wcsncpy(nd->dev_id, d->screens[i].id, 255);
                return true;
            }
        }
        return d->num_screens == 0;
    default:
        return true;
    }
}

/* The device of a node that only names what it is for (RATA_ROLE_*), found on this machine. A
   node the preset left with its generic name takes the device's. Roles without a device stay as
   they are and show as missing. */
static void preset_role_set(RataNode* nd, const wchar_t* id, const char* dev_name) {
    static const char* const kGeneric[] = { "Microphone", "Instrument", "Speakers / Headphones", "Screen", "Camera", "Second Camera" };
    wcsncpy(nd->dev_id, id, 255);
    nd->dev_id[255] = L'\0';
    rata_node_source_defaults(nd);
    for (int i = 0; i < (int)(sizeof(kGeneric) / sizeof(kGeneric[0])); ++i) {
        if (strcmp(nd->name, kGeneric[i]) == 0) { copy_trunc(nd->name, sizeof(nd->name), dev_name); return; }
    }
}

static void preset_resolve_roles(RataAppState* st, RataPreset* p) {
    bool video = false;
    for (int i = 0; i < p->n_nodes; ++i) if (p->nodes[i].used && p->nodes[i].kind == RATA_NODE_SCREEN) video = true;
    if (video) rata_devices_enum_screens(&st->devs);
    const RataDeviceList* d = &st->devs;
    int in = d->num_inputs ? 0 : -1, out = d->num_outputs ? 0 : -1, mon = -1, cam[2] = { -1, -1 };
    for (int i = 0; i < (int)d->num_inputs; ++i)  if (d->inputs[i].is_default)  { in = i; break; }
    for (int i = 0; i < (int)d->num_outputs; ++i) if (d->outputs[i].is_default) { out = i; break; }
    for (int i = 0; i < (int)d->num_screens; ++i) {
        const RataScreenTarget* s = &d->screens[i];
        if (s->kind == RATA_SCR_MONITOR && (mon < 0 || (s->is_primary && !d->screens[mon].is_primary))) mon = i;
        if (s->kind == RATA_SCR_CAMERA) {
            if (cam[0] < 0) cam[0] = i;
            else if (cam[1] < 0) cam[1] = i;
        }
    }
    bool has_mic = false;
    for (int i = 0; i < p->n_nodes; ++i) if (p->nodes[i].used && wcscmp(p->nodes[i].dev_id, RATA_ROLE_MIC) == 0) has_mic = true;
    for (int i = 0; i < p->n_nodes; ++i) {
        RataNode* nd = &p->nodes[i];
        if (!nd->used) continue;
        bool inst = wcscmp(nd->dev_id, RATA_ROLE_INST) == 0;
        if (nd->kind == RATA_NODE_INPUT && in >= 0 && (inst || wcscmp(nd->dev_id, RATA_ROLE_MIC) == 0)) {
            /* An instrument beside a microphone: the second input of the same interface, or
               another device when that one has a single channel */
            int k = in;
            if (has_mic && inst) {
                if (d->inputs[in].channels == 1 && d->num_inputs > 1) {
                    k = (in == 0) ? 1 : 0;
                } else if (d->inputs[in].channels != 1) {
                    for (int w = 0; w < p->n_wires; ++w) if (p->wires[w].used && p->wires[w].src_node == i) p->wires[w].src_pin = 1;
                }
            }
            preset_role_set(nd, d->inputs[k].id, d->inputs[k].name);
        } else if (nd->kind == RATA_NODE_OUTPUT && out >= 0 && wcscmp(nd->dev_id, RATA_ROLE_OUT) == 0) {
            preset_role_set(nd, d->outputs[out].id, d->outputs[out].name);
        } else if (nd->kind == RATA_NODE_SCREEN) {
            int k = (wcscmp(nd->dev_id, RATA_ROLE_SCREEN) == 0) ? mon : (wcscmp(nd->dev_id, RATA_ROLE_CAMERA) == 0) ? cam[0] :
                    (wcscmp(nd->dev_id, RATA_ROLE_CAM2) == 0) ? cam[1] : -1;
            if (k >= 0) preset_role_set(nd, d->screens[k].id, d->screens[k].name);
        } else if (nd->kind == RATA_NODE_LAYOUT && p->new_layouts) {
            /* Its own layout each time: one with the same name may be in use */
            char base[48];
            copy_trunc(base, sizeof(base), p->ref_name[i]);
            for (int k = 2; k < 100; ++k) {
                if (find_layout_by_name(st, p->ref_name[i]) < 0) break;
                snprintf(p->ref_name[i], sizeof(p->ref_name[0]), "%.40s %d", base, k);
            }
        }
    }
}

/* Places the nodes of p (freed here) centered at screen (sx, sy) and selects them. done: what to
   say when it went well ("“Voice” added", "Pasted"). out_map (optional, RATA_MAX_NODES):
   the slot each node of p got, -1 for none. */
bool preset_insert(HWND hwnd, RataWinState* ws, RataPreset* p, const wchar_t* done, int sx, int sy, int* out_map) {
    RataAppState* st = ws->app;
    preset_resolve_roles(st, p);

    int need = 0, room = 0;
    for (int i = 0; i < p->n_nodes; ++i) if (p->nodes[i].used) need++;
    for (int i = 0; i < RATA_MAX_NODES; ++i) if (rata_node_slot_free(st, i)) room++;
    if (need > room) {
        free(p);
        set_toast(ws, L"Not enough room on the map for these nodes (node limit)", 2600);
        return false;
    }
    /* Inside an open variant the preset's nodes join its shown position: sources, processors
       and layouts only, no variants */
    uint8_t scope = st->map_scope;
    if (scope) {
        bool fits = true;
        for (int i = 0; i < p->n_nodes && fits; ++i) {
            const RataNode* nd = &p->nodes[i];
            if (nd->used && (nd->variant || rata_variant_is_special(nd->kind) || !rata_variant_kind_ok(nd->kind))) fits = false;
        }
        if (!fits) {
            free(p);
            set_toast(ws, L"This can't go inside a variant: only sources, processors and layouts", 2800);
            return false;
        }
    }
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < p->n_nodes; ++i) {
        const RataNode* nd = &p->nodes[i];
        if (!nd->used || nd->variant) continue;   /* a variant's inside moves with it */
        if (nd->x < x0) x0 = nd->x;
        if (nd->y < y0) y0 = nd->y;
        if (nd->x + nd->w > x1) x1 = nd->x + nd->w;
        if (nd->y + nd->h > y1) y1 = nd->y + nd->h;
    }
    for (int i = 0; i < p->n_notes; ++i) {
        const RataNote* n = &p->notes[i];
        if (!n->used || n->kind != RATA_NOTE_MAP || n->variant) continue;
        if (n->x < x0) x0 = n->x;
        if (n->y < y0) y0 = n->y;
        if (n->x + n->w > x1) x1 = n->x + n->w;
        if (n->y + n->h > y1) y1 = n->y + n->h;
    }
    if (x1 < x0) { free(p); set_toast(ws, L"There is nothing in it", 1800); return false; }

    RECT vp = get_canvas_vp(ws);
    float wx = 0.0f, wy = 0.0f;
    rata_canvas_screen_to_world(&st->cfg, vp, (float)sx, (float)sy, &wx, &wy);
    float dx = wx - 0.5f * (x0 + x1), dy = wy - 0.5f * (y0 + y1);

    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    ws->replace_node = -1;

    static int map[RATA_MAX_NODES];
    int missing = 0, streams = 0, dropped = 0, muted_out = 0;
    for (int i = 0; i < RATA_MAX_NODES; ++i) map[i] = -1;
    /* The preset's variants get free variant slots; without one their nodes come in plain
       (the active position only) */
    int vmap[RATA_MAX_VARIANTS];
    for (int v = 0; v < RATA_MAX_VARIANTS; ++v) {
        vmap[v] = -1;
        if (!p->variants[v].used) continue;
        for (int k = 0; k < RATA_MAX_VARIANTS; ++k) {
            if (st->variants[k].used) continue;
            bool taken = false;
            for (int j = 0; j < v && !taken; ++j) taken = (vmap[j] == k);
            if (taken) continue;
            vmap[v] = k;
            rata_top_raise(&rata_top.variants, k);
            break;
        }
        if (vmap[v] < 0) { dropped++; continue; }
        RataVariant* va = &st->variants[vmap[v]];
        *va = p->variants[v];
        va->used = true;
        va->view_zoom = 0.0f;   /* fitted when it first opens */
        for (int q = 0; q < va->n_pos && q < RATA_VARIANT_MAX_POS; ++q) {
            RataHotkeyOwner self = { RATA_HKO_POSITION, vmap[v], q };
            if (va->hotkey[q] && rata_hotkey_owner(st, va->hotkey[q], &self, NULL, NULL, 0)) va->hotkey[q] = 0;
        }
        if (st->next_variant_id == 0) st->next_variant_id = 1;
        va->id = st->next_variant_id++;
        if (va->active >= va->n_pos) va->active = 0;
    }
    for (int i = 0; i < p->n_nodes; ++i) {
        RataNode* nd = &p->nodes[i];
        if (!nd->used) continue;
        if (rata_variant_is_special(nd->kind)) {
            /* the Variant, Variant In and Out nodes come with their variant only */
            int rv = (int)nd->var_ref - 1;
            if (rv < 0 || rv >= RATA_MAX_VARIANTS || vmap[rv] < 0) continue;
            nd->var_ref = (uint8_t)(vmap[rv] + 1);
        } else {
            nd->var_ref = 0;
        }
        int pv = (int)nd->variant - 1;
        if (scope) {
            nd->variant = scope;
            nd->vpos    = st->variants[scope - 1].active;
            nd->parked  = false;
        } else if (pv >= 0 && (pv >= RATA_MAX_VARIANTS || vmap[pv] < 0)) {
            if (nd->parked) continue;
            nd->variant = 0; nd->vpos = 0;
        } else if (pv >= 0) {
            nd->variant = (uint8_t)(vmap[pv] + 1);
        } else {
            nd->parked = false;
        }
        nd->x += dx;
        nd->y += dy;
        if (nd->kind == RATA_NODE_BUS) {
            const char* bn = p->ref_name[i][0] ? p->ref_name[i] : nd->name;
            int b = find_bus_by_name(st, bn);
            if (b < 0) {
                b = rata_take_bus_slot(st);
                if (b < 0) { dropped++; continue; }
                RataBus* bs = &st->buses[b];
                rata_bus_init(bs);
                if (p->ref_bus[i].ch_to) { *bs = p->ref_bus[i]; bs->used = true; }
                if (!bs->ch_from) bs->ch_from = bs->ch_to;
                bs->id = st->next_bus_id++;
                snprintf(bs->name, sizeof(bs->name), "%s", bn);
            }
            nd->bus_id = st->buses[b].id;
            snprintf(nd->name, sizeof(nd->name), "%s", st->buses[b].name);
        } else if (nd->kind == RATA_NODE_LAYOUT) {
            const char* ln = p->ref_name[i][0] ? p->ref_name[i] : nd->name;
            int l = find_layout_by_name(st, ln);
            if (l < 0) {
                l = rata_take_layout_slot(st);
                if (l < 0) { dropped++; continue; }
                RataLayout* ly = &st->layouts[l];
                memset(ly, 0, sizeof(*ly));
                ly->used = true;
                ly->id   = st->next_layout_id++;
                snprintf(ly->name, sizeof(ly->name), "%s", ln);
            }
            nd->layout_id     = st->layouts[l].id;
            nd->lay_solo_wire = -1;
            snprintf(nd->name, sizeof(nd->name), "%s", st->layouts[l].name);
        } else if (nd->kind == RATA_NODE_STREAM) {
            nd->str_cam_id  = (st->next_cam_id <= RATA_VCAM_MAX_ID) ? st->next_cam_id++ : 0;
            nd->str_cam_reg = RATA_VCAM_UNREGISTERED;
            nd->str_key[0]  = '\0';
            if (nd->str_vcam) streams++;
        } else if (nd->kind == RATA_NODE_OUTPUT && nd->muted) {
            muted_out++;
        }
        if (!preset_resolve_device(st, nd, p->dev_name[i])) missing++;
        if (nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC || rata_node_is_encoder(nd->kind) ||
            nd->kind == RATA_NODE_EXPORT || nd->kind == RATA_NODE_STREAM) {
            char base[64], nm[64];
            snprintf(base, sizeof(base), "%s", nd->name);
            unique_node_name(st, base, nm, sizeof(nm));
            if (strcmp(nm, base) != 0) {
                /* "Compressor 2" taken: number on from "Compressor", not "Compressor 2 2" */
                size_t n = strlen(base), e = n;
                while (e > 0 && base[e - 1] >= '0' && base[e - 1] <= '9') e--;
                if (e < n && e > 1 && base[e - 1] == ' ') {
                    base[e - 1] = '\0';
                    unique_node_name(st, base, nm, sizeof(nm));
                }
            }
            snprintf(nd->name, sizeof(nd->name), "%s", nm);
        }
        int slot = rata_take_node_slot(st);
        if (slot < 0) { dropped++; continue; }
        st->nodes[slot] = *nd;
        st->nodes[slot].used = !nd->parked;
        map[i] = slot;
        if (!nd->parked && nd->variant == scope) ws->sel_nodes[slot] = true;
    }
    /* Export sections point at the preset's encoders: now at their new slots */
    for (int i = 0; i < p->n_nodes; ++i) {
        if (map[i] < 0 || st->nodes[map[i]].kind != RATA_NODE_EXPORT) continue;
        RataNode* nd = &st->nodes[map[i]];
        for (int f = 0; f < RATA_EXPORT_MAX_FILES; ++f) {
            int e = nd->exp_files[f].enc_node;
            if (e >= 0) nd->exp_files[f].enc_node = (e < p->n_nodes) ? map[e] : -1;
        }
    }
    for (int w = 0; w < p->n_wires; ++w) {
        RataWire c = p->wires[w];
        if (!c.used || c.src_node < 0 || c.src_node >= p->n_nodes || c.dst_node < 0 || c.dst_node >= p->n_nodes) continue;
        if (map[c.src_node] < 0 || map[c.dst_node] < 0) continue;
        c.src_node = map[c.src_node];
        c.dst_node = map[c.dst_node];
        if (c.parked || st->nodes[c.src_node].parked || st->nodes[c.dst_node].parked) {
            /* a wire of a position not shown: kept as it is, checked when the position comes in */
            if (!c.parked || !st->nodes[c.src_node].parked || !st->nodes[c.dst_node].parked) continue;
            int k = rata_take_wire_slot(st);
            if (k < 0) continue;
            c.used     = false;
            c.derived  = false;
            c.pw_owner = -1;
            c.variant  = st->nodes[c.src_node].variant;
            st->wires[k] = c;
            continue;
        }
        if (c.vid_hotkey && rata_hotkey_owner(st, c.vid_hotkey, NULL, NULL, NULL, 0)) c.vid_hotkey = 0;   /* one key, one job */
        add_wire_copy(st, &c);
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire c = p->pwires[i];
        if (!c.used || c.variant >= RATA_MAX_VARIANTS || vmap[c.variant] < 0) continue;
        if (c.node >= 0) {
            if (c.node >= p->n_nodes || map[c.node] < 0) continue;
            c.node = map[c.node];
        }
        c.variant = (uint8_t)vmap[c.variant];
        if (c.props.vid_hotkey && rata_hotkey_owner(st, c.props.vid_hotkey, NULL, NULL, NULL, 0)) c.props.vid_hotkey = 0;
        int k = rata_take_pwire_slot(st);
        if (k >= 0) st->pwires[k] = c;
    }
    if (out_map) memcpy(out_map, map, sizeof(map));
    rata_variant_rebuild(st);
    int notes_lost = 0;
    for (int i = 0; i < p->n_notes; ++i) {
        RataNote nt = p->notes[i];
        if (!nt.used) continue;
        if (nt.kind == RATA_NOTE_MAP) {
            nt.x += dx;
            nt.y += dy;
            nt.node = -1;
            /* A note of a variant that came along stays in its position */
            int pv = (int)nt.variant - 1;
            if (pv >= 0 && pv < RATA_MAX_VARIANTS && vmap[pv] >= 0) {
                nt.variant = (uint8_t)(vmap[pv] + 1);
                if (nt.parked) nt.used = false;
            } else {
                if (nt.parked) continue;
                nt.variant = scope;   /* inside an open variant: its shown position */
                nt.vpos    = scope ? st->variants[scope - 1].active : 0;
            }
        } else {
            nt.variant = 0; nt.vpos = 0; nt.parked = false;
            if (nt.node < 0 || nt.node >= p->n_nodes || map[nt.node] < 0) continue;
            nt.node = map[nt.node];
        }
        int slot = rata_take_note_slot(st);
        if (slot < 0) { notes_lost++; continue; }
        st->notes[slot] = nt;
        if (nt.kind == RATA_NOTE_MAP && nt.used && nt.variant == scope) ws->sel_notes[slot] = true;
    }
    free(p);

    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!ws->sel_nodes[i]) continue;
        if (st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    rata_asio_sync_registry(st, rata_share_mine);
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);

    wchar_t msg[240];
    if (missing > 0) {
        swprintf(msg, 240, L"%ls · %d device%ls not found: right-click › Replace", done, missing, missing == 1 ? L"" : L"s");
    } else if (streams > 0) {
        swprintf(msg, 240, L"%ls · register the Stream camera from its node menu", done);
    } else if (dropped > 0 || notes_lost > 0) {
        swprintf(msg, 240, L"%ls · some items did not fit", done);
    } else if (muted_out > 0) {
        swprintf(msg, 240, L"%ls · its output is muted: put headphones on, then unmute it", done);
    } else {
        swprintf(msg, 240, L"%ls", done);
    }
    set_toast(ws, msg, (missing > 0 || muted_out > 0) ? 4200 : 2400);
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

void preset_apply(HWND hwnd, RataWinState* ws, int idx, int sx, int sy) {
    int np = 0;
    const RataPresetInfo* pl = rata_preset_list(&np);
    if (idx < 0 || idx >= np) return;
    wchar_t wn[96], done[120];
    MultiByteToWideChar(CP_UTF8, 0, pl[idx].name, -1, wn, 96);
    wn[95] = L'\0';
    swprintf(done, 120, L"“%ls” added", wn);
    RataPreset* p = rata_preset_load(pl[idx].path);
    if (!p) { set_toast(ws, L"This preset could not be read", 2200); return; }
    preset_insert(hwnd, ws, p, done, sx, sy, NULL);
}

bool preset_save_to(RataWinState* ws, const wchar_t* path, const char* name, bool update) {
    bool ok = rata_preset_save(ws->app, ws->sel_nodes, ws->sel_notes, path);
    rata_preset_refresh();
    wchar_t wn[96], msg[160];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wn, 96);
    if (ok) swprintf(msg, 160, update ? L"Preset “%ls” updated" : L"Preset “%ls” saved", wn);
    else    swprintf(msg, 160, L"Preset “%ls” could not be saved", wn);
    set_toast(ws, msg, 2400);
    return ok;
}

static void preset_trim_name(const char* in, char* out, size_t cap) {
    while (*in == ' ') ++in;
    copy_trunc(out, cap, in);
    size_t l = strlen(out);
    while (l > 0 && (out[l - 1] == ' ' || out[l - 1] == '.')) out[--l] = '\0';
}

/* New preset / rename: false keeps the modal open (name not usable) */
bool preset_commit_modal(RataWinState* ws) {
    char name[96];
    preset_trim_name(ws->modal_buf, name, sizeof(name));
    wchar_t path[MAX_PATH];
    if (!name[0] || !rata_preset_path_for(name, path, MAX_PATH)) {
        set_toast(ws, L"Type a name (without < > : \" / \\ | ? *)", 2400);
        return false;
    }
    if (ws->modal_mode == MODAL_PRESET_NAME) {
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
            set_toast(ws, L"A preset with that name exists: pick another or use Preset › Update", 2800);
            return false;
        }
        preset_save_to(ws, path, name, false);
        return true;
    }
    int np = 0;
    const RataPresetInfo* pl = rata_preset_list(&np);
    int idx = ws->modal_bus_idx;
    if (idx < 0 || idx >= np) return true;
    if (_wcsicmp(pl[idx].path, path) == 0 && strcmp(pl[idx].name, name) == 0) return true;
    if (_wcsicmp(pl[idx].path, path) != 0 && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
        set_toast(ws, L"A preset with that name exists", 2200);
        return false;
    }
    if (!MoveFileW(pl[idx].path, path)) {
        set_toast(ws, L"The preset could not be renamed", 2200);
        return true;
    }
    rata_preset_refresh();
    set_toast(ws, L"Preset renamed", 1600);
    return true;
}

/* Deleted to the Recycle Bin, so it can be restored */
void preset_delete(RataWinState* ws, int idx) {
    int np = 0;
    const RataPresetInfo* pl = rata_preset_list(&np);
    if (idx < 0 || idx >= np) return;
    wchar_t from[MAX_PATH + 2];
    memset(from, 0, sizeof(from));
    wcsncpy(from, pl[idx].path, MAX_PATH - 1);   /* double-NUL terminated */
    SHFILEOPSTRUCTW op;
    memset(&op, 0, sizeof(op));
    op.wFunc  = FO_DELETE;
    op.pFrom  = from;
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    bool ok = SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
    rata_preset_refresh();
    set_toast(ws, ok ? L"Preset moved to the Recycle Bin" : L"The preset could not be deleted", 2200);
}

/* Default name of a new preset: the selected processor's name when one, else "Preset N" */
void preset_default_name(const RataWinState* ws, char* out, size_t cap) {
    for (int k = 1; k <= RATA_MAX_PRESETS; ++k) {
        snprintf(out, cap, "Preset %d", k);
        wchar_t path[MAX_PATH];
        if (rata_preset_path_for(out, path, MAX_PATH) && GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;
    }
    (void)ws;
}
