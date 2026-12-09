/* Editing the map: copying wires and nodes, inserting, replacing and swapping processors, aligning, the
   clipboard, duplicates (also in parallel), copying settings between nodes, fitting and arranging the map. */
#include "ui/rata_win.h"

/* ---- Graph editing: Replace, Insert, Align ------------------------------------------------- */

/* Adds a copy of a wire (mute flag and Layout placement included).
   Returns 1 when added, 2 when that wire already exists, 0 when not allowed or no room. */
int add_wire_copy(RataAppState* st, const RataWire* w) {
    for (int i = 0; i < rata_top.wires; ++i) {
        const RataWire* e = &st->wires[i];
        if (e->used && e->src_node == w->src_node && e->src_pin == w->src_pin &&
            e->dst_node == w->dst_node && e->dst_pin == w->dst_pin) return 2;
    }
    if (!rata_graph_can_connect(st, w->src_node, w->src_pin, w->dst_node, w->dst_pin)) return 0;
    int i = rata_take_wire_slot(st);
    if (i < 0) return 0;
    st->wires[i]          = *w;
    st->wires[i].used     = true;
    st->wires[i].parked   = false;
    st->wires[i].derived  = false;
    st->wires[i].pw_owner = -1;
    st->wires[i].variant  = st->nodes[w->src_node].variant;
    st->wires[i].vpos     = st->nodes[w->src_node].vpos;
    return 1;
}

/* Media of a wire a processor can be inserted on: audio or video signal wires, not the
   encoder -> Export ones. RATA_MEDIA_NONE otherwise. */
static RataMedia wire_insert_media(const RataAppState* st, int w) {
    const RataWire* wr = &st->wires[w];
    if (!wr->used || wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES ||
        wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) return RATA_MEDIA_NONE;
    if (rata_node_is_encoder(st->nodes[wr->src_node].kind) || rata_node_is_export(st->nodes[wr->dst_node].kind)) {
        return RATA_MEDIA_NONE;
    }
    return rata_graph_pin_media(st, wr->src_node, false, wr->src_pin);
}

/* A port wire takes a processor like a wire: its media, none toward an export or from an encoder */
static RataMedia pwire_insert_media(const RataAppState* st, int pw) {
    int sn, sp, dn, dp;
    if (pw < 0 || pw >= RATA_MAX_PORT_WIRES || !st->pwires[pw].used || !rata_variant_pwire_ends(st, pw, &sn, &sp, &dn, &dp)) {
        return RATA_MEDIA_NONE;
    }
    if (rata_node_is_encoder(st->nodes[sn].kind) || rata_node_is_export(st->nodes[dn].kind)) return RATA_MEDIA_NONE;
    return rata_variant_port_media(st->pwires[pw].port_pin);
}

/* Common insert media of the selected wires; 0 when none are selected, media are mixed or
   one of them cannot take a processor */
int sel_insert_media(const RataWinState* ws) {
    int media = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        if (!ws->app->wires[w].used || !ws->sel_wires[w]) continue;
        RataMedia m = wire_insert_media(ws->app, w);
        if (m == RATA_MEDIA_NONE || (media != 0 && (int)m != media)) return 0;
        media = (int)m;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (!ws->sel_pwires[i] || !ws->app->pwires[i].used) continue;
        RataMedia m = pwire_insert_media(ws->app, i);
        if (m == RATA_MEDIA_NONE || (media != 0 && (int)m != media)) return 0;
        media = (int)m;
    }
    return media;
}

/* Replace: the new node takes the place and the outside wires of the old ones (one node, or
   every node of a selection: they all become this single node), then the old ones go.
   Wires between the old nodes go with them. Pins map by index (wrapping when the new node
   has fewer); wires the new node cannot take are dropped and reported. */
static void replace_nodes_with(RataWinState* ws, const bool* olds, int new_idx) {
    RataAppState* st = ws->app;
    RataNode* nn = &st->nodes[new_idx];
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    int n_old = 0, n_muted = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!olds[i] || i == new_idx || !st->nodes[i].used) continue;
        const RataNode* on = &st->nodes[i];
        if (on->x < x0) x0 = on->x;
        if (on->y < y0) y0 = on->y;
        if (on->x + on->w > x1) x1 = on->x + on->w;
        if (on->y + on->h > y1) y1 = on->y + on->h;
        n_old++;
        if (on->muted) n_muted++;
    }
    if (n_old == 0) return;
    nn->x     = 0.5f * (x0 + x1 - nn->w);
    nn->y     = 0.5f * (y0 + y1 - nn->h);
    nn->muted = (n_muted == n_old);

    static RataWire saved[RATA_MAX_WIRES];
    int ns = 0, lost = 0;
    bool new_sc = rata_node_has_sidechain(nn);
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived) continue;   /* port wires were moved above */
        bool s_old = wr->src_node >= 0 && wr->src_node < RATA_MAX_NODES && olds[wr->src_node];
        bool d_old = wr->dst_node >= 0 && wr->dst_node < RATA_MAX_NODES && olds[wr->dst_node];
        if (s_old == d_old) continue;   /* both inside: dropped with the old nodes */
        if (d_old && !new_sc && is_sidechain_pin(st, wr->dst_node, wr->dst_pin)) { lost++; continue; }   /* not into L or R */
        saved[ns++] = *wr;
    }
    /* Node notes move to the new node; setting notes only when it has the same settings */
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind == RATA_NOTE_MAP || nt->node < 0 || nt->node >= RATA_MAX_NODES || !olds[nt->node]) continue;
        const RataNode* on = &st->nodes[nt->node];
        bool same_settings = (on->kind == nn->kind && on->proc_type == nn->proc_type);
        if (nt->kind == RATA_NOTE_NODE || same_settings) nt->node = new_idx;
    }
    /* Inside a variant the new node takes the old one's place there, port wires included */
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!olds[i] || i == new_idx || !st->nodes[i].used) continue;
        if (st->nodes[i].variant && rata_variant_kind_ok(nn->kind)) {
            nn->variant = st->nodes[i].variant;
            nn->vpos    = st->nodes[i].vpos;
        }
        break;
    }
    for (int p = 0; p < rata_top.pwires; ++p) {
        RataPortWire* pw = &st->pwires[p];
        if (!pw->used || pw->node < 0 || pw->node >= RATA_MAX_NODES || pw->node == new_idx || !olds[pw->node]) continue;
        if (pw->inner != (nn->variant != 0)) continue;
        int nin2 = 0, nout2 = 0;
        rata_graph_pin_counts(st, new_idx, &nin2, &nout2);
        bool node_in = pw->inner ? (pw->side == 0) : (pw->side == 1);
        int n = node_in ? nin2 : nout2;
        if (n <= 0) continue;
        if (node_in && !new_sc && is_sidechain_pin(st, pw->node, pw->node_pin)) { pw->used = false; lost++; continue; }
        pw->node = new_idx;
        pw->node_pin %= n;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (olds[i] && i != new_idx && st->nodes[i].used) delete_node_and_wires(ws, i);
    }

    int nin = 0, nout = 0;
    rata_graph_pin_counts(st, new_idx, &nin, &nout);
    for (int i = 0; i < ns; ++i) {
        RataWire c  = saved[i];
        bool     ok = true;
        if (olds[c.src_node]) {
            if (nout <= 0) ok = false;
            else { c.src_node = new_idx; c.src_pin %= nout; }
        } else {
            if (nin <= 0) ok = false;
            else { c.dst_node = new_idx; c.dst_pin %= nin; }
        }
        if (!ok || add_wire_copy(st, &c) == 0) lost++;
    }
    if (lost > 0) {
        wchar_t msg[96];
        swprintf(msg, 96, L"Replaced \u2014 %d wire%ls could not be kept", lost, lost == 1 ? L"" : L"s");
        set_toast(ws, msg, 2600);
    }
}

/* The two selected nodes, when exactly two are */
bool selected_pair(const RataWinState* ws, int* a, int* b) {
    int n = 0;
    *a = *b = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!ws->app->nodes[i].used || !ws->sel_nodes[i]) continue;
        if (n == 0) *a = i; else if (n == 1) *b = i;
        n++;
    }
    return n == 2;
}

/* Same kind, or kinds that replace each other (two processors, two inputs...) */
bool nodes_swappable(const RataAppState* st, int a, int b) {
    if (a < 0 || b < 0 || !st->nodes[a].used || !st->nodes[b].used) return false;
    if (st->nodes[a].variant != st->nodes[b].variant) return false;   /* one inside a variant, one out */
    if (rata_variant_is_special(st->nodes[a].kind) || rata_variant_is_special(st->nodes[b].kind)) return false;
    if (st->nodes[a].kind == st->nodes[b].kind) return true;
    int ga = rata_menu_replace_group(st, a);
    return ga >= 0 && ga == rata_menu_replace_group(st, b);
}

/* a and b trade places on the map and in the wiring, each keeping its own settings and
   notes: a chain A -> B becomes B -> A */
void swap_nodes(RataWinState* ws, int a, int b) {
    RataAppState* st = ws->app;
    if (!nodes_swappable(st, a, b)) return;
    if (node_is_recording(st, a) || node_is_recording(st, b)) {
        set_toast(ws, L"Can't swap a node that is recording or live", 2400);
        return;
    }
    RataNode* na = &st->nodes[a];
    RataNode* nb = &st->nodes[b];
    float cax = na->x + 0.5f * na->w, cay = na->y + 0.5f * na->h;
    float cbx = nb->x + 0.5f * nb->w, cby = nb->y + 0.5f * nb->h;
    na->x = cbx - 0.5f * na->w;  na->y = cby - 0.5f * na->h;
    nb->x = cax - 0.5f * nb->w;  nb->y = cay - 0.5f * nb->h;

    int ain = 0, aout = 0, bin = 0, bout = 0;
    rata_graph_pin_counts(st, a, &ain, &aout);
    rata_graph_pin_counts(st, b, &bin, &bout);
    int lost = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        bool ok = true;
        if (wr->src_node == a || wr->src_node == b) {
            int to = (wr->src_node == a) ? b : a, n = (to == a) ? aout : bout;
            if (n <= 0) ok = false; else { wr->src_node = to; wr->src_pin %= n; }
        }
        if (wr->dst_node == a || wr->dst_node == b) {
            int to = (wr->dst_node == a) ? b : a, n = (to == a) ? ain : bin;
            if (n <= 0 || (is_sidechain_pin(st, wr->dst_node, wr->dst_pin) && !rata_node_has_sidechain(&st->nodes[to]))) ok = false; else { wr->dst_node = to; wr->dst_pin %= n; }
        }
        if (!ok) { wr->used = false; ws->sel_wires[w] = false; lost++; }
    }
    /* Two wires the pin folding made identical: one stays */
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* x = &st->wires[w];
        if (!x->used) continue;
        for (int k = w + 1; k < rata_top.wires; ++k) {
            RataWire* y = &st->wires[k];
            if (y->used && y->src_node == x->src_node && y->dst_node == x->dst_node &&
                y->src_pin == x->src_pin && y->dst_pin == x->dst_pin) {
                y->used = false; ws->sel_wires[k] = false; lost++;
            }
        }
    }

    int both[2] = { a, b };
    for (int k = 0; k < 2; ++k) {
        int i = both[k];
        if (st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    if (get_active_insp_node(ws) >= 0) rata_screen_preview_sync(get_active_insp_node(ws), st);   /* the one previewed */
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (st->nodes[i].used && st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    if (lost > 0) {
        wchar_t msg[96];
        swprintf(msg, 96, L"Swapped — %d wire%ls could not be kept", lost, lost == 1 ? L"" : L"s");
        set_toast(ws, msg, 2600);
    }
}

static void replace_node_wires(RataWinState* ws, int old_idx, int new_idx) {
    static bool one[RATA_MAX_NODES];
    memset(one, 0, sizeof(one));
    one[old_idx] = true;
    replace_nodes_with(ws, one, new_idx);
}
static bool connect_any(RataAppState* st, int sn, int sp, int dn, int dp);

/* The wire let go over the empty map goes to the node just added there: its first pins that take
   it. A stereo pair comes whole (the other channel along the same way). */
static void loose_wire_connect(RataWinState* ws, int slot) {
    RataAppState* st = ws->app;
    int from = ws->wire_src_node, p0 = ws->wire_src_pin;
    bool from_in = ws->wire_src_is_in;
    ws->loose = false;
    if (from < 0 || from >= RATA_MAX_NODES || from == slot || !st->nodes[from].used) return;
    int fi = 0, fo = 0, ni = 0, no = 0;
    rata_canvas_node_pin_counts(st, from, &fi, &fo);
    rata_canvas_node_pin_counts(st, slot, &ni, &no);
    int n_from = from_in ? fi : fo, n_new = from_in ? no : ni, made = 0;
    RataMedia md = rata_graph_pin_media(st, from, from_in, p0);
    bool pair = md == RATA_MEDIA_AUDIO && n_from >= 2 && n_new >= 2 && p0 < 2 && !rata_node_is_export(st->nodes[from].kind) &&
                rata_graph_pin_media(st, from, from_in, 1 - p0) == md;
    for (int k = 0; k < (pair ? 2 : 1); ++k) {
        int fp = k ? 1 - p0 : p0;
        for (int t = 0; t < n_new; ++t) {
            int np = pair ? (fp + t) % n_new : t;
            if (from_in ? connect_any(st, slot, np, from, fp) : connect_any(st, from, fp, slot, np)) { made++; break; }
        }
    }
    if (!made) { set_toast(ws, L"Added: this wire can't go to it", 2200); return; }
    rata_variant_rebuild(st);
    int ex = from_in ? from : slot;
    if (st->nodes[ex].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, ex);
    rata_export_update_live(st);
}

int add_node_at_screen_ex(RataWinState* ws, RataNodeKind kind, int proc_type, const char* name,
                                 const wchar_t* dev_id, uint32_t bus_id, int sx, int sy) {
    RataAppState* st = ws->app;
    if (st->map_scope && !rata_variant_kind_ok(kind)) {
        set_toast(ws, L"Only sources, processors and layouts can go in a variant", 2400);
        return -1;
    }
    int slot = rata_take_node_slot(st);
    if (slot < 0) {
        set_toast(ws, L"Maximum number of nodes reached", 2000);
        return -1;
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
    if (kind == RATA_NODE_LAYOUT) nd->layout_id = bus_id;
    else                          nd->bus_id    = bus_id;
    nd->proc_type = proc_type;
    rata_node_init_defaults(nd);
    snprintf(nd->name, sizeof(nd->name), "%s", (name && name[0]) ? name : "Node");
    if (dev_id && dev_id[0]) wcsncpy(nd->dev_id, dev_id, 255);
    rata_node_source_defaults(nd);

    int repl = ws->replace_node;
    ws->replace_node = -1;
    if (repl >= 0 && repl < RATA_MAX_NODES && repl != slot && st->nodes[repl].used) {
        if (ws->sel_nodes[repl]) {
            /* Replace on a selection: every selected node becomes this one */
            static bool olds[RATA_MAX_NODES];
            memcpy(olds, ws->sel_nodes, sizeof(olds));
            olds[slot] = false;
            replace_nodes_with(ws, olds, slot);
        } else {
            replace_node_wires(ws, repl, slot);
        }
        rata_export_update_live(st);
    }
    if (!st->nodes[slot].variant && st->map_scope) {
        /* added inside a variant: it joins the shown position */
        rata_variant_join(st, (int)st->map_scope - 1, slot);
    }

    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    ws->sel_nodes[slot] = true;
    if (ws->loose) loose_wire_connect(ws, slot);
    rata_audio_sync(ws->audio);
    rata_config_save(st);
    return slot;
}

void add_node_at_screen(RataWinState* ws, RataNodeKind kind, const char* name, const wchar_t* dev_id, uint32_t bus_id, int sx, int sy) {
    add_node_at_screen_ex(ws, kind, 0, name, dev_id, bus_id, sx, sy);
}

/* One wire between two pins, a port wire when either end is a Variant node's */
static bool connect_any(RataAppState* st, int sn, int sp, int dn, int dp) {
    if (rata_variant_is_special(st->nodes[sn].kind) || rata_variant_is_special(st->nodes[dn].kind)) {
        const char* err = NULL;
        return rata_variant_connect_pins(st, sn, sp, dn, dp, &err);
    }
    return rata_canvas_add_wire(st, sn, sp, dn, dp);
}

typedef struct WireEnd { int node, pin; float x, y; } WireEnd;

static int cmp_wire_end(const void* a, const void* b) {
    const WireEnd *p = (const WireEnd*)a, *q = (const WireEnd*)b;
    if (fabsf(p->y - q->y) > 34.0f) return p->y < q->y ? -1 : 1;
    if (p->x != q->x) return p->x < q->x ? -1 : 1;
    return p->node - q->node;
}

/* The audio pins that follow (node, pin) on that side: of the node, and when it is selected with others, of the ones
   after it, as they are read on the map. single: only that pin of each node. */
static int pins_after(const RataWinState* ws, int node, int pin, bool is_in, bool single, WireEnd* out, int cap) {
    const RataAppState* st = ws->app;
    static WireEnd nodes[RATA_MAX_NODES];
    int n = 0, first = 0, cnt = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (i != node && !(ws->sel_nodes[node] && ws->sel_nodes[i] && rata_canvas_node_shown(st, i))) continue;
        nodes[n++] = (WireEnd){ i, 0, st->nodes[i].x, st->nodes[i].y };
    }
    qsort(nodes, (size_t)n, sizeof(nodes[0]), cmp_wire_end);
    while (nodes[first].node != node) first++;
    for (int k = first; k < n; ++k) {
        int i = nodes[k].node, nin, nout;
        rata_graph_pin_counts(st, i, &nin, &nout);
        for (int p = k == first || single ? pin : 0; p < (is_in ? nin : nout) && cnt < cap; ++p) {
            if (rata_graph_pin_media(st, i, is_in, p) != RATA_MEDIA_AUDIO || (is_in && is_sidechain_pin(st, i, p) && !(k == first && p == pin))) continue;
            out[cnt++] = (WireEnd){ i, p, 0.0f, 0.0f };
            if (single && st->nodes[i].kind != RATA_NODE_BUS) break;     /* the channels of a bus are what they go to, one for each */
        }
    }
    return cnt;
}

/* Shift: from these two pins on, one wire after another until one side ends. False: not sound, or nothing to do. */
bool wire_rest(RataWinState* ws, int sn, int sp, int dn, int dp, bool single) {
    RataAppState* st = ws->app;
    static WireEnd s[RATA_MAX_NODES], d[RATA_MAX_NODES];
    if (rata_graph_pin_media(st, sn, false, sp) != RATA_MEDIA_AUDIO || rata_graph_pin_media(st, dn, true, dp) != RATA_MEDIA_AUDIO) return false;
    int ns = pins_after(ws, sn, sp, false, single, s, RATA_MAX_NODES), nd = pins_after(ws, dn, dp, true, single, d, RATA_MAX_NODES), made = 0;
    for (int i = 0; i < ns && i < nd; ++i) if (connect_any(st, s[i].node, s[i].pin, d[i].node, d[i].pin)) made++;
    if (!made) return false;
    rata_variant_rebuild(st);
    for (int i = 0; i < nd && i < ns; ++i) if (st->nodes[d[i].node].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, d[i].node);
    rata_export_update_live(st);
    rata_audio_sync(ws->audio);
    rata_config_save(st);
    wchar_t msg[48];
    swprintf(msg, 48, L"%d wire%ls connected in order", made, made == 1 ? L"" : L"s");
    set_toast(ws, msg, 1800);
    return true;
}

/* What is selected to insert on: wires and port wires as one list */
typedef struct InsWire {
    int      sn, sp, dn, dp;
    int      wire, pwire;      /* the one it was, -1 the other */
    int      group;            /* processor it goes through */
    uint32_t outs;             /* outputs of the processor that take its place */
    RataWire props;            /* mute and Layout placement */
} InsWire;

static int selected_wires(const RataWinState* ws, InsWire* e) {
    const RataAppState* st = ws->app;
    int n = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived || !ws->sel_wires[w]) continue;
        InsWire x = { wr->src_node, wr->src_pin, wr->dst_node, wr->dst_pin, w, -1, 0, 0u, *wr };
        e[n++] = x;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        InsWire x = { 0, 0, 0, 0, -1, i, 0, 0u, st->pwires[i].props };
        if (!ws->sel_pwires[i] || !st->pwires[i].used || !rata_variant_pwire_ends(st, i, &x.sn, &x.sp, &x.dn, &x.dp)) continue;
        e[n++] = x;
    }
    return n;
}

/* The selected wires leave from several nodes: one processor for all of them, or one per node */
bool insert_several(const RataWinState* ws) {
    static InsWire e[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES];
    int n = selected_wires(ws, e);
    for (int i = 1; i < n; ++i) if (e[i].sn != e[0].sn) return true;
    return false;
}

/* One processor for all would feed itself: one of the wires goes on to where another begins */
bool insert_one_loops(const RataWinState* ws) {
    const RataAppState* st = ws->app;
    static InsWire e[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES];
    static bool on[RATA_MAX_NODES];
    int n = selected_wires(ws, e);
    memset(on, 0, sizeof(on));
    for (int i = 0; i < n; ++i) if (st->nodes[e[i].dn].kind != RATA_NODE_BUS) on[e[i].dn] = true;   /* a Bus may feed back */
    for (bool more = true; more; ) {
        more = false;
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* wr = &st->wires[w];
            if (!wr->used || wr->derived || !on[wr->src_node] || on[wr->dst_node] || st->nodes[wr->dst_node].kind == RATA_NODE_BUS) continue;
            on[wr->dst_node] = more = true;
        }
        for (int i = 0; i < rata_top.pwires; ++i) {
            int sn, sp, dn, dp;
            if (st->pwires[i].parked || !rata_variant_pwire_ends(st, i, &sn, &sp, &dn, &dp)) continue;
            if (!on[sn] || on[dn] || st->nodes[dn].kind == RATA_NODE_BUS) continue;
            on[dn] = more = true;
        }
    }
    for (int i = 0; i < n; ++i) if (on[e[i].sn]) return true;
    return false;
}

/* A wire or port wire with the settings of another (NULL: new ones) */
static bool connect_like(RataAppState* st, int sn, int sp, int dn, int dp, const RataWire* props, bool muted) {
    if (props && !rata_variant_is_special(st->nodes[sn].kind) && !rata_variant_is_special(st->nodes[dn].kind)) {
        RataWire c = *props;
        c.src_node = sn; c.src_pin = sp; c.dst_node = dn; c.dst_pin = dp; c.muted = muted;
        return add_wire_copy(st, &c) != 0;
    }
    if (!connect_any(st, sn, sp, dn, dp)) return false;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (wr->used && !wr->derived && wr->src_node == sn && wr->src_pin == sp && wr->dst_node == dn && wr->dst_pin == dp) wr->muted = muted;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        int a, ap, b, bp;
        if (st->pwires[i].parked || !rata_variant_pwire_ends(st, i, &a, &ap, &b, &bp) || a != sn || ap != sp || b != dn || bp != dp) continue;
        if (props) {
            const RataWire was = st->pwires[i].props;
            RataWire* p = &st->pwires[i].props;
            *p = *props;
            p->used = was.used; p->derived = was.derived; p->parked = was.parked; p->pw_owner = was.pw_owner;
            p->variant = was.variant; p->vpos = was.vpos;
            p->src_node = was.src_node; p->src_pin = was.src_pin; p->dst_node = was.dst_node; p->dst_pin = was.dst_pin;
        }
        st->pwires[i].props.muted = muted;
    }
    return true;
}

/* Which of the pins in the set it is */
static int pin_rank(uint32_t set, int pin) {
    int r = 0;
    for (int k = 0; k < pin && k < 32; ++k) if (set & (1u << k)) r++;
    return r;
}

/* Insert: a processor takes the place of the selected wires, one per source node or (one) a
   single one for all of them. Its inputs take the source pins in order (L to the first, R to the
   second) and its outputs go where the wires went, with their mute and Layout placement. A source
   with a single pin feeds every input whose output is used, so no pin is left without wire.
   With several sources, a muted wire stays muted on its own side. */
void insert_processors(RataWinState* ws, bool audio, int ptype, bool one) {
    RataAppState* st = ws->app;
    static InsWire e[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES];
    if (sel_insert_media(ws) != (int)(audio ? RATA_MEDIA_AUDIO : RATA_MEDIA_VIDEO)) {
        set_toast(ws, L"A processor can only be inserted on wires of one media", 2200);
        return;
    }
    const int n = selected_wires(ws, e);
    if (n == 0) return;
    if (one && insert_one_loops(ws)) { set_toast(ws, L"One processor for all these wires would feed itself", 2400); return; }

    /* The processors, before any wire is touched */
    int created[RATA_MAX_NODES], ncreated = 0, lost = 0;
    const RECT vp = get_canvas_vp(ws);
    ws->replace_node = -1;
    for (int i = 0; i < n; ++i) e[i].group = -1;
    for (int i = 0; i < n; ++i) {
        if (e[i].group >= 0) continue;
        float x = 0.0f, y = 0.0f, sx = 0.0f, sy = 0.0f;
        int   m = 0;
        for (int j = i; j < n; ++j) {
            if (!one && e[j].sn != e[i].sn) continue;
            const RataNode *a = &st->nodes[e[j].sn], *b = &st->nodes[e[j].dn];
            x += 0.5f * (a->x + 0.5f * a->w + b->x + 0.5f * b->w);
            y += 0.5f * (a->y + 0.5f * a->h + b->y + 0.5f * b->h);
            m++;
        }
        x /= (float)m; y /= (float)m;
        rata_canvas_world_to_screen(&st->cfg, vp, x, y, &sx, &sy);
        char nm[64];
        unique_node_name(st, audio ? rata_audio_proc_name(ptype) : rata_video_proc_name(ptype), nm, sizeof(nm));
        int P = add_node_at_screen_ex(ws, audio ? RATA_NODE_AUDIO_PROC : RATA_NODE_VIDEO_PROC, ptype, nm, NULL, 0, (int)lroundf(sx), (int)lroundf(sy));
        if (P < 0) break;                                   /* no room: the wires left stay as they are */
        RataNode* nd = &st->nodes[P];
        nd->x = x - 0.5f * nd->w;
        nd->y = y - 0.5f * nd->h;
        float side = 0.0f;
        for (int k = 0; k < ncreated; ++k) {                /* beside the others, not over them */
            const RataNode* o = &st->nodes[created[k]];
            if (nd->x < o->x + o->w + 16.0f && o->x < nd->x + nd->w + 16.0f && nd->y < o->y + o->h + 16.0f && o->y < nd->y + nd->h + 16.0f) {
                if (side == 0.0f) side = nd->x < o->x ? -1.0f : 1.0f;
                nd->x = side < 0.0f ? o->x - nd->w - 32.0f : o->x + o->w + 32.0f;
                k = -1;
            }
        }
        if (!rata_variant_is_special(st->nodes[e[i].sn].kind)) {
            nd->variant = st->nodes[e[i].sn].variant;       /* inserted inside a variant: it joins that position */
            nd->vpos    = st->nodes[e[i].sn].vpos;
        }
        for (int j = i; j < n; ++j) if (one || e[j].sn == e[i].sn) e[j].group = ncreated;
        created[ncreated++] = P;
    }
    for (int i = 0; i < n; ++i) {
        if (e[i].group < 0) continue;
        if (e[i].wire >= 0) st->wires[e[i].wire].used = false;
        else                st->pwires[e[i].pwire].used = false;
    }
    rata_variant_rebuild(st);

    for (int g = 0; g < ncreated; ++g) {
        const int P = created[g];
        int nin = 0, nout = 0;
        rata_graph_pin_counts(st, P, &nin, &nout);
        if (rata_node_has_sidechain(&st->nodes[P])) nin = 2;   /* the sound goes through L and R */
        if (nin <= 0 || nout <= 0) continue;
        const uint32_t all = (1u << nout) - 1u;
        for (int i = 0; i < n; ++i) {
            if (e[i].group != g) continue;
            uint32_t from = 0u, to = 0u;                       /* pins of its source, and of where it goes */
            for (int j = 0; j < n; ++j) {
                if (e[j].group != g) continue;
                if (e[j].sn == e[i].sn) from |= 1u << (e[j].sp & 31);
                if (e[j].dn == e[i].dn) to   |= 1u << (e[j].dp & 31);
            }
            if (from & (from - 1u))  e[i].outs = 1u << (pin_rank(from, e[i].sp) % nout);
            else if (to & (to - 1u)) e[i].outs = 1u << (pin_rank(to, e[i].dp) % nout);
            else                     e[i].outs = all;
        }
        for (int i = 0; i < n; ++i) {                          /* in: each source pin once */
            if (e[i].group != g) continue;
            uint32_t from = 0u, outs = 0u;
            bool first = true, muted = true;
            for (int j = 0; j < n; ++j) {
                if (e[j].group != g || e[j].sn != e[i].sn) continue;
                from |= 1u << (e[j].sp & 31);
                if (e[j].sp != e[i].sp) continue;
                if (j < i) first = false;
                outs  |= e[j].outs;
                muted  = muted && e[j].props.muted;
            }
            if (!first) continue;
            const bool pins = (from & (from - 1u)) != 0u;
            for (int k = 0; k < nin; ++k) {
                if (pins ? k != pin_rank(from, e[i].sp) % nin : !(outs & (1u << (k % nout)))) continue;
                if (!connect_like(st, e[i].sn, e[i].sp, P, k, NULL, one && muted)) lost++;
            }
        }
        for (int i = 0; i < n; ++i) {                          /* out: wires that meet become one */
            for (int k = 0; e[i].group == g && k < nout; ++k) {
                if (!(e[i].outs & (1u << k))) continue;
                bool first = true, muted = true;
                for (int j = 0; j < n; ++j) {
                    if (e[j].group != g || e[j].dn != e[i].dn || e[j].dp != e[i].dp || !(e[j].outs & (1u << k))) continue;
                    if (j < i) first = false;
                    muted = muted && e[j].props.muted;
                }
                if (first && !connect_like(st, P, k, e[i].dn, e[i].dp, &e[i].props, muted)) lost++;
            }
        }
    }
    rata_variant_rebuild(st);

    clear_selection(ws);
    for (int i = 0; i < ncreated; ++i) ws->sel_nodes[created[i]] = true;
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    if (lost > 0) {
        wchar_t msg[96];
        swprintf(msg, 96, L"Inserted \u2014 %d wire%ls could not be connected", lost, lost == 1 ? L"" : L"s");
        set_toast(ws, msg, 2600);
    }
}

/* A repair or a match that was accepted: its processors take the place of the analyzer, which is done
   and goes, in a column; what comes after moves down if they need more room. What an earlier proposal of the analyzer left there is
   replaced; when it was the same processors they only take the new settings. */
void apply_chain(HWND hwnd, RataWinState* ws, int node, const RataRepairStep* step, int n)
{
    RataAppState* st = ws->app;
    if (node < 0 || node >= RATA_MAX_NODES || !st->nodes[node].used || n <= 0) return;
    int  c[RATA_REPAIR_STEPS + 2], m = rata_diagnosis_chain(st, node, c, RATA_REPAIR_STEPS + 2);
    bool same = m == n;
    wchar_t msg[96];
    for (int i = 0; i < n && same; ++i) same = st->nodes[c[i]].proc_type == step[i].type;
    if (same) {
        for (int i = 0; i < n; ++i) { st->nodes[c[i]].fx = step[i].fx; st->nodes[c[i]].bypass = false; }
        swprintf(msg, 96, L"New settings for the %d processor%ls that followed", n, n == 1 ? L"" : L"s");
    } else {
        int used = 0;
        for (int i = 0; i < rata_top.nodes; ++i) used += st->nodes[i].used;
        if (used - m + n > RATA_MAX_NODES) { set_toast(ws, L"There is no room for these processors: the map is full", 2600); return; }
        const RataNode at = st->nodes[node];
        int src = node, made = 0;
        for (int i = 0; i < m; ++i) { bridge_node(st, c[i]); delete_node_and_wires(ws, c[i]); }
        for (int i = 0; i < n; ++i) {
            int outs = 0;
            clear_selection(ws);
            for (int w = 0; w < rata_top.wires; ++w) {
                if (!st->wires[w].used || st->wires[w].src_node != src || st->wires[w].derived) continue;
                ws->sel_wires[w] = true; outs++;
            }
            for (int w = 0; w < rata_top.pwires; ++w) {
                int sn, spn, dn, dp;
                if (!st->pwires[w].used || !rata_variant_pwire_ends(st, w, &sn, &spn, &dn, &dp) || sn != src) continue;
                ws->sel_pwires[w] = true; outs++;
            }
            int P = -1;
            if (outs) {
                insert_processors(ws, true, step[i].type, false);
                for (int k = 0; k < rata_top.nodes && P < 0; ++k) if (ws->sel_nodes[k]) P = k;
            } else {
                char nm[64];
                RECT vp = get_canvas_vp(ws);
                unique_node_name(st, rata_audio_proc_name(step[i].type), nm, sizeof(nm));
                ws->replace_node = -1;
                P = add_node_at_screen_ex(ws, RATA_NODE_AUDIO_PROC, step[i].type, nm, NULL, 0, (vp.left + vp.right) / 2, (vp.top + vp.bottom) / 2);
                if (P >= 0) {
                    st->nodes[P].variant = at.variant; st->nodes[P].vpos = at.vpos;
                    rata_canvas_add_wire(st, src, 0, P, 0);
                    rata_canvas_add_wire(st, src, 1, P, 1);
                }
            }
            if (P < 0 || P == src) break;
            st->nodes[P].fx = step[i].fx;
            st->nodes[P].advised = true;
            c[made++] = src = P;
            if (made > RATA_REPAIR_STEPS) break;
        }
        if (!made) return;
        /* In a column under the node (wires go down); what comes after it makes room */
        static bool after[RATA_MAX_NODES];
        memset(after, 0, sizeof(after));
        after[src] = true;
        for (bool more = true; more;) {
            more = false;
            for (int w = 0; w < rata_top.wires; ++w) {
                const RataWire* q = &st->wires[w];
                if (q->used && after[q->src_node] && !after[q->dst_node] && q->dst_node != node) after[q->dst_node] = more = true;
            }
        }
        const float gap = 40.0f;
        float y = at.y, push = 0.0f;
        for (int i = 0; i < made; ++i) {
            RataNode* p = &st->nodes[c[i]];
            p->x = at.x + 0.5f * (at.w - p->w); p->y = y;
            y += p->h + gap;
            after[c[i]] = false;
        }
        for (int i = 0; i < rata_top.nodes; ++i) {
            const RataNode* q = &st->nodes[i];
            if (q->used && after[i] && q->variant == at.variant && q->vpos == at.vpos && y - q->y > push) push = y - q->y;
        }
        for (int i = 0; i < rata_top.nodes; ++i) {
            RataNode* q = &st->nodes[i];
            if (q->used && after[i] && q->variant == at.variant && q->vpos == at.vpos) q->y += push;
        }
        n = made;
        swprintf(msg, 96, L"%d processor%ls in the place of the analyzer", made, made == 1 ? L"" : L"s");
    }
    bridge_node(st, node);
    delete_node_and_wires(ws, node);
    clear_selection(ws);
    for (int i = 0; i < n; ++i) ws->sel_nodes[c[i]] = true;
    ws->insp_node_idx = c[0];
    map_fit(hwnd, ws, false);
    rata_variant_rebuild(st);
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    set_toast(ws, msg, 2600);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* ---- Simplify Chain ---- */

static bool is_processor(const RataNode* nd) { return nd->used && (nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC); }

bool sel_is_chain(const RataWinState* ws)
{
    int n = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!ws->app->nodes[i].used || !ws->sel_nodes[i]) continue;
        if (!is_processor(&ws->app->nodes[i])) return false;
        n++;
    }
    return n >= 2;
}

/* The processor all of what i gives goes to, when it gets nothing else (but its Sidechain); -1: no */
static int chain_next(const RataAppState* st, int i)
{
    const int  need = st->nodes[i].kind == RATA_NODE_AUDIO_PROC ? 2 : 1;
    const bool sound = need == 2;
    int to = -1, n = 0;
    uint32_t pins = 0u;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* q = &st->wires[w];
        if (!q->used || q->src_node != i) continue;
        if (q->derived || q->muted || q->src_pin != q->dst_pin || q->src_pin >= need || (to >= 0 && q->dst_node != to)) return -1;
        to = q->dst_node; pins |= 1u << q->src_pin; n++;
    }
    if (n != need || pins != (1u << need) - 1u || to == i) return -1;
    const RataNode *a = &st->nodes[i], *b = &st->nodes[to];
    if (!is_processor(b) || b->kind != a->kind || a->variant != b->variant || a->vpos != b->vpos || a->muted || b->muted) return -1;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* q = &st->wires[w];
        if (q->used && q->dst_node == to && q->src_node != i && !(sound && is_sidechain_pin(st, to, q->dst_pin))) return -1;
    }
    for (int w = 0; w < rata_top.pwires; ++w) {
        int sn, sp, dn, dp;
        if (!st->pwires[w].used || !rata_variant_pwire_ends(st, w, &sn, &sp, &dn, &dp)) continue;
        if (sn == i || (dn == to && !(sound && is_sidechain_pin(st, to, dp)))) return -1;
    }
    return to;
}

static bool sidechain_fed(const RataAppState* st, int i)
{
    if (!is_sidechain_pin(st, i, 2)) return false;
    for (int w = 0; w < rata_top.wires; ++w) if (st->wires[w].used && st->wires[w].dst_node == i && st->wires[w].dst_pin == 2) return true;
    for (int w = 0; w < rata_top.pwires; ++w) {
        int sn, sp, dn, dp;
        if (st->pwires[w].used && rata_variant_pwire_ends(st, w, &sn, &sp, &dn, &dp) && dn == i && dp == 2) return true;
    }
    return false;
}

static void chains_free(RataSimplifyChain* c, int n)
{
    for (int i = 0; c && i < n; ++i) free(c[i].step);
    free(c);
}

void simplify_stop(RataWinState* ws)
{
    rata_simplify_free(ws->simplify);
    chains_free(ws->sim_was, ws->sim_was_n);
    ws->simplify = NULL; ws->sim_was = NULL; ws->sim_was_n = 0;
}

void simplify_start(HWND hwnd, RataWinState* ws)
{
    const RataAppState* st = ws->app;
    static int  nx[RATA_MAX_NODES];
    static bool follows[RATA_MAX_NODES];
    if (ws->simplify) { set_toast(ws, L"A chain is being simplified already", 1800); InvalidateRect(hwnd, NULL, FALSE); return; }
    if (!sel_is_chain(ws)) { set_toast(ws, L"Select the processors of a chain, and only processors, to simplify it", 2600); InvalidateRect(hwnd, NULL, FALSE); return; }
    memset(follows, 0, sizeof(follows));
    for (int i = 0; i < rata_top.nodes; ++i) {
        nx[i] = ws->sel_nodes[i] && is_processor(&st->nodes[i]) ? chain_next(st, i) : -1;
        if (nx[i] >= 0 && !ws->sel_nodes[nx[i]]) nx[i] = -1;
        if (nx[i] >= 0) follows[nx[i]] = true;
    }
    RataSimplifyChain *c = (RataSimplifyChain*)calloc(RATA_MAX_NODES, sizeof(*c)), *was = (RataSimplifyChain*)calloc(RATA_MAX_NODES, sizeof(*c));
    int  nc = 0, np = 0;
    bool ok = c && was;
    for (int i = 0; i < rata_top.nodes && ok; ++i) {
        if (nx[i] < 0 || follows[i]) continue;                /* the first of a chain */
        int n = 1;
        for (int k = i; nx[k] >= 0; k = nx[k]) n++;
        c[nc].step   = (RataSimplifyStep*)calloc((size_t)n, sizeof(RataSimplifyStep));
        was[nc].step = (RataSimplifyStep*)calloc((size_t)n, sizeof(RataSimplifyStep));
        ok = c[nc].step && was[nc].step;
        for (int k = i, m = 0; ok && m < n; k = nx[k], ++m) {
            c[nc].step[m].nd = st->nodes[k]; c[nc].step[m].from = k; c[nc].step[m].side = sidechain_fed(st, k);
            was[nc].step[m] = c[nc].step[m];
        }
        c[nc].n = was[nc].n = n;
        np += n; nc++;
    }
    if (!ok || !nc) {
        chains_free(c, nc + (ok ? 0 : 1)); chains_free(was, nc + (ok ? 0 : 1));
        if (ok) set_toast(ws, L"These processors are not one after another: each has to go only to the next one", 3200);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    ws->sim_was = was; ws->sim_was_n = nc;
    ws->simplify = rata_simplify_start(c, nc, rata_audio_get_sr(ws->audio));
    if (!ws->simplify) { simplify_stop(ws); return; }
    wchar_t msg[96];
    swprintf(msg, 96, L"Looking for fewer processors that do the same as these %d…", np);
    set_toast(ws, msg, 600000);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Whether the chain is still the one the result is for */
static bool chain_same(const RataAppState* st, const RataSimplifyChain* c)
{
    for (int i = 0; i < c->n; ++i) {
        const RataNode *a = &c->step[i].nd, *b = &st->nodes[c->step[i].from];
        if (!is_processor(b) || a->kind != b->kind || a->proc_type != b->proc_type || a->bypass != b->bypass || a->variant != b->variant || a->vpos != b->vpos ||
            memcmp(&a->fx, &b->fx, sizeof(a->fx)) || memcmp(&a->vp_curve, &b->vp_curve, sizeof(a->vp_curve)) || a->vp_hsl_on != b->vp_hsl_on || a->vp_hue != b->vp_hue ||
            a->vp_sat != b->vp_sat || a->vp_light != b->vp_light || wcscmp(a->vc_lut_path, b->vc_lut_path) || a->vib_on != b->vib_on || a->at_mode != b->at_mode ||
            a->vib_min_st != b->vib_min_st || a->vib_max_st != b->vib_max_st || a->vib_mix != b->vib_mix || a->vib_rate_ms != b->vib_rate_ms ||
            c->step[i].side != sidechain_fed(st, c->step[i].from)) return false;
        if (i + 1 < c->n && chain_next(st, c->step[i].from) != c->step[i + 1].from) return false;
    }
    return true;
}

/* A shorter chain is there: what is left of it takes its new settings and the first places, the rest goes
   and the wires are joined across it */
void simplify_poll(HWND hwnd, RataWinState* ws)
{
    RataAppState* st = ws->app;
    const RataSimplifyResult* r = rata_simplify_result(ws->simplify);
    if (!r || undo_busy(hwnd, ws)) return;
    int   was = 0, now = 0, changed = 0;
    float diff = 0.0f;
    bool  video = false, done = false;
    for (int q = 0; q < r->n; ++q) {
        const RataSimplifyChain *c = &r->chain[q], *o = &ws->sim_was[q];
        if (c->n >= o->n) { was += o->n; now += o->n; continue; }
        if (!chain_same(st, o)) { changed++; continue; }
        static bool keep[RATA_MAX_NODES];
        memset(keep, 0, sizeof(keep));
        for (int i = 0; i < c->n; ++i) keep[c->step[i].from] = true;
        if (!done) { rata_undo_poll(&ws->undo, st, false, GetTickCount(), true); clear_selection(ws); done = true; }
        const bool insp_gone = ws->insp_node_idx >= 0 && ws->insp_node_idx < RATA_MAX_NODES && !keep[ws->insp_node_idx];
        for (int i = 0, k = 0; i < o->n; ++i) {
            const int at = o->step[i].from;
            if (!keep[at]) continue;
            const RataNode *s = &c->step[k].nd, place = st->nodes[o->step[k].from];
            RataNode* nd = &st->nodes[at];
            RataNode  t  = *s;                             /* everything but what the node is */
            memcpy(t.name, nd->name, sizeof(t.name));
            memcpy(t.dev_id, nd->dev_id, sizeof(t.dev_id));
            t.used = true; t.muted = nd->muted; t.bypass = false; t.advised = false;
            t.variant = nd->variant; t.vpos = nd->vpos; t.parked = nd->parked; t.var_ref = nd->var_ref;
            t.x = o->step[k].from == at ? nd->x : place.x; t.y = o->step[k].from == at ? nd->y : place.y;
            t.w = nd->w; t.h = nd->h;
            if (t.proc_type != nd->proc_type) {
                const bool  aud = nd->kind == RATA_NODE_AUDIO_PROC;
                const char* own = aud ? rata_audio_proc_name(nd->proc_type) : rata_video_proc_name(nd->proc_type);
                if (is_sidechain_pin(st, at, 2) && !rata_node_has_sidechain(&t)) drop_sidechain(ws, at);
                if (strncmp(nd->name, own, strlen(own)) == 0) {
                    nd->name[0] = t.name[0] = '\0';
                    unique_node_name(st, aud ? rata_audio_proc_name(t.proc_type) : rata_video_proc_name(t.proc_type), t.name, sizeof(t.name));
                }
            }
            *nd = t;
            ws->sel_nodes[at] = true;
            if (insp_gone && k == 0) ws->insp_node_idx = at;
            k++;
        }
        for (int i = 0; i < o->n; ++i) {
            const int at = o->step[i].from;
            if (keep[at]) continue;
            bridge_node(st, at);
            delete_node_and_wires(ws, at);
        }
        if (st->nodes[o->step[0].from].kind == RATA_NODE_VIDEO_PROC) video = true;
        for (int i = 0; i < c->n && video; ++i) refresh_video_node(st, c->step[i].from);
        was += o->n; now += c->n;
        if (c->diff > diff) diff = c->diff;
    }
    simplify_stop(ws);
    wchar_t msg[128];
    if (done) {
        rata_variant_rebuild(st);
        rata_audio_sync(ws->audio);
        rata_export_update_live(st);
        rata_config_save(st);
        if (diff < 0.05f || video) swprintf(msg, 128, L"%d processors are now %d and nothing else changes (Ctrl+Z: as before)", was, now);
        else                       swprintf(msg, 128, L"%d processors are now %d, at most %.1f dB apart (Ctrl+Z: as before)", was, now, (double)diff);
        set_toast(ws, msg, 4500);
    } else if (changed) {
        set_toast(ws, L"The chain changed meanwhile, so it was left as it is", 2800);
    } else {
        set_toast(ws, L"It can't be done with fewer processors", 2600);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Order along an alignment line: position on the line, ties broken by the other axis */
static bool align_before(const RataAppState* st, int a, int b, bool horizontal) {
    const RataNode* na = &st->nodes[a];
    const RataNode* nb = &st->nodes[b];
    float pa = horizontal ? na->x : na->y, pb = horizontal ? nb->x : nb->y;
    if (pa != pb) return pa < pb;
    return horizontal ? (na->y < nb->y) : (na->x < nb->x);
}

/* Align: the selected nodes share one row (or column) at their average center; nodes that
   would overlap on it are pushed apart in their current order. */
void align_selected(RataWinState* ws, bool horizontal) {
    RataAppState* st = ws->app;
    int idx[RATA_MAX_NODES];
    int n = 0;
    float sum = 0.0f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !ws->sel_nodes[i]) continue;
        idx[n++] = i;
        sum += horizontal ? (st->nodes[i].y + 0.5f * st->nodes[i].h) : (st->nodes[i].x + 0.5f * st->nodes[i].w);
    }
    if (n < 2) return;
    /* Order along the line (before moving, so ties follow the other axis) */
    for (int a = 1; a < n; ++a) {
        int v = idx[a], b = a - 1;
        while (b >= 0 && align_before(st, v, idx[b], horizontal)) { idx[b + 1] = idx[b]; b--; }
        idx[b + 1] = v;
    }
    float c = sum / (float)n;
    for (int k = 0; k < n; ++k) {
        RataNode* nd = &st->nodes[idx[k]];
        if (horizontal) nd->y = c - 0.5f * nd->h;
        else            nd->x = c - 0.5f * nd->w;
    }
    const float gap = 24.0f;
    for (int k = 1; k < n; ++k) {
        RataNode* pv = &st->nodes[idx[k - 1]];
        RataNode* nd = &st->nodes[idx[k]];
        if (horizontal) { float mn = pv->x + pv->w + gap; if (nd->x < mn) nd->x = mn; }
        else            { float mn = pv->y + pv->h + gap; if (nd->y < mn) nd->y = mn; }
    }
}

/* ---- Copy, paste, duplicate ---------------------------------------------------------------------
   The selection goes through the preset writer and reader, so wires, variants, notes and devices
   come along as they do with a preset (a stream key never does). On the clipboard it is the preset
   text in a format of its own. */
UINT clip_format(void) {
    static UINT f;
    if (!f) f = RegisterClipboardFormatW(L"RATA nodes");
    return f;
}

static bool clip_temp_path(wchar_t* out) {
    wchar_t dir[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, dir);
    return n > 0 && n < MAX_PATH && GetTempFileNameW(dir, L"rat", 0, out) != 0;
}

static bool clip_anything_selected(const RataWinState* ws) {
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (nd->used && ws->sel_nodes[i] && (nd->kind == RATA_NODE_VARIANT || !rata_variant_is_special(nd->kind))) return true;
    }
    for (int n = 0; n < rata_top.notes; ++n) if (ws->app->notes[n].used && ws->app->notes[n].kind == RATA_NOTE_MAP && ws->sel_notes[n]) return true;
    return false;
}

bool sel_copy(HWND hwnd, RataWinState* ws) {
    wchar_t path[MAX_PATH];
    if (!clip_anything_selected(ws) || !clip_temp_path(path)) return false;
    bool ok = false;
    if (rata_preset_save(ws->app, ws->sel_nodes, ws->sel_notes, path)) {
        FILE* f = _wfopen(path, L"rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            rewind(f);
            HGLOBAL h = n > 0 ? GlobalAlloc(GMEM_MOVEABLE, sizeof(uint32_t) + (size_t)n) : NULL;
            uint8_t* d = h ? (uint8_t*)GlobalLock(h) : NULL;
            if (d) {
                uint32_t len = (uint32_t)n;
                memcpy(d, &len, sizeof(len));
                ok = fread(d + sizeof(len), 1, (size_t)n, f) == (size_t)n;
                GlobalUnlock(h);
                if (ok) {
                    ok = OpenClipboard(hwnd) != 0;
                    if (ok) {
                        EmptyClipboard();
                        ok = SetClipboardData(clip_format(), h) != NULL;
                        CloseClipboard();
                    }
                }
            }
            if (h && !ok) GlobalFree(h);
            fclose(f);
        }
    }
    DeleteFileW(path);
    set_toast(ws, ok ? L"Copied" : L"Could not copy", 1200);
    InvalidateRect(hwnd, NULL, FALSE);
    return ok;
}

void sel_paste(HWND hwnd, RataWinState* ws, int sx, int sy) {
    wchar_t path[MAX_PATH];
    if (!IsClipboardFormatAvailable(clip_format()) || !clip_temp_path(path)) return;
    bool ok = false;
    if (OpenClipboard(hwnd)) {
        HGLOBAL h = GetClipboardData(clip_format());
        const uint8_t* d = h ? (const uint8_t*)GlobalLock(h) : NULL;
        if (d) {
            uint32_t len = 0;
            size_t have = GlobalSize(h);
            if (have > sizeof(len)) memcpy(&len, d, sizeof(len));
            FILE* f = (len > 0 && len <= have - sizeof(len)) ? _wfopen(path, L"wb") : NULL;
            if (f) {
                ok = fwrite(d + sizeof(len), 1, len, f) == len;
                if (fclose(f) != 0) ok = false;
            }
            GlobalUnlock(h);
        }
        CloseClipboard();
    }
    RataPreset* p = ok ? rata_preset_load(path) : NULL;
    DeleteFileW(path);
    if (!p) { set_toast(ws, L"What was copied could not be read", 2000); InvalidateRect(hwnd, NULL, FALSE); return; }
    p->new_layouts = true;
    preset_insert(hwnd, ws, p, L"Pasted", sx, sy, NULL);
}

/* A copy beside the selection; the clipboard stays as it is */
void sel_duplicate(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    wchar_t path[MAX_PATH];
    if (!clip_anything_selected(ws) || !clip_temp_path(path)) return;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || !ws->sel_nodes[i] || (rata_variant_is_special(nd->kind) && nd->kind != RATA_NODE_VARIANT)) continue;
        x0 = fminf(x0, nd->x); y0 = fminf(y0, nd->y); x1 = fmaxf(x1, nd->x + nd->w); y1 = fmaxf(y1, nd->y + nd->h);
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind != RATA_NOTE_MAP || !ws->sel_notes[n]) continue;
        x0 = fminf(x0, nt->x); y0 = fminf(y0, nt->y); x1 = fmaxf(x1, nt->x + nt->w); y1 = fmaxf(y1, nt->y + nt->h);
    }
    RataPreset* p = rata_preset_save(st, ws->sel_nodes, ws->sel_notes, path) ? rata_preset_load(path) : NULL;
    DeleteFileW(path);
    if (!p) { set_toast(ws, L"Could not duplicate", 1800); InvalidateRect(hwnd, NULL, FALSE); return; }
    p->new_layouts = true;
    float sx = 0.0f, sy = 0.0f;
    rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), 0.5f * (x0 + x1) + (x1 - x0) + 32.0f, 0.5f * (y0 + y1), &sx, &sy);
    preset_insert(hwnd, ws, p, L"Duplicated", (int)roundf(sx), (int)roundf(sy), NULL);
}

/* ---- Duplicate in Parallel ----------------------------------------------------------------------
   The copy works beside the original: what feeds it and what it feeds are the same nodes. Only what
   changes the signal is copied (processors, encoders, variants); sources, buses, layouts and
   destinations in the selection are shared by both. */
static bool parallel_kind(const RataNode* nd) {
    return nd->used && (nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC ||
                        nd->kind == RATA_NODE_VARIANT || rata_node_is_encoder(nd->kind));
}

bool parallel_any(const RataWinState* ws) {
    for (int i = 0; i < rata_top.nodes; ++i) if (ws->sel_nodes[i] && parallel_kind(&ws->app->nodes[i])) return true;
    return false;
}

/* The settings a repeated wire starts with: the same, its Layout view in front, its key left to the first */
static RataWire parallel_props(const RataAppState* st, const RataWire* from, int dst_node) {
    RataWire c = *from;
    c.vid_hotkey = 0;
    if (st->nodes[dst_node].kind == RATA_NODE_LAYOUT) {
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* o = &st->wires[w];
            if (o->used && o->dst_node == dst_node && o->vid_z >= c.vid_z) c.vid_z = o->vid_z + 1;
        }
    }
    return c;
}

/* A port wire sn:sp -> dn:dp with the settings of another one */
static bool parallel_port_wire(RataAppState* st, int sn, int sp, int dn, int dp, const RataWire* from) {
    RataWire props = parallel_props(st, from, dn);
    if (!rata_variant_connect_pins(st, sn, sp, dn, dp, NULL)) return false;
    for (int k = 0; k < rata_top.pwires; ++k) {
        int a, ap, b, bp;
        if (!st->pwires[k].used || st->pwires[k].parked || !rata_variant_pwire_ends(st, k, &a, &ap, &b, &bp)) continue;
        if (a != sn || ap != sp || b != dn || bp != dp) continue;
        st->pwires[k].props = props;
        /* the engine wires made just now hold the default settings: made again from these */
        for (int w = 0; w < rata_top.wires; ++w) {
            if (st->wires[w].used && st->wires[w].derived && st->wires[w].pw_owner == k) st->wires[w].used = false;
        }
        rata_variant_rebuild(st);
        break;
    }
    return true;
}

void sel_parallel(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    static bool     pick[RATA_MAX_NODES];
    static int      num[RATA_MAX_NODES], placed[RATA_MAX_NODES], twin[RATA_MAX_NODES];
    static RataWire wires[RATA_MAX_WIRES];
    static RataPortWire pwires[RATA_MAX_PORT_WIRES];
    bool var_in[RATA_MAX_VARIANTS];
    wchar_t path[MAX_PATH];
    if (!parallel_any(ws)) { set_toast(ws, L"Select a processor, an encoder or a variant to put another one beside it", 2400); InvalidateRect(hwnd, NULL, FALSE); return; }
    if (!clip_temp_path(path)) return;

    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        pick[i] = ws->sel_nodes[i] && parallel_kind(nd);
        if (!pick[i]) continue;
        x0 = fminf(x0, nd->x); y0 = fminf(y0, nd->y); x1 = fmaxf(x1, nd->x + nd->w); y1 = fmaxf(y1, nd->y + nd->h);
    }
    /* To the right, past whatever is in the way */
    const float gap = 32.0f;
    float dx = x1 - x0 + gap;
    for (int guard = 0; guard < rata_top.nodes; ++guard) {
        float push = 0.0f;
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (!pick[i]) continue;
            const RataNode* a = &st->nodes[i];
            for (int j = 0; j < rata_top.nodes; ++j) {
                const RataNode* b = &st->nodes[j];
                if (!b->used || b->variant != a->variant) continue;
                if (a->y >= b->y + b->h || a->y + a->h <= b->y) continue;
                if (a->x + dx >= b->x + b->w + 0.5f * gap || a->x + dx + a->w + 0.5f * gap <= b->x) continue;
                push = fmaxf(push, b->x + b->w + gap - (a->x + dx));
            }
        }
        if (push <= 0.0f) break;
        dx += push;
    }

    rata_preset_numbers(st, pick, num, var_in);
    memcpy(wires, st->wires, sizeof(wires));
    memcpy(pwires, st->pwires, sizeof(pwires));
    RataPreset* p = rata_preset_save(st, pick, NULL, path) ? rata_preset_load(path) : NULL;
    DeleteFileW(path);
    if (!p) { set_toast(ws, L"Could not duplicate", 1800); InvalidateRect(hwnd, NULL, FALSE); return; }
    p->new_layouts = true;
    /* port wire ends while the originals are the only ones */
    static int pe[RATA_MAX_PORT_WIRES][4];
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (!pwires[i].used || pwires[i].parked || !rata_variant_pwire_ends(st, i, &pe[i][0], &pe[i][1], &pe[i][2], &pe[i][3])) pe[i][0] = -1;
    }
    float sx = 0.0f, sy = 0.0f;
    rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), 0.5f * (x0 + x1) + dx, 0.5f * (y0 + y1), &sx, &sy);
    if (!preset_insert(hwnd, ws, p, L"Duplicated in parallel", (int)roundf(sx), (int)roundf(sy), placed)) { InvalidateRect(hwnd, NULL, FALSE); return; }

    for (int i = 0; i < rata_top.nodes; ++i) {
        twin[i] = (pick[i] && num[i] >= 0) ? placed[num[i]] : -1;
        if (twin[i] < 0) continue;
        st->nodes[twin[i]].x = st->nodes[i].x + dx;   /* not rounded to the screen's pixels */
        st->nodes[twin[i]].y = st->nodes[i].y;
    }
    int lost = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* o = &wires[w];
        if (!o->used || o->derived) continue;
        int s = twin[o->src_node], d = twin[o->dst_node];
        if ((s < 0) == (d < 0)) continue;   /* untouched, or between two copies: came with them */
        RataWire c = parallel_props(st, o, o->dst_node);
        if (s >= 0) c.src_node = s; else c.dst_node = d;
        if (add_wire_copy(st, &c) == 0) lost++;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (pe[i][0] < 0) continue;
        int s = twin[pe[i][0]], d = twin[pe[i][2]];
        if ((s < 0) == (d < 0)) continue;
        if (!parallel_port_wire(st, s >= 0 ? s : pe[i][0], pe[i][1], d >= 0 ? d : pe[i][2], pe[i][3], &pwires[i].props)) lost++;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (st->nodes[i].used && st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    if (lost > 0) {
        wchar_t msg[140];
        swprintf(msg, 140, L"Duplicated in parallel \u2014 %d wire%ls could not be repeated (one input only, or no room)", lost, lost == 1 ? L"" : L"s");
        set_toast(ws, msg, 3000);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The one selected node, else the one in the inspector; -1 when several are selected */
static int sel_one_node(const RataWinState* ws) {
    int one = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!ws->app->nodes[i].used || !ws->sel_nodes[i]) continue;
        if (one >= 0) return -1;
        one = i;
    }
    return one >= 0 ? one : get_active_insp_node(ws);
}

bool settings_kind(const RataNode* nd) {
    return nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC || rata_node_is_encoder(nd->kind);
}

bool settings_fit(const RataWinState* ws, int i) {
    const RataNode* nd = &ws->app->nodes[i];
    return ws->set_clip_ok && nd->used && nd->kind == ws->set_clip.kind && nd->proc_type == ws->set_clip.proc_type &&
           !node_is_recording(ws->app, i);
}

void settings_copy(HWND hwnd, RataWinState* ws) {
    int i = sel_one_node(ws);
    if (i < 0 || !settings_kind(&ws->app->nodes[i])) {
        set_toast(ws, L"Select one processor or encoder to copy its settings", 2200);
    } else {
        ws->set_clip    = ws->app->nodes[i];
        ws->set_clip_ok = true;
        set_toast(ws, L"Settings copied", 1200);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

void settings_paste(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    int n = 0, one = sel_one_node(ws);
    for (int i = 0; i < rata_top.nodes; ++i) {
        if ((!ws->sel_nodes[i] && i != one) || !settings_fit(ws, i)) continue;
        RataNode* nd = &st->nodes[i];
        RataNode  t  = ws->set_clip;   /* everything but what the node is and where it stands */
        memcpy(t.name, nd->name, sizeof(t.name));
        memcpy(t.dev_id, nd->dev_id, sizeof(t.dev_id));
        t.bus_id = nd->bus_id; t.layout_id = nd->layout_id;
        t.muted  = nd->muted;  t.bypass    = nd->bypass;
        t.x = nd->x; t.y = nd->y; t.w = nd->w; t.h = nd->h;
        t.variant = nd->variant; t.vpos = nd->vpos; t.parked = nd->parked; t.var_ref = nd->var_ref;
        *nd = t;
        if (nd->kind != RATA_NODE_AUDIO_PROC && nd->kind != RATA_NODE_AUDIO_ENC) refresh_video_node(st, i);
        n++;
    }
    if (n) {
        rata_audio_sync(ws->audio);
        rata_export_update_live(st);
        rata_config_save(st);
        wchar_t msg[64];
        swprintf(msg, 64, n == 1 ? L"Settings pasted" : L"Settings pasted to %d nodes", n);
        set_toast(ws, msg, 1400);
    } else {
        set_toast(ws, ws->set_clip_ok ? L"The copied settings are for another type of node" : L"No settings copied yet (Ctrl+Shift+C)", 2200);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

void node_rename_open(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    int i = sel_one_node(ws);
    if (i < 0) return;
    const RataNode* nd = &st->nodes[i];
    if (rata_variant_is_special(nd->kind)) {
        int v = (int)nd->var_ref - 1;
        if (v >= 0 && v < RATA_MAX_VARIANTS && st->variants[v].used) open_modal(ws, MODAL_RENAME_VARIANT, v, st->variants[v].name);
    } else if (nd->kind == RATA_NODE_BUS) {
        for (int b = 0; b < rata_top.buses; ++b) if (st->buses[b].used && st->buses[b].id == nd->bus_id) { open_modal(ws, MODAL_RENAME_BUS, b, st->buses[b].name); break; }
    } else if (nd->kind == RATA_NODE_LAYOUT) {
        for (int l = 0; l < rata_top.layouts; ++l) if (st->layouts[l].used && st->layouts[l].id == nd->layout_id) { open_modal(ws, MODAL_RENAME_LAYOUT, l, st->layouts[l].name); break; }
    } else {
        open_modal(ws, MODAL_RENAME_NODE, i, nd->name);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* What the nodes and notes of the map in view (or the selected ones) take up; false: nothing there */
bool map_bounds(const RataWinState* ws, bool sel, float* bx0, float* by0, float* bx1, float* by1) {
    const RataAppState* st = ws->app;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i) || (sel && !ws->sel_nodes[i])) continue;
        x0 = fminf(x0, nd->x); y0 = fminf(y0, nd->y); x1 = fmaxf(x1, nd->x + nd->w); y1 = fmaxf(y1, nd->y + nd->h);
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind != RATA_NOTE_MAP || nt->variant != rata_canvas_scope() || (sel && !ws->sel_notes[n])) continue;
        x0 = fminf(x0, nt->x); y0 = fminf(y0, nt->y); x1 = fmaxf(x1, nt->x + nt->w); y1 = fmaxf(y1, nt->y + nt->h);
    }
    *bx0 = x0; *by0 = y0; *bx1 = x1; *by1 = y1;
    return x1 >= x0;
}

/* Everything on the map in view (or the selection) in the part the side panels leave free */
void map_fit(HWND hwnd, RataWinState* ws, bool sel) {
    RataAppState* st = ws->app;
    float x0, y0, x1, y1;
    if (!map_bounds(ws, sel, &x0, &y0, &x1, &y1)) return;
    RECT vp = get_canvas_vp(ws);
    int cx, cy, half;
    visible_map_center(ws, &cx, &cy);
    half = cx - vp.left;
    if (ws->left_open && !IsRectEmpty(&ws->r_bus_panel) && cx - ws->r_bus_panel.right >= 40) half = cx - ws->r_bus_panel.right;
    float z = fminf(2.0f * (float)half / (x1 - x0 + 80.0f), (float)(vp.bottom - vp.top) / (y1 - y0 + 80.0f));
    z = clampf_ui(z, RATA_ZOOM_MIN, 1.0f);
    rata_canvas_animate_to(&st->cfg, &ws->anim, z, 0.5f * (x0 + x1) - ((float)cx - 0.5f * (float)(vp.left + vp.right)) / z,
                           0.5f * (y0 + y1) - ((float)cy - 0.5f * (float)(vp.top + vp.bottom)) / z);
    rata_config_save(st);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Arrange: the map shown laid out by its wiring, or only the selected nodes (two at least, else
   all). The view follows when the result does not fit in it. */
void map_arrange(HWND hwnd, RataWinState* ws, bool sel) {
    RataAppState* st = ws->app;
    int n_sel = 0;
    for (int i = 0; i < rata_top.nodes; ++i) if (rata_canvas_node_shown(st, i) && ws->sel_nodes[i]) n_sel++;
    if (n_sel < 2) sel = false;
    if (!rata_arrange(st, rata_canvas_scope(), sel ? ws->sel_nodes : NULL, sel ? ws->sel_notes : NULL)) {
        set_toast(ws, L"Already arranged", 1200);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    rata_config_save(st);
    RECT vp = get_canvas_vp(ws);
    int cx, cy;
    visible_map_center(ws, &cx, &cy);
    if (ws->left_open && !IsRectEmpty(&ws->r_bus_panel) && ws->r_bus_panel.right < cx) vp.left = ws->r_bus_panel.right;
    if (get_active_insp_node(ws) >= 0 && !IsRectEmpty(&ws->r_insp_panel) && ws->r_insp_panel.left > cx) vp.right = ws->r_insp_panel.left;
    bool out = false;
    for (int i = 0; i < rata_top.nodes && !out; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i) || (sel && !ws->sel_nodes[i])) continue;
        float x0, y0, x1, y1;
        rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), nd->x, nd->y, &x0, &y0);
        rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), nd->x + nd->w, nd->y + nd->h, &x1, &y1);
        out = x0 < (float)vp.left || y0 < (float)vp.top || x1 > (float)vp.right || y1 > (float)vp.bottom;
    }
    for (int n = 0; n < rata_top.notes && !out; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind != RATA_NOTE_MAP || nt->variant != rata_canvas_scope() || (sel && !ws->sel_notes[n])) continue;
        float x0, y0, x1, y1;
        rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), nt->x, nt->y, &x0, &y0);
        rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), nt->x + nt->w, nt->y + nt->h, &x1, &y1);
        out = x0 < (float)vp.left || y0 < (float)vp.top || x1 > (float)vp.right || y1 > (float)vp.bottom;
    }
    if (out) map_fit(hwnd, ws, sel);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Arrows: the selected nodes and notes, 8 units (Shift 1) */
bool sel_nudge(HWND hwnd, RataWinState* ws, float dx, float dy) {
    RataAppState* st = ws->app;
    bool any = false;
    for (int i = 0; i < rata_top.nodes; ++i) if (rata_canvas_node_shown(st, i) && ws->sel_nodes[i]) { st->nodes[i].x += dx; st->nodes[i].y += dy; any = true; }
    for (int n = 0; n < rata_top.notes; ++n) {
        if (st->notes[n].used && st->notes[n].kind == RATA_NOTE_MAP && ws->sel_notes[n]) { st->notes[n].x += dx; st->notes[n].y += dy; any = true; }
    }
    if (any) { rata_config_save(st); InvalidateRect(hwnd, NULL, FALSE); }
    return any;
}
