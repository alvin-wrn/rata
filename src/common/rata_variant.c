#include "common/rata_variant.h"

#include <stdio.h>
#include <string.h>
#include <wchar.h>

/* World size of the nodes a variant puts on the maps */
#define VAR_NODE_W      168.0f
#define VAR_NODE_H      96.0f    /* Variant: kind, name and a row of position tabs */
#define VAR_PORT_NODE_H 68.0f    /* Variant In / Variant Out */

/* ---------------------------------------------------------------------------------------------
   Basics
   --------------------------------------------------------------------------------------------- */

bool rata_variant_is_special(RataNodeKind k) {
    return k == RATA_NODE_VARIANT || k == RATA_NODE_VAR_IN || k == RATA_NODE_VAR_OUT;
}

bool rata_variant_kind_ok(RataNodeKind k) {
    switch (k) {
    case RATA_NODE_INPUT:
    case RATA_NODE_LOOPBACK:
    case RATA_NODE_APP:
    case RATA_NODE_SCREEN:
    case RATA_NODE_AUDIO_PROC:
    case RATA_NODE_VIDEO_PROC:
    case RATA_NODE_LAYOUT:     return true;
    default:                   return false;
    }
}

bool rata_node_slot_free(const RataAppState* st, int i) {
    return i >= 0 && i < RATA_MAX_NODES && !st->nodes[i].used && !st->nodes[i].parked;
}

bool rata_wire_slot_free(const RataAppState* st, int i) {
    return i >= 0 && i < RATA_MAX_WIRES && !st->wires[i].used && !st->wires[i].parked;
}

bool rata_note_slot_free(const RataAppState* st, int i) {
    return i >= 0 && i < RATA_MAX_NOTES && !st->notes[i].used && !st->notes[i].parked;
}

RataTop rata_top;

void rata_top_raise(volatile int* top, int slot) {
    if (slot >= *top) *top = slot + 1;
}

int rata_take_node_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_NODES; ++i) if (rata_node_slot_free(st, i)) { rata_top_raise(&rata_top.nodes, i); return i; }
    return -1;
}

int rata_take_wire_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_WIRES; ++i) if (rata_wire_slot_free(st, i)) { rata_top_raise(&rata_top.wires, i); return i; }
    return -1;
}

int rata_take_pwire_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_PORT_WIRES; ++i) if (!st->pwires[i].used) { rata_top_raise(&rata_top.pwires, i); return i; }
    return -1;
}

int rata_take_note_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_NOTES; ++i) if (rata_note_slot_free(st, i)) { rata_top_raise(&rata_top.notes, i); return i; }
    return -1;
}

int rata_take_bus_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_BUSES; ++i) if (!st->buses[i].used) { rata_top_raise(&rata_top.buses, i); return i; }
    return -1;
}

int rata_take_layout_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_LAYOUTS; ++i) if (!st->layouts[i].used) { rata_top_raise(&rata_top.layouts, i); return i; }
    return -1;
}

int rata_take_variant_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_VARIANTS; ++i) if (!st->variants[i].used) { rata_top_raise(&rata_top.variants, i); return i; }
    return -1;
}

static bool is_map_member(const RataNote* nt, int v) {
    return (nt->used || nt->parked) && nt->kind == RATA_NOTE_MAP && nt->variant == (uint8_t)(v + 1);
}

/* A node a position holds (not the fixed Variant In / Variant Out) */
static bool is_member(const RataNode* nd, int v) {
    return (nd->used || nd->parked) && nd->variant == (uint8_t)(v + 1) && !rata_variant_is_special(nd->kind);
}

RataMedia rata_variant_port_media(int pin) {
    if (pin == 0) return RATA_MEDIA_VIDEO;
    if (pin == 1 || pin == 2) return RATA_MEDIA_AUDIO;
    return RATA_MEDIA_NONE;
}

void rata_variant_pos_label(const RataVariant* va, int k, char* out, int cap) {
    if (cap <= 0) return;
    if (k >= 0 && k < RATA_VARIANT_MAX_POS && va->pos_name[k][0]) snprintf(out, (size_t)cap, "%s", va->pos_name[k]);
    else snprintf(out, (size_t)cap, "%d", k + 1);
}

int rata_variant_of_node(const RataAppState* st, int node) {
    if (!st || node < 0 || node >= RATA_MAX_NODES) return -1;
    const RataNode* nd = &st->nodes[node];
    if (!nd->used && !nd->parked) return -1;
    int v = (int)nd->variant - 1;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return -1;
    return v;
}

int rata_variant_node(const RataAppState* st, int v, RataNodeKind kind) {
    if (!st || v < 0 || v >= RATA_MAX_VARIANTS) return -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (nd->used && nd->kind == kind && nd->var_ref == (uint8_t)(v + 1)) return i;
    }
    return -1;
}

bool rata_variant_pin_port(const RataAppState* st, int node, bool is_in, int pin, int* v, int* side, bool* inner) {
    if (!st || node < 0 || node >= RATA_MAX_NODES || pin < 0 || pin >= RATA_VPORT_PINS) return false;
    const RataNode* nd = &st->nodes[node];
    if (!nd->used || !rata_variant_is_special(nd->kind)) return false;
    int vv = (int)nd->var_ref - 1;
    if (vv < 0 || vv >= RATA_MAX_VARIANTS || !st->variants[vv].used) return false;
    int sd;
    bool in_;
    if (nd->kind == RATA_NODE_VARIANT)     { sd = is_in ? 0 : 1; in_ = false; }
    else if (nd->kind == RATA_NODE_VAR_IN) { if (is_in) return false;  sd = 0; in_ = true; }
    else                                   { if (!is_in) return false; sd = 1; in_ = true; }
    if (v) *v = vv;
    if (side) *side = sd;
    if (inner) *inner = in_;
    return true;
}

bool rata_variant_pwire_ends(const RataAppState* st, int pw, int* sn, int* sp, int* dn, int* dp) {
    if (!st || pw < 0 || pw >= RATA_MAX_PORT_WIRES) return false;
    const RataPortWire* p = &st->pwires[pw];
    if (!p->used || p->variant >= RATA_MAX_VARIANTS || !st->variants[p->variant].used) return false;
    int v = p->variant;
    int a, ap, b, bp;
    if (!p->inner) {
        int vn = rata_variant_node(st, v, RATA_NODE_VARIANT);
        if (p->side == 0) { a = p->node; ap = p->node_pin; b = vn; bp = p->port_pin; }
        else              { a = vn; ap = p->port_pin; b = p->node; bp = p->node_pin; }
    } else if (p->side == 0) {
        a = rata_variant_node(st, v, RATA_NODE_VAR_IN); ap = p->port_pin;
        if (p->node < 0) { b = rata_variant_node(st, v, RATA_NODE_VAR_OUT); bp = p->node_pin; }
        else             { b = p->node; bp = p->node_pin; }
    } else {
        a = p->node; ap = p->node_pin;
        b = rata_variant_node(st, v, RATA_NODE_VAR_OUT); bp = p->port_pin;
    }
    if (a < 0 || b < 0 || a >= RATA_MAX_NODES || b >= RATA_MAX_NODES) return false;
    if (sn) *sn = a;
    if (sp) *sp = ap;
    if (dn) *dn = b;
    if (dp) *dp = bp;
    return true;
}

static void drop_node(RataAppState* st, int i) {
    RataNode* nd = &st->nodes[i];
    nd->used = false; nd->parked = false; nd->variant = 0; nd->vpos = 0; nd->var_ref = 0;
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (nt->used && nt->kind != RATA_NOTE_MAP && nt->node == i) nt->used = false;
    }
}

/* Settings of a new port wire: the defaults of a plain wire (a Layout view fills the canvas,
   stacked above the views already there) */
static void default_props(const RataAppState* st, RataWire* p, int layout_node) {
    memset(p, 0, sizeof(*p));
    p->vid_w      = 1.0f;
    p->vid_h      = 1.0f;
    p->vid_aspect = RATA_ASP_FREE;
    p->vid_fit    = RATA_SCR_FIT;
    p->pw_owner   = -1;
    if (layout_node >= 0) {
        int max_z = -1;
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* e = &st->wires[w];
            if (e->used && e->dst_node == layout_node && e->vid_z > max_z) max_z = e->vid_z;
        }
        for (int i = 0; i < rata_top.pwires; ++i) {
            const RataPortWire* q = &st->pwires[i];
            if (q->used && q->node == layout_node && q->props.vid_z > max_z) max_z = q->props.vid_z;
        }
        p->vid_z = max_z + 1;
    }
}

/* ---------------------------------------------------------------------------------------------
   The Variant, Variant In and Variant Out nodes
   --------------------------------------------------------------------------------------------- */

/* World bounds of the nodes of the active position */
static bool members_bounds(const RataAppState* st, int v, float* x0, float* y0, float* x1, float* y1) {
    bool any = false;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || !is_member(nd, v)) continue;
        if (!any) { *x0 = nd->x; *y0 = nd->y; *x1 = nd->x + nd->w; *y1 = nd->y + nd->h; any = true; continue; }
        if (nd->x < *x0) *x0 = nd->x;
        if (nd->y < *y0) *y0 = nd->y;
        if (nd->x + nd->w > *x1) *x1 = nd->x + nd->w;
        if (nd->y + nd->h > *y1) *y1 = nd->y + nd->h;
    }
    return any;
}

/* (cx, top): the node's top edge, centred on cx */
/* A special node carries its variant's name (node and variant live in one struct: no snprintf) */
static void copy_name(char* dst, size_t cap, const char* src) {
    size_t n = strlen(src);
    if (n >= cap) n = cap - 1;
    memmove(dst, src, n);
    dst[n] = '\0';
}

static void make_special(RataAppState* st, int slot, RataNodeKind kind, int v, float cx, float top) {
    RataNode* nd = &st->nodes[slot];
    memset(nd, 0, sizeof(*nd));
    nd->used    = true;
    nd->kind    = kind;
    nd->var_ref = (uint8_t)(v + 1);
    nd->variant = (kind == RATA_NODE_VARIANT) ? 0 : (uint8_t)(v + 1);
    nd->w       = VAR_NODE_W;
    nd->h       = (kind == RATA_NODE_VARIANT) ? VAR_NODE_H : VAR_PORT_NODE_H;
    nd->x       = cx - 0.5f * nd->w;
    nd->y       = top;
    nd->lay_solo_wire = -1;
    copy_name(nd->name, sizeof(nd->name), st->variants[v].name);
}

/* Drops the nodes whose variant is gone (and doubles), keeps the rest in their scope and puts
   back the missing ones: the Variant node where the active position's nodes are (they keep
   their world place inside), Variant In above them and Variant Out below. */
static void ensure_nodes(RataAppState* st) {
    bool seen[RATA_MAX_VARIANTS][3];
    memset(seen, 0, sizeof(seen));
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* nd = &st->nodes[i];
        if (!rata_variant_is_special(nd->kind)) continue;
        if (!nd->used && !nd->parked) { nd->var_ref = 0; continue; }
        int v = (int)nd->var_ref - 1;
        int k = (int)nd->kind - (int)RATA_NODE_VARIANT;
        if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || seen[v][k]) { drop_node(st, i); continue; }
        seen[v][k]  = true;
        nd->used    = true;
        nd->parked  = false;
        nd->vpos    = 0;
        nd->variant = (k == 0) ? 0 : (uint8_t)(v + 1);
        if (strcmp(nd->name, st->variants[v].name) != 0) copy_name(nd->name, sizeof(nd->name), st->variants[v].name);
    }
    for (int v = 0; v < rata_top.variants; ++v) {
        if (!st->variants[v].used || (seen[v][0] && seen[v][1] && seen[v][2])) continue;
        float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
        if (!members_bounds(st, v, &x0, &y0, &x1, &y1)) { x0 = x1 = 0.0f; y0 = y1 = 0.0f; }
        float cx = 0.5f * (x0 + x1);
        for (int k = 0; k < 3; ++k) {
            if (seen[v][k]) continue;
            int s = rata_take_node_slot(st);
            if (s < 0) return;
            if (k == 0)      make_special(st, s, RATA_NODE_VARIANT, v, cx, 0.5f * (y0 + y1) - 0.5f * VAR_NODE_H);
            else if (k == 1) make_special(st, s, RATA_NODE_VAR_IN,  v, cx, y0 - 150.0f);
            else             make_special(st, s, RATA_NODE_VAR_OUT, v, cx, y1 + 90.0f);
        }
    }
}

/* ---------------------------------------------------------------------------------------------
   Derived wires
   --------------------------------------------------------------------------------------------- */

static bool vid_same(const RataWire* a, const RataWire* b) {
    return a->vid_x == b->vid_x && a->vid_y == b->vid_y && a->vid_w == b->vid_w && a->vid_h == b->vid_h &&
           a->vid_black == b->vid_black && a->vid_hidden == b->vid_hidden && a->vid_z == b->vid_z &&
           a->vid_aspect == b->vid_aspect && a->vid_fit == b->vid_fit && a->vid_lock_pos == b->vid_lock_pos &&
           a->vid_lock_ar == b->vid_lock_ar && a->vid_hotkey == b->vid_hotkey && a->vid_transp == b->vid_transp &&
           a->vid_filter == b->vid_filter && a->vid_blend == b->vid_blend;
}

static void vid_copy(RataWire* dst, const RataWire* src) {
    dst->vid_x = src->vid_x;   dst->vid_y = src->vid_y;   dst->vid_w = src->vid_w;   dst->vid_h = src->vid_h;
    dst->vid_black = src->vid_black;   dst->vid_hidden = src->vid_hidden;   dst->vid_z = src->vid_z;
    dst->vid_aspect = src->vid_aspect; dst->vid_fit = src->vid_fit;
    dst->vid_lock_pos = src->vid_lock_pos; dst->vid_lock_ar = src->vid_lock_ar;
    dst->vid_hotkey = src->vid_hotkey; dst->vid_transp = src->vid_transp;
    dst->vid_filter = src->vid_filter; dst->vid_blend = src->vid_blend;
}

void rata_variant_writeback(RataAppState* st) {
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || !wr->derived) continue;
        int o = wr->pw_owner;
        if (o < 0 || o >= RATA_MAX_PORT_WIRES || !st->pwires[o].used) continue;
        if (!vid_same(wr, &st->pwires[o].props)) vid_copy(&st->pwires[o].props, wr);
    }
}

typedef struct OldDerived { int slot, sn, sp, dn, dp; } OldDerived;

static bool g_held[RATA_MAX_WIRES];    /* slots the derived wires had before the rebuild */

static int take_slot(const RataAppState* st, const OldDerived* old, int n_old, int sn, int sp, int dn, int dp) {
    for (int i = 0; i < n_old; ++i) {
        if (old[i].sn == sn && old[i].sp == sp && old[i].dn == dn && old[i].dp == dp &&
            rata_wire_slot_free(st, old[i].slot)) return old[i].slot;
    }
    /* A slot no other derived wire held, so their indices (and Layout hotkeys) stay put */
    for (int s = 0; s < RATA_MAX_WIRES; ++s) {
        if (g_held[s] || !rata_wire_slot_free(st, s)) continue;
        rata_top_raise(&rata_top.wires, s);
        return s;
    }
    return rata_take_wire_slot(st);
}

static bool derive_one(RataAppState* st, const OldDerived* old, int n_old,
                       int sn, int sp, int dn, int dp, int owner, bool other_muted) {
    if (!rata_graph_can_connect_any_scope(st, sn, sp, dn, dp)) return false;
    int s = take_slot(st, old, n_old, sn, sp, dn, dp);
    if (s < 0) return false;
    RataWire w = st->pwires[owner].props;
    w.used     = true;
    w.src_node = sn; w.src_pin = sp;
    w.dst_node = dn; w.dst_pin = dp;
    w.muted    = st->pwires[owner].props.muted || other_muted;
    w.variant  = 0;
    w.vpos     = 0;
    w.parked   = false;
    w.derived  = true;
    w.pw_owner = (int16_t)owner;
    st->wires[s] = w;
    return true;
}

static bool pwire_valid(const RataAppState* st, const RataPortWire* p) {
    if (p->variant >= RATA_MAX_VARIANTS || !st->variants[p->variant].used) return false;
    if (p->port_pin >= RATA_VPORT_PINS || p->side > 1) return false;
    const RataVariant* va = &st->variants[p->variant];
    if (p->inner && p->pos >= va->n_pos) return false;
    if (p->node < 0) {
        /* through: Variant In straight to Variant Out */
        return p->inner && p->side == 0 && p->node_pin >= 0 && p->node_pin < RATA_VPORT_PINS &&
               rata_variant_port_media(p->node_pin) == rata_variant_port_media(p->port_pin);
    }
    if (p->node >= RATA_MAX_NODES) return false;
    const RataNode* nd = &st->nodes[p->node];
    if (!nd->used && !nd->parked) return false;
    if (rata_variant_is_special(nd->kind)) return false;   /* variants don't wire to each other */
    if (p->inner) {
        if (nd->variant != (uint8_t)(p->variant + 1) || nd->vpos != p->pos) return false;
    } else {
        if (nd->variant != 0 || nd->parked) return false;
    }
    if (nd->used) {
        /* inner input port wire feeds a node input, inner output takes a node output;
           outer ones the other way round */
        bool node_in = p->inner ? (p->side == 0) : (p->side == 1);
        if (rata_graph_pin_media(st, p->node, node_in, p->node_pin) != rata_variant_port_media(p->port_pin)) return false;
    }
    return true;
}

int rata_variant_rebuild(RataAppState* st) {
    rata_variant_writeback(st);

    static OldDerived old[RATA_MAX_WIRES];
    int n_old = 0;
    memset(g_held, 0, sizeof(g_held));
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (wr->derived) {
            if (wr->used) {
                old[n_old].slot = w;
                g_held[w] = true;
                old[n_old].sn = wr->src_node; old[n_old].sp = wr->src_pin;
                old[n_old].dn = wr->dst_node; old[n_old].dp = wr->dst_pin;
                n_old++;
            }
            wr->used = false;
            wr->derived = false;
            wr->pw_owner = -1;
        }
    }

    /* Membership left over by deleted nodes, wires or variants */
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* nd = &st->nodes[i];
        if (rata_variant_is_special(nd->kind)) continue;   /* ensure_nodes looks after them */
        nd->var_ref = 0;
        if (!nd->used && !nd->parked) { nd->variant = 0; nd->vpos = 0; continue; }
        int v = (int)nd->variant - 1;
        if (nd->variant && (v >= RATA_MAX_VARIANTS || !st->variants[v].used || nd->vpos >= st->variants[v].n_pos)) {
            if (nd->parked) { nd->parked = false; nd->used = false; }
            nd->variant = 0; nd->vpos = 0;
        }
        if (!nd->variant && nd->parked) { nd->parked = false; nd->used = false; }
    }
    ensure_nodes(st);
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (nt->kind != RATA_NOTE_MAP || (!nt->used && !nt->parked)) {
            if (!nt->used) nt->parked = false;
            nt->variant = 0; nt->vpos = 0;
            continue;
        }
        int v = (int)nt->variant - 1;
        if (nt->variant && (v >= RATA_MAX_VARIANTS || !st->variants[v].used || nt->vpos >= st->variants[v].n_pos)) {
            if (nt->parked) { nt->parked = false; nt->used = false; }
            nt->variant = 0; nt->vpos = 0;
        }
        if (!nt->variant && nt->parked) { nt->parked = false; nt->used = false; }
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->parked) continue;
        bool ok = wr->src_node >= 0 && wr->src_node < RATA_MAX_NODES && wr->dst_node >= 0 && wr->dst_node < RATA_MAX_NODES &&
                  st->nodes[wr->src_node].parked && st->nodes[wr->dst_node].parked;
        if (!ok) { wr->parked = false; wr->used = false; }
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire* p = &st->pwires[i];
        if (!p->used) continue;
        if (!pwire_valid(st, p)) { p->used = false; continue; }
        p->parked = p->inner && p->pos != st->variants[p->variant].active;
    }

    int fails = 0;
    for (int v = 0; v < rata_top.variants; ++v) {
        if (!st->variants[v].used) continue;
        int act = st->variants[v].active;
        /* Muted Variant node: nothing goes in or out; muted Variant Input / Output: that side */
        int nv = rata_variant_node(st, v, RATA_NODE_VARIANT);
        int ni = rata_variant_node(st, v, RATA_NODE_VAR_IN);
        int no = rata_variant_node(st, v, RATA_NODE_VAR_OUT);
        bool m_var = nv >= 0 && st->nodes[nv].muted;
        bool m_in  = m_var || (ni >= 0 && st->nodes[ni].muted);
        bool m_out = m_var || (no >= 0 && st->nodes[no].muted);
        /* Bypassed Variant node: the inside is skipped, each input port passes straight to the
           matching output port (like a processor's bypass, applied to the whole block) */
        bool byp = nv >= 0 && st->nodes[nv].bypass;
        for (int i = 0; i < rata_top.pwires; ++i) {
            const RataPortWire* a = &st->pwires[i];
            if (!a->used || a->variant != v) continue;
            if (byp) {
                if (!a->inner && a->side == 0) {
                    /* outer source -> input port -> outer destinations on the same pin */
                    for (int k = 0; k < rata_top.pwires; ++k) {
                        const RataPortWire* c = &st->pwires[k];
                        if (!c->used || c->variant != v || c->inner || c->side != 1 || c->port_pin != a->port_pin) continue;
                        if (!derive_one(st, old, n_old, a->node, a->node_pin, c->node, c->node_pin, k,
                                        a->props.muted || m_in || m_out)) fails++;
                    }
                }
                continue;
            }
            if (!a->inner && a->side == 0) {
                /* outer source -> input port -> inner destinations / throughs */
                for (int j = 0; j < rata_top.pwires; ++j) {
                    const RataPortWire* b = &st->pwires[j];
                    if (!b->used || b->variant != v || !b->inner || b->side != 0 || b->pos != act ||
                        b->port_pin != a->port_pin) continue;
                    if (b->node >= 0) {
                        if (!derive_one(st, old, n_old, a->node, a->node_pin, b->node, b->node_pin, j, a->props.muted || m_in)) fails++;
                    } else {
                        for (int k = 0; k < rata_top.pwires; ++k) {
                            const RataPortWire* c = &st->pwires[k];
                            if (!c->used || c->variant != v || c->inner || c->side != 1 || c->port_pin != b->node_pin) continue;
                            if (!derive_one(st, old, n_old, a->node, a->node_pin, c->node, c->node_pin, k,
                                            a->props.muted || b->props.muted || m_in || m_out)) fails++;
                        }
                    }
                }
            } else if (a->inner && a->side == 1 && a->pos == act) {
                /* inner source -> output port -> outer destinations */
                for (int k = 0; k < rata_top.pwires; ++k) {
                    const RataPortWire* c = &st->pwires[k];
                    if (!c->used || c->variant != v || c->inner || c->side != 1 || c->port_pin != a->port_pin) continue;
                    if (!derive_one(st, old, n_old, a->node, a->node_pin, c->node, c->node_pin, k, a->props.muted || m_out)) fails++;
                }
            }
        }
    }
    return fails;
}

uint32_t rata_variant_signature(const RataAppState* st) {
    uint32_t h = 2166136261u;
#define MIX(x) do { h ^= (uint32_t)(x); h *= 16777619u; } while (0)
    for (int v = 0; v < rata_top.variants; ++v) {
        const RataVariant* va = &st->variants[v];
        MIX(va->used); MIX(va->active); MIX(va->n_pos);
    }
    bool any = false;
    for (int v = 0; v < rata_top.variants && !any; ++v) any = st->variants[v].used;
    if (!any) {
        /* Nothing derived: only leftovers to clean (a variant removed by undo) */
        for (int i = 0; i < rata_top.pwires; ++i) MIX(st->pwires[i].used);
        for (int w = 0; w < rata_top.wires; ++w) MIX(st->wires[w].derived | (st->wires[w].parked << 1));
        for (int i = 0; i < rata_top.nodes; ++i) {
            const RataNode* nd = &st->nodes[i];
            MIX(nd->parked | (nd->variant << 1) | ((uint32_t)nd->var_ref << 9) | ((uint32_t)nd->used << 17));
        }
        return h;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        MIX(nd->used | (nd->parked << 1) | (nd->variant << 2) | (nd->vpos << 10) | ((uint32_t)nd->kind << 18));
        MIX(nd->var_ref);
        if (rata_variant_is_special(nd->kind)) MIX((nd->used && nd->muted) | ((nd->used && nd->bypass) << 1));   /* mute / bypass change what it passes on */
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        const RataPortWire* p = &st->pwires[i];
        MIX(p->used);
        if (!p->used) continue;
        MIX(p->variant | (p->pos << 8) | (p->side << 16) | (p->inner << 17) | (p->port_pin << 18) | (p->props.muted << 20));
        MIX(p->node); MIX(p->node_pin);
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        bool plain = wr->used && !wr->derived;
        MIX(plain | (wr->derived << 1));
        if (!plain) continue;
        MIX(wr->src_node | (wr->src_pin << 16)); MIX(wr->dst_node | (wr->dst_pin << 16));
    }
    for (int b = 0; b < rata_top.buses; ++b) MIX(st->buses[b].used | (st->buses[b].ch_to << 1) | (st->buses[b].ch_from << 10));
#undef MIX
    return h;
}

/* ---------------------------------------------------------------------------------------------
   Create / dissolve
   --------------------------------------------------------------------------------------------- */

typedef struct End { int node, pin; } End;

static int add_end(End* arr, int n, int node, int pin) {
    for (int i = 0; i < n; ++i) if (arr[i].node == node && arr[i].pin == pin) return n;
    arr[n].node = node; arr[n].pin = pin;
    return n + 1;
}

static int port_pin_of(const RataAppState* st, int node, bool is_in, int pin) {
    RataMedia m = rata_graph_pin_media(st, node, is_in, pin);
    if (m == RATA_MEDIA_VIDEO) return 0;
    if (m == RATA_MEDIA_AUDIO) return 1 + (pin & 1);
    return -1;
}

int rata_variant_create(RataAppState* st, const bool* sel, const bool* sel_notes, const char** err) {
    static const char* e_dummy;
    if (!err) err = &e_dummy;
    *err = NULL;
    int v = rata_take_variant_slot(st);
    if (v < 0) { *err = "There can be up to 255 variants"; return -1; }

    bool mem[RATA_MAX_NODES];
    int n_mem = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        mem[i] = sel[i] && st->nodes[i].used;
        if (!mem[i]) continue;
        n_mem++;
        if (rata_variant_is_special(st->nodes[i].kind)) { *err = "A variant can't go inside another variant"; return -1; }
        if (!rata_variant_kind_ok(st->nodes[i].kind)) { *err = "Only sources, processors and layouts can go in a variant"; return -1; }
        if (st->nodes[i].variant) { *err = "A selected node already belongs to a variant"; return -1; }
    }
    if (n_mem == 0) { *err = "Select the nodes for the variant first"; return -1; }
    int free_nodes = 0;
    for (int i = 0; i < RATA_MAX_NODES; ++i) if (rata_node_slot_free(st, i)) free_nodes++;
    if (free_nodes < 3) { *err = "No room for the variant's nodes (it takes 3 nodes)"; return -1; }
    for (int i = 0; i < rata_top.pwires; ++i) {
        const RataPortWire* p = &st->pwires[i];
        if (p->used && !p->inner && p->node >= 0 && p->node < RATA_MAX_NODES && mem[p->node]) {
            *err = "A selected node is wired to another variant: variants don't join each other";
            return -1;
        }
    }

    /* The wires crossing the selection, per port pin. Every source of a port pin reaches every
       destination through it, so they must already be wired that way. */
    int need_pw = 0;
    for (int side = 0; side < 2; ++side) {
        for (int k = 0; k < RATA_VPORT_PINS; ++k) {
            static End outs[RATA_MAX_WIRES], ins[RATA_MAX_WIRES];
            int n_o = 0, n_i = 0, n_w = 0;
            for (int w = 0; w < rata_top.wires; ++w) {
                const RataWire* wr = &st->wires[w];
                if (!wr->used) continue;
                bool sm = mem[wr->src_node], dm = mem[wr->dst_node];
                if (sm == dm) continue;
                if (side == 0 && dm && port_pin_of(st, wr->dst_node, true, wr->dst_pin) == k) {
                    n_o = add_end(outs, n_o, wr->src_node, wr->src_pin);
                    n_i = add_end(ins, n_i, wr->dst_node, wr->dst_pin);
                    n_w++;
                } else if (side == 1 && sm && port_pin_of(st, wr->src_node, false, wr->src_pin) == k) {
                    n_i = add_end(ins, n_i, wr->src_node, wr->src_pin);
                    n_o = add_end(outs, n_o, wr->dst_node, wr->dst_pin);
                    n_w++;
                }
            }
            if (n_w != n_o * n_i) {
                *err = "The wires crossing the selection can't share the variant's pins: add the nodes they join";
                return -1;
            }
            need_pw += n_o + n_i;
        }
    }
    int free_pw = 0;
    for (int i = 0; i < RATA_MAX_PORT_WIRES; ++i) if (!st->pwires[i].used) free_pw++;
    if (need_pw > free_pw) { *err = "No room for more port wires"; return -1; }

    /* Port wires; the settings of the old wire (mute, Layout view) go to the end that owns them:
       the inner one on the input port, the outer one on the output port */
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        bool sm = mem[wr->src_node], dm = mem[wr->dst_node];
        if (sm == dm) continue;
        int side = dm ? 0 : 1;
        int k = dm ? port_pin_of(st, wr->dst_node, true, wr->dst_pin) : port_pin_of(st, wr->src_node, false, wr->src_pin);
        int on = dm ? wr->src_node : wr->dst_node, op = dm ? wr->src_pin : wr->dst_pin;   /* outside end */
        int in_ = dm ? wr->dst_node : wr->src_node, ip = dm ? wr->dst_pin : wr->src_pin;  /* member end */
        for (int pass = 0; pass < 2; ++pass) {
            bool inner = (pass == 1);
            int node = inner ? in_ : on, pin = inner ? ip : op;
            bool exists = false;
            for (int i = 0; i < rata_top.pwires && !exists; ++i) {
                const RataPortWire* p = &st->pwires[i];
                exists = p->used && p->variant == v && p->side == side && p->inner == inner &&
                         p->port_pin == k && p->node == node && p->node_pin == pin;
            }
            if (exists) continue;
            int s = rata_take_pwire_slot(st);
            if (s < 0) continue;
            RataPortWire* p = &st->pwires[s];
            memset(p, 0, sizeof(*p));
            p->used = true; p->variant = (uint8_t)v; p->pos = 0; p->side = (uint8_t)side; p->inner = inner;
            p->port_pin = (uint8_t)k; p->node = node; p->node_pin = pin;
            bool owner = (side == 0) ? inner : !inner;
            default_props(st, &p->props, -1);
            if (owner) {
                p->props = *wr;
                p->props.used = false;
            }
            p->props.derived = false; p->props.parked = false; p->props.variant = 0; p->props.vpos = 0;
            p->props.pw_owner = -1;
        }
        wr->used = false;
    }

    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!mem[i]) continue;
        st->nodes[i].variant = (uint8_t)(v + 1);
        st->nodes[i].vpos    = 0;
        st->nodes[i].parked  = false;
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (wr->used && mem[wr->src_node] && mem[wr->dst_node]) { wr->variant = (uint8_t)(v + 1); wr->vpos = 0; }
    }
    for (int n = 0; sel_notes && n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (sel_notes[n] && nt->used && nt->kind == RATA_NOTE_MAP && nt->variant == 0) { nt->variant = (uint8_t)(v + 1); nt->vpos = 0; }
    }

    RataVariant* va = &st->variants[v];
    memset(va, 0, sizeof(*va));   /* view_zoom 0: its inside is fitted the first time it opens */
    va->used = true;
    if (st->next_variant_id == 0) st->next_variant_id = 1;
    va->id = st->next_variant_id++;
    snprintf(va->name, sizeof(va->name), "Variant %u", (unsigned)va->id);
    va->n_pos  = 1;
    va->active = 0;
    rata_variant_rebuild(st);   /* makes the Variant node where the selection was, and In / Out around it */
    return v;
}

bool rata_variant_dissolve(RataAppState* st, int v) {
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return false;
    rata_variant_rebuild(st);
    /* The active position's nodes and map notes move to where the Variant node is */
    int vn = rata_variant_node(st, v, RATA_NODE_VARIANT);
    float x0 = 0.0f, y0 = 0.0f, x1 = 0.0f, y1 = 0.0f;
    if (vn >= 0 && members_bounds(st, v, &x0, &y0, &x1, &y1)) {
        const RataNode* vnd = &st->nodes[vn];
        float dx = (vnd->x + 0.5f * vnd->w) - 0.5f * (x0 + x1);
        float dy = (vnd->y + 0.5f * vnd->h) - 0.5f * (y0 + y1);
        for (int i = 0; i < rata_top.nodes; ++i) {
            RataNode* nd = &st->nodes[i];
            if (nd->used && is_member(nd, v)) { nd->x += dx; nd->y += dy; }
        }
        for (int n = 0; n < rata_top.notes; ++n) {
            RataNote* nt = &st->notes[n];
            if (nt->used && is_map_member(nt, v)) { nt->x += dx; nt->y += dy; }
        }
    }
    /* What the ports joined becomes plain wires */
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used || !wr->derived) continue;
        int o = wr->pw_owner;
        if (o < 0 || o >= RATA_MAX_PORT_WIRES || st->pwires[o].variant != v) continue;
        wr->derived = false;
        wr->pw_owner = -1;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* nd = &st->nodes[i];
        if (rata_variant_is_special(nd->kind) && nd->var_ref == (uint8_t)(v + 1)) { drop_node(st, i); continue; }
        if (nd->variant != (uint8_t)(v + 1)) continue;
        if (nd->parked) drop_node(st, i);
        else if (nd->used) { nd->variant = 0; nd->vpos = 0; }
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (wr->variant != (uint8_t)(v + 1)) continue;
        if (wr->parked) { wr->parked = false; wr->used = false; }
        wr->variant = 0; wr->vpos = 0;
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (!is_map_member(nt, v)) continue;
        if (nt->parked) { nt->parked = false; nt->used = false; }
        nt->variant = 0; nt->vpos = 0;
    }
    for (int i = 0; i < rata_top.pwires; ++i) if (st->pwires[i].used && st->pwires[i].variant == v) st->pwires[i].used = false;
    st->variants[v].used = false;
    rata_variant_rebuild(st);
    return true;
}

/* ---------------------------------------------------------------------------------------------
   Positions
   --------------------------------------------------------------------------------------------- */

bool rata_variant_add_position(RataAppState* st, int v, const char** err) {
    static const char* e_dummy;
    if (!err) err = &e_dummy;
    *err = NULL;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return false;
    RataVariant* va = &st->variants[v];
    if (va->n_pos >= RATA_VARIANT_MAX_POS) { *err = "A variant holds up to 64 positions"; return false; }
    rata_variant_rebuild(st);
    uint8_t a = va->active, np = va->n_pos;

    int n_nodes = 0, n_wires = 0, n_pw = 0, f_nodes = 0, f_wires = 0, f_pw = 0;
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        if (st->nodes[i].used && is_member(&st->nodes[i], v)) n_nodes++;
        if (rata_node_slot_free(st, i)) f_nodes++;
    }
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        const RataWire* wr = &st->wires[w];
        if (wr->used && !wr->derived && wr->variant == (uint8_t)(v + 1)) n_wires++;
        if (rata_wire_slot_free(st, w)) f_wires++;
    }
    for (int i = 0; i < RATA_MAX_PORT_WIRES; ++i) {
        const RataPortWire* p = &st->pwires[i];
        if (p->used && p->variant == v && p->inner && p->pos == a) n_pw++;
        if (!p->used) f_pw++;
    }
    int n_notes = 0, f_notes = 0;
    for (int n = 0; n < RATA_MAX_NOTES; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used) { if (rata_note_slot_free(st, n)) f_notes++; continue; }
        if (is_map_member(nt, v)) n_notes++;
        else if (nt->kind != RATA_NOTE_MAP && nt->node >= 0 && nt->node < RATA_MAX_NODES &&
                 st->nodes[nt->node].used && is_member(&st->nodes[nt->node], v)) n_notes++;
    }
    if (n_nodes > f_nodes) { *err = "No room for more nodes (positions count toward the map's nodes)"; return false; }
    if (n_wires > f_wires) { *err = "No room for more wires"; return false; }
    if (n_pw > f_pw)       { *err = "No room for more port wires"; return false; }
    if (n_notes > f_notes) { *err = "No room for more notes (positions count toward the map's notes)"; return false; }

    /* The live nodes go on into the new position; parked copies keep the old one */
    int map[RATA_MAX_NODES];
    for (int i = 0; i < RATA_MAX_NODES; ++i) map[i] = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !is_member(&st->nodes[i], v)) continue;
        int c = rata_take_node_slot(st);
        if (c < 0) break;
        st->nodes[c] = st->nodes[i];
        st->nodes[c].used   = false;
        st->nodes[c].parked = true;
        st->nodes[c].vpos   = a;
        st->nodes[c].lay_solo_wire = -1;
        st->nodes[i].vpos   = np;
        map[i] = c;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (map[i] < 0) continue;
        for (int n = 0; n < rata_top.notes; ++n) {
            const RataNote* nt = &st->notes[n];
            if (!nt->used || nt->kind == RATA_NOTE_MAP || nt->node != i) continue;
            int f = rata_take_note_slot(st);
            if (f < 0) break;
            st->notes[f] = *nt;
            st->notes[f].node = map[i];
        }
    }
    /* Map notes: the shown ones go on into the new position, parked copies keep the old one */
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (!nt->used || !is_map_member(nt, v) || nt->vpos != a) continue;
        int f = rata_take_note_slot(st);
        if (f < 0) break;
        st->notes[f] = *nt;
        st->notes[f].used   = false;
        st->notes[f].parked = true;
        nt->vpos = np;
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived || wr->variant != (uint8_t)(v + 1)) continue;
        if (map[wr->src_node] < 0 || map[wr->dst_node] < 0) continue;
        int c = rata_take_wire_slot(st);
        if (c < 0) break;
        st->wires[c] = *wr;
        st->wires[c].src_node = map[wr->src_node];
        st->wires[c].dst_node = map[wr->dst_node];
        st->wires[c].used   = false;
        st->wires[c].parked = true;
        st->wires[c].vpos   = a;
        wr->vpos = np;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire* p = &st->pwires[i];
        if (!p->used || p->variant != v || !p->inner || p->pos != a) continue;
        if (p->node >= 0 && map[p->node] < 0) continue;
        int c = rata_take_pwire_slot(st);
        if (c < 0) break;
        st->pwires[c] = *p;
        if (p->node >= 0) st->pwires[c].node = map[p->node];
        st->pwires[c].parked = true;
        p->pos = np;
    }
    va->hotkey[np] = 0;
    va->pos_name[np][0] = '\0';
    va->n_pos  = (uint8_t)(np + 1);
    va->active = np;
    rata_variant_rebuild(st);
    return true;
}

/* Swaps two node slots and every reference to them */
static void swap_slots(RataAppState* st, int a, int b) {
    RataNode t = st->nodes[a];
    st->nodes[a] = st->nodes[b];
    st->nodes[b] = t;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used && !wr->parked) continue;
        if (wr->src_node == a) wr->src_node = b; else if (wr->src_node == b) wr->src_node = a;
        if (wr->dst_node == a) wr->dst_node = b; else if (wr->dst_node == b) wr->dst_node = a;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire* p = &st->pwires[i];
        if (!p->used) continue;
        if (p->node == a) p->node = b; else if (p->node == b) p->node = a;
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind == RATA_NOTE_MAP) continue;
        if (nt->node == a) nt->node = b; else if (nt->node == b) nt->node = a;
    }
}

/* The same device or object, so the engines keep it running across the switch */
static bool same_source(const RataNode* x, const RataNode* y) {
    if (x->kind != y->kind) return false;
    switch (x->kind) {
    case RATA_NODE_INPUT:
    case RATA_NODE_LOOPBACK:
    case RATA_NODE_APP:
    case RATA_NODE_SCREEN:     return wcscmp(x->dev_id, y->dev_id) == 0;
    case RATA_NODE_LAYOUT:     return x->layout_id == y->layout_id;
    case RATA_NODE_AUDIO_PROC:
    case RATA_NODE_VIDEO_PROC: return x->proc_type == y->proc_type;
    default:                   return false;
    }
}

bool rata_variant_switch(RataAppState* st, int v, int pos) {
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return false;
    RataVariant* va = &st->variants[v];
    if (pos < 0 || pos >= va->n_pos) return false;
    if (pos == va->active) return true;
    rata_variant_rebuild(st);
    uint8_t a = va->active;
    uint8_t mv = (uint8_t)(v + 1);

    bool leaving[RATA_MAX_NODES];
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* nd = &st->nodes[i];
        leaving[i] = false;
        if (!is_member(nd, v)) continue;
        if (nd->used && nd->vpos == a)           { nd->used = false; nd->parked = true; leaving[i] = true; }
        else if (nd->parked && nd->vpos == pos)  { nd->used = true;  nd->parked = false; }
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (wr->derived || wr->variant != mv) continue;
        if (wr->used && wr->vpos == a)           { wr->used = false; wr->parked = true; }
        else if (wr->parked && wr->vpos == pos)  { wr->used = true;  wr->parked = false; }
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (!is_map_member(nt, v)) continue;
        if (nt->used && nt->vpos == a)           { nt->used = false; nt->parked = true; }
        else if (nt->parked && nt->vpos == pos)  { nt->used = true;  nt->parked = false; }
    }
    va->active = (uint8_t)pos;

    /* A node that comes in for one of the same source takes its slot */
    bool done[RATA_MAX_NODES];
    memset(done, 0, sizeof(done));
    for (int e = 0; e < rata_top.nodes; ++e) {
        const RataNode* ne = &st->nodes[e];
        if (done[e] || !ne->used || !is_member(ne, v) || leaving[e]) continue;
        for (int l = 0; l < rata_top.nodes; ++l) {
            if (!leaving[l] || done[l] || !same_source(ne, &st->nodes[l])) continue;
            swap_slots(st, e, l);
            done[e] = done[l] = true;   /* slot l holds the incoming node, e the parked one */
            break;
        }
    }
    rata_variant_rebuild(st);
    return true;
}

bool rata_variant_delete_position(RataAppState* st, int v, int pos) {
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return false;
    RataVariant* va = &st->variants[v];
    if (va->n_pos <= 1 || pos < 0 || pos >= va->n_pos) return false;
    if (va->active == pos) rata_variant_switch(st, v, pos > 0 ? pos - 1 : 1);
    uint8_t mv = (uint8_t)(v + 1);
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* nd = &st->nodes[i];
        if (!is_member(nd, v)) continue;
        if (nd->vpos == pos) drop_node(st, i);
        else if (nd->vpos > pos) nd->vpos--;
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (wr->variant != mv || wr->derived || (!wr->used && !wr->parked)) continue;
        if (wr->vpos == pos) { wr->used = false; wr->parked = false; wr->variant = 0; }
        else if (wr->vpos > pos) wr->vpos--;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire* p = &st->pwires[i];
        if (!p->used || p->variant != v || !p->inner) continue;
        if (p->pos == pos) p->used = false;
        else if (p->pos > pos) p->pos--;
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (!is_map_member(nt, v)) continue;
        if (nt->vpos == pos) { nt->used = false; nt->parked = false; nt->variant = 0; nt->vpos = 0; }
        else if (nt->vpos > pos) nt->vpos--;
    }
    for (int k = pos; k + 1 < va->n_pos; ++k) {
        va->hotkey[k] = va->hotkey[k + 1];
        memcpy(va->pos_name[k], va->pos_name[k + 1], sizeof(va->pos_name[k]));
    }
    va->hotkey[va->n_pos - 1] = 0;
    va->pos_name[va->n_pos - 1][0] = '\0';
    va->n_pos--;
    if (va->active > pos) va->active--;
    rata_variant_rebuild(st);
    return true;
}

/* ---------------------------------------------------------------------------------------------
   Port wires
   --------------------------------------------------------------------------------------------- */

static bool add_pwire(RataAppState* st, const RataPortWire* np, const char** err) {
    for (int i = 0; i < rata_top.pwires; ++i) {
        const RataPortWire* p = &st->pwires[i];
        if (p->used && p->variant == np->variant && p->side == np->side && p->inner == np->inner &&
            (!p->inner || p->pos == np->pos) && p->port_pin == np->port_pin &&
            p->node == np->node && p->node_pin == np->node_pin) return true;   /* already there */
    }
    int s = rata_take_pwire_slot(st);
    if (s < 0) { *err = "No room for more port wires"; return false; }
    int before = rata_variant_rebuild(st);
    st->pwires[s] = *np;
    st->pwires[s].used = true;
    int after = rata_variant_rebuild(st);
    if (after > before || !st->pwires[s].used) {
        st->pwires[s].used = false;
        rata_variant_rebuild(st);
        *err = "This connection is not allowed";
        return false;
    }
    return true;
}

/* A node pin to a port pin: a node inside gets an inner port wire (Variant In -> its input,
   its output -> Variant Out), a node on the map an outer one (its output -> Variant node,
   Variant node -> its input) */
static bool connect_node(RataAppState* st, int v, int side, int pin, int node, bool node_is_in,
                         int node_pin, const char** err) {
    *err = "This connection is not allowed";
    if (node < 0 || node >= RATA_MAX_NODES || !st->nodes[node].used) return false;
    if (rata_variant_is_special(st->nodes[node].kind)) { *err = "Variants don't wire to each other: go through a node"; return false; }
    bool member = st->nodes[node].variant == (uint8_t)(v + 1);
    if (!member && st->nodes[node].variant) return false;
    bool want_in = member ? (side == 0) : (side == 1);
    if (node_is_in != want_in) return false;
    if (rata_graph_pin_media(st, node, node_is_in, node_pin) != rata_variant_port_media(pin)) {
        *err = "Video and audio pins don't connect";
        return false;
    }
    RataPortWire np;
    memset(&np, 0, sizeof(np));
    np.variant  = (uint8_t)v;
    np.side     = (uint8_t)side;
    np.inner    = member;
    np.pos      = member ? st->variants[v].active : 0;
    np.port_pin = (uint8_t)pin;
    np.node     = node;
    np.node_pin = node_pin;
    bool into_layout = node_is_in && st->nodes[node].kind == RATA_NODE_LAYOUT;
    default_props(st, &np.props, into_layout ? node : -1);
    if (!add_pwire(st, &np, err)) return false;
    *err = NULL;
    return true;
}

/* Inside: a Variant In pin straight to a Variant Out pin */
static bool connect_through(RataAppState* st, int v, int in_pin, int out_pin, const char** err) {
    if (rata_variant_port_media(in_pin) != rata_variant_port_media(out_pin)) {
        *err = "Video and audio pins don't connect";
        return false;
    }
    RataPortWire np;
    memset(&np, 0, sizeof(np));
    np.variant  = (uint8_t)v;
    np.side     = 0;
    np.inner    = true;
    np.pos      = st->variants[v].active;
    np.port_pin = (uint8_t)in_pin;
    np.node     = -1;
    np.node_pin = out_pin;
    default_props(st, &np.props, -1);
    if (!add_pwire(st, &np, err)) return false;
    *err = NULL;
    return true;
}

bool rata_variant_connect_pins(RataAppState* st, int sn, int sp, int dn, int dp, const char** err) {
    static const char* e_dummy;
    if (!err) err = &e_dummy;
    *err = "This connection is not allowed";
    int vs = -1, ss = 0, vd = -1, sd = 0;
    bool is_ = false, id_ = false;
    bool s_port = rata_variant_pin_port(st, sn, false, sp, &vs, &ss, &is_);
    bool d_port = rata_variant_pin_port(st, dn, true, dp, &vd, &sd, &id_);
    if (s_port && d_port) {
        if (vs == vd && is_ && id_ && ss == 0 && sd == 1) return connect_through(st, vs, sp, dp, err);
        *err = "Variants don't wire to each other: go through a node";
        return false;
    }
    if (s_port) return connect_node(st, vs, ss, sp, dn, true, dp, err);
    if (d_port) return connect_node(st, vd, sd, dp, sn, false, sp, err);
    return false;
}

bool rata_variant_join(RataAppState* st, int v, int node) {
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return false;
    if (node < 0 || node >= RATA_MAX_NODES || !st->nodes[node].used || st->nodes[node].variant) return false;
    if (!rata_variant_kind_ok(st->nodes[node].kind)) return false;
    st->nodes[node].variant = (uint8_t)(v + 1);
    st->nodes[node].vpos    = st->variants[v].active;
    return true;
}

void rata_variant_remove_pwire(RataAppState* st, int pw) {
    if (pw < 0 || pw >= RATA_MAX_PORT_WIRES) return;
    st->pwires[pw].used = false;
    rata_variant_rebuild(st);
}
