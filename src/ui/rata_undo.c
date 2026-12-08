#include "ui/rata_undo.h"
#include "common/rata_tables.h"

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

struct RataUndoSnap {
    uint32_t next_bus_id, next_layout_id, next_cam_id, next_variant_id;
    Table*   t[RATA_T_COUNT];
};

/* Live-only fields are not part of what the user made: zero in the items (how an inside was last
   looked at, what is registered with Windows, a layout's solo view, whether a file plays) */
#define F(type, field) { (uint32_t)offsetof(type, field), (uint32_t)sizeof(((type*)0)->field) }
typedef struct Kind {
    uint32_t size;
    int      n_live;
    struct { uint32_t at, len; } live[3];            /* in the order of the struct: kinds_ready */
} Kind;
static Kind kKinds[RATA_T_COUNT] = {
    { (uint32_t)sizeof(RataNode),     3, { F(RataNode, str_cam_reg), F(RataNode, lay_solo_wire), F(RataNode, med) } },
    { (uint32_t)sizeof(RataWire),     0, { { 0, 0 } } },
    { (uint32_t)sizeof(RataNote),     0, { { 0, 0 } } },
    { (uint32_t)sizeof(RataPortWire), 0, { { 0, 0 } } },
    { (uint32_t)sizeof(RataBus),      1, { F(RataBus, registered) } },
    { (uint32_t)sizeof(RataLayout),   0, { { 0, 0 } } },
    { (uint32_t)sizeof(RataVariant),  3, { F(RataVariant, view_zoom), F(RataVariant, view_pan_x), F(RataVariant, view_pan_y) } },
};
#undef F

static void kinds_ready(void) {
    for (int t = 0; t < RATA_T_COUNT; ++t) {
        Kind* k = &kKinds[t];
        for (int a = 1; a < k->n_live; ++a)
            for (int b = a; b > 0 && k->live[b].at < k->live[b - 1].at; --b) {
                uint32_t at = k->live[b].at, len = k->live[b].len;
                k->live[b] = k->live[b - 1];
                k->live[b - 1].at = at; k->live[b - 1].len = len;
            }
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
    for (int t = 0; t < RATA_T_COUNT; ++t) table_drop(u, s->t[t]);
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
    if (t == RATA_T_NODES) ((RataNode*)(void*)it->data)->lay_solo_wire = -1;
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
    const int top = rata_table_top(t);
    int k = 0;
    for (int i = 0; i < top; ++i) {
        if (!rata_table_kept(st, t, i)) continue;
        if (k >= tb->n || tb->e[k].slot != i || !item_same(t, tb->e[k].it, rata_table_at(st, t, i))) return false;
        k++;
    }
    return k == tb->n;
}

static bool snap_same(const RataUndoSnap* s, const RataAppState* st) {
    if (!s || s->next_bus_id != st->next_bus_id || s->next_layout_id != st->next_layout_id ||
        s->next_cam_id != st->next_cam_id || s->next_variant_id != st->next_variant_id) return false;
    for (int t = 0; t < RATA_T_COUNT; ++t) if (!table_same(s->t[t], st, t)) return false;
    return true;
}

static Table* table_make(RataUndo* u, const RataAppState* st, int t, const Table* base) {
    const int top = rata_table_top(t);
    int n = 0, b = 0;
    for (int i = 0; i < top; ++i) if (rata_table_kept(st, t, i)) n++;
    Table* tb = (Table*)malloc(sizeof(Table) + (size_t)n * sizeof(Ent));
    if (!tb) return NULL;
    tb->refs = 1;
    tb->n    = 0;
    u->bytes += sizeof(Table);
    for (int i = 0; i < top && tb->n < n; ++i) {
        if (!rata_table_kept(st, t, i)) continue;
        const void* live = rata_table_at(st, t, i);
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
    for (int t = 0; t < RATA_T_COUNT; ++t) {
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
    const int   top = rata_table_top(t);
    int e = 0;
    for (int i = 0; i < top; ++i) {
        void* live = rata_table_at(st, t, i);
        while (e < tb->n && tb->e[e].slot < i) e++;
        if (e >= tb->n || tb->e[e].slot != i) {
            rata_table_clear(st, t, i);
            continue;
        }
        const Item* it = tb->e[e].it;
        if (t == RATA_T_NODES) {
            RataNode* nd = (RataNode*)live;
            const bool         was  = nd->used;
            const RataNodeKind kind = nd->kind;
            const uint8_t      reg  = nd->str_cam_reg;
            const int32_t      solo = nd->lay_solo_wire;
            const RataMedLive  med  = nd->med;
            memcpy(nd, it->data, k->size);
            if (was && kind == nd->kind) { nd->str_cam_reg = reg; nd->lay_solo_wire = solo; nd->med = med; }
        } else if (t == RATA_T_VARIANTS) {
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
    for (int t = 0; t < RATA_T_COUNT; ++t) table_put(s->t[t], st, t);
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

/* ---- what others did ---- */

static bool item_merge(int t, uint8_t* it, const uint8_t* was, const uint8_t* now, bool write) {
    const uint32_t size = rata_table_size(t);
    bool any = false;
    for (uint32_t at = 0u; at < size; at += 4u) {
        const uint32_t n = size - at < 4u ? size - at : 4u;
        if (memcmp(was + at, now + at, n) == 0 || memcmp(it + at, was + at, n) != 0) continue;     /* the step has its own there */
        any = true;
        if (write) memcpy(it + at, now + at, n); else break;
    }
    return any;
}

typedef struct Pair { void *from, *to; } Pair;

/* A copy of the table with that slot as it is now, or the same one when nothing changes in it */
static Table* table_merge(RataUndo* u, Table* tb, int t, int slot, const void* was, const void* now, Pair* items, int* n_items) {
    int k = 0;
    while (k < tb->n && tb->e[k].slot < slot) k++;
    const bool there = k < tb->n && tb->e[k].slot == slot;
    Item* it = NULL;
    if (was && now) {
        if (!there) return tb;                                  /* not yet, or not any more, in that step */
        Item* old = tb->e[k].it;
        for (int i = 0; i < *n_items && !it; ++i) if (items[i].from == old) it = (Item*)items[i].to;
        if (it) { if (it == old) return tb; it->refs++; }
        else if (!item_merge(t, (uint8_t*)old->data, (const uint8_t*)was, (const uint8_t*)now, false)) {
            items[*n_items].from = items[*n_items].to = old; (*n_items)++;
            return tb;
        } else {
            it = item_new(u, t, old->data);
            if (!it) return tb;
            item_merge(t, (uint8_t*)it->data, (const uint8_t*)was, (const uint8_t*)now, true);
            items[*n_items].from = old; items[*n_items].to = it; (*n_items)++;
        }
    } else if (now) {
        if (there) return tb;
        for (int i = 0; i < *n_items && !it; ++i) if (!items[i].from) it = (Item*)items[i].to;
        if (it) it->refs++;
        else {
            it = item_new(u, t, now);
            if (!it) return tb;
            items[*n_items].from = NULL; items[*n_items].to = it; (*n_items)++;
        }
    } else if (!there) return tb;

    const int n = tb->n + (now ? (there ? 0 : 1) : -1);
    Table* o = (Table*)malloc(sizeof(Table) + (size_t)n * sizeof(Ent));
    if (!o) { if (it) item_drop(u, it); return tb; }
    o->refs = 1;
    o->n    = n;
    int w = 0;
    for (int i = 0; i < tb->n; ++i) {
        if (i == k && now) { o->e[w].slot = slot; o->e[w].it = it; w++; }
        if (i == k && there) continue;
        o->e[w] = tb->e[i];
        o->e[w].it->refs++;
        w++;
    }
    if (k == tb->n && now) { o->e[w].slot = slot; o->e[w].it = it; }
    u->bytes += sizeof(Table) + (size_t)n * sizeof(Ent);
    return o;
}

void rata_undo_merge(RataUndo* u, int t, int slot, const void* was, const void* now) {
    if (!u->base || (!was && !now)) return;
    const int n = u->n_undo + u->n_redo + 2;
    Pair* m = (Pair*)malloc(((size_t)n * 2u + 2u) * sizeof(Pair));
    if (!m) return;
    Pair *tabs = m, *items = m + n;
    int  n_tabs = 0, n_items = 0;
    for (int i = 0; i < n; ++i) {
        RataUndoSnap* s = i < u->n_undo ? u->undo[i] : i < u->n_undo + u->n_redo ? u->redo[i - u->n_undo] : i == n - 2 ? u->base : u->pending;
        if (!s) continue;
        Table *tb = s->t[t], *to = NULL;
        for (int k = n_tabs - 1; k >= 0 && !to; --k) if (tabs[k].from == tb) to = (Table*)tabs[k].to;
        if (!to) {
            to = table_merge(u, tb, t, slot, was, now, items, &n_items);
            tabs[n_tabs].from = tb; tabs[n_tabs].to = to; n_tabs++;
            tb->refs++;                                         /* none may go while its address stands for it */
            if (to != tb) to->refs--;                           /* each step that takes it adds its own */
        }
        if (to == tb) continue;
        to->refs++;
        s->t[t] = to;
        tb->refs--;
    }
    for (int k = 0; k < n_tabs; ++k) table_drop(u, (Table*)tabs[k].from);
    free(m);
}

void rata_undo_ids(RataUndo* u, const RataAppState* st) {
    for (int i = 0; i < u->n_undo + u->n_redo + 2; ++i) {
        RataUndoSnap* s = i < u->n_undo ? u->undo[i] : i < u->n_undo + u->n_redo ? u->redo[i - u->n_undo] : i == u->n_undo + u->n_redo ? u->base : u->pending;
        if (!s) continue;
        s->next_bus_id     = st->next_bus_id;
        s->next_layout_id  = st->next_layout_id;
        s->next_cam_id     = st->next_cam_id;
        s->next_variant_id = st->next_variant_id;
    }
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
