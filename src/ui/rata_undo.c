#include "ui/rata_undo.h"

#include <stdlib.h>
#include <string.h>

/* Snapshot layout: header, then the used nodes / wires / notes, each preceded by its index.
   Buses and layouts are small and kept whole. */
typedef struct SnapHead {
    uint32_t   next_bus_id;
    uint32_t   next_layout_id;
    uint32_t   next_cam_id;
    uint32_t   next_variant_id;
    uint16_t   n_nodes, n_wires, n_notes, n_pwires;
    RataBus    buses[RATA_MAX_BUSES];
    RataLayout layouts[RATA_MAX_LAYOUTS];
    RataVariant variants[RATA_MAX_VARIANTS];
} SnapHead;

struct RataUndoSnap {
    size_t  size;
    uint8_t data[];
};

/* Live-only fields are not part of what the user made: zeroed in snapshots */
static void norm_node(RataNode* n) {
    n->str_cam_reg   = 0;
    n->lay_solo_wire = -1;
}

/* Parked nodes and wires (variant positions not shown) are part of the map too */
static bool node_kept(const RataAppState* st, int i) { return st->nodes[i].used || st->nodes[i].parked; }
static bool wire_kept(const RataAppState* st, int i) { return st->wires[i].used || st->wires[i].parked; }
static bool note_kept(const RataAppState* st, int i) { return st->notes[i].used || st->notes[i].parked; }

static size_t snap_size(const RataAppState* st) {
    size_t s = sizeof(SnapHead);
    for (int i = 0; i < RATA_MAX_NODES; ++i) if (node_kept(st, i)) s += sizeof(int32_t) + sizeof(RataNode);
    for (int i = 0; i < RATA_MAX_WIRES; ++i) if (wire_kept(st, i)) s += sizeof(int32_t) + sizeof(RataWire);
    for (int i = 0; i < RATA_MAX_NOTES; ++i) if (note_kept(st, i)) s += sizeof(int32_t) + sizeof(RataNote);
    for (int i = 0; i < RATA_MAX_PORT_WIRES; ++i) if (st->pwires[i].used) s += sizeof(int32_t) + sizeof(RataPortWire);
    return s;
}

static void capture_into(const RataAppState* st, uint8_t* p) {
    SnapHead* h = (SnapHead*)p;
    memset(h, 0, sizeof(*h));
    h->next_bus_id    = st->next_bus_id;
    h->next_layout_id = st->next_layout_id;
    h->next_cam_id    = st->next_cam_id;
    h->next_variant_id = st->next_variant_id;
    memcpy(h->variants, st->variants, sizeof(h->variants));
    for (int v = 0; v < RATA_MAX_VARIANTS; ++v) {
        /* how an inside was last looked at is not a change */
        h->variants[v].view_zoom = 0.0f; h->variants[v].view_pan_x = 0.0f; h->variants[v].view_pan_y = 0.0f;
    }
    memcpy(h->buses, st->buses, sizeof(h->buses));
    memcpy(h->layouts, st->layouts, sizeof(h->layouts));
    for (int i = 0; i < RATA_MAX_BUSES; ++i) h->buses[i].registered = false;   /* h is the aligned start */
    uint8_t* q = p + sizeof(SnapHead);
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        if (!node_kept(st, i)) continue;
        int32_t idx = i;
        memcpy(q, &idx, sizeof(idx)); q += sizeof(idx);
        static RataNode tmp;
        memcpy(&tmp, &st->nodes[i], sizeof(RataNode));
        norm_node(&tmp);
        memcpy(q, &tmp, sizeof(RataNode));
        q += sizeof(RataNode);
        h->n_nodes++;
    }
    for (int i = 0; i < RATA_MAX_WIRES; ++i) {
        if (!wire_kept(st, i)) continue;
        int32_t idx = i;
        memcpy(q, &idx, sizeof(idx)); q += sizeof(idx);
        memcpy(q, &st->wires[i], sizeof(RataWire)); q += sizeof(RataWire);
        h->n_wires++;
    }
    for (int i = 0; i < RATA_MAX_NOTES; ++i) {
        if (!note_kept(st, i)) continue;
        int32_t idx = i;
        memcpy(q, &idx, sizeof(idx)); q += sizeof(idx);
        memcpy(q, &st->notes[i], sizeof(RataNote)); q += sizeof(RataNote);
        h->n_notes++;
    }
    for (int i = 0; i < RATA_MAX_PORT_WIRES; ++i) {
        if (!st->pwires[i].used) continue;
        int32_t idx = i;
        memcpy(q, &idx, sizeof(idx)); q += sizeof(idx);
        memcpy(q, &st->pwires[i], sizeof(RataPortWire)); q += sizeof(RataPortWire);
        h->n_pwires++;
    }
}

static RataUndoSnap* snap_dup(const void* data, size_t size) {
    RataUndoSnap* s = (RataUndoSnap*)malloc(sizeof(RataUndoSnap) + size);
    if (!s) return NULL;
    s->size = size;
    memcpy(s->data, data, size);
    return s;
}

static bool snap_eq(const RataUndoSnap* s, const void* data, size_t size) {
    return s && s->size == size && memcmp(s->data, data, size) == 0;
}

/* Captures st into the scratch buffer; returns its size (0 on failure) */
static size_t capture(RataUndo* u, const RataAppState* st) {
    size_t need = snap_size(st);
    if (need > u->scratch_cap) {
        void* p = realloc(u->scratch, need);
        if (!p) return 0;
        u->scratch = p;
        u->scratch_cap = need;
    }
    capture_into(st, (uint8_t*)u->scratch);
    return need;
}

static void restore(const RataUndoSnap* s, RataAppState* st) {
    const SnapHead* h = (const SnapHead*)s->data;
    /* Live registration of the buses still there */
    bool reg[RATA_MAX_BUSES];
    for (int i = 0; i < RATA_MAX_BUSES; ++i) {
        reg[i] = false;
        if (!h->buses[i].used) continue;
        for (int k = 0; k < RATA_MAX_BUSES; ++k) {
            if (st->buses[k].used && st->buses[k].id == h->buses[i].id) { reg[i] = st->buses[k].registered; break; }
        }
    }
    memcpy(st->buses, h->buses, sizeof(st->buses));
    for (int i = 0; i < RATA_MAX_BUSES; ++i) st->buses[i].registered = reg[i];
    memcpy(st->layouts, h->layouts, sizeof(st->layouts));
    st->next_bus_id    = h->next_bus_id;
    st->next_layout_id = h->next_layout_id;
    st->next_cam_id    = h->next_cam_id;
    st->next_variant_id = h->next_variant_id;
    {
        /* views stay as they are for the variants still there */
        RataVariant cur[RATA_MAX_VARIANTS];
        memcpy(cur, st->variants, sizeof(cur));
        memcpy(st->variants, h->variants, sizeof(st->variants));
        for (int v = 0; v < RATA_MAX_VARIANTS; ++v) {
            if (!cur[v].used || !st->variants[v].used || cur[v].id != st->variants[v].id) continue;
            st->variants[v].view_zoom  = cur[v].view_zoom;
            st->variants[v].view_pan_x = cur[v].view_pan_x;
            st->variants[v].view_pan_y = cur[v].view_pan_y;
        }
    }

    static bool keep[RATA_MAX_NODES];
    static uint8_t cam_reg[RATA_MAX_NODES];
    static int32_t solo[RATA_MAX_NODES];
    static RataNodeKind kind[RATA_MAX_NODES];
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        keep[i]    = st->nodes[i].used;
        kind[i]    = st->nodes[i].kind;
        cam_reg[i] = st->nodes[i].str_cam_reg;
        solo[i]    = st->nodes[i].lay_solo_wire;
        st->nodes[i].used   = false;
        st->nodes[i].parked = false;
    }
    for (int i = 0; i < RATA_MAX_WIRES; ++i) { st->wires[i].used = false; st->wires[i].parked = false; st->wires[i].derived = false; }
    for (int i = 0; i < RATA_MAX_NOTES; ++i) { st->notes[i].used = false; st->notes[i].parked = false; }
    for (int i = 0; i < RATA_MAX_PORT_WIRES; ++i) st->pwires[i].used = false;

    const uint8_t* q = s->data + sizeof(SnapHead);
    for (int k = 0; k < h->n_nodes; ++k) {
        int32_t idx;
        memcpy(&idx, q, sizeof(idx)); q += sizeof(idx);
        if (idx >= 0 && idx < RATA_MAX_NODES) {
            memcpy(&st->nodes[idx], q, sizeof(RataNode));
            if (keep[idx] && kind[idx] == st->nodes[idx].kind) {
                st->nodes[idx].str_cam_reg   = cam_reg[idx];
                st->nodes[idx].lay_solo_wire = solo[idx];
            }
        }
        q += sizeof(RataNode);
    }
    for (int k = 0; k < h->n_wires; ++k) {
        int32_t idx;
        memcpy(&idx, q, sizeof(idx)); q += sizeof(idx);
        if (idx >= 0 && idx < RATA_MAX_WIRES) memcpy(&st->wires[idx], q, sizeof(RataWire));
        q += sizeof(RataWire);
    }
    for (int k = 0; k < h->n_notes; ++k) {
        int32_t idx;
        memcpy(&idx, q, sizeof(idx)); q += sizeof(idx);
        if (idx >= 0 && idx < RATA_MAX_NOTES) memcpy(&st->notes[idx], q, sizeof(RataNote));
        q += sizeof(RataNote);
    }
    for (int k = 0; k < h->n_pwires; ++k) {
        int32_t idx;
        memcpy(&idx, q, sizeof(idx)); q += sizeof(idx);
        if (idx >= 0 && idx < RATA_MAX_PORT_WIRES) memcpy(&st->pwires[idx], q, sizeof(RataPortWire));
        q += sizeof(RataPortWire);
    }
}

static void stack_clear(RataUndo* u, RataUndoSnap** stk, int* n) {
    for (int i = 0; i < *n; ++i) {
        u->bytes -= stk[i]->size;
        free(stk[i]);
    }
    *n = 0;
}

/* Pushes onto a stack, dropping its oldest entry when full */
static void stack_push(RataUndo* u, RataUndoSnap** stk, int* n, RataUndoSnap* s) {
    if (*n >= RATA_UNDO_MAX) {
        u->bytes -= stk[0]->size;
        free(stk[0]);
        memmove(&stk[0], &stk[1], (size_t)(*n - 1) * sizeof(stk[0]));
        (*n)--;
    }
    stk[(*n)++] = s;
    u->bytes += s->size;
    while (u->bytes > RATA_UNDO_BYTES && u->n_undo > 1) {
        u->bytes -= u->undo[0]->size;
        free(u->undo[0]);
        memmove(&u->undo[0], &u->undo[1], (size_t)(u->n_undo - 1) * sizeof(u->undo[0]));
        u->n_undo--;
    }
}

void rata_undo_init(RataUndo* u, const RataAppState* st) {
    memset(u, 0, sizeof(*u));
    size_t n = capture(u, st);
    if (n) u->base = snap_dup(u->scratch, n);
}

void rata_undo_free(RataUndo* u) {
    stack_clear(u, u->undo, &u->n_undo);
    stack_clear(u, u->redo, &u->n_redo);
    free(u->base);
    free(u->pending);
    free(u->scratch);
    memset(u, 0, sizeof(*u));
}

bool rata_undo_poll(RataUndo* u, const RataAppState* st, bool busy, DWORD now, bool force) {
    if (!u->base) return false;
    size_t n = capture(u, st);
    if (!n) return false;
    if (snap_eq(u->base, u->scratch, n)) {
        free(u->pending);
        u->pending = NULL;
        return false;
    }
    if (!snap_eq(u->pending, u->scratch, n)) {
        free(u->pending);
        u->pending = snap_dup(u->scratch, n);
        u->pending_since = now;
        if (!u->pending) return false;
    }
    if (!force && (busy || now - u->pending_since < RATA_UNDO_SETTLE)) return false;
    stack_push(u, u->undo, &u->n_undo, u->base);
    u->base = u->pending;
    u->pending = NULL;
    stack_clear(u, u->redo, &u->n_redo);
    return true;
}

void rata_undo_rebase(RataUndo* u, const RataAppState* st) {
    size_t n = capture(u, st);
    if (!n) return;
    RataUndoSnap* s = snap_dup(u->scratch, n);
    if (!s) return;
    free(u->base);
    u->base = s;
    free(u->pending);
    u->pending = NULL;
}

bool rata_undo_can_undo(const RataUndo* u) { return u->n_undo > 0 || u->pending != NULL; }
bool rata_undo_can_redo(const RataUndo* u) { return u->n_redo > 0; }

bool rata_undo_undo(RataUndo* u, RataAppState* st) {
    rata_undo_poll(u, st, false, GetTickCount(), true);
    if (u->n_undo <= 0 || !u->base) return false;
    RataUndoSnap* prev = u->undo[--u->n_undo];
    u->bytes -= prev->size;
    stack_push(u, u->redo, &u->n_redo, u->base);
    u->base = prev;
    restore(prev, st);
    return true;
}

bool rata_undo_redo(RataUndo* u, RataAppState* st) {
    rata_undo_poll(u, st, false, GetTickCount(), true);
    if (u->n_redo <= 0 || !u->base) return false;
    RataUndoSnap* next = u->redo[--u->n_redo];
    u->bytes -= next->size;
    stack_push(u, u->undo, &u->n_undo, u->base);
    u->base = next;
    restore(next, st);
    return true;
}

bool rata_undo_load(RataUndo* u, RataAppState* st, const RataAppState* from) {
    rata_undo_poll(u, st, false, GetTickCount(), true);
    if (!u->base) return false;
    size_t n = capture(u, from);
    RataUndoSnap* s = n ? snap_dup(u->scratch, n) : NULL;
    if (!s) return false;
    stack_push(u, u->undo, &u->n_undo, u->base);
    stack_clear(u, u->redo, &u->n_redo);
    u->base = s;
    restore(s, st);
    return true;
}
