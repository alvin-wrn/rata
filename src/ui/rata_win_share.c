/* Team view and the shared workspace: whose map, who holds what, and what goes to the others. */
#include "ui/rata_win.h"

/* ---- Shared workspace ----
   rata_share finds by itself what changed here and tells it; this keeps it from doing so in the middle of a drag, says
   what is being held, brings the engines in line with what others did, and draws them (rata_team). As a guest the own
   map waits in ws->own, and in its file, which is not written meanwhile. */

RECT team_area(const RataWinState* ws) {
    RECT r = get_base_vp(ws);
    if (ws->left_open && !IsRectEmpty(&ws->r_bus_panel)) r.left = ws->r_bus_panel.right;
    if (get_active_insp_node(ws) >= 0 && !IsRectEmpty(&ws->r_insp_panel)) r.right = ws->r_insp_panel.left;
    return r;
}

/* Where on the map the others may be seen, and this mouse told */
static RECT team_visible(const RataWinState* ws) {
    RECT a = team_area(ws), vp = get_canvas_vp(ws), r;
    if (!IntersectRect(&r, &a, &vp)) SetRectEmpty(&r);
    return r;
}

static void team_name(const RataWinState* ws, int no, char* out, size_t cap) {
    const RataPerson* p = rata_share_person(ws->share, no);
    snprintf(out, cap, "%s", p ? p->name : "Someone else");
}

/* What is being dragged or typed here */
static int share_holds(const RataWinState* ws, RataHold* h) {
    int n = 0;
    if (ws->dragging_nodes) {
        for (int i = 0; i < rata_top.nodes; ++i) if (ws->sel_nodes[i] && ws->app->nodes[i].used) h[n++] = (RataHold){ (uint16_t)i, 0, 0u, 0u };
    }
    if (ws->dragging_nodes || ws->note_drag >= 0) {
        for (int i = 0; i < rata_top.notes; ++i)
            if ((ws->sel_notes[i] || i == ws->note_drag) && ws->app->notes[i].used) h[n++] = (RataHold){ (uint16_t)(i | 0x8000), 0, 0u, 0u };
    }
    int      node = get_active_insp_node(ws);
    uint32_t key  = 0u;
    const int d = ws->insp_drag_slider, id = ws->modal_param_id;
    if (d >= FX_DRAG_VALUE)                 key = 0x10000u | (uint32_t)(100 + d - FX_DRAG_VALUE);
    else if (d == 29)                       key = 0x50000u | (uint32_t)ws->lay_op_wire;
    else if (d && d != 33)                  key = 0x10000u | (uint32_t)d;
    else if (ws->eq_drag_pt >= 0)           key = 0x20000u | (uint32_t)ws->eq_drag_kind;
    else if (ws->scr_crop_drag_mode >= 0)   key = 0x30000u;
    else if (ws->lay_drag_wire >= 0)        key = 0x40000u | (uint32_t)ws->lay_drag_wire;
    switch (ws->modal_mode) {
    case MODAL_DSP_VAL:
        node = ws->modal_node_idx;
        key  = id >= FX_MODAL_CURVE ? 0x20000u | (uint32_t)((id >> 8) & 0xFF) : id >= FX_MODAL_PARAM ? 0x10000u | (uint32_t)(100 + (id & 0xFF)) : 0x60000u | (uint32_t)id;
        break;
    case MODAL_RENAME_NODE:   node = ws->modal_bus_idx;  key = 0x70000u; break;
    case MODAL_STREAM_SERVER:
    case MODAL_STREAM_KEY:
    case MODAL_SRC_TEXT:
    case MODAL_EXPORT_DIR:
    case MODAL_EXPORT_NAME:   node = ws->modal_node_idx; key = 0x70000u | (uint32_t)ws->modal_mode; break;
    case MODAL_NOTE:
        if (ws->note_edit >= 0) h[n++] = (RataHold){ (uint16_t)(ws->note_edit | 0x8000), 0, 0u, 0u };
        break;
    default: break;
    }
    if (key && node >= 0) h[n++] = (RataHold){ (uint16_t)node, 0, key, 0u };
    return n;
}

/* The label of the control the mouse is on: its row, or the last one above it */
static uint32_t share_mark(const RataWinState* ws) {
    const RataNoteAnchor* best = NULL;
    for (int i = 0; i < ws->notes_ui.n_anchors; ++i) {
        const RataNoteAnchor* a = &ws->notes_ui.anchors[i];
        if (a->r.top > ws->mouse_y || (a->r.bottom >= ws->mouse_y && a->r.left > ws->mouse_x)) continue;
        if (!best || a->r.top > best->r.top + 4 || (a->r.top > best->r.top - 4 && a->r.left > best->r.left)) best = a;
    }
    return best ? rata_share_key(best->key) : 0u;
}

static void share_let_go(HWND hwnd, RataWinState* ws, int who) {
    char name[RATA_LAN_NAME], s[120];
    team_name(ws, who, name, sizeof(name));
    if (ws->modal_mode != MODAL_NONE) { ws->modal_mode = MODAL_NONE; ws->note_edit = -1; ws->replace_node = -1; }
    end_drags(hwnd, ws, true);
    snprintf(s, sizeof(s), "%s is changing that right now", name);
    rata_team_alert(&ws->team, who, s, (POINT){ ws->mouse_x, ws->mouse_y });
    InvalidateRect(hwnd, NULL, FALSE);
}

static void share_before(void* ctx) { RataWinState* ws = (RataWinState*)ctx; ws->share_was = nodes_before(ws->app); }

/* Host: what a guest can't change, because of what it is doing here */
static bool share_allow(void* ctx, int t, int slot, const void* was, const void* now) {
    RataWinState* ws = (RataWinState*)ctx;
    if (t == RATA_T_NODES && was) {
        const RataNode* a = (const RataNode*)was;
        if (!now && a->kind == RATA_NODE_STREAM && rata_share_mine(ws->app->nodes[slot].owner) && ws->app->nodes[slot].str_cam_reg != RATA_VCAM_UNREGISTERED) return false;
        if (!node_is_recording(ws->app, slot)) return true;
        if (!now) return false;
        static RataNode b;
        b = *(const RataNode*)now;
        b.x = a->x; b.y = a->y;
        return memcmp(a, &b, sizeof(b)) == 0;
    }
    if (t == RATA_T_BUSES && was) {
        const RataBus *a = (const RataBus*)was, *b = (const RataBus*)now;
        if (ws->app->buses[slot].registered && rata_share_mine(ws->app->buses[slot].owner) && (!b || b->id != a->id || strcmp(a->name, b->name) != 0)) return false;
    }
    return true;
}

/* Something of the map changed in other hands */
static void share_map_changed(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    /* What was being dragged or typed may be gone */
    if (ws->wiring && !st->nodes[ws->wire_src_node].used) end_drags(hwnd, ws, false);
    if (ws->note_edit >= 0 && !st->notes[ws->note_edit].used) { ws->note_edit = -1; ws->modal_mode = MODAL_NONE; }
    const bool node_modal = ws->modal_mode == MODAL_DSP_VAL || ws->modal_mode == MODAL_STREAM_SERVER || ws->modal_mode == MODAL_STREAM_KEY || ws->modal_mode == MODAL_SRC_TEXT || ws->modal_mode == MODAL_EXPORT_NAME || ws->modal_mode == MODAL_EXPORT_DIR;
    if (node_modal && ws->modal_node_idx >= 0 && !st->nodes[ws->modal_node_idx].used) ws->modal_mode = MODAL_NONE;
    if (ws->insp_node_idx >= 0 && !st->nodes[ws->insp_node_idx].used && (ws->insp_drag_slider || ws->eq_drag_pt >= 0 || ws->scr_crop_drag_mode >= 0 || ws->lay_drag_wire >= 0)) end_drags(hwnd, ws, false);
    for (int n = 0; n < rata_top.notes; ++n) if (!st->notes[n].used) ws->sel_notes[n] = false;
    if (ws->note_drag >= 0 && !st->notes[ws->note_drag].used) end_drags(hwnd, ws, false);
    if (ws->replace_node >= 0 && !st->nodes[ws->replace_node].used) ws->replace_node = -1;
    if (ws->menu.open && ws->menu.root_group != RATA_GRP_ROOT && ws->menu.root_group != RATA_GRP_PERSON && ws->share_was) {
        /* It may be about something that is not there any more */
        for (int i = 0; i < rata_top.nodes; ++i) if (ws->share_was[i].used && !st->nodes[i].used) { rata_menu_close(&ws->menu); break; }
    }
    rata_asio_sync_registry(st, rata_share_mine);
    rata_stream_sync_cameras(st);
    variant_resync(hwnd, ws, ws->share_was);
    ws->share_told = rata_config_edits();
}

/* The map of the window is another one from here on */
static void share_other_map(HWND hwnd, RataWinState* ws, const RataNode* before) {
    RataAppState* st = ws->app;
    rata_canvas_set_scope(st->map_scope);
    ws->anim.active = false;
    clear_selection(ws);
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    ws->notes_ui.open_node = ws->notes_ui.open_param_node = -1;
    ws->insp_node_idx = -1;
    ws->drag0_node = -1;
    ws->replace_node = -1;
    ws->note_edit = ws->note_drag = -1;
    ws->hk_cap_wire = ws->vhk_cap = ws->mk_cap = -1;
    memset(ws->cv_sel, 0, sizeof(ws->cv_sel));
    rata_analyzer_freeze(false);
    rata_screen_preview_sync(-1, NULL);
    variant_resync(hwnd, ws, before);
}

static void share_leave(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    if (!ws->share) return;
    simplify_stop(ws);
    end_drags(hwnd, ws, false);
    if (ws->menu.open) rata_menu_close(&ws->menu);
    ws->modal_mode = MODAL_NONE;
    const bool guest = !rata_share_is_host(ws->share);
    if (!guest) rata_share_tell(ws->share);
    if (guest) {
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (!st->nodes[i].used) continue;
            if (st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_stop(i);
            if (st->nodes[i].kind == RATA_NODE_STREAM) rata_stream_stop(i);
        }
        if (st->map_scope) variant_panel_close(hwnd, ws);
    }
    rata_netvid_sync(NULL);
    rata_files_end();
    free(s_med_far);
    s_med_far = NULL;
    rata_export_far(-1, NULL);
    rata_stream_far(-1, NULL);
    memset(ws->share_sum, 0, sizeof(ws->share_sum));
    rata_share_close(ws->share);
    ws->share = NULL;
    rata_remote_stop();
    memset(ws->share_port, 0, sizeof(ws->share_port));
    memset(ws->share_port_told, 0, sizeof(ws->share_port_told));
    rata_team_end(&ws->team);
    ws->n_hold = 0;
    if (guest && ws->own) {
        const RataNode* before = nodes_before(st);
        const RataViewConfig cfg = st->cfg;
        memcpy(&ws->own->devs, &st->devs, sizeof(st->devs));
        memcpy(st, ws->own, sizeof(*st));
        st->cfg = cfg;                       /* the theme, the size of the window...: of the program, not of the map */
        st->cfg.zoom = ws->own->cfg.zoom; st->cfg.pan_x = ws->own->cfg.pan_x; st->cfg.pan_y = ws->own->cfg.pan_y;
        rata_undo_free(&ws->undo);
        ws->undo = ws->own_undo;
        memset(&ws->own_undo, 0, sizeof(ws->own_undo));
        free(ws->own);
        ws->own = NULL;
        rata_config_hold(false);
        rata_variant_rebuild(st);
        share_other_map(hwnd, ws, before);
        rata_undo_rebase(&ws->undo, st);
    } else {
        variant_resync(hwnd, ws, NULL);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* What records or is live here, told to everyone: they see it as if it were theirs. And what others said goes when they do */
typedef struct MediaSaid { uint32_t node, pad; RataMediaInfo info; RataMediaNow now; } MediaSaid;

static void share_states(RataWinState* ws, bool again) {
    const RataAppState* st = ws->app;
    if (again) memset(ws->share_sum, 0, sizeof(ws->share_sum));
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        const bool ex = nd->kind == RATA_NODE_EXPORT;
        int who;
        if (nd->used && rata_node_is_media(nd)) {
            if (rata_canvas_node_elsewhere(st, nd, &who)) { if (who < 0 && s_med_far) s_med_far[i].known = false; continue; }
            MediaSaid m;
            memset(&m, 0, sizeof(m));
            m.node = (uint32_t)i;
            if (!rata_media_peek(nd->dev_id + 4, &m.info) || !rata_media_now(nd->dev_id + 4, &m.now)) continue;
            const double pos = m.now.pos;
            m.now.pos = 0.0;
            uint32_t h = 2166136261u ^ nd->med.seek_n;
            for (uint32_t k = 0u; k < sizeof(m); ++k) h = (h ^ ((const uint8_t*)&m)[k]) * 16777619u;
            if (h == ws->share_sum[i]) continue;
            ws->share_sum[i] = h;
            m.now.pos = pos;
            rata_share_send(ws->share, -1, SHARE_M_MEDIA, &m, sizeof(m), false);
            continue;
        }
        if (!nd->used || (!ex && nd->kind != RATA_NODE_STREAM)) { if (ws->share_sum[i]) { ws->share_sum[i] = 0u; } rata_export_far(i, NULL); rata_stream_far(i, NULL); continue; }
        if (rata_canvas_node_elsewhere(st, nd, &who)) { if (who < 0) { rata_export_far(i, NULL); rata_stream_far(i, NULL); } continue; }
        struct { uint32_t node, pad; union { RataExportStatus e; RataStreamStatus s; } u; } m;
        memset(&m, 0, sizeof(m));
        m.node = (uint32_t)i;
        if (ex) rata_export_get_status(i, &m.u.e); else rata_stream_get_status(i, &m.u.s);
        const uint32_t len = 8u + (uint32_t)(ex ? sizeof(m.u.e) : sizeof(m.u.s));
        uint32_t h = 2166136261u;
        for (uint32_t k = 0u; k < len; ++k) h = (h ^ ((const uint8_t*)&m)[k]) * 16777619u;
        if (h == ws->share_sum[i]) continue;
        ws->share_sum[i] = h;
        rata_share_send(ws->share, -1, ex ? SHARE_M_REC : SHARE_M_LIVE, &m, len, false);
    }
}

/* Where the sound and the pictures of everyone go: each tells the port it has */

static void share_ports(RataWinState* ws) {
    const uint16_t port = rata_remote_port();
    for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) {
        const RataPerson* p = rata_share_person(ws->share, i);
        if (!p) { ws->share_port[i] = 0; ws->share_port_told[i] = false; }
        else if (i != rata_share_me(ws->share) && !ws->share_port_told[i] && port) {
            rata_share_send(ws->share, i, SHARE_M_PORT, &port, sizeof(port), false);
            ws->share_port_told[i] = true;
        }
        rata_remote_key(rata_share_media(ws->share));
        rata_remote_peer(i, !p ? 0u : i == 0 && !rata_share_is_host(ws->share) ? ws->join.ip : p->ip, ws->share_port[i]);
    }
}

static void share_other(void* ctx, int from, uint8_t type, const uint8_t* data, uint32_t len) {
    RataWinState* ws = (RataWinState*)ctx;
    if (from < 0 || from >= RATA_SHARE_PEOPLE) return;
    RataAppState* st = ws->app;
    if (type == SHARE_M_PORT && len == sizeof(uint16_t)) { memcpy(&ws->share_port[from], data, len); ws->share_people = true; return; }
    if (type >= RATA_FILES_MSG) { if (rata_files_msg(ws->share, st, from, type, data, len)) ws->share_file = true; return; }
    if (type == SHARE_M_SAID && len > 0u && len < 400u) {
        char s[400];
        memcpy(s, data, len);
        s[len] = '\0';
        toast_utf8(ws, s, 2600);
        return;
    }
    uint32_t node = 0u;
    if (len < 4u) return;
    memcpy(&node, data, type == SHARE_M_REC || type == SHARE_M_LIVE || type == SHARE_M_MEDIA ? 4u : 2u);
    if (node >= RATA_MAX_NODES || !st->nodes[node].used) return;
    const bool mine = rata_share_mine(st->nodes[node].owner);
    if (type == SHARE_M_MEDIA && len == sizeof(MediaSaid) && !mine && rata_share_owner(ws->share, st->nodes[node].owner) == from) {
        MediaSaid m;
        memcpy(&m, data, sizeof(m));
        m.info.acodec[sizeof(m.info.acodec) - 1] = m.info.vcodec[sizeof(m.info.vcodec) - 1] = '\0';
        const bool sane = m.info.dur >= 0.0 && m.info.dur < 1e7 && m.now.pos >= 0.0 && m.now.pos < 1e7 && m.now.from >= 0.0 && m.now.from <= m.now.to && m.now.to < 1e7;
        if (!s_med_far) s_med_far = (MediaFar*)calloc(RATA_MAX_NODES, sizeof(MediaFar));
        if (s_med_far && sane) s_med_far[node] = (MediaFar){ m.info, m.now, GetTickCount(), true };
        ws->share_drawn = true;
    } else if ((type == SHARE_M_REC || type == SHARE_M_LIVE) && !mine && rata_share_owner(ws->share, st->nodes[node].owner) == from) {
        if (type == SHARE_M_REC && len == 8u + sizeof(RataExportStatus) && st->nodes[node].kind == RATA_NODE_EXPORT) {
            RataExportStatus e;
            memcpy(&e, data + 8, sizeof(e));
            e.enc_text[sizeof(e.enc_text) - 1] = e.status_text[sizeof(e.status_text) - 1] = '\0';
            rata_export_far((int)node, &e);
        } else if (type == SHARE_M_LIVE && len == 8u + sizeof(RataStreamStatus) && st->nodes[node].kind == RATA_NODE_STREAM) {
            RataStreamStatus s;
            memcpy(&s, data + 8, sizeof(s));
            s.enc_text[sizeof(s.enc_text) - 1] = s.status_text[sizeof(s.status_text) - 1] = '\0';
            rata_stream_far((int)node, &s);
        }
        ws->share_drawn = true;
    } else if (type == SHARE_M_DO && len == sizeof(ShareDo) && mine) {
        ShareDo d;
        char    said[200], line[300], name[RATA_LAN_NAME];
        memcpy(&d, data, sizeof(d));
        node_do_here(ws, d, said, sizeof(said));
        if (said[0]) {
            rata_share_send(ws->share, from, SHARE_M_SAID, said, (uint32_t)strlen(said), false);
            team_name(ws, from, name, sizeof(name));
            snprintf(line, sizeof(line), "%s: %s", name, said);
            toast_utf8(ws, line, 2600);
        }
        share_states(ws, false);
        ws->share_drawn = true;
    } else if (type == SHARE_M_KEY_ASK && len == sizeof(ShareDo) && rata_share_is_host(ws->share) && st->nodes[node].kind == RATA_NODE_STREAM &&
               rata_share_owner(ws->share, st->nodes[node].owner) == from) {        /* only to the computer that streams it */
        uint8_t m[4 + 256];
        memset(m, 0, sizeof(m));
        memcpy(m, data, 4u);
        memcpy(m + 4, st->nodes[node].str_key, 255u);
        rata_share_send(ws->share, from, SHARE_M_KEY, m, sizeof(m), false);
        SecureZeroMemory(m, sizeof(m));
    } else if (type == SHARE_M_KEY && len == 4u + 256u && from == 0 && mine) {
        char msg[160] = "";
        char k[256];
        memcpy(k, data + 4, 256u);
        k[255] = '\0';
        rata_stream_key((int)node, k);
        const bool ok = rata_stream_start((int)node, st, msg, sizeof(msg));
        rata_stream_key(-1, NULL);
        SecureZeroMemory(k, sizeof(k));
        toast_utf8(ws, ok ? "Live" : msg[0] ? msg : "Cannot go live", ok ? 1800 : 2600);
        share_states(ws, false);
        ws->share_drawn = true;
    }
}

static RataShareHooks share_hooks(RataWinState* ws) {
    RataShareHooks h = { 0 };
    h.ctx = ws; h.allow = share_allow; h.before = share_before; h.other = share_other;
    return h;
}

static void share_begin(HWND hwnd, RataWinState* ws, bool host, const char* password) {
    RataAppState* st = ws->app;
    const RataTeamPrefs* p = rata_team_prefs();
    if (ws->share) return;
    simplify_stop(ws);
    rata_undo_poll(&ws->undo, st, false, GetTickCount(), true);
    const RataShareHooks hk = share_hooks(ws);
    const RataNode* before = nodes_before(st);
    if (host) {
        ws->share = rata_share_host(hwnd, RATA_MSG_SHARE, st, &ws->undo, p->space, p->user, password, p->ban, p->n_ban, &hk);
        if (!ws->share) { set_toast(ws, L"Windows does not let RATA listen on the network", 4000); return; }
        rata_team_start(&ws->team);
        variant_resync(hwnd, ws, before);
        set_toast(ws, L"Shared: others in this network can join it from their map's menu", 4500);
    } else {
        if (recording_or_live(ws)) { set_toast(ws, L"Stop what is recording or live before joining", 3000); return; }
        if (st->map_scope) variant_panel_close(hwnd, ws);
        ws->own = (RataAppState*)malloc(sizeof(RataAppState));
        if (!ws->own) { set_toast(ws, L"Not enough memory", 2600); return; }
        rata_config_flush(st, true);
        memcpy(ws->own, st, sizeof(*st));
        ws->own_undo = ws->undo;
        memset(&ws->undo, 0, sizeof(ws->undo));
        rata_config_hold(true);
        ws->share = rata_share_join(hwnd, RATA_MSG_SHARE, st, &ws->undo, ws->join.ip, ws->join.port, ws->join.name, p->user, password, &hk);
        if (!ws->share) {
            memcpy(st, ws->own, sizeof(*st));
            ws->undo = ws->own_undo;
            memset(&ws->own_undo, 0, sizeof(ws->own_undo));
            free(ws->own);
            ws->own = NULL;
            rata_config_hold(false);
            set_toast(ws, L"That workspace can't be reached", 3000);
            return;
        }
        rata_undo_init(&ws->undo, st);
        rata_team_start(&ws->team);
        share_other_map(hwnd, ws, before);
        set_toast(ws, L"Joining…", 8000);
    }
    rata_netvid_grade(p->pics);
    rata_remote_start(hwnd, RATA_MSG_REMOTE);
    ws->share_told = rata_config_edits();
    InvalidateRect(hwnd, NULL, FALSE);
}

static void share_mouse(HWND hwnd, RataWinState* ws) {
    const RECT  v  = team_visible(ws);
    const POINT pt = { ws->mouse_x, ws->mouse_y };
    float x = 0.0f, y = 0.0f;
    bool on = PtInRect(&v, pt) && !PtInRect(&ws->team.r_box, pt) && !ws->menu.open && ws->modal_mode == MODAL_NONE;
    if (on && GetTickCount() - ws->share_moved > 1500u) {    /* gone from the window without a word */
        POINT c;
        RECT  wr;
        if (GetCursorPos(&c) && GetWindowRect(hwnd, &wr) && !PtInRect(&wr, c)) on = false;
    }
    if (on) rata_canvas_screen_to_world(&ws->app->cfg, get_canvas_vp(ws), (float)pt.x, (float)pt.y, &x, &y);
    rata_share_mouse(ws->share, on, ws->app->map_scope, x, y);
}

static void share_mice(HWND hwnd, RataWinState* ws) {
    rata_team_mice(&ws->team, hwnd, ws->share, ws->app, get_canvas_vp(ws), team_visible(ws), ws->f_sm, ws->modal_mode != MODAL_NONE && !ws->modal_inline);
}

/* The network has something */
static void share_in(HWND hwnd, RataWinState* ws) {
    const bool busy = undo_busy(hwnd, ws);
    rata_share_busy(ws->share, busy);
    if (!busy && ws->share_told != rata_config_edits()) { rata_share_tell(ws->share); ws->share_told = rata_config_edits(); }
    ws->share_was = NULL;
    const uint32_t f = rata_share_pump(ws->share);
    if (f & RATA_SHARE_OVER) {
        char why[140];
        snprintf(why, sizeof(why), "%s", rata_share_why(ws->share));
        share_leave(hwnd, ws);
        toast_utf8(ws, why, 5000);
        return;
    }
    if ((f & (RATA_SHARE_PEOPLE_ | RATA_SHARE_IN)) || ws->share_people) {
        ws->share_people = false;
        share_ports(ws);
        share_states(ws, true);
        rata_audio_sync(ws->audio);
    }
    if (ws->share_file) {                    /* what could not be read before */
        ws->share_file = false;
        ws->share_drawn = true;
        rata_audio_sync(ws->audio);
        rata_export_update_live(ws->app);
        rata_screen_preview_sync(get_active_insp_node(ws), ws->app);
    }
    if (ws->share_drawn) { ws->share_drawn = false; InvalidateRect(hwnd, NULL, FALSE); }
    if (f & RATA_SHARE_MAP) { share_map_changed(hwnd, ws); rata_netvid_sync(ws->app); }
    if (f & RATA_SHARE_IN) {
        char s[140];
        snprintf(s, sizeof(s), "You are in %s. Your own map comes back when you leave", rata_share_name(ws->share));
        toast_utf8(ws, s, 4500);
        map_fit(hwnd, ws, false);
        rata_team_wake(&ws->team);
    }
    if (f & RATA_SHARE_DENIED) {
        ws->n_hold = 0;
        ws->share_no = rata_share_denied(ws->share);
        share_let_go(hwnd, ws, ws->share_no);
    }
    if (f & RATA_SHARE_BACK) set_toast(ws, L"Not all of that could be done: someone else was changing it", 2600);
    if (f & RATA_SHARE_CHAT) rata_team_wake(&ws->team);
    if (f & (RATA_SHARE_CHAT | RATA_SHARE_PEOPLE_ | RATA_SHARE_IN | RATA_SHARE_BACK)) InvalidateRect(hwnd, NULL, FALSE);
    if (f & (RATA_SHARE_MOUSE | RATA_SHARE_PEOPLE_)) share_mice(hwnd, ws);
}

/* Who is being heard now, a bit each */
static uint32_t share_talks(const RataWinState* ws) {
    const RataAppState* st = ws->app;
    uint32_t r = 0u;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || st->nodes[i].kind != RATA_NODE_VOICE) continue;
        const int who = rata_share_owner(ws->share, st->nodes[i].owner);
        float pk[2];
        if (who >= 0 && !st->nodes[i].muted && rata_audio_node_level(ws->audio, i, false, pk, NULL) && (pk[0] > 0.006f || pk[1] > 0.006f)) r |= 1u << who;
    }
    return r;
}

/* After every message: what was done here goes out, what is being done is held */
void share_after(HWND hwnd, RataWinState* ws, UINT msg) {
    static RataHold h[RATA_MAX_NODES + RATA_MAX_NOTES + 2];
    if (msg == WM_PAINT || msg == WM_NCHITTEST || msg == WM_SETCURSOR || msg == RATA_MSG_SHARE) return;
    int n = share_holds(ws, h);
    const bool busy = undo_busy(hwnd, ws);
    rata_share_busy(ws->share, busy);
    const DWORD now = GetTickCount();
    if (!busy && (ws->share_told != rata_config_edits() || (msg == WM_TIMER && now - ws->share_told_ms > 400u))) {
        ws->share_told    = rata_config_edits();
        ws->share_told_ms = now;
        rata_share_tell(ws->share);
        rata_netvid_sync(ws->app);
        rata_files_sync(ws->share, ws->app);
        share_states(ws, false);
    }
    if (n != ws->n_hold || (n && memcmp(h, ws->hold0, (size_t)(n < 4 ? n : 4) * sizeof(RataHold)) != 0)) {
        memcpy(ws->hold0, h, (size_t)(n < 4 ? n : 4) * sizeof(RataHold));
        ws->n_hold = n;
        int who = -1;
        for (int i = 0; i < n && who < 0; ++i) who = rata_share_held(ws->share, h[i].node, h[i].key, false);
        if (who >= 0) { share_let_go(hwnd, ws, who); n = ws->n_hold = 0; }
        if (n && h[n - 1].key) h[n - 1].mark = share_mark(ws);
        rata_share_hold(ws->share, h, n);
    }
    if (msg == WM_MOUSEMOVE) ws->share_moved = now;
    if (msg == WM_MOUSEMOVE || msg == WM_TIMER) share_mouse(hwnd, ws);
    if (msg == WM_TIMER) {
        bool draw = rata_team_tick(&ws->team);
        const uint32_t talks = share_talks(ws);
        if (talks != ws->team.talks) { ws->team.talks = talks; draw = true; }
        if (ws->team.focus && now / 500u != ws->share_blink) { ws->share_blink = now / 500u; draw = true; }
        if (draw) InvalidateRect(hwnd, NULL, FALSE);
    }
    if (msg != WM_MOUSEMOVE || ws->panning) share_mice(hwnd, ws);
}

/* What the chat and the people take; true: nobody else gets it */
bool share_takes(HWND hwnd, RataWinState* ws, UINT msg, WPARAM wp, LPARAM lp) {
    RataTeam* t = &ws->team;
    const bool free_ui = ws->modal_mode == MODAL_NONE && !ws->menu.open;
    POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (msg) {
    case RATA_MSG_SHARE: share_in(hwnd, ws); return true;
    case RATA_MSG_REMOTE: rata_audio_sync(ws->audio); rata_netvid_sync(ws->app); return true;
    case WM_ENDSESSION:  if (wp) share_leave(hwnd, ws); return false;
    case WM_DESTROY:     share_leave(hwnd, ws); return false;
    case WM_MOUSEMOVE: {
        if (t->te.mouse_sel) { rata_te_mouse_move(&t->te, ws->surf.hdc, pt.x); InvalidateRect(hwnd, NULL, FALSE); return true; }
        const bool over = free_ui && GetCapture() != hwnd && PtInRect(&t->r_box, pt);
        int who = -1;
        for (int i = 0; over && i < RATA_SHARE_PEOPLE; ++i) if (PtInRect(&t->r_who[i], pt)) who = i;
        if (over != t->over || who != t->hov_who) { t->over = over; InvalidateRect(hwnd, NULL, FALSE); }
        if (!over) return false;
        ws->mouse_x = pt.x; ws->mouse_y = pt.y;
        return true;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        if (!free_ui || !PtInRect(&t->r_box, pt)) {
            if (t->focus) { t->focus = false; InvalidateRect(hwnd, NULL, FALSE); }
            return false;
        }
        ws->mouse_x = pt.x; ws->mouse_y = pt.y;
        ws->lib.search_focus = false;
        for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) {
            if (!PtInRect(&t->r_who[i], pt)) continue;
            rata_menu_open_ctx(&ws->menu, RATA_GRP_PERSON, i, pt.x, pt.y + 6, ws->w, ws->h - RATA_SB_H, ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
        t->focus = true;
        if (PtInRect(&t->r_input, pt) && t->buf[0]) {
            rata_te_mouse_down(&t->te, ws->surf.hdc, pt.x, key_down(VK_SHIFT), msg == WM_LBUTTONDBLCLK);
            SetCapture(hwnd);
        }
        rata_team_wake(t);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    }
    case WM_LBUTTONUP:
        if (!t->te.mouse_sel) return false;
        rata_te_mouse_up(&t->te);
        release_mouse(ws);
        return true;
    case WM_RBUTTONDOWN:
        if (ws->modal_mode != MODAL_NONE || !PtInRect(&t->r_box, pt)) return false;
        for (int i = 0; i < RATA_SHARE_PEOPLE; ++i)
            if (PtInRect(&t->r_who[i], pt)) rata_menu_open_ctx(&ws->menu, RATA_GRP_PERSON, i, pt.x, pt.y, ws->w, ws->h - RATA_SB_H, ws->app);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    case WM_MOUSEWHEEL:
        ScreenToClient(hwnd, &pt);
        if (!free_ui || !PtInRect(&t->r_box, pt)) return false;
        t->scroll += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 3 : -3;
        rata_team_wake(t);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    case WM_SETCURSOR:
        if (LOWORD(lp) != HTCLIENT || !free_ui) return false;
        pt.x = ws->mouse_x; pt.y = ws->mouse_y;
        if (!PtInRect(&t->r_box, pt)) return false;
        SetCursor(LoadCursor(NULL, PtInRect(&t->r_input, pt) ? IDC_IBEAM : t->hov_who >= 0 ? IDC_HAND : IDC_ARROW));
        return true;
    case WM_KEYDOWN:
        if (!free_ui || ws->hk_cap_wire >= 0 || ws->vhk_cap >= 0 || ws->mk_cap >= 0) return false;
        if (!t->focus) {
            if (wp != VK_RETURN || ws->lib.search_focus || GetCapture() == hwnd) return false;
            t->focus = true;
        } else if (wp == VK_RETURN) {
            char s[RATA_SHARE_TEXT * 2];
            if (t->buf[0] && WideCharToMultiByte(CP_UTF8, 0, t->buf, -1, s, (int)sizeof(s), NULL, NULL) > 0) {
                rata_share_say(ws->share, s);
                t->buf[0] = L'\0';
                t->scroll = 0;
                rata_te_reset(&t->te, false);
            } else t->focus = false;
        } else if (wp == VK_ESCAPE) t->focus = false;
        else if (wp == VK_PRIOR)    t->scroll += t->room > 1 ? t->room - 1 : 1;
        else if (wp == VK_NEXT)     t->scroll -= t->room > 1 ? t->room - 1 : 1;
        else {
            bool changed = false;
            rata_te_key(&t->te, hwnd, (UINT)wp, NULL, &changed);
        }
        rata_team_wake(t);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    case WM_CHAR:
        if (!t->focus || !free_ui) return false;
        if (wp != L'\r') rata_te_char(&t->te, (wchar_t)wp, NULL);
        rata_team_wake(t);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    default: return false;
    }
}

void share_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int who) {
    RataTeamPrefs* p = rata_team_prefs();
    RataAppState* st = ws->app;
    switch (res.action) {
    case RATA_ACT_SHARE_START: {
        char name[RATA_LAN_NAME + 16];
        snprintf(name, sizeof(name), "%s", p->space);
        if (!name[0]) snprintf(name, sizeof(name), "%.24s's map", p->user[0] ? p->user : "My");
        open_modal(ws, MODAL_SHARE_NAME, -1, name);
        break;
    }
    case RATA_ACT_SHARE_JOIN: {
        RataLanSpace sp[32];
        const int n = rata_lan_spaces(sp, 32);
        int k = -1;
        for (int i = 0; i < n; ++i) if ((int32_t)(uint32_t)sp[i].id == res.param) k = i;
        if (k < 0) { set_toast(ws, L"That workspace is not being shared any more", 2600); break; }
        ws->join = sp[k];
        open_modal(ws, MODAL_SHARE_USER, 1, p->user);
        break;
    }
    case RATA_ACT_SHARE_STOP: {
        const bool host = rata_share_is_host(ws->share);
        share_leave(hwnd, ws);
        set_toast(ws, host ? L"This map is only yours again" : L"You left. This is your own map", 2600);
        break;
    }
    case RATA_ACT_SHARE_VOICE:
        for (int i = 0; i < rata_top.nodes; ++i) {
            RataNode* nd = &st->nodes[i];
            if (!nd->used || nd->kind != RATA_NODE_VOICE || !rata_share_mine(nd->owner)) continue;
            nd->hidden = !nd->hidden;
            ws->sel_nodes[i] = false;
            if (nd->hidden && ws->insp_node_idx == i) ws->insp_node_idx = -1;
            if (!nd->hidden) { clear_selection(ws); ws->sel_nodes[i] = true; map_fit(hwnd, ws, true); }
            rata_config_save(st);
        }
        break;
    case RATA_ACT_SHARE_GO: {
        float x, y;
        const RataPerson* q = rata_share_person(ws->share, who);
        if (q && q->scope != st->map_scope) {
            if (q->scope && st->variants[q->scope - 1].used) variant_panel_open(hwnd, ws, q->scope - 1); else variant_panel_close(hwnd, ws);
        }
        if (!rata_team_mouse_at(q, st, &x, &y)) { set_toast(ws, L"Their mouse is not on the map now", 2000); break; }
        rata_canvas_animate_to(&st->cfg, &ws->anim, st->cfg.zoom, x, y);
        break;
    }
    case RATA_ACT_SHARE_OUT:
    case RATA_ACT_SHARE_BAN: {
        const RataPerson* q = rata_share_person(ws->share, who);
        if (!q || who <= 0) break;
        const bool ban = res.action == RATA_ACT_SHARE_BAN;
        if (ban) {
            rata_team_ban(q->ip, q->name);
            rata_share_set_bans(ws->share, p->ban, p->n_ban);
            const uint32_t ip = q->ip;
            for (int i = 1; i < RATA_SHARE_PEOPLE; ++i) {       /* everyone at that computer */
                const RataPerson* o = rata_share_person(ws->share, i);
                if (o && o->ip == ip) rata_share_expel(ws->share, i, true);
            }
        } else rata_share_expel(ws->share, who, false);
        rata_team_wake(&ws->team);
        share_mice(hwnd, ws);
        break;
    }
    case RATA_ACT_SHARE_PICS:
        p->pics = res.param;
        rata_team_prefs_save();
        rata_netvid_grade(p->pics);
        if (ws->share) rata_netvid_sync(st);
        break;
    case RATA_ACT_SHARE_UNBAN:
        rata_team_unban(res.param);
        rata_share_set_bans(ws->share, p->ban, p->n_ban);
        set_toast(ws, L"That computer can join again", 2200);
        break;
    default: break;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The names, one after the other; false: the dialog stays */
bool share_commit_modal(HWND hwnd, RataWinState* ws) {
    RataTeamPrefs* p = rata_team_prefs();
    char s[RATA_LAN_NAME];
    const char* a = ws->modal_buf;
    while (*a == ' ') a++;
    copy_trunc(s, sizeof(s), a);
    for (size_t n = strlen(s); n > 0 && s[n - 1] == ' ';) s[--n] = '\0';
    if (ws->modal_mode == MODAL_SHARE_PASS) {
        char pass[RATA_LAN_PASS];
        const bool host = ws->modal_bus_idx == 0;
        copy_trunc(pass, sizeof(pass), ws->modal_buf);
        if (!host && !pass[0]) return false;
        if (host) memcpy(ws->share_pass, pass, sizeof(pass));
        ws->modal_mode = MODAL_NONE;
        share_begin(hwnd, ws, host, pass);
        SecureZeroMemory(pass, sizeof(pass));
        if (!host) { SecureZeroMemory(ws->modal_buf, sizeof(ws->modal_buf)); SecureZeroMemory(ws->modal_w, sizeof(ws->modal_w)); }
        return true;
    }
    if (!s[0]) return false;
    if (ws->modal_mode == MODAL_SHARE_NAME) {
        memcpy(p->space, s, sizeof(s));
        open_modal(ws, MODAL_SHARE_USER, 0, p->user);
        return false;
    }
    memcpy(p->user, s, sizeof(s));
    rata_team_prefs_save();
    if (ws->modal_bus_idx == 0) { open_modal(ws, MODAL_SHARE_PASS, 0, ws->share_pass); return false; }
    if (ws->join.locked)        { open_modal(ws, MODAL_SHARE_PASS, 1, ""); return false; }
    ws->modal_mode = MODAL_NONE;
    share_begin(hwnd, ws, false, "");
    return true;
}

/* Only looks for workspaces while the list is in sight */
void share_look(HWND hwnd, RataWinState* ws) {
    const bool want = !ws->share && ws->menu.open && ws->menu.root_group == RATA_GRP_ROOT && ws->menu.open_sub[0] == RATA_GRP_SHARE;
    if (want == ws->share_looking) return;
    ws->share_looking = want;
    rata_lan_look(hwnd, RATA_MSG_SPACES, want);
}
