#include "ui/rata_undo.h"

#include <stddef.h>
#include <stdlib.h>
#include <string.h>

/* A snapshot is a list of what is there per table (nodes, wires...). What did not change since the
   one before is not copied: both hold the same item, and a table without changes is the same table.
   So a step costs what it changes, whatever the size of the map. */

typedef struct Item {
    int      refs;
    uint32_t size;
    uint64_t data[];
} Item;

typedef struct Ent { int32_t slot; Item* it; } Ent;

typedef struct Table {
    int refs, n;
    Ent e[];
} Table;

enum { T_NODES, T_WIRES, T_NOTES, T_PWIRES, T_BUSES, T_LAYOUTS, T_VARIANTS, T_COUNT };

struct RataUndoSnap {
    uint32_t next_bus_id, next_layout_id, next_cam_id, next_variant_id;
    Table*   t[T_COUNT];
};

/* Live-only fields are not part of what the user made: zero in the items (how an inside was last
   looked at, what is registered with Windows, a layout's solo view) */
#define F(type, field) { (uint32_t)offsetof(type, field), (uint32_t)sizeof(((type*)0)->field) }
typedef struct Kind {
    uint32_t size;
    int      n_live;
    struct { uint32_t at, len; } live[3];            /* in the order of the struct: kinds_ready */
} Kind;
static Kind kKinds[T_COUNT] = {
    { (uint32_t)sizeof(RataNode),     2, { F(RataNode, str_cam_reg), F(RataNode, lay_solo_wire) } },
    { (uint32_t)sizeof(RataWire),     0, { { 0, 0 } } },
    { (uint32_t)sizeof(RataNote),     0, { { 0, 0 } } },
    { (uint32_t)sizeof(RataPortWire), 0, { { 0, 0 } } },
    { (uint32_t)sizeof(RataBus),      1, { F(RataBus, registered) } },
    { (uint32_t)sizeof(RataLayout),   0, { { 0, 0 } } },
    { (uint32_t)sizeof(RataVariant),  3, { F(RataVariant, view_zoom), F(RataVariant, view_pan_x), F(RataVariant, view_pan_y) } },
};
#undef F

static void kinds_ready(void) {
    for (int t = 0; t < T_COUNT; ++t) {
        Kind* k = &kKinds[t];
        for (int a = 1; a < k->n_live; ++a)
            for (int b = a; b > 0 && k->live[b].at < k->live[b - 1].at; --b) {
                uint32_t at = k->live[b].at, len = k->live[b].len;
                k->live[b] = k->live[b - 1];
                k->live[b - 1].at = at; k->live[b - 1].len = len;
            }
    }
}

static int table_top(int t) {
    switch (t) {
    case T_NODES:   return rata_top.nodes;
    case T_WIRES:   return rata_top.wires;
    case T_NOTES:   return rata_top.notes;
    case T_PWIRES:  return rata_top.pwires;
    case T_BUSES:   return rata_top.buses;
    case T_LAYOUTS: return rata_top.layouts;
    default:        return rata_top.variants;
    }
}

static void* slot_at(const RataAppState* st, int t, int i) {
    switch (t) {
    case T_NODES:   return (void*)&st->nodes[i];
    case T_WIRES:   return (void*)&st->wires[i];
    case T_NOTES:   return (void*)&st->notes[i];
    case T_PWIRES:  return (void*)&st->pwires[i];
    case T_BUSES:   return (void*)&st->buses[i];
    case T_LAYOUTS: return (void*)&st->layouts[i];
    default:        return (void*)&st->variants[i];
    }
}

/* Parked nodes and wires (variant positions not shown) are part of the map too */
static bool slot_kept(const RataAppState* st, int t, int i) {
    switch (t) {
    case T_NODES:   return st->nodes[i].used || st->nodes[i].parked;
    case T_WIRES:   return st->wires[i].used || st->wires[i].parked;
    case T_NOTES:   return st->notes[i].used || st->notes[i].parked;
    case T_PWIRES:  return st->pwires[i].used;
    case T_BUSES:   return st->buses[i].used;
    case T_LAYOUTS: return st->layouts[i].used;
    default:        return st->variants[i].used;
    }
}

/* ---- items and tables ---- */

static void item_drop(RataUndo* u, Item* it) {
    if (!it || --it->refs > 0) return;
    u->bytes -= sizeof(Item) + it->size;
    free(it);
}

static void table_drop(RataUndo* u, Table* t) {
    if (!t || --t->refs > 0) return;
    for (int i = 0; i < t->n; ++i) item_drop(u, t->e[i].it);
    u->bytes -= sizeof(Table) + (size_t)t->n * sizeof(Ent);
    free(t);
}

static void snap_drop(RataUndo* u, RataUndoSnap* s) {
    if (!s) return;
    for (int t = 0; t < T_COUNT; ++t) table_drop(u, s->t[t]);
    free(s);
}

static Item* item_new(RataUndo* u, int t, const void* live) {
    const Kind* k = &kKinds[t];
    Item* it = (Item*)malloc(sizeof(Item) + ((size_t)k->size + 7u) / 8u * 8u);
    if (!it) return NULL;
    it->refs = 1;
    it->size = k->size;
    memcpy(it->data, live, k->size);
    for (int i = 0; i < k->n_live; ++i) memset((uint8_t*)it->data + k->live[i].at, 0, k->live[i].len);
    if (t == T_NODES) ((RataNode*)(void*)it->data)->lay_solo_wire = -1;
    u->bytes += sizeof(Item) + it->size;
    return it;
}

static bool item_same(int t, const Item* it, const void* live) {
    const Kind*    k = &kKinds[t];
    const uint8_t *a = (const uint8_t*)it->data, *b = (const uint8_t*)live;
    uint32_t at = 0u;
    for (int i = 0; i < k->n_live; ++i) {
        if (memcmp(a + at, b + at, k->live[i].at - at) != 0) return false;
        at = k->live[i].at + k->live[i].len;
    }
    return memcmp(a + at, b + at, k->size - at) == 0;
}

static bool table_same(const Table* tb, const RataAppState* st, int t) {
    const int top = table_top(t);
    int k = 0;
    for (int i = 0; i < top; ++i) {
        if (!slot_kept(st, t, i)) continue;
        if (k >= tb->n || tb->e[k].slot != i || !item_same(t, tb->e[k].it, slot_at(st, t, i))) return false;
        k++;
    }
    return k == tb->n;
}

static bool snap_same(const RataUndoSnap* s, const RataAppState* st) {
    if (!s || s->next_bus_id != st->next_bus_id || s->next_layout_id != st->next_layout_id ||
        s->next_cam_id != st->next_cam_id || s->next_variant_id != st->next_variant_id) return false;
    for (int t = 0; t < T_COUNT; ++t) if (!table_same(s->t[t], st, t)) return false;
    return true;
}

static Table* table_make(RataUndo* u, const RataAppState* st, int t, const Table* base) {
    const int top = table_top(t);
    int n = 0, b = 0;
    for (int i = 0; i < top; ++i) if (slot_kept(st, t, i)) n++;
    Table* tb = (Table*)malloc(sizeof(Table) + (size_t)n * sizeof(Ent));
    if (!tb) return NULL;
    tb->refs = 1;
    tb->n    = 0;
    u->bytes += sizeof(Table);
    for (int i = 0; i < top && tb->n < n; ++i) {
        if (!slot_kept(st, t, i)) continue;
        const void* live = slot_at(st, t, i);
        Item* it;
        while (base && b < base->n && base->e[b].slot < i) b++;
        if (base && b < base->n && base->e[b].slot == i && item_same(t, base->e[b].it, live)) { it = base->e[b].it; it->refs++; }
        else it = item_new(u, t, live);
        if (!it) { table_drop(u, tb); return NULL; }
        tb->e[tb->n].slot = i;
        tb->e[tb->n].it   = it;
        tb->n++;
        u->bytes += sizeof(Ent);
    }
    return tb;
}

/* near: the snapshot it has most in common with, or NULL */
static RataUndoSnap* snap_make(RataUndo* u, const RataAppState* st, const RataUndoSnap* near_to) {
    RataUndoSnap* s = (RataUndoSnap*)calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->next_bus_id     = st->next_bus_id;
    s->next_layout_id  = st->next_layout_id;
    s->next_cam_id     = st->next_cam_id;
    s->next_variant_id = st->next_variant_id;
    for (int t = 0; t < T_COUNT; ++t) {
        Table* tb = near_to ? near_to->t[t] : NULL;
        if (tb && table_same(tb, st, t)) { tb->refs++; s->t[t] = tb; continue; }
        s->t[t] = table_make(u, st, t, tb);
        if (!s->t[t]) { snap_drop(u, s); return NULL; }
    }
    return s;
}

/* ---- putting one back ---- */

static void table_put(const Table* tb, RataAppState* st, int t) {
    const Kind* k   = &kKinds[t];
    const int   top = table_top(t);
    int e = 0;
    for (int i = 0; i < top; ++i) {
        void* live = slot_at(st, t, i);
        while (e < tb->n && tb->e[e].slot < i) e++;
        if (e >= tb->n || tb->e[e].slot != i) {
            switch (t) {
            case T_NODES:   st->nodes[i].used = false; st->nodes[i].parked = false; break;
            case T_WIRES:   st->wires[i].used = false; st->wires[i].parked = false; st->wires[i].derived = false; break;
            case T_NOTES:   st->notes[i].used = false; st->notes[i].parked = false; break;
            case T_PWIRES:  st->pwires[i].used = false; break;
            case T_BUSES:   st->buses[i].used = false; st->buses[i].registered = false; break;
            case T_LAYOUTS: st->layouts[i].used = false; break;
            default:        st->variants[i].used = false; break;
            }
            continue;
        }
        const Item* it = tb->e[e].it;
        if (t == T_NODES) {
            RataNode* nd = (RataNode*)live;
            const bool         was  = nd->used;
            const RataNodeKind kind = nd->kind;
            const uint8_t      reg  = nd->str_cam_reg;
            const int32_t      solo = nd->lay_solo_wire;
            memcpy(nd, it->data, k->size);
            if (was && kind == nd->kind) { nd->str_cam_reg = reg; nd->lay_solo_wire = solo; }
        } else if (t == T_VARIANTS) {
            RataVariant* va = (RataVariant*)live;
            const bool     was = va->used;
            const uint32_t id  = va->id;
            const float    z = va->view_zoom, x = va->view_pan_x, y = va->view_pan_y;
            memcpy(va, it->data, k->size);
            if (was && id == va->id) { va->view_zoom = z; va->view_pan_x = x; va->view_pan_y = y; }
        } else {
            memcpy(live, it->data, k->size);
        }
    }
}

static void restore(const RataUndoSnap* s, RataAppState* st) {
    /* Live registration of the buses still there, by id: one can come back in another slot */
    uint32_t reg[RATA_MAX_BUSES];
    int      nr = 0;
    for (int i = 0; i < rata_top.buses; ++i) if (st->buses[i].used && st->buses[i].registered) reg[nr++] = st->buses[i].id;
    for (int t = 0; t < T_COUNT; ++t) table_put(s->t[t], st, t);
    for (int i = 0; i < rata_top.buses; ++i)
        for (int k = 0; k < nr; ++k) if (st->buses[i].used && st->buses[i].id == reg[k]) st->buses[i].registered = true;
    st->next_bus_id     = s->next_bus_id;
    st->next_layout_id  = s->next_layout_id;
    st->next_cam_id     = s->next_cam_id;
    st->next_variant_id = s->next_variant_id;
}

/* ---- steps ---- */

static void stack_clear(RataUndo* u, RataUndoSnap** stk, int* n) {
    for (int i = 0; i < *n; ++i) snap_drop(u, stk[i]);
    *n = 0;
}

static void drop_oldest(RataUndo* u, RataUndoSnap** stk, int* n) {
    snap_drop(u, stk[0]);
    memmove(&stk[0], &stk[1], (size_t)(*n - 1) * sizeof(stk[0]));
    (*n)--;
}

/* Pushes onto a stack, dropping its oldest entry when full */
static void stack_push(RataUndo* u, RataUndoSnap** stk, int* n, RataUndoSnap* s) {
    if (*n >= RATA_UNDO_MAX) drop_oldest(u, stk, n);
    stk[(*n)++] = s;
    while (u->bytes > RATA_UNDO_BYTES && u->n_undo > 1) drop_oldest(u, u->undo, &u->n_undo);
}

void rata_undo_init(RataUndo* u, const RataAppState* st) {
    kinds_ready();
    memset(u, 0, sizeof(*u));
    u->base = snap_make(u, st, NULL);
}

void rata_undo_free(RataUndo* u) {
    stack_clear(u, u->undo, &u->n_undo);
    stack_clear(u, u->redo, &u->n_redo);
    snap_drop(u, u->base);
    snap_drop(u, u->pending);
    memset(u, 0, sizeof(*u));
}

static void pending_drop(RataUndo* u) {
    snap_drop(u, u->pending);
    u->pending = NULL;
}

bool rata_undo_poll(RataUndo* u, const RataAppState* st, bool busy, DWORD now, bool force) {
    if (!u->base) return false;
    if (snap_same(u->base, st)) { pending_drop(u); return false; }
    if (!snap_same(u->pending, st)) {
        RataUndoSnap* s = snap_make(u, st, u->pending ? u->pending : u->base);
        pending_drop(u);
        u->pending = s;
        u->pending_since = now;
        if (!s) return false;
    }
    if (!force && (busy || now - u->pending_since < RATA_UNDO_SETTLE)) return false;
    stack_push(u, u->undo, &u->n_undo, u->base);
    u->base = u->pending;
    u->pending = NULL;
    stack_clear(u, u->redo, &u->n_redo);
    return true;
}

void rata_undo_rebase(RataUndo* u, const RataAppState* st) {
    RataUndoSnap* s = snap_make(u, st, u->base);
    if (!s) return;
    snap_drop(u, u->base);
    u->base = s;
    pending_drop(u);
}

bool rata_undo_can_undo(const RataUndo* u) { return u->n_undo > 0 || u->pending != NULL; }
bool rata_undo_can_redo(const RataUndo* u) { return u->n_redo > 0; }

bool rata_undo_undo(RataUndo* u, RataAppState* st) {
    rata_undo_poll(u, st, false, GetTickCount(), true);
    if (u->n_undo <= 0 || !u->base) return false;
    RataUndoSnap* prev = u->undo[--u->n_undo];
    stack_push(u, u->redo, &u->n_redo, u->base);
    u->base = prev;
    restore(prev, st);
    return true;
}

bool rata_undo_redo(RataUndo* u, RataAppState* st) {
    rata_undo_poll(u, st, false, GetTickCount(), true);
    if (u->n_redo <= 0 || !u->base) return false;
    RataUndoSnap* next = u->redo[--u->n_redo];
    stack_push(u, u->undo, &u->n_undo, u->base);
    u->base = next;
    restore(next, st);
    return true;
}

bool rata_undo_load(RataUndo* u, RataAppState* st, const RataAppState* from) {
    rata_undo_poll(u, st, false, GetTickCount(), true);
    if (!u->base) return false;
    RataUndoSnap* s = snap_make(u, from, u->base);
    if (!s) return false;
    stack_push(u, u->undo, &u->n_undo, u->base);
    stack_clear(u, u->redo, &u->n_redo);
    u->base = s;
    restore(s, st);
    return true;
}
