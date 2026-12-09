/* Keys: the computer keyboard as MIDI, hotkeys of Layout views, mute keys, and the Variants panel with its
   hotkeys. */
#include "ui/rata_win.h"

bool handle_kbd_midi_key(HWND hwnd, RataWinState* ws, WPARAM wp, LPARAM lp, bool down) {
    if (!ws || !ws->app || !ws->audio) return false;
    int semi = rata_piano_semitone(wp, lp);
    if (semi < 0) return false;
    if (down && (GetKeyState(VK_CONTROL) & 0x8000)) return false;

    bool handled = false;
    bool was_repeat = down && ((lp & (1 << 30)) != 0);
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (!rata_node_plays_keyboard(nd)) continue;
        handled = true;
        if (!was_repeat) {
            int midi = 48 + nd->at_kbd_oct * 12 + semi;
            if (midi >= 0 && midi <= 127) {
                rata_audio_set_kbd_note(ws->audio, i, midi, down);
            }
        }
    }
    if (handled && !was_repeat) {
        int sni = get_active_insp_node(ws);
        if (sni >= 0 && ws->app->nodes[sni].at_mode == RATA_AT_KEYBOARD) {
            InvalidateRect(hwnd, NULL, FALSE);
        }
    }
    return handled;
}

static bool wire_is_layout_view(const RataAppState* st, int w) {
    if (w < 0 || w >= RATA_MAX_WIRES || !st->wires[w].used) return false;
    const RataWire* wr = &st->wires[w];
    return wr->dst_pin == 0 && wr->dst_node >= 0 && wr->dst_node < RATA_MAX_NODES &&
           st->nodes[wr->dst_node].used && st->nodes[wr->dst_node].kind == RATA_NODE_LAYOUT;
}

/* Registers the hotkeys of every Layout view when they changed (none while one is being typed,
   so the keys reach the window) */
void hotkeys_sync(HWND hwnd, RataWinState* ws) {
    bool capturing = ws->hk_cap_wire >= 0 || ws->mk_cap >= 0;
    uint32_t sig = 2166136261u;
    for (int w = 0; w < rata_top.wires && !capturing; ++w) {
        if (!ws->app->wires[w].vid_hotkey || !wire_is_layout_view(ws->app, w)) continue;
        sig = (sig ^ ((uint32_t)w * 65536u + ws->app->wires[w].vid_hotkey)) * 16777619u;
    }
    if (capturing) sig = 0;
    if (sig == ws->hk_sig) return;
    ws->hk_sig = sig;
    for (int w = 0; w < rata_top.wires; ++w) {
        if (ws->hk_reg[w]) { UnregisterHotKey(hwnd, RATA_HOTKEY_BASE + w); ws->hk_reg[w] = false; }
    }
    if (capturing) return;
    wchar_t taken[48] = L"";
    for (int w = 0; w < rata_top.wires; ++w) {
        uint16_t hk = ws->app->wires[w].vid_hotkey;
        if (!hk || !wire_is_layout_view(ws->app, w)) continue;
        if (RegisterHotKey(hwnd, RATA_HOTKEY_BASE + w, (UINT)(hk >> 8) | MOD_NOREPEAT, hk & 0xFFu)) {
            ws->hk_reg[w] = true;
        } else if (!taken[0]) {
            rata_hotkey_name(hk, taken, 48);
        }
    }
    if (taken[0]) {
        wchar_t msg[96];
        swprintf(msg, 96, L"%ls is already used by another program", taken);
        set_toast(ws, msg, 3000);
    }
}

void hotkeys_unregister_all(HWND hwnd, RataWinState* ws) {
    for (int w = 0; w < rata_top.wires; ++w) {
        if (ws->hk_reg[w]) { UnregisterHotKey(hwnd, RATA_HOTKEY_BASE + w); ws->hk_reg[w] = false; }
    }
    ws->hk_sig = 0;
}

/* Brings a view to the front of its Layout (whole canvas), or back into the layout */
void layout_solo_toggle(HWND hwnd, RataWinState* ws, int wi) {
    if (!wire_is_layout_view(ws->app, wi)) return;
    RataNode* lay = &ws->app->nodes[ws->app->wires[wi].dst_node];
    lay->lay_solo_wire = (lay->lay_solo_wire == wi) ? -1 : wi;
    int a = get_active_insp_node(ws);
    if (a >= 0) rata_screen_preview_sync(a, ws->app);
    rata_export_update_live(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Layout view opacity slider (1 % steps) */
void lay_opacity_drag(RataWinState* ws, int sni, POINT pt) {
    int wi = ws->lay_op_wire;
    if (wi < 0 || wi >= RATA_MAX_WIRES || !ws->app->wires[wi].used) return;
    for (int k = 0; k < ws->lay_ui_cnt; ++k) {
        if (ws->lay_ui[k].wire_idx != wi) continue;
        RECT tr = ws->lay_ui[k].sld_opacity;
        int tw = tr.right - tr.left;
        float t = (tw > 1) ? (float)(pt.x - tr.left) / (float)tw : 1.0f;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        float tr_ = 1.0f - roundf(t * 100.0f) / 100.0f;
        if (fabsf(tr_ - ws->app->wires[wi].vid_transp) < 0.0001f) return;
        ws->app->wires[wi].vid_transp = tr_;
        refresh_video_node(ws->app, sni);
        return;
    }
}

/* Layout fullscreen switch slider: 0 (cut) .. 1000 ms in 50 ms steps */
void lay_fade_drag(RataWinState* ws, int sni, POINT pt) {
    RECT tr = ws->ih.r_insp_lay_fade;
    int tw = tr.right - tr.left;
    float t = (tw > 1) ? (float)(pt.x - tr.left) / (float)tw : 0.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    RataNode* nd = &ws->app->nodes[sni];
    nd->lay_fade_ms = (uint16_t)(lroundf(t * 20.0f) * 50);
    refresh_video_node(ws->app, sni);
}
/* A key typed while a view's hotkey is being set */
void hotkey_capture_key(HWND hwnd, RataWinState* ws, WPARAM vk) {
    int wi = ws->hk_cap_wire;
    if (!wire_is_layout_view(ws->app, wi)) { ws->hk_cap_wire = -1; return; }
    if (rata_hotkey_is_modifier(vk)) return;   /* wait for the key */
    UINT mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;
    if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
    RataWire* wr = &ws->app->wires[wi];
    if (vk == VK_ESCAPE && !mods) {
        /* cancelled */
    } else if ((vk == VK_BACK || vk == VK_DELETE) && !mods) {
        wr->vid_hotkey = 0;
        rata_config_save(ws->app);
    } else {
        bool bare_ok = (vk >= VK_F1 && vk <= VK_F24 && vk != VK_F12) || (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ||
                       vk == VK_PAUSE || vk == VK_SCROLL || vk == VK_INSERT || vk == VK_HOME || vk == VK_END ||
                       vk == VK_PRIOR || vk == VK_NEXT;
        if (!mods && !bare_ok) {
            set_toast(ws, vk == VK_F12 ? L"F12 is reserved by Windows: add Ctrl, Alt or Shift"
                                       : L"Add Ctrl, Alt or Shift: a bare key would stop typing in every app", 2600);
            InvalidateRect(hwnd, NULL, FALSE);
            return;   /* still waiting */
        }
        uint16_t hk = (uint16_t)((vk & 0xFFu) | (mods << 8));
        wchar_t name[48], msg[200];
        rata_hotkey_name(hk, name, 48);
        /* One key, one job: a key some other view, position or the piano holds is refused */
        RataHotkeyOwner self = { RATA_HKO_VIEW, wi, 0 };
        if (wr->derived && wr->pw_owner >= 0) { self.a = wr->pw_owner; self.b = 1; }
        char owner[160];
        if (rata_hotkey_owner(ws->app, hk, &self, NULL, owner, (int)sizeof(owner))) {
            wchar_t wo[160];
            MultiByteToWideChar(CP_UTF8, 0, owner, -1, wo, 160);
            swprintf(msg, 200, L"%ls is already used by %ls: press another key", name, wo);
            set_toast(ws, msg, 3200);
            InvalidateRect(hwnd, NULL, FALSE);
            return;   /* still waiting */
        }
        swprintf(msg, 200, L"%ls brings this view to the front (again: back to the layout)", name);
        wr->vid_hotkey = hk;
        if (wr->derived) rata_variant_writeback(ws->app);   /* kept on its port wire */
        rata_config_save(ws->app);
        set_toast(ws, msg, 2600);
    }
    ws->hk_cap_wire = -1;
    hotkeys_sync(hwnd, ws);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* ---- Variants ------------------------------------------------------------------------------
   The inside of a variant opens in a floating panel (rata_varpanel): the same map, scoped to
   the variant (rata_canvas_set_scope), with its own view. While it is open cfg zoom / pan are
   the inside's view and the main map's wait in app->main_*. */
void variant_panel_layout(RataWinState* ws) {
    RataAppState* st = ws->app;
    if (!st->map_scope || !ws->surf.hdc) return;
    /* Between the library and the inspector, when they are open */
    RECT room = get_base_vp(ws);
    if (ws->left_open) room.left += RATA_LEFT_W;
    if (get_active_insp_node(ws) >= 0) room.right -= insp_width(ws);
    if (room.right - room.left < 360) room = get_base_vp(ws);
    rata_varpanel_layout(&ws->vpanel, room, &st->variants[st->map_scope - 1], ws->surf.hdc, ws->f_bold, ws->f_reg);
}

/* ---- What flips the mute of a source --------------------------------------------------------
   A key, button, pedal or pad (rata_trigger), each press or while it is down. It is something that
   happens, not a step: Ctrl+Z does not open a microphone. */
void mute_changed(HWND hwnd, RataWinState* ws, int ni) {
    if (ws->app->nodes[ni].kind == RATA_NODE_SCREEN) sync_screen_node_preview_and_layouts(ws->app, ni);
    else rata_audio_sync(ws->audio);
    rata_config_save(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
}

static void mute_set(HWND hwnd, RataWinState* ws, int ni, bool muted, bool held) {
    static RataNode was;
    RataNode* nd = &ws->app->nodes[ni];
    if (nd->muted == muted && (nd->mute_held != 0u) == held) return;
    was = *nd;
    nd->muted     = muted;
    nd->mute_held = held ? 1u : 0u;
    rata_undo_merge(&ws->undo, RATA_T_NODES, ni, &was, nd);
    mute_changed(hwnd, ws, ni);
}

/* As it is without what is held down */
static void mute_let_go(HWND hwnd, RataWinState* ws, int ni) {
    const RataNode* nd = &ws->app->nodes[ni];
    if (nd->mute_held) mute_set(hwnd, ws, ni, !nd->muted, false);
}

void mute_keys_sync(HWND hwnd, RataWinState* ws) {
    static RataTrigger want[256];
    const RataAppState* st = ws->app;
    int      n = 0;
    if (ws->mk_cap >= 0 && (!st->nodes[ws->mk_cap].used || ws->mk_cap != get_active_insp_node(ws))) ws->mk_cap = -1;
    uint32_t sig = ws->mk_cap >= 0 ? 1u : 2166136261u;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (nd->mute_held && (nd->used || nd->parked) && (!ws->share || rata_share_is_host(ws->share)) && rata_share_owner(ws->share, nd->mute_own) < 0) mute_let_go(hwnd, ws, i);      /* who held it left */
        if (!nd->used || !nd->mute_by.kind || !rata_node_is_source(nd->kind) || !rata_share_mine(nd->mute_own) || n >= 256) continue;
        int k = 0;
        while (k < n && !rata_trigger_same(&want[k], &nd->mute_by)) k++;
        if (k < n) continue;
        want[n++] = nd->mute_by;
        sig = (sig ^ nd->mute_by.dev) * 16777619u;
        sig = (sig ^ ((uint32_t)nd->mute_by.code << 16 | (uint32_t)nd->mute_by.mods << 8 | nd->mute_by.kind)) * 16777619u;
    }
    if (sig == ws->mk_sig) return;
    ws->mk_sig = sig;
    rata_trigger_want(want, n, ws->mk_cap >= 0);
}

static bool typing_here(const RataWinState* ws) {
    return ws->modal_mode != MODAL_NONE || (ws->lib.search_focus && ws->left_open) || ws->team.focus;
}

/* What was pressed while the key of a source is being set */
static void mute_key_learn(HWND hwnd, RataWinState* ws, const RataTrigger* t) {
    RataNode* nd = &ws->app->nodes[ws->mk_cap];
    const bool key = t->kind == RATA_TRIG_KEY;
    ws->mk_eat = key ? t->code : 0;
    if (key && t->code == VK_ESCAPE && !t->mods) {
        set_toast(ws, L"Key not changed", 1200);
    } else if (key && (t->code == VK_BACK || t->code == VK_DELETE) && !t->mods) {
        mute_let_go(hwnd, ws, ws->mk_cap);
        memset(&nd->mute_by, 0, sizeof(nd->mute_by));
        set_toast(ws, L"Key cleared", 1200);
    } else {
        wchar_t name[120], msg[300], wo[160];
        char    owner[160];
        RataHotkeyOwner self = { RATA_HKO_MUTE, ws->mk_cap, 0 };
        rata_trigger_name(t, name, 120);
        if (key && rata_hotkey_owner(ws->app, (uint16_t)(t->code | t->mods << 8), &self, NULL, owner, (int)sizeof(owner))) {
            MultiByteToWideChar(CP_UTF8, 0, owner, -1, wo, 160);
            swprintf(msg, 300, L"%ls is already used by %ls: press another one", name, wo);
            set_toast(ws, msg, 3200);
            ws->mk_sig = 0u;                                   /* still waiting: ask again */
            InvalidateRect(hwnd, NULL, FALSE);
            return;
        }
        static const RataOwner kHere = { 1u, 0u };             /* the host, whoever looks at it */
        mute_let_go(hwnd, ws, ws->mk_cap);
        nd->mute_by  = *t;
        nd->mute_own = ws->share && !rata_share_is_host(ws->share) ? rata_share_my_owner() : kHere;
        const bool types = key && !rata_hotkey_global_ok((uint16_t)(t->code | t->mods << 8)) && !(t->code >= VK_LSHIFT && t->code <= VK_RMENU);
        swprintf(msg, 300, types ? L"%ls mutes or unmutes %ls. It does so too when you type it in another program" : L"%ls mutes or unmutes %ls, also from other programs", name, wtxt(nd->name));
        set_toast(ws, msg, types ? 5000 : 2800);
    }
    ws->mk_cap = -1;
    rata_config_save(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
}

void mute_keys_pump(HWND hwnd, RataWinState* ws) {
    RataTriggerEvent e;
    while (rata_trigger_next(&e)) {
        if (ws->mk_cap >= 0) { if (e.down) mute_key_learn(hwnd, ws, &e.what); continue; }
        const bool types = e.what.kind == RATA_TRIG_KEY && !(e.what.mods & (MOD_CONTROL | MOD_ALT)) && GetForegroundWindow() == hwnd && typing_here(ws);
        for (int i = 0; i < rata_top.nodes; ++i) {
            const RataNode* nd = &ws->app->nodes[i];
            if ((!nd->used && !nd->parked) || !rata_node_is_source(nd->kind) || !rata_trigger_same(&nd->mute_by, &e.what) || !rata_share_mine(nd->mute_own)) continue;
            if (!e.down)                             mute_let_go(hwnd, ws, i);
            else if (!nd->used || types)             continue;
            else if (!nd->mute_while)                mute_set(hwnd, ws, i, !nd->muted, false);
            else if (!nd->mute_held)                 mute_set(hwnd, ws, i, !nd->muted, true);
        }
    }
    mute_keys_sync(hwnd, ws);
}

/* A key typed in RATA that flips a mute does nothing else here */
bool mute_key_takes(RataWinState* ws, WPARAM vk) {
    if (typing_here(ws)) return false;
    const unsigned mods = (key_down(VK_CONTROL) ? (unsigned)MOD_CONTROL : 0u) | (key_down(VK_MENU) ? (unsigned)MOD_ALT : 0u) | (key_down(VK_SHIFT) ? (unsigned)MOD_SHIFT : 0u);
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (nd->used && nd->mute_by.kind == RATA_TRIG_KEY && nd->mute_by.code == vk && nd->mute_by.mods == mods && rata_node_is_source(nd->kind) && rata_share_mine(nd->mute_own)) return true;
    }
    return false;
}

bool mute_key_click(HWND hwnd, RataWinState* ws, int ni, POINT pt, int was_cap) {
    RataNode* nd = &ws->app->nodes[ni];
    if (!rata_node_is_source(nd->kind)) return false;
    if (PtInRect(&ws->ih.r_insp_mk, pt)) {
        if (was_cap != ni) ws->mk_cap = ni;
        mute_keys_sync(hwnd, ws);
    } else if (PtInRect(&ws->ih.r_insp_mk_while, pt)) {
        mute_let_go(hwnd, ws, ni);
        nd->mute_while = !nd->mute_while;
        rata_config_save(ws->app);
    } else if (PtInRect(&ws->ih.r_insp_mk_off, pt)) {
        mute_let_go(hwnd, ws, ni);
        memset(&nd->mute_by, 0, sizeof(nd->mute_by));
        rata_config_save(ws->app);
    } else return false;
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

/* Mute / Unmute the selected nodes, wires and port wires: all muted when any was not */
void mute_selection(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    bool any = false, any_unmuted = false;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !ws->sel_nodes[i]) continue;
        any = true;
        if (!st->nodes[i].muted) any_unmuted = true;
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        if (!st->wires[w].used || !ws->sel_wires[w]) continue;
        any = true;
        if (!st->wires[w].muted) any_unmuted = true;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (!st->pwires[i].used || !ws->sel_pwires[i]) continue;
        any = true;
        if (!st->pwires[i].props.muted) any_unmuted = true;
    }
    if (!any) return;
    for (int i = 0; i < rata_top.nodes; ++i)       if (st->nodes[i].used && ws->sel_nodes[i]) { st->nodes[i].muted = any_unmuted; st->nodes[i].mute_held = 0u; }
    for (int w = 0; w < rata_top.wires; ++w)       if (st->wires[w].used && ws->sel_wires[w]) st->wires[w].muted = any_unmuted;
    for (int i = 0; i < rata_top.pwires; ++i)  if (st->pwires[i].used && ws->sel_pwires[i]) st->pwires[i].props.muted = any_unmuted;
    /* Port wires and Variant nodes mute through the wires derived from them */
    rata_variant_rebuild(st);
    variant_resync(hwnd, ws, NULL);
    rata_audio_sync(ws->audio);
    rata_config_save(st);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Only Variant Input / Output are selected: nothing Delete can take away */
bool fixed_only_selected(const RataWinState* ws) {
    int fixed = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (!nd->used || !ws->sel_nodes[i]) continue;
        if (nd->kind != RATA_NODE_VAR_IN && nd->kind != RATA_NODE_VAR_OUT) return false;
        fixed++;
    }
    for (int w = 0; w < rata_top.wires; ++w) if (ws->app->wires[w].used && ws->sel_wires[w]) return false;
    for (int n = 0; n < rata_top.notes; ++n) if (ws->app->notes[n].used && ws->sel_notes[n]) return false;
    for (int i = 0; i < rata_top.pwires; ++i) if (ws->sel_pwires[i]) return false;
    return fixed > 0;
}

void clear_selection(RataWinState* ws) {
    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    ws->hov_pwire    = -1;
    ws->hov_wire     = -1;
    ws->hov_pin_node = -1;
    ws->hov_tab_node = -1;
    ws->notes_ui.open_node = -1;
    if (ws->insp_node_idx >= 0) {
        ws->insp_node_idx = -1;
        rata_screen_preview_sync(-1, NULL);
    }
}

/* The view that shows all the shown position holds */
static void variant_panel_fit(RataWinState* ws) {
    RataAppState* st = ws->app;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i)) continue;
        if (nd->x < x0) x0 = nd->x;
        if (nd->y < y0) y0 = nd->y;
        if (nd->x + nd->w > x1) x1 = nd->x + nd->w;
        if (nd->y + nd->h > y1) y1 = nd->y + nd->h;
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind != RATA_NOTE_MAP || nt->variant != st->map_scope) continue;
        if (nt->x < x0) x0 = nt->x;
        if (nt->y < y0) y0 = nt->y;
        if (nt->x + nt->w > x1) x1 = nt->x + nt->w;
        if (nt->y + nt->h > y1) y1 = nt->y + nt->h;
    }
    if (x1 < x0) { x0 = -100.0f; x1 = 100.0f; y0 = -100.0f; y1 = 100.0f; }
    RECT m = ws->vpanel.map;
    float mw = (float)(m.right - m.left) - 120.0f, mh = (float)(m.bottom - m.top) - 100.0f;
    if (mw < 100.0f) mw = 100.0f;
    if (mh < 100.0f) mh = 100.0f;
    float zx = mw / (x1 - x0 + 1.0f), zy = mh / (y1 - y0 + 1.0f);
    float z = (zx < zy) ? zx : zy;
    if (z < 0.35f) z = 0.35f;
    if (z > 1.10f) z = 1.10f;
    st->cfg.zoom  = z;
    st->cfg.pan_x = 0.5f * (x0 + x1);
    st->cfg.pan_y = 0.5f * (y0 + y1);
}

void variant_panel_close(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    if (!st->map_scope) return;
    int v = (int)st->map_scope - 1;
    if (v < RATA_MAX_VARIANTS && st->variants[v].used) {
        st->variants[v].view_zoom  = st->cfg.zoom;
        st->variants[v].view_pan_x = st->cfg.pan_x;
        st->variants[v].view_pan_y = st->cfg.pan_y;
    }
    ws->anim.active = false;
    st->cfg.zoom  = st->main_zoom;
    st->cfg.pan_x = st->main_pan_x;
    st->cfg.pan_y = st->main_pan_y;
    st->map_scope = 0;
    rata_canvas_set_scope(0);
    if (ws->vhk_cap >= 0) { ws->vhk_cap = -1; vhotkeys_sync(hwnd, ws); }
    clear_selection(ws);
    memset(&ws->vpanel, 0, sizeof(ws->vpanel));
    ws->vp_hov.part = RATA_VP_NONE;
    rata_config_save(st);
    InvalidateRect(hwnd, NULL, FALSE);
}

void variant_panel_open(HWND hwnd, RataWinState* ws, int v) {
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || st->map_scope == (uint8_t)(v + 1)) return;
    if (st->map_scope) variant_panel_close(hwnd, ws);
    ws->anim.active = false;
    st->main_zoom  = st->cfg.zoom;
    st->main_pan_x = st->cfg.pan_x;
    st->main_pan_y = st->cfg.pan_y;
    st->map_scope  = (uint8_t)(v + 1);
    rata_canvas_set_scope(st->map_scope);
    clear_selection(ws);
    variant_panel_layout(ws);
    const RataVariant* va = &st->variants[v];
    if (va->view_zoom > 0.0f) {
        st->cfg.zoom  = va->view_zoom;
        st->cfg.pan_x = va->view_pan_x;
        st->cfg.pan_y = va->view_pan_y;
    } else {
        variant_panel_fit(ws);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The variant module changes the state; here the engines follow. `before` is the node array
   from before the change (NULL: the nodes did not change, only wiring). */
void variant_resync(HWND hwnd, RataWinState* ws, const RataNode* before) {
    RataAppState* st = ws->app;
    /* The open variant is gone (dissolved, undone): back to the main map */
    if (st->map_scope && !st->variants[st->map_scope - 1].used) variant_panel_close(hwnd, ws);
    for (int i = 0; before && i < rata_top.nodes; ++i) {
        if (!before[i].used || (st->nodes[i].used && st->nodes[i].kind == before[i].kind)) continue;
        if (before[i].kind == RATA_NODE_EXPORT) rata_export_stop(i);
        if (before[i].kind == RATA_NODE_STREAM) rata_stream_stop(i);
    }
    for (int i = 0; i < rata_top.nodes; ++i) if (!st->nodes[i].used) ws->sel_nodes[i] = false;
    for (int w = 0; w < rata_top.wires; ++w) if (!st->wires[w].used || st->wires[w].derived) ws->sel_wires[w] = false;
    for (int i = 0; i < rata_top.pwires; ++i) if (!st->pwires[i].used || st->pwires[i].parked) ws->sel_pwires[i] = false;
    if (ws->insp_node_idx >= 0 && !st->nodes[ws->insp_node_idx].used) {
        ws->insp_node_idx = -1;
        rata_screen_preview_sync(-1, NULL);
    }
    if (ws->notes_ui.open_node >= 0       && !st->nodes[ws->notes_ui.open_node].used)       ws->notes_ui.open_node = -1;
    if (ws->notes_ui.open_param_node >= 0 && !st->nodes[ws->notes_ui.open_param_node].used) ws->notes_ui.open_param_node = -1;
    ws->hov_wire     = -1;
    ws->hov_pin_node = -1;
    ws->hov_pwire    = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        if (nd->kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    if (get_active_insp_node(ws) >= 0) rata_screen_preview_sync(get_active_insp_node(ws), st);
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    ws->var_sig = rata_variant_signature(st);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Something the variants depend on changed (a node or wire deleted, undo...): make the
   derived wires again */
void variant_poll(HWND hwnd, RataWinState* ws) {
    uint32_t sig = rata_variant_signature(ws->app);
    if (sig == ws->var_sig) return;
    rata_variant_rebuild(ws->app);
    variant_resync(hwnd, ws, NULL);
}

void toast_utf8(RataWinState* ws, const char* msg, DWORD ms) {
    wchar_t w[200];
    MultiByteToWideChar(CP_UTF8, 0, msg, -1, w, 200);
    set_toast(ws, w, ms);
}

void variant_switch_ui(HWND hwnd, RataWinState* ws, int v, int pos) {
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || pos < 0 || pos >= st->variants[v].n_pos) return;
    if (st->variants[v].active == pos) return;
    const RataNode* before = nodes_before(st);
    rata_variant_switch(st, v, pos);
    variant_resync(hwnd, ws, before);
    wchar_t msg[96], nm[48];
    MultiByteToWideChar(CP_UTF8, 0, st->variants[v].name, -1, nm, 48);
    swprintf(msg, 96, L"%ls · position %d", nm, pos + 1);
    set_toast(ws, msg, 1200);
}

/* The next key typed becomes position p's key (see vhotkey_capture_key) */
void variant_key_capture(HWND hwnd, RataWinState* ws, int v, int p) {
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || p < 0 || p >= st->variants[v].n_pos) return;
    ws->vhk_cap = v * RATA_VARIANT_MAX_POS + p;
    vhotkeys_sync(hwnd, ws);   /* none registered while one is typed, so every key reaches RATA */
    char lbl[RATA_VARIANT_POS_NAME];
    wchar_t wl[RATA_VARIANT_POS_NAME], msg[128];
    rata_variant_pos_label(&st->variants[v], p, lbl, (int)sizeof(lbl));
    MultiByteToWideChar(CP_UTF8, 0, lbl, -1, wl, RATA_VARIANT_POS_NAME);
    swprintf(msg, 128, L"Press the key for %ls%ls (Esc: cancel, Delete: none)", st->variants[v].pos_name[p][0] ? L"" : L"position ", wl);
    set_toast(ws, msg, 8000);
    InvalidateRect(hwnd, NULL, FALSE);
}

void variant_add_pos_ui(HWND hwnd, RataWinState* ws, int v) {
    const char* err = NULL;
    const RataNode* before = nodes_before(ws->app);
    if (!rata_variant_add_position(ws->app, v, &err)) {
        if (err) toast_utf8(ws, err, 2600);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    variant_resync(hwnd, ws, before);
    wchar_t msg[96];
    swprintf(msg, 96, L"Position %d: changes made now stay in it", ws->app->variants[v].active + 1);
    set_toast(ws, msg, 2400);
}

void variant_delete_pos_ui(HWND hwnd, RataWinState* ws, int v, int pos) {
    const RataNode* before = nodes_before(ws->app);
    if (!rata_variant_delete_position(ws->app, v, pos)) return;
    variant_resync(hwnd, ws, before);
    set_toast(ws, L"Position deleted", 1400);
}

void variant_dissolve_ui(HWND hwnd, RataWinState* ws, int v) {
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return;
    int n_pos = st->variants[v].n_pos;
    const RataNode* before = nodes_before(st);
    rata_variant_dissolve(st, v);
    variant_resync(hwnd, ws, before);
    set_toast(ws, n_pos > 1 ? L"Variant removed: the shown position stays as plain nodes (Ctrl+Z brings it back)"
                            : L"Variant removed: its nodes stay, wired as before", 3200);
}

void variant_create_ui(HWND hwnd, RataWinState* ws) {
    const char* err = NULL;
    int v = rata_variant_create(ws->app, ws->sel_nodes, ws->sel_notes, &err);
    if (v < 0) {
        if (err) toast_utf8(ws, err, 3000);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    variant_resync(hwnd, ws, NULL);
    set_toast(ws, L"Variant created · double-click it to edit its positions", 2400);
}

void vhotkeys_sync(HWND hwnd, RataWinState* ws) {
    bool capturing = ws->vhk_cap >= 0 || ws->hk_cap_wire >= 0 || ws->mk_cap >= 0;
    uint32_t sig = 2166136261u;
    for (int v = 0; v < rata_top.variants && !capturing; ++v) {
        const RataVariant* va = &ws->app->variants[v];
        if (!va->used) continue;
        for (int p = 0; p < va->n_pos; ++p) {
            if (va->hotkey[p] && rata_hotkey_global_ok(va->hotkey[p])) sig = (sig ^ ((uint32_t)(v * 16 + p) * 65536u + va->hotkey[p])) * 16777619u;
        }
    }
    if (capturing) sig = 0;
    if (sig == ws->vhk_sig) return;
    ws->vhk_sig = sig;
    for (int k = 0; k < rata_top.variants * RATA_VARIANT_MAX_POS; ++k) {
        if (ws->vhk_reg[k]) { UnregisterHotKey(hwnd, RATA_VHOTKEY_BASE + k); ws->vhk_reg[k] = false; }
    }
    if (capturing) return;
    for (int v = 0; v < rata_top.variants; ++v) {
        const RataVariant* va = &ws->app->variants[v];
        if (!va->used) continue;
        for (int p = 0; p < va->n_pos; ++p) {
            uint16_t hk = va->hotkey[p];
            if (!hk || !rata_hotkey_global_ok(hk)) continue;
            int k = v * RATA_VARIANT_MAX_POS + p;
            if (RegisterHotKey(hwnd, RATA_VHOTKEY_BASE + k, (UINT)(hk >> 8) | MOD_NOREPEAT, hk & 0xFFu)) ws->vhk_reg[k] = true;
        }
    }
}

void vhotkeys_unregister_all(HWND hwnd, RataWinState* ws) {
    for (int k = 0; k < rata_top.variants * RATA_VARIANT_MAX_POS; ++k) {
        if (ws->vhk_reg[k]) { UnregisterHotKey(hwnd, RATA_VHOTKEY_BASE + k); ws->vhk_reg[k] = false; }
    }
    ws->vhk_sig = 0;
}

/* A key typed while a position's key is being set */
void vhotkey_capture_key(HWND hwnd, RataWinState* ws, WPARAM vk) {
    int v = ws->vhk_cap / RATA_VARIANT_MAX_POS, p = ws->vhk_cap % RATA_VARIANT_MAX_POS;
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || p >= st->variants[v].n_pos) { ws->vhk_cap = -1; return; }
    if (rata_hotkey_is_modifier(vk)) return;   /* wait for the key */
    UINT mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;
    if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
    if (vk == VK_ESCAPE && !mods) {
        set_toast(ws, L"Key not changed", 1200);
    } else if ((vk == VK_BACK || vk == VK_DELETE) && !mods) {
        st->variants[v].hotkey[p] = 0;
        rata_config_save(st);
        set_toast(ws, L"Key cleared", 1200);
    } else if (vk == VK_F12 && !mods) {
        set_toast(ws, L"F12 is reserved by Windows: add Ctrl, Alt or Shift", 2400);
        return;   /* still waiting */
    } else {
        uint16_t hk = (uint16_t)((vk & 0xFFu) | (mods << 8));
        wchar_t name[48], msg[200];
        rata_hotkey_name(hk, name, 48);
        /* One key, one job: a key another position (of any variant), a Layout view or the
           piano holds is refused */
        RataHotkeyOwner self = { RATA_HKO_POSITION, v, p };
        char owner[160];
        if (rata_hotkey_owner(st, hk, &self, NULL, owner, (int)sizeof(owner))) {
            wchar_t wo[160];
            MultiByteToWideChar(CP_UTF8, 0, owner, -1, wo, 160);
            swprintf(msg, 200, L"%ls is already used by %ls: press another key", name, wo);
            set_toast(ws, msg, 3200);
            InvalidateRect(hwnd, NULL, FALSE);
            return;   /* still waiting */
        }
        st->variants[v].hotkey[p] = hk;
        rata_config_save(st);
        char lbl[RATA_VARIANT_POS_NAME];
        wchar_t wl[RATA_VARIANT_POS_NAME];
        rata_variant_pos_label(&st->variants[v], p, lbl, (int)sizeof(lbl));
        MultiByteToWideChar(CP_UTF8, 0, lbl, -1, wl, RATA_VARIANT_POS_NAME);
        if (rata_hotkey_global_ok(hk)) swprintf(msg, 200, L"%ls switches to %ls, also from other apps", name, wl);
        else swprintf(msg, 200, L"%ls switches to %ls while RATA has the focus", name, wl);
        set_toast(ws, msg, 2800);
    }
    ws->vhk_cap = -1;
    vhotkeys_sync(hwnd, ws);
    hotkeys_sync(hwnd, ws);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* A key pressed in RATA that switches a position (keys Windows does not deliver as hotkeys) */
bool vhotkey_local(HWND hwnd, RataWinState* ws, WPARAM vk) {
    UINT mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;
    if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
    uint16_t hk = (uint16_t)((vk & 0xFFu) | (mods << 8));
    for (int v = 0; v < rata_top.variants; ++v) {
        const RataVariant* va = &ws->app->variants[v];
        if (!va->used) continue;
        for (int p = 0; p < va->n_pos; ++p) {
            if (va->hotkey[p] != hk || ws->vhk_reg[v * RATA_VARIANT_MAX_POS + p]) continue;
            variant_switch_ui(hwnd, ws, v, p);
            return true;
        }
    }
    return false;
}
