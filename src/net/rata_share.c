#include "net/rata_share.h"
#include "net/rata_seal.h"
#include "common/rata_config.h"
#include "common/rata_graph.h"
#include "common/rata_node.h"
#include "common/rata_tables.h"
#include "common/rata_text.h"
#include "common/rata_variant.h"

#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHARE_VERSION 2u
#define PART_BYTES    (192u * 1024u)        /* the whole map goes in parts of about this */
#define CHAT_LINES    200
#define MOUSE_MS      7u                    /* no more of them than a fast screen shows */

enum {
    M_HELLO = 16,                           /* guest: who it is */
    M_WELCOME,                              /* host: who you are */
    M_NO,                                   /* host: why not */
    M_PEOPLE,                               /* host: everyone */
    M_CHANGE,                               /* items; guest: to do, host: done */
    M_READY,                                /* host: that was the whole map */
    M_HOLD,
    M_DENY,
    M_MOUSE,
    M_SAY,
    M_ROUTE                                 /* for the sound and pictures, to one person or all */
};

enum { OP_GONE, OP_NEW, OP_SET };

/* ---- bytes ---- */

typedef struct Buf { uint8_t* p; uint32_t n, cap; bool bad; } Buf;

static void need(Buf* b, uint32_t more) {
    if (b->n + more <= b->cap || b->bad) return;
    uint32_t cap = b->cap ? b->cap : 256u;
    while (cap < b->n + more) cap *= 2u;
    uint8_t* p = (uint8_t*)realloc(b->p, cap);
    if (!p) { b->bad = true; return; }
    b->p = p; b->cap = cap;
}
static void put(Buf* b, const void* d, uint32_t n) { need(b, n); if (!b->bad && n) { memcpy(b->p + b->n, d, n); b->n += n; } }
static void put8(Buf* b, uint8_t v)                { put(b, &v, 1u); }
static void put16(Buf* b, uint16_t v)              { put(b, &v, 2u); }
static void put32(Buf* b, uint32_t v)              { put(b, &v, 4u); }
static void put_text(Buf* b, const char* s)        { uint16_t n = (uint16_t)strlen(s); put16(b, n); put(b, s, n); }

typedef struct Rd { const uint8_t *p, *e; bool bad; } Rd;

static const uint8_t* take(Rd* r, uint32_t n) {
    if (r->bad || (size_t)(r->e - r->p) < n) { r->bad = true; return NULL; }
    const uint8_t* q = r->p;
    r->p += n;
    return q;
}
static void     get(Rd* r, void* d, uint32_t n) { const uint8_t* q = take(r, n); if (q) memcpy(d, q, n); else memset(d, 0, n); }
static uint8_t  get8(Rd* r)  { uint8_t v;  get(r, &v, 1u); return v; }
static uint16_t get16(Rd* r) { uint16_t v; get(r, &v, 2u); return v; }
static uint32_t get32(Rd* r) { uint32_t v; get(r, &v, 4u); return v; }
static void get_text(Rd* r, char* o, uint32_t cap) {
    uint32_t n = get16(r);
    const uint8_t* q = take(r, n);
    if (!q) n = 0u;
    if (n > cap - 1u) {                     /* never in the middle of a character */
        n = cap - 1u;
        while (n && (q[n] & 0xC0u) == 0x80u) n--;
    }
    if (n) memcpy(o, q, n);
    o[n] = '\0';
}

/* ---- the pieces of an item ----
   What can change without the rest. Texts, curves and files go whole: half of one and half of another make no sense. */

typedef struct Piece { uint16_t at, len; } Piece;
typedef struct Whole { uint32_t at, len, each; } Whole;
#define W(type, f)      { (uint32_t)offsetof(type, f), (uint32_t)sizeof(((type*)0)->f), (uint32_t)sizeof(((type*)0)->f) }
#define W_EACH(type, f) { (uint32_t)offsetof(type, f), (uint32_t)sizeof(((type*)0)->f), (uint32_t)sizeof(((type*)0)->f[0]) }

static const Whole kNode[] = {
    W(RataNode, name), W(RataNode, dev_id), W(RataNode, at_midi_path), W(RataNode, at_midi_in_name), W(RataNode, eq), W_EACH(RataNode, fx.curve),
    W(RataNode, vc_lut_path), W(RataNode, vp_curve), W(RataNode, venc_engine), W(RataNode, exp_dir), W(RataNode, exp_mix_name),
    W_EACH(RataNode, exp_files), W(RataNode, str_server), W(RataNode, str_key), W(RataNode, owner) };
static const Whole kNote[]    = { W(RataNote, key), W(RataNote, title), W(RataNote, text) };
static const Whole kBus[]     = { W(RataBus, name), W(RataBus, owner) };
static const Whole kLayout[]  = { W(RataLayout, name) };
static const Whole kVariant[] = { W(RataVariant, name), W_EACH(RataVariant, pos_name) };
static const struct { const Whole* w; int n; } kWhole[RATA_T_COUNT] = {
    { kNode, (int)(sizeof(kNode) / sizeof(kNode[0])) }, { NULL, 0 }, { kNote, 3 }, { NULL, 0 }, { kBus, 2 }, { kLayout, 1 }, { kVariant, 2 } };

static Piece* g_piece[RATA_T_COUNT];
static int    g_pieces[RATA_T_COUNT];
static uint32_t g_layout;                   /* both programs have to agree on what an item looks like */

static bool pieces_ready(void) {
    if (g_layout) return true;
    uint32_t h = 2166136261u;
    for (int t = 0; t < RATA_T_COUNT; ++t) {
        const uint32_t size = rata_table_size(t);
        Piece* pc = (Piece*)malloc((size / 2u + 16u) * sizeof(Piece));
        if (!pc) return false;
        int n = 0;
        for (uint32_t at = 0u; at < size;) {
            uint32_t len = 4u - (at & 3u), next = size;
            for (int k = 0; k < kWhole[t].n; ++k) {
                const Whole* w = &kWhole[t].w[k];
                if (at >= w->at && at < w->at + w->len) { len = w->each - (at - w->at) % w->each; next = size; break; }
                if (w->at > at && w->at < next) next = w->at;
            }
            if (len > next - at) len = next - at;
            pc[n].at = (uint16_t)at; pc[n].len = (uint16_t)len; n++;
            h = (h ^ at ^ (len << 16)) * 16777619u;
            at += len;
        }
        g_piece[t] = pc;
        g_pieces[t] = n;
        h = (h ^ size) * 16777619u;
    }
    const uint32_t more[6] = { RATA_NODE_KIND_COUNT, RATA_APROC_COUNT, RATA_VPROC_COUNT, RATA_FX_MAX_PARAMS, (uint32_t)offsetof(RataNode, fx), (uint32_t)offsetof(RataNode, exp_files) };
    for (int i = 0; i < 6; ++i) h = (h ^ more[i]) * 16777619u;
    g_layout = h ? h : 1u;
    return true;
}

/* ---- the state ---- */

typedef struct Cell {
    uint8_t* s;                             /* guest: what the host has */
    uint8_t* t;                             /* what the host has, or will have once what was sent arrives. NULL: not there */
    uint32_t gen;                           /* another for what comes to this slot later */
} Cell;

typedef struct Txn { struct Txn* next; uint32_t seq; Buf b; } Txn;       /* sent, not answered */

typedef struct Person {
    RataPerson pub;
    RataHold*  hold;
    int        n_hold;
} Person;

struct RataShare {
    RataLan*       lan;
    bool           host, ready, over, busy, before, met, locked, keyed;
    uint8_t        media[RATA_SEAL_KEY];
    RataAppState*  st;
    RataUndo*      undo;
    RataShareHooks hk;
    char           name[RATA_LAN_NAME], user[RATA_LAN_NAME], why[120];
    int            me;
    RataOwner      my;                      /* guest: what my nodes carry */
    Cell*          cell[RATA_T_COUNT];
    uint32_t       gen_next, seq_next;
    Txn           *txn, **txn_end;
    Person         who[RATA_SHARE_PEOPLE];
    int            denied;
    DWORD          mouse_at;
    RataChatLine*  chat;
    int            n_chat;
    uint32_t       found;
    uint32_t       ids[4];                  /* next ids when everyone last had them */
    bool           rebuild;                 /* the wires of the variants have to be made again */
    bool           prune;
    uint8_t*       tmp[3];
};

static RataShare* g_sh;

/* ---- whose ---- */

static const RataOwner kNobody = { 0u, 0u }, kHost = { 1u, 0u };

bool rata_share_mine(RataOwner o) {
    if (g_sh && !g_sh->host) return rata_owner_same(o, kNobody) || (g_sh->me > 0 && rata_owner_same(o, g_sh->my));     /* nobody's: just made here */
    return rata_owner_same(o, kNobody) || rata_owner_same(o, kHost);
}
RataOwner rata_share_my_owner(void) { return g_sh && !g_sh->host ? g_sh->my : kNobody; }

int rata_share_node_at(const RataShare* sh, const RataNode* nd) {
    return sh && nd >= sh->st->nodes && nd < sh->st->nodes + RATA_MAX_NODES ? (int)(nd - sh->st->nodes) : -1;
}

int rata_share_owner(const RataShare* sh, RataOwner o) {
    if (!sh) return rata_share_mine(o) ? 0 : -1;
    if (rata_owner_same(o, kNobody) || rata_owner_same(o, kHost)) return sh->host || rata_owner_same(o, kHost) ? 0 : sh->me;
    for (int i = 1; i < RATA_SHARE_PEOPLE; ++i) if (sh->who[i].pub.used && rata_owner_same(sh->who[i].pub.owner, o)) return i;
    return -1;
}

/* ---- items as everyone has them ----
   The host's own carry kHost on the way: "nobody's" would be whoever reads it. What only its owner knows (is it
   registered in Windows) is not changed by others, and the stream key of the host does not leave it. */

static bool is_mine(const RataShare* sh, RataOwner o) {
    return sh->host ? rata_owner_same(o, kNobody) || rata_owner_same(o, kHost) : rata_owner_same(o, sh->my);
}

static bool kept(const RataShare* sh, int t, int i) {
    return rata_table_kept(sh->st, t, i) && !(t == RATA_T_WIRES && sh->st->wires[i].derived);
}

static const char kMask[] = RATA_SHARE_KEY_MASK;

static void as_all(const RataShare* sh, int t, const void* live, const void* told, uint8_t* out) {
    memcpy(out, live, rata_table_size(t));
    if (t == RATA_T_NODES) {
        RataNode*       nd = (RataNode*)(void*)out;
        const RataNode* to = (const RataNode*)told;
        if (sh->host && rata_node_owned(nd->kind) && rata_owner_same(nd->owner, kNobody)) nd->owner = kHost;
        if (sh->host && nd->str_key[0]) { memset(nd->str_key, 0, sizeof(nd->str_key)); memcpy(nd->str_key, kMask, sizeof(kMask)); }
        if (!is_mine(sh, nd->owner)) nd->str_cam_reg = to ? to->str_cam_reg : 0;
    } else if (t == RATA_T_BUSES) {
        RataBus* b = (RataBus*)(void*)out;
        if (sh->host && rata_owner_same(b->owner, kNobody)) b->owner = kHost;
        if (!is_mine(sh, b->owner)) b->registered = told ? ((const RataBus*)told)->registered : false;
    } else if (t == RATA_T_VARIANTS) {
        RataVariant* v = (RataVariant*)(void*)out;
        v->view_zoom = v->view_pan_x = v->view_pan_y = 0.0f;
    }
}

/* And back: as the host keeps them */
static void as_here(const RataShare* sh, int t, uint8_t* it) {
    RataOwner* o = t == RATA_T_NODES ? &((RataNode*)(void*)it)->owner : t == RATA_T_BUSES ? &((RataBus*)(void*)it)->owner : NULL;
    if (sh->host && o && rata_owner_same(*o, kHost)) *o = kNobody;
}

/* ---- writing and reading them ---- */

static uint16_t ranges(int t, const uint8_t* was, const uint8_t* now, Buf* b) {
    const Piece* pc = g_piece[t];
    const int    n  = g_pieces[t];
    uint16_t cnt = 0;
    for (int k = 0; k < n; ++k) {
        if (memcmp(was + pc[k].at, now + pc[k].at, pc[k].len) == 0) continue;
        const uint32_t at = pc[k].at;
        while (k + 1 < n && memcmp(was + pc[k + 1].at, now + pc[k + 1].at, pc[k + 1].len) != 0) k++;
        const uint32_t end = (uint32_t)pc[k].at + pc[k].len;
        put16(b, (uint16_t)at);
        put16(b, (uint16_t)(end - at));
        put(b, now + at, end - at);
        if (t == RATA_T_NODES) {            /* the texts of its files: their numbers only mean something here */
            const RataNode* nd = (const RataNode*)(const void*)now;
            for (int f = 0; f < RATA_EXPORT_MAX_FILES; ++f) {
                const uint32_t fa = (uint32_t)(offsetof(RataNode, exp_files) + (size_t)f * sizeof(RataExportFile));
                if (fa < at || fa >= end) continue;
                const wchar_t* d = rata_text_w_get(nd->exp_files[f].dir);
                uint16_t dn = (uint16_t)(wcslen(d) * sizeof(wchar_t));
                put16(b, dn);
                put(b, d, dn);
                put_text(b, rata_text_get(nd->exp_files[f].name));
            }
        }
        cnt++;
    }
    return cnt;
}

static void put_item(Buf* b, int t, int slot, uint32_t gen, int op, const uint8_t* was, const uint8_t* now) {
    static const uint64_t zero[4096];       /* larger than any item */
    put8(b, (uint8_t)t); put8(b, (uint8_t)op); put16(b, (uint16_t)slot); put32(b, gen);
    if (op == OP_GONE) return;
    const uint32_t at = b->n;
    put16(b, 0u);
    const uint16_t n = ranges(t, op == OP_NEW ? (const uint8_t*)zero : was, now, b);
    if (!b->bad) memcpy(b->p + at, &n, 2u);
}

typedef struct ItemHead { int t, op, slot; uint32_t gen; } ItemHead;

static bool get_head(Rd* r, ItemHead* h) {
    h->t = get8(r); h->op = get8(r); h->slot = get16(r); h->gen = get32(r);
    if (h->t >= RATA_T_COUNT || h->op > OP_SET || h->slot >= rata_table_cap(h->t)) r->bad = true;
    return !r->bad;
}

/* to NULL: only goes past it */
static void get_body(Rd* r, const ItemHead* h, uint8_t* to) {
    if (h->op == OP_GONE) return;
    const uint32_t size = rata_table_size(h->t);
    const int n = get16(r);
    for (int i = 0; i < n && !r->bad; ++i) {
        const uint32_t at = get16(r), len = get16(r);
        const uint8_t* q = take(r, len);
        if (at + len > size) r->bad = true;
        if (r->bad) return;
        if (to) memcpy(to + at, q, len);
        if (h->t != RATA_T_NODES) continue;
        for (int f = 0; f < RATA_EXPORT_MAX_FILES && !r->bad; ++f) {
            const uint32_t fa = (uint32_t)(offsetof(RataNode, exp_files) + (size_t)f * sizeof(RataExportFile));
            if (fa < at || fa >= at + len) continue;
            wchar_t dir[260];
            char    name[RATA_EXPORT_NAME];
            uint32_t dn = get16(r);
            const uint8_t* d = take(r, dn);
            uint32_t k = d ? dn / (uint32_t)sizeof(wchar_t) : 0u;
            if (k > 259u) k = 259u;
            if (k) memcpy(dir, d, k * sizeof(wchar_t));
            dir[k] = L'\0';
            get_text(r, name, sizeof(name));
            if (to && !r->bad) {
                RataNode* nd = (RataNode*)(void*)to;
                nd->exp_files[f].dir  = rata_text_w(dir);
                nd->exp_files[f].name = rata_text(name);
            }
        }
    }
}

/* ---- the map here ---- */

/* The item went from `was` to `now` for everyone. What is being changed here and was not sent stays as it is. */
static void merge(RataShare* sh, int t, int slot, const uint8_t* was, const uint8_t* now, bool undo) {
    RataAppState*  st   = sh->st;
    const uint32_t size = rata_table_size(t);
    uint8_t*       live = (uint8_t*)rata_table_at(st, t, slot);
    if (!sh->before) { sh->before = true; if (sh->hk.before) sh->hk.before(sh->hk.ctx); }
    if (!now) {
        if (!was) return;
        if (kept(sh, t, slot)) rata_table_clear(st, t, slot);
        if (t == RATA_T_WIRES || t == RATA_T_PWIRES) sh->rebuild = true;
        if (t == RATA_T_NODES || t == RATA_T_VARIANTS) sh->rebuild = sh->prune = true;
        if (undo) rata_undo_merge(sh->undo, t, slot, was, NULL);
        sh->found |= RATA_SHARE_MAP;
        return;
    }
    uint8_t *a = sh->tmp[0], *b = sh->tmp[1];
    if (was && !kept(sh, t, slot)) return;      /* deleted here, not told yet */
    if (!was) {
        rata_table_raise(t, slot);
        memcpy(a, now, size);
        as_here(sh, t, a);
        memcpy(live, a, size);
        if (undo) rata_undo_merge(sh->undo, t, slot, NULL, live);
    } else {
        as_all(sh, t, live, was, a);
        memcpy(b, now, size);
        as_here(sh, t, b);
        uint8_t* c = sh->tmp[2];
        memcpy(c, was, size);
        as_here(sh, t, c);
        bool any = false;
        for (int k = 0; k < g_pieces[t]; ++k) {
            const Piece p = g_piece[t][k];
            if (memcmp(was + p.at, now + p.at, p.len) == 0 || memcmp(a + p.at, was + p.at, p.len) != 0) continue;
            if (t == RATA_T_NODES && sh->host && p.at == offsetof(RataNode, str_key)) continue;     /* received apart */
            memcpy(live + p.at, b + p.at, p.len);
            any = true;
        }
        if (undo) rata_undo_merge(sh->undo, t, slot, c, b);
        if (!any) return;
    }
    if (t != RATA_T_NOTES && t != RATA_T_LAYOUTS) sh->rebuild = true;
    sh->found |= RATA_SHARE_MAP;
}

static uint8_t* copy_of(int t, const uint8_t* it) {
    uint8_t* p = (uint8_t*)malloc(rata_table_size(t) + 8u);
    if (p) memcpy(p, it, rata_table_size(t));
    return p;
}

/* Ids of buses, layouts, cameras and variants: everyone takes theirs from places nobody else does */
static uint32_t id_next(uint32_t used, int lane) {
    const uint32_t first = used + 1u;
    uint32_t n = first / 64u * 64u + (uint32_t)lane * 4u;
    if (n + 3u < first) n += 64u;
    return n < first ? first : n ? n : 1u;
}

static void ids_update(RataShare* sh) {
    RataAppState* st = sh->st;
    uint32_t m[4] = { 0u, 0u, 0u, 0u };
    for (int i = 0; i < rata_top.buses; ++i)    if (st->buses[i].used && st->buses[i].id > m[0])       m[0] = st->buses[i].id;
    for (int i = 0; i < rata_top.layouts; ++i)  if (st->layouts[i].used && st->layouts[i].id > m[1])   m[1] = st->layouts[i].id;
    for (int i = 0; i < rata_top.nodes; ++i)    if (st->nodes[i].used && st->nodes[i].str_cam_id > m[2]) m[2] = st->nodes[i].str_cam_id;
    for (int i = 0; i < rata_top.variants; ++i) if (st->variants[i].used && st->variants[i].id > m[3]) m[3] = st->variants[i].id;
    uint32_t* next[4] = { &st->next_bus_id, &st->next_layout_id, &st->next_cam_id, &st->next_variant_id };
    bool moved = false;
    for (int k = 0; k < 4; ++k) {
        if (m[k] < sh->ids[k]) m[k] = sh->ids[k];       /* never one that was given before */
        sh->ids[k] = m[k];
        const uint32_t n = id_next(m[k], sh->me);
        if (*next[k] != n) { *next[k] = n; moved = true; }
    }
    if (moved) rata_undo_ids(sh->undo, st);
}

/* What follows from what arrived: wires that no longer fit, the wires variants make */
static void after(RataShare* sh) {
    if (!sh->ready) return;
    if (sh->prune && sh->host) rata_graph_prune_invalid(sh->st);
    if (sh->rebuild || sh->prune) rata_variant_rebuild(sh->st);
    sh->prune = sh->rebuild = false;
    ids_update(sh);
}

/* ---- telling ---- */

static void change_begin(Buf* b, int origin, uint32_t seq) { put8(b, (uint8_t)origin); put32(b, seq); put32(b, 0u); }
static void change_count(Buf* b, uint32_t n)               { if (!b->bad) memcpy(b->p + 5, &n, 4u); }

/* Nodes made here are of this computer; also the ones that now point to another device, and nobody said whose */
static void claim(RataShare* sh, int slot, const RataNode* told) {
    RataNode* nd = &sh->st->nodes[slot];
    if (!rata_node_owned(nd->kind) || nd->kind == RATA_NODE_VOICE) return;
    const RataOwner me = sh->host ? kNobody : sh->my;
    if (!told) { if (rata_owner_same(nd->owner, kNobody)) nd->owner = me; return; }
    if (is_mine(sh, nd->owner) || memcmp(told->dev_id, nd->dev_id, sizeof(nd->dev_id)) == 0) return;
    RataOwner was = told->owner;
    if (sh->host && rata_owner_same(was, kHost)) was = kNobody;
    if (rata_owner_same(nd->owner, was)) nd->owner = me;
}

void       rata_share_busy(RataShare* sh, bool busy) { if (sh) sh->busy = busy; }
RataShare* rata_share_now(void)                      { return g_sh; }

bool rata_share_tell(RataShare* sh) {
    if (!sh || !sh->ready || sh->over || sh->busy) return false;
    Buf b = { 0 };
    uint32_t n = 0u;
    change_begin(&b, sh->me, sh->seq_next);
    /* Buses, layouts and variants first: the nodes refer to them */
    static const int kOrder[RATA_T_COUNT] = { RATA_T_BUSES, RATA_T_LAYOUTS, RATA_T_VARIANTS, RATA_T_NODES, RATA_T_WIRES, RATA_T_PWIRES, RATA_T_NOTES };
    for (int o = 0; o < RATA_T_COUNT; ++o) {
        const int t = kOrder[o], top = rata_table_top(t);
        const uint32_t size = rata_table_size(t);
        for (int i = 0; i < top; ++i) {
            Cell* c = &sh->cell[t][i];
            if (!kept(sh, t, i)) {
                if (!c->t) continue;
                put_item(&b, t, i, c->gen, OP_GONE, NULL, NULL);
                free(c->t);
                c->t = NULL;
                n++;
                continue;
            }
            uint8_t* live = (uint8_t*)rata_table_at(sh->st, t, i);
            if (c->t && memcmp(live, c->t, size) == 0) continue;
            if (t == RATA_T_NODES) claim(sh, i, (const RataNode*)(const void*)c->t);
            if (t == RATA_T_BUSES && !c->t && !sh->host && rata_owner_same(((RataBus*)(void*)live)->owner, kNobody)) ((RataBus*)(void*)live)->owner = sh->my;
            uint8_t* a = sh->tmp[0];
            as_all(sh, t, live, c->t, a);
            if (c->t && t == RATA_T_NODES) {
                const RataNode *x = (const RataNode*)(const void*)a, *y = (const RataNode*)(const void*)c->t;
                if (x->kind != y->kind || x->proc_type != y->proc_type) {        /* another node in its place */
                    put_item(&b, t, i, c->gen, OP_GONE, NULL, NULL);
                    free(c->t);
                    c->t = NULL;
                    n++;
                }
            }
            if (c->t) {
                if (memcmp(a, c->t, size) == 0) continue;
                put_item(&b, t, i, c->gen, OP_SET, c->t, a);
                memcpy(c->t, a, size);
            } else {
                uint8_t* p = copy_of(t, a);
                if (!p) continue;
                c->t   = p;
                c->gen = (uint32_t)sh->me << 24 | (++sh->gen_next & 0xFFFFFFu);
                put_item(&b, t, i, c->gen, OP_NEW, NULL, a);
            }
            n++;
        }
    }
    if (!n || b.bad) { free(b.p); if (b.bad) sh->over = true; return false; }
    change_count(&b, n);
    if (sh->host) {
        rata_lan_send(sh->lan, -1, -1, M_CHANGE, b.p, b.n, false);
        free(b.p);
    } else {
        rata_lan_send(sh->lan, 0, -1, M_CHANGE, b.p, b.n, false);
        Txn* x = (Txn*)calloc(1, sizeof(Txn));
        if (x) { x->seq = sh->seq_next; x->b = b; *sh->txn_end = x; sh->txn_end = &x->next; }
        else free(b.p);
    }
    sh->seq_next++;
    ids_update(sh);
    return true;
}

static void send_map(RataShare* sh, int peer) {
    Buf b = { 0 };
    uint32_t n = 0u;
    change_begin(&b, 0, 0u);
    for (int t = 0; t < RATA_T_COUNT; ++t) {
        for (int i = 0; i < rata_table_top(t); ++i) {
            const Cell* c = &sh->cell[t][i];
            if (!c->t) continue;
            put_item(&b, t, i, c->gen, OP_NEW, NULL, c->t);
            n++;
            if (b.n < PART_BYTES) continue;
            change_count(&b, n);
            rata_lan_send(sh->lan, peer, -1, M_CHANGE, b.p, b.n, false);
            b.n = 0u; n = 0u;
            change_begin(&b, 0, 0u);
        }
    }
    change_count(&b, n);
    if (n && !b.bad) rata_lan_send(sh->lan, peer, -1, M_CHANGE, b.p, b.n, false);
    b.n = 0u;
    for (int k = 0; k < 4; ++k) put32(&b, sh->ids[k]);
    rata_lan_send(sh->lan, peer, -1, M_READY, b.p, b.n, false);
    free(b.p);
}

/* ---- host: what a guest did ---- */

static void clean(int t, uint8_t* it) {
    switch (t) {
    case RATA_T_NODES: {
        RataNode* nd = (RataNode*)(void*)it;
        rata_config_clean_node(nd);
        if (nd->parked) nd->used = false; else nd->used = true;
        break;
    }
    case RATA_T_WIRES: {
        RataWire* w = (RataWire*)(void*)it;
        w->used = !w->parked;
        w->derived = false;
        if (w->src_node < 0 || w->src_node >= RATA_MAX_NODES) w->src_node = 0;
        if (w->dst_node < 0 || w->dst_node >= RATA_MAX_NODES) w->dst_node = 0;
        if (w->vid_aspect < 0 || w->vid_aspect >= RATA_ASP_COUNT) w->vid_aspect = RATA_ASP_FREE;
        if (w->vid_fit < 0 || w->vid_fit >= RATA_SCR_FIT_CNT) w->vid_fit = RATA_SCR_FIT;
        if (w->vid_filter >= RATA_SCALER_COUNT) w->vid_filter = 0;
        if (w->vid_blend >= RATA_BLEND_COUNT) w->vid_blend = 0;
        if (!isfinite(w->vid_x) || !isfinite(w->vid_y) || !isfinite(w->vid_w) || !isfinite(w->vid_h)) { w->vid_x = w->vid_y = 0.0f; w->vid_w = w->vid_h = 1.0f; }
        if (!isfinite(w->vid_transp)) w->vid_transp = 0.0f;
        break;
    }
    case RATA_T_NOTES: {
        RataNote* o = (RataNote*)(void*)it;
        o->used = !o->parked;
        if (o->kind > RATA_NOTE_PARAM) o->kind = RATA_NOTE_MAP;
        if (o->color >= RATA_NOTE_COLORS) o->color = 0;
        if (o->node < -1 || o->node >= RATA_MAX_NODES) o->node = -1;
        o->key[sizeof(o->key) - 1] = o->title[sizeof(o->title) - 1] = o->text[sizeof(o->text) - 1] = '\0';
        if (!isfinite(o->x) || !isfinite(o->y) || !isfinite(o->w) || !isfinite(o->h)) { o->x = o->y = 0.0f; o->w = 200.0f; o->h = 120.0f; }
        break;
    }
    case RATA_T_PWIRES: {
        RataPortWire* p = (RataPortWire*)(void*)it;
        p->used = true;
        if (p->variant >= RATA_MAX_VARIANTS) p->variant = 0;
        if (p->port_pin >= RATA_VPORT_PINS) p->port_pin = 0;
        p->side = p->side ? 1 : 0;
        if (p->node < -1 || p->node >= RATA_MAX_NODES) p->node = -1;
        clean(RATA_T_WIRES, (uint8_t*)(void*)&p->props);
        break;
    }
    case RATA_T_BUSES: {
        RataBus* b = (RataBus*)(void*)it;
        b->used = true;
        b->name[sizeof(b->name) - 1] = '\0';
        if (b->ch_to < 1 || b->ch_to > RATA_BUS_CH) b->ch_to = 2;
        if (b->ch_from < 1 || b->ch_from > RATA_BUS_CH) b->ch_from = 2;
        if (b->format > 2) b->format = 0;
        break;
    }
    case RATA_T_LAYOUTS: {
        RataLayout* l = (RataLayout*)(void*)it;
        l->used = true;
        l->name[sizeof(l->name) - 1] = '\0';
        break;
    }
    default: {
        RataVariant* v = (RataVariant*)(void*)it;
        v->used = true;
        v->name[sizeof(v->name) - 1] = '\0';
        if (v->n_pos < 1 || v->n_pos > RATA_VARIANT_MAX_POS) v->n_pos = 1;
        if (v->active >= v->n_pos) v->active = 0;
        for (int k = 0; k < RATA_VARIANT_MAX_POS; ++k) v->pos_name[k][RATA_VARIANT_POS_NAME - 1] = '\0';
        break;
    }
    }
}

static int held_by_other(const RataShare* sh, int no, int node) {
    for (int p = 0; p < RATA_SHARE_PEOPLE; ++p) {
        if (p == no) continue;
        for (int k = 0; k < sh->who[p].n_hold; ++k) if (sh->who[p].hold[k].node == node) return p;
    }
    return -1;
}

static void guest_change(RataShare* sh, int from, Rd* r) {
    get8(r);
    const uint32_t seq = get32(r), n = get32(r);
    Buf b = { 0 };
    uint32_t done = 0u;
    change_begin(&b, from, seq);
    uint8_t* now = (uint8_t*)malloc(16384);
    for (uint32_t k = 0u; now && k < n && !r->bad; ++k) {
        ItemHead h;
        if (!get_head(r, &h)) break;
        Cell* c = &sh->cell[h.t][h.slot];
        const uint32_t size = rata_table_size(h.t);
        bool ok = h.op == OP_NEW ? !c->t && !kept(sh, h.t, h.slot) : c->t && c->gen == h.gen;
        if (h.op == OP_NEW) memset(now, 0, size);
        else if (c->t)      memcpy(now, c->t, size);
        get_body(r, &h, now);
        if (r->bad) break;
        const int as_held = h.t == RATA_T_NODES ? h.slot : h.t == RATA_T_NOTES ? h.slot | 0x8000 : -1;
        if (ok && h.op == OP_GONE) {
            if (as_held >= 0 && held_by_other(sh, from, as_held) >= 0) ok = false;
            if (h.t == RATA_T_NODES && ((RataNode*)(void*)c->t)->kind == RATA_NODE_VOICE) ok = false;
            if (ok && sh->hk.allow && !sh->hk.allow(sh->hk.ctx, h.t, h.slot, c->t, NULL)) ok = false;
            if (!ok) continue;
            uint8_t* was = c->t;
            c->t = NULL;
            merge(sh, h.t, h.slot, was, NULL, true);
            free(was);
            put_item(&b, h.t, h.slot, h.gen, OP_GONE, NULL, NULL);
            done++;
            continue;
        }
        if (!ok) continue;
        clean(h.t, now);
        if (h.t == RATA_T_VARIANTS) { RataVariant* v = (RataVariant*)(void*)now; v->view_zoom = v->view_pan_x = v->view_pan_y = 0.0f; }
        char key[256] = "";
        bool key_new = false;
        if (h.t == RATA_T_NODES) {
            RataNode* nd = (RataNode*)(void*)now;
            if (nd->kind == RATA_NODE_VOICE && h.op == OP_NEW) continue;        /* the host makes them */
            if (strcmp(nd->str_key, kMask) != 0) {
                key_new = c->t || nd->str_key[0];
                memcpy(key, nd->str_key, sizeof(key));
                memset(nd->str_key, 0, sizeof(nd->str_key));
                if (key[0]) memcpy(nd->str_key, kMask, sizeof(kMask));
            } else if (!c->t) memset(nd->str_key, 0, sizeof(nd->str_key));      /* a copy of one that can't be read */
        }
        if (sh->hk.allow && !sh->hk.allow(sh->hk.ctx, h.t, h.slot, c->t, now)) continue;
        if (c->t) {
            put_item(&b, h.t, h.slot, c->gen, OP_SET, c->t, now);
            uint8_t* was = copy_of(h.t, c->t);
            if (!was) continue;
            memcpy(c->t, now, size);
            merge(sh, h.t, h.slot, was, now, true);
            free(was);
        } else {
            c->t = copy_of(h.t, now);
            if (!c->t) continue;
            c->gen = h.gen;
            put_item(&b, h.t, h.slot, c->gen, OP_NEW, NULL, now);
            merge(sh, h.t, h.slot, NULL, now, true);
            if (h.t == RATA_T_NODES && !key_new) memset(sh->st->nodes[h.slot].str_key, 0, sizeof(key));
        }
        if (key_new) {
            RataNode* nd = &sh->st->nodes[h.slot];
            if (strcmp(nd->str_key, key) != 0) memcpy(nd->str_key, key, sizeof(key));
        }
        if (h.t == RATA_T_WIRES || h.t == RATA_T_PWIRES || (h.t == RATA_T_NODES && h.op == OP_NEW)) sh->prune = true;
        done++;
    }
    free(now);
    change_count(&b, done);
    if (!b.bad) {
        rata_lan_send(sh->lan, from, -1, M_CHANGE, b.p, b.n, false);            /* its answer, whatever came of it */
        if (done) rata_lan_send(sh->lan, -1, from, M_CHANGE, b.p, b.n, false);
    }
    free(b.p);
    after(sh);
}

/* ---- guest: what the host says ---- */

typedef struct Spot { uint16_t slot; uint8_t t; } Spot;

/* What was sent and the host had to say something about: as the host has it, and over that what it has not answered yet */
static void settle(RataShare* sh, int t, int slot, bool mine) {
    Cell* c = &sh->cell[t][slot];
    uint8_t* now = c->s ? copy_of(t, c->s) : NULL;
    for (Txn* x = sh->txn; x; x = x->next) {
        Rd r = { x->b.p, x->b.p + x->b.n, false };
        take(&r, 5u);
        const uint32_t n = get32(&r);
        for (uint32_t k = 0u; k < n; ++k) {
            ItemHead h;
            if (!get_head(&r, &h)) break;
            if (h.t != t || h.slot != slot) { get_body(&r, &h, NULL); continue; }
            if (h.op == OP_GONE) { free(now); now = NULL; continue; }
            if (h.op == OP_NEW)  { free(now); now = (uint8_t*)calloc(1, rata_table_size(t) + 8u); }
            get_body(&r, &h, now);
        }
    }
    uint8_t* was = c->t;
    if (!was && !now) return;
    if (was && now && memcmp(was, now, rata_table_size(t)) == 0) { free(now); return; }
    c->t = now;
    merge(sh, t, slot, was, now, sh->ready);
    if (mine) sh->found |= RATA_SHARE_BACK;
    free(was);
}

static int spot_cmp(const void* a, const void* b) {
    const Spot *x = (const Spot*)a, *y = (const Spot*)b;
    return x->t != y->t ? (int)x->t - (int)y->t : (int)x->slot - (int)y->slot;
}

static void host_change(RataShare* sh, Rd* r) {
    const int origin = get8(r);
    const uint32_t seq = get32(r), n = get32(r);
    if (n > 2000000u) { r->bad = true; return; }
    uint32_t cap = n, cnt = 0u;
    Txn* ack = NULL;
    bool mine = false;                      /* the answer to something sent from here */
    if (sh->ready && origin == sh->me && sh->txn && sh->txn->seq == seq) {
        ack = sh->txn;
        mine = true;
        sh->txn = ack->next;
        if (!sh->txn) sh->txn_end = &sh->txn;
        uint32_t an;
        memcpy(&an, ack->b.p + 5, 4u);
        cap += an;
    }
    Spot* sp = (Spot*)malloc((cap + 1u) * sizeof(Spot));
    if (!sp) { r->bad = true; return; }
    for (uint32_t k = 0u; k < n && !r->bad; ++k) {
        ItemHead h;
        if (!get_head(r, &h)) break;
        Cell* c = &sh->cell[h.t][h.slot];
        if (h.op == OP_GONE) { free(c->s); c->s = NULL; }
        else {
            if (h.op == OP_NEW || !c->s) { free(c->s); c->s = (uint8_t*)calloc(1, rata_table_size(h.t) + 8u); }
            if (!c->s) { r->bad = true; break; }
            get_body(r, &h, c->s);
            c->gen = h.gen;
        }
        sp[cnt].t = (uint8_t)h.t; sp[cnt].slot = (uint16_t)h.slot; cnt++;
    }
    if (ack) {
        Rd a = { ack->b.p, ack->b.p + ack->b.n, false };
        take(&a, 5u);
        const uint32_t an = get32(&a);
        for (uint32_t k = 0u; k < an; ++k) {
            ItemHead h;
            if (!get_head(&a, &h)) break;
            get_body(&a, &h, NULL);
            sp[cnt].t = (uint8_t)h.t; sp[cnt].slot = (uint16_t)h.slot; cnt++;
        }
        free(ack->b.p);
        free(ack);
    }
    qsort(sp, cnt, sizeof(Spot), spot_cmp);
    for (uint32_t k = 0u; k < cnt; ++k)
        if (k == 0u || spot_cmp(&sp[k], &sp[k - 1]) != 0) settle(sh, sp[k].t, sp[k].slot, mine);
    free(sp);
    after(sh);
}

/* ---- people ---- */

static void chat_add(RataShare* sh, int no, const char* name, const char* text) {
    if (!sh->chat || !text[0]) return;
    if (sh->n_chat == CHAT_LINES) { memmove(sh->chat, sh->chat + 1, (CHAT_LINES - 1) * sizeof(RataChatLine)); sh->n_chat--; }
    RataChatLine* l = &sh->chat[sh->n_chat++];
    l->no = no;
    l->at = GetTickCount();
    snprintf(l->name, sizeof(l->name), "%s", name);
    snprintf(l->text, sizeof(l->text), "%s", text);
    sh->found |= RATA_SHARE_CHAT;
}

static void note_of(RataShare* sh, const char* who, const char* what) {
    char s[120];
    snprintf(s, sizeof(s), "%s %s", who, what);
    chat_add(sh, -1, "", s);
}

/* Who left does not understand what is said from then on */
static void new_media(RataShare* sh) { sh->keyed = rata_seal_random(sh->media, sizeof(sh->media)); }

static void send_people(RataShare* sh) {
    Buf b = { 0 };
    int n = 0;
    for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) if (sh->who[i].pub.used) n++;
    put(&b, sh->media, RATA_SEAL_KEY);
    put8(&b, (uint8_t)n);
    for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) {
        const RataPerson* p = &sh->who[i].pub;
        if (!p->used) continue;
        put8(&b, (uint8_t)i);
        put32(&b, i ? p->owner.ip : kHost.ip);
        put32(&b, i ? p->owner.no : kHost.no);
        put32(&b, p->ip);
        put(&b, &p->ping, 4u);
        put_text(&b, p->name);
    }
    if (!b.bad) rata_lan_send(sh->lan, -1, -1, M_PEOPLE, b.p, b.n, false);
    free(b.p);
    rata_lan_people(sh->lan, n);
}

static void hold_set(Person* p, const RataHold* h, int n) {
    free(p->hold);
    p->hold = NULL;
    p->n_hold = 0;
    if (n <= 0) return;
    p->hold = (RataHold*)malloc((size_t)n * sizeof(RataHold));
    if (!p->hold) return;
    memcpy(p->hold, h, (size_t)n * sizeof(RataHold));
    p->n_hold = n;
}

static void send_hold(RataShare* sh, int no, int to, int except) {
    const Person* p = &sh->who[no];
    Buf b = { 0 };
    put8(&b, (uint8_t)no);
    put(&b, p->hold, (uint32_t)p->n_hold * (uint32_t)sizeof(RataHold));
    if (!b.bad) rata_lan_send(sh->lan, to, except, M_HOLD, b.p, b.n, false);
    free(b.p);
}

static int hold_clash(const RataShare* sh, int no, const RataHold* h, int n) {
    for (int p = 0; p < RATA_SHARE_PEOPLE; ++p) {
        if (p == no) continue;
        for (int k = 0; k < sh->who[p].n_hold; ++k)
            for (int i = 0; i < n; ++i)
                if (sh->who[p].hold[k].node == h[i].node && sh->who[p].hold[k].key == h[i].key) return p;
    }
    return -1;
}

void rata_share_hold(RataShare* sh, const RataHold* h, int n) {
    if (!sh || sh->over) return;
    if (n == 0 && sh->who[sh->me].n_hold == 0) return;
    hold_set(&sh->who[sh->me], h, n);
    if (sh->host) send_hold(sh, 0, -1, -1);
    else          send_hold(sh, sh->me, 0, -1);
}

static void person_gone(RataShare* sh, int no) {
    Person* p = &sh->who[no];
    if (!p->pub.used) return;
    note_of(sh, p->pub.name, "left");
    hold_set(p, NULL, 0);
    memset(&p->pub, 0, sizeof(p->pub));
    sh->found |= RATA_SHARE_PEOPLE_;
    new_media(sh);
    send_people(sh);
    uint8_t m = (uint8_t)no;
    rata_lan_send(sh->lan, -1, -1, M_HOLD, &m, 1u, false);
}

/* The Voice node of someone: theirs alone, beside everything else */
static void voice_for(RataShare* sh, RataOwner o, const char* name) {
    RataAppState* st = sh->st;
    const bool host = rata_owner_same(o, kNobody);
    float right = 0.0f, top = 0.0f;
    bool  any = false;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        if (nd->kind == RATA_NODE_VOICE) { if (rata_owner_same(nd->owner, o)) return; continue; }
        if (nd->variant) continue;
        if (!any || nd->x + nd->w > right) right = nd->x + nd->w;
        if (!any || nd->y < top) top = nd->y;
        any = true;
    }
    const int s = rata_take_node_slot(st);
    if (s < 0) return;
    RataNode* nd = &st->nodes[s];
    memset(nd, 0, sizeof(*nd));
    nd->used = true;
    nd->kind = RATA_NODE_VOICE;
    rata_node_init_defaults(nd);
    nd->w = 168.0f; nd->h = 68.0f;
    nd->x = any ? ceilf((right + 84.0f) / RATA_GRID_STEP) * RATA_GRID_STEP : -84.0f;
    nd->y = any ? floorf(top / RATA_GRID_STEP) * RATA_GRID_STEP : -34.0f;
    nd->owner = host ? kNobody : o;
    (void)name;
    snprintf(nd->name, sizeof(nd->name), "Group Voice");
    rata_undo_merge(sh->undo, RATA_T_NODES, s, NULL, nd);
    sh->found |= RATA_SHARE_MAP;
}

static void refuse(RataShare* sh, int peer, const char* why) {
    Buf b = { 0 };
    put_text(&b, why);
    if (!b.bad) rata_lan_send(sh->lan, peer, -1, M_NO, b.p, b.n, false);
    free(b.p);
    rata_lan_drop(sh->lan, peer);
}

static void hello(RataShare* sh, int from, Rd* r) {
    const uint32_t ver = get32(r), lay = get32(r), inst = get32(r);
    char name[RATA_LAN_NAME];
    get_text(r, name, sizeof(name));
    Person* p = &sh->who[from];
    if (p->pub.used) return;
    if (r->bad || ver != SHARE_VERSION || lay != g_layout) { refuse(sh, from, "Both computers need the same version of RATA"); return; }
    if (!name[0]) snprintf(name, sizeof(name), "Guest");
    RataOwner o = { rata_lan_ip(sh->lan, from), inst ? inst : 1u };
    for (int i = 1; i < RATA_SHARE_PEOPLE; ++i)
        if (sh->who[i].pub.used && rata_owner_same(sh->who[i].pub.owner, o)) { refuse(sh, from, "That RATA is already in this workspace"); return; }
    rata_lan_trust(sh->lan, from);
    p->pub.used = true;
    p->pub.here = true;
    p->pub.ping = -1.0f;
    p->pub.ip = o.ip;
    p->pub.owner = o;
    snprintf(p->pub.name, sizeof(p->pub.name), "%s", name);
    if (!sh->before) { sh->before = true; if (sh->hk.before) sh->hk.before(sh->hk.ctx); }
    voice_for(sh, o, name);
    after(sh);
    rata_share_tell(sh);                    /* so what goes now is all there is */
    Buf b = { 0 };
    put8(&b, (uint8_t)from);
    put32(&b, o.ip);
    put32(&b, o.no);
    put_text(&b, sh->name);
    if (!b.bad) rata_lan_send(sh->lan, from, -1, M_WELCOME, b.p, b.n, false);
    free(b.p);
    send_map(sh, from);
    send_people(sh);
    for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) if (i != from && sh->who[i].n_hold) send_hold(sh, i, from, -1);
    note_of(sh, name, "joined");
    sh->found |= RATA_SHARE_PEOPLE_;
}

/* ---- messages ---- */

static void mouse_in(RataShare* sh, int no, Rd* r) {
    float   f[2];
    uint8_t on = get8(r), scope = get8(r);
    get(r, f, 8u);
    if (r->bad || no < 0 || no >= RATA_SHARE_PEOPLE || !isfinite(f[0]) || !isfinite(f[1])) return;
    RataPerson* p = &sh->who[no].pub;
    p->on_map = on != 0;
    p->scope  = scope;
    p->x = f[0]; p->y = f[1];
    p->moved = GetTickCount();
    sh->found |= RATA_SHARE_MOUSE;
}

static void route(RataShare* sh, int from, const uint8_t* d, uint32_t len) {
    if (len < 3u) return;
    uint8_t* m = (uint8_t*)(size_t)d;       /* to, from, type */
    const int to = m[0];
    if (sh->host) m[1] = (uint8_t)from;     /* nobody speaks for another */
    const bool here = !sh->host || to == 0 || to == 255;
    if (sh->host && to == 255) rata_lan_send(sh->lan, -1, from, M_ROUTE, d, len, false);
    else if (sh->host && to && to < RATA_SHARE_PEOPLE && sh->who[to].pub.used) rata_lan_send(sh->lan, to, -1, M_ROUTE, d, len, false);
    if (here && sh->hk.other) sh->hk.other(sh->hk.ctx, m[1], m[2], d + 3, len - 3u);
}

static void from_guest(RataShare* sh, const RataLanMsg* m) {
    Rd r = { m->data, m->data + m->len, false };
    const int no = m->peer;
    if (m->type == RATA_LAN_IN) { if (m->len == 5u && m->data[4]) refuse(sh, no, "The host does not let this computer in"); return; }
    if (m->type == RATA_LAN_OUT) { person_gone(sh, no); return; }
    if (m->type == M_HELLO) { hello(sh, no, &r); return; }
    Person* p = &sh->who[no];
    if (!p->pub.used) return;
    switch (m->type) {
    case M_CHANGE:
        guest_change(sh, no, &r);
        rata_share_tell(sh);                /* what it led to */
        if (r.bad) rata_lan_drop(sh->lan, no);
        break;
    case M_HOLD: {
        get8(&r);
        const int n = (int)((size_t)(r.e - r.p) / sizeof(RataHold));
        RataHold* h = n ? (RataHold*)malloc((size_t)n * sizeof(RataHold)) : NULL;
        if (h) memcpy(h, r.p, (size_t)n * sizeof(RataHold));
        const int other = h ? hold_clash(sh, no, h, n) : -1;
        hold_set(p, h, other >= 0 ? 0 : n);
        free(h);
        if (other >= 0) { uint8_t o = (uint8_t)other; rata_lan_send(sh->lan, no, -1, M_DENY, &o, 1u, false); }
        send_hold(sh, no, -1, no);
        sh->found |= RATA_SHARE_PEOPLE_;
        break;
    }
    case M_MOUSE: {
        if (m->len != 11u) break;
        get8(&r);
        mouse_in(sh, no, &r);
        uint8_t o[11];
        memcpy(o, m->data, 11u);
        o[0] = (uint8_t)no;
        rata_lan_send(sh->lan, -1, no, M_MOUSE, o, 11u, true);
        break;
    }
    case M_SAY: {
        char s[RATA_SHARE_TEXT];
        get8(&r);
        get_text(&r, s, sizeof(s));
        chat_add(sh, no, p->pub.name, s);
        Buf b = { 0 };
        put8(&b, (uint8_t)no);
        put_text(&b, s);
        if (!b.bad) rata_lan_send(sh->lan, -1, no, M_SAY, b.p, b.n, false);
        free(b.p);
        break;
    }
    case M_ROUTE: route(sh, no, m->data, m->len); break;
    default: break;
    }
}

static void end_with(RataShare* sh, const char* why) {
    if (sh->over) return;
    sh->over = true;
    snprintf(sh->why, sizeof(sh->why), "%s", why);
    sh->found |= RATA_SHARE_OVER;
}

static void from_host(RataShare* sh, const RataLanMsg* m) {
    Rd r = { m->data, m->data + m->len, false };
    switch (m->type) {
    case RATA_LAN_IN: {
        Buf b = { 0 };
        put32(&b, SHARE_VERSION);
        put32(&b, g_layout);
        put32(&b, (uint32_t)rata_config_instance());
        put_text(&b, sh->user);
        if (!b.bad) rata_lan_send(sh->lan, 0, -1, M_HELLO, b.p, b.n, false);
        free(b.p);
        break;
    }
    case RATA_LAN_OUT:
        end_with(sh, m->len && m->data[0] == RATA_LAN_OUT_WAIT ? "The host does not take more passwords for now. Wait half a minute" :
                     m->len && m->data[0] == RATA_LAN_OUT_PASS ? (sh->locked ? "That is not the password" : "Someone changed what was said on the way, or that workspace asks for a password") :
                     sh->ready ? "The connection with the host was lost" : "The host does not answer");
        break;
    case M_NO:
        get_text(&r, sh->why, sizeof(sh->why));
        sh->over = true;
        sh->found |= RATA_SHARE_OVER;
        break;
    case M_WELCOME:
        sh->me = get8(&r) & 15;
        sh->my.ip = get32(&r);
        sh->my.no = get32(&r);
        get_text(&r, sh->name, sizeof(sh->name));
        rata_slot_lane = sh->me;
        break;
    case M_PEOPLE: {
        bool seen[RATA_SHARE_PEOPLE] = { false };
        get(&r, sh->media, RATA_SEAL_KEY);
        if (!r.bad) sh->keyed = true;
        const int n = get8(&r);
        for (int k = 0; k < n && !r.bad; ++k) {
            const int i = get8(&r) & 15;
            RataPerson* p = &sh->who[i].pub;
            RataOwner o;
            char name[RATA_LAN_NAME];
            o.ip = get32(&r); o.no = get32(&r);
            uint32_t ip = get32(&r);
            float ping;
            get(&r, &ping, 4u);
            get_text(&r, name, sizeof(name));
            if (r.bad) break;
            if (p->used && strcmp(p->name, name) != 0) memset(p, 0, sizeof(*p));
            if (!p->used && sh->met && i != sh->me) note_of(sh, name, "joined");
            p->used = p->here = true;
            p->owner = o; p->ip = ip; p->ping = isfinite(ping) ? ping : -1.0f;
            snprintf(p->name, sizeof(p->name), "%s", name);
            seen[i] = true;
        }
        for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) {
            if (seen[i] || !sh->who[i].pub.used) continue;
            note_of(sh, sh->who[i].pub.name, "left");
            hold_set(&sh->who[i], NULL, 0);
            memset(&sh->who[i].pub, 0, sizeof(sh->who[i].pub));
        }
        sh->met = true;
        sh->found |= RATA_SHARE_PEOPLE_;
        break;
    }
    case M_CHANGE:
        host_change(sh, &r);
        if (r.bad) end_with(sh, "The host sent something that can't be read");
        break;
    case M_READY:
        for (int k = 0; k < 4; ++k) sh->ids[k] = get32(&r);
        sh->ready = true;
        sh->rebuild = true;
        after(sh);
        rata_undo_free(sh->undo);
        rata_undo_init(sh->undo, sh->st);
        sh->found |= RATA_SHARE_IN | RATA_SHARE_MAP;
        break;
    case M_HOLD: {
        const int no = get8(&r);
        if (r.bad || no >= RATA_SHARE_PEOPLE || no == sh->me) break;
        hold_set(&sh->who[no], (const RataHold*)(const void*)r.p, (int)((size_t)(r.e - r.p) / sizeof(RataHold)));
        sh->found |= RATA_SHARE_PEOPLE_;
        break;
    }
    case M_DENY:
        sh->denied = get8(&r) & 15;
        hold_set(&sh->who[sh->me], NULL, 0);
        sh->found |= RATA_SHARE_DENIED;
        break;
    case M_MOUSE: {
        const int no = get8(&r);
        if (no != sh->me) mouse_in(sh, no, &r);
        break;
    }
    case M_SAY: {
        char s[RATA_SHARE_TEXT];
        const int no = get8(&r);
        get_text(&r, s, sizeof(s));
        if (!r.bad && no < RATA_SHARE_PEOPLE) chat_add(sh, no, sh->who[no].pub.name, s);
        break;
    }
    case M_ROUTE: route(sh, 0, m->data, m->len); break;
    default: break;
    }
}

uint32_t rata_share_pump(RataShare* sh) {
    if (!sh) return 0u;
    sh->before = false;
    for (RataLanMsg* m; !sh->over && (m = rata_lan_next(sh->lan)) != NULL;) {
        if (sh->host) from_guest(sh, m); else from_host(sh, m);
        free(m);
    }
    if (sh->host) {
        for (int i = 1; i < RATA_SHARE_PEOPLE; ++i) if (sh->who[i].pub.used) sh->who[i].pub.ping = rata_lan_ping(sh->lan, i);
    } else sh->who[0].pub.ping = rata_lan_ping(sh->lan, 0);
    const uint32_t f = sh->found;
    sh->found = 0u;
    return f;
}

/* ---- what the window asks for ---- */

void rata_share_mouse(RataShare* sh, bool on_map, int scope, float x, float y) {
    if (!sh || !sh->ready || sh->over) return;
    RataPerson* p = &sh->who[sh->me].pub;
    if (!on_map && !p->on_map) return;
    if (on_map && p->on_map && GetTickCount() - sh->mouse_at < MOUSE_MS) return;
    if (on_map && p->on_map && p->x == x && p->y == y && p->scope == (uint8_t)scope) return;
    const bool last = on_map != p->on_map;
    p->on_map = on_map; p->scope = (uint8_t)scope; p->x = x; p->y = y;
    sh->mouse_at = GetTickCount();
    uint8_t m[11] = { (uint8_t)sh->me, on_map ? 1u : 0u, (uint8_t)scope };
    memcpy(m + 3, &x, 4u);
    memcpy(m + 7, &y, 4u);
    rata_lan_send(sh->lan, sh->host ? -1 : 0, -1, M_MOUSE, m, sizeof(m), !last);
}

void rata_share_say(RataShare* sh, const char* text) {
    if (!sh || !sh->ready || sh->over || !text[0]) return;
    char s[RATA_SHARE_TEXT];
    Buf b = { 0 };
    Rd r;
    Buf q = { 0 };
    put_text(&q, text);                     /* cut to what fits, like everyone will read it */
    r.p = q.p; r.e = q.p + q.n; r.bad = q.bad;
    get_text(&r, s, sizeof(s));
    free(q.p);
    put8(&b, (uint8_t)sh->me);
    put_text(&b, s);
    if (!b.bad) rata_lan_send(sh->lan, sh->host ? -1 : 0, -1, M_SAY, b.p, b.n, false);
    free(b.p);
    chat_add(sh, sh->me, sh->who[sh->me].pub.name, s);
}

void rata_share_expel(RataShare* sh, int no, bool ban) {
    if (!sh || !sh->host || no < 1 || no >= RATA_SHARE_PEOPLE || !sh->who[no].pub.used) return;
    char name[RATA_LAN_NAME];
    snprintf(name, sizeof(name), "%s", sh->who[no].pub.name);
    refuse(sh, no, ban ? "The host does not let this computer in" : "The host took you out of the workspace");
    note_of(sh, name, ban ? "was banned" : "was taken out");
    memset(sh->who[no].pub.name, 0, sizeof(sh->who[no].pub.name));
    hold_set(&sh->who[no], NULL, 0);
    memset(&sh->who[no].pub, 0, sizeof(sh->who[no].pub));
    new_media(sh);
    send_people(sh);
    sh->found |= RATA_SHARE_PEOPLE_;
}

void rata_share_set_bans(RataShare* sh, const uint32_t* ban, int n) { if (sh && sh->host) rata_lan_ban(sh->lan, ban, n); }

void rata_share_send(RataShare* sh, int to, uint8_t type, const void* data, uint32_t len, bool spare) {
    if (!sh || sh->over || to == sh->me) return;
    uint8_t* m = (uint8_t*)malloc(len + 3u);
    if (!m) return;
    m[0] = to < 0 ? 255u : (uint8_t)to;
    m[1] = (uint8_t)sh->me;
    m[2] = type;
    if (len) memcpy(m + 3, data, len);
    rata_lan_send(sh->lan, sh->host ? to : 0, -1, M_ROUTE, m, len + 3u, spare);
    free(m);
}

const uint8_t*    rata_share_media(const RataShare* sh)   { return sh && sh->keyed ? sh->media : NULL; }
bool              rata_share_is_host(const RataShare* sh) { return sh && sh->host; }
bool              rata_share_ready(const RataShare* sh)   { return sh && sh->ready; }
const char*       rata_share_name(const RataShare* sh)    { return sh ? sh->name : ""; }
const char*       rata_share_why(const RataShare* sh)     { return sh ? sh->why : ""; }
int               rata_share_me(const RataShare* sh)      { return sh ? sh->me : 0; }
int               rata_share_denied(const RataShare* sh)  { return sh ? sh->denied : -1; }
const RataPerson* rata_share_person(const RataShare* sh, int no) { return sh && no >= 0 && no < RATA_SHARE_PEOPLE && sh->who[no].pub.used ? &sh->who[no].pub : NULL; }
int               rata_share_count(const RataShare* sh) { int n = 0; for (int i = 0; sh && i < RATA_SHARE_PEOPLE; ++i) n += sh->who[i].pub.used; return n; }
int               rata_share_chat(const RataShare* sh, const RataChatLine** l) { *l = sh ? sh->chat : NULL; return sh && sh->chat ? sh->n_chat : 0; }
int               rata_share_holds(const RataShare* sh, int no, const RataHold** h) { *h = sh->who[no].hold; return sh->who[no].n_hold; }

uint32_t rata_share_key(const char* s) {
    uint32_t h = 2166136261u;
    for (; *s; ++s) h = (h ^ (uint8_t)*s) * 16777619u;
    return h ? h : 1u;
}

int rata_share_held(const RataShare* sh, int node, uint32_t key, bool any) {
    if (!sh) return -1;
    for (int p = 0; p < RATA_SHARE_PEOPLE; ++p) {
        if (p == sh->me) continue;
        for (int k = 0; k < sh->who[p].n_hold; ++k)
            if (sh->who[p].hold[k].node == node && (any || sh->who[p].hold[k].key == key)) return p;
    }
    return -1;
}

uint32_t rata_share_color(int no) {
    static const uint8_t c[RATA_SHARE_PEOPLE][3] = {
        { 255, 176, 32 }, { 64, 170, 255 }, { 255, 92, 120 }, { 80, 210, 120 }, { 190, 120, 255 }, { 255, 130, 60 }, { 40, 210, 210 }, { 255, 110, 210 },
        { 170, 205, 50 }, { 120, 140, 255 }, { 235, 90, 70 }, { 60, 190, 160 }, { 220, 170, 110 }, { 150, 180, 200 }, { 210, 90, 160 }, { 130, 200, 90 } };
    no &= 15;
    return RGB(c[no][0], c[no][1], c[no][2]);
}

/* ---- beginning and end ---- */

static RataShare* share_new(RataAppState* st, RataUndo* undo, const char* name, const char* user, const RataShareHooks* hk) {
    if (!pieces_ready()) return NULL;
    RataShare* sh = (RataShare*)calloc(1, sizeof(*sh));
    if (!sh) return NULL;
    bool ok = true;
    sh->st = st;
    sh->undo = undo;
    if (hk) sh->hk = *hk;
    sh->txn_end = &sh->txn;
    sh->denied = -1;
    snprintf(sh->name, sizeof(sh->name), "%s", name);
    snprintf(sh->user, sizeof(sh->user), "%s", user);
    uint32_t big = 0u;
    for (int t = 0; t < RATA_T_COUNT; ++t) {
        sh->cell[t] = (Cell*)calloc((size_t)rata_table_cap(t), sizeof(Cell));
        ok = ok && sh->cell[t];
        if (rata_table_size(t) > big) big = rata_table_size(t);
    }
    for (int k = 0; k < 3; ++k) { sh->tmp[k] = (uint8_t*)malloc(big + 8u); ok = ok && sh->tmp[k]; }
    sh->chat = (RataChatLine*)malloc(CHAT_LINES * sizeof(RataChatLine));
    if (!ok) { rata_share_close(sh); return NULL; }
    return sh;
}

RataShare* rata_share_host(HWND hwnd, UINT msg, RataAppState* st, RataUndo* undo, const char* name, const char* user, const char* password,
                           const uint32_t* ban, int n_ban, const RataShareHooks* hooks) {
    RataShare* sh = share_new(st, undo, name, user, hooks);
    if (!sh) return NULL;
    sh->host = sh->ready = true;
    for (int i = 0; i < rata_top.nodes; ++i) if (rata_owner_same(st->nodes[i].owner, kHost)) st->nodes[i].owner = kNobody;
    sh->lan = rata_lan_host(hwnd, msg, name, user, password, ban, n_ban);
    new_media(sh);
    if (!sh->lan || !sh->keyed) { rata_share_close(sh); return NULL; }
    g_sh = sh;
    rata_slot_lane = 0;
    RataPerson* p = &sh->who[0].pub;
    p->used = p->here = true;
    p->ping = 0.0f;
    snprintf(p->name, sizeof(p->name), "%s", user);
    sh->ids[0] = st->next_bus_id     ? st->next_bus_id - 1u : 0u;
    sh->ids[1] = st->next_layout_id  ? st->next_layout_id - 1u : 0u;
    sh->ids[2] = st->next_cam_id     ? st->next_cam_id - 1u : 0u;
    sh->ids[3] = st->next_variant_id ? st->next_variant_id - 1u : 0u;
    voice_for(sh, kNobody, user);
    ids_update(sh);
    rata_share_tell(sh);                    /* nobody to tell: this fills the cells */
    return sh;
}

RataShare* rata_share_join(HWND hwnd, UINT msg, RataAppState* st, RataUndo* undo, uint32_t ip, uint16_t port,
                           const char* name, const char* user, const char* password, const RataShareHooks* hooks) {
    RataShare* sh = share_new(st, undo, name, user, hooks);
    if (!sh) return NULL;
    sh->locked = password[0] != 0;
    sh->lan = rata_lan_join(hwnd, msg, ip, port, password);
    if (!sh->lan) { rata_share_close(sh); return NULL; }
    for (int t = 0; t < RATA_T_COUNT; ++t)
        for (int i = 0; i < rata_table_top(t); ++i) memset(rata_table_at(st, t, i), 0, rata_table_size(t));
    st->map_scope = 0;
    g_sh = sh;
    return sh;
}

void rata_share_close(RataShare* sh) {
    if (!sh) return;
    if (sh->lan) {
        if (sh->host) for (int i = 1; i < RATA_SHARE_PEOPLE; ++i) if (sh->who[i].pub.used) refuse(sh, i, "The host stopped sharing the workspace");
        rata_lan_close(sh->lan);
    }
    if (g_sh == sh) { g_sh = NULL; rata_slot_lane = -1; }
    while (sh->txn) { Txn* x = sh->txn; sh->txn = x->next; free(x->b.p); free(x); }
    for (int t = 0; t < RATA_T_COUNT; ++t) {
        for (int i = 0; sh->cell[t] && i < rata_table_cap(t); ++i) { free(sh->cell[t][i].s); free(sh->cell[t][i].t); }
        free(sh->cell[t]);
    }
    for (int p = 0; p < RATA_SHARE_PEOPLE; ++p) free(sh->who[p].hold);
    for (int k = 0; k < 3; ++k) free(sh->tmp[k]);
    free(sh->chat);
    SecureZeroMemory(sh->media, sizeof(sh->media));
    free(sh);
}

uint64_t rata_share_sum(const RataShare* sh) {
    uint64_t h = 1469598103934665603ull;
    for (int t = 0; t < RATA_T_COUNT; ++t) {
        for (int i = 0; i < rata_table_top(t); ++i) {
            const uint8_t* p = sh->cell[t][i].t;
            if (!p) continue;
            h = (h ^ (uint64_t)(t * 100000 + i)) * 1099511628211ull;
            uint8_t* a = copy_of(t, p);
            if (t == RATA_T_NODES)
                for (int f = 0; f < RATA_EXPORT_MAX_FILES; ++f) {
                    RataExportFile* e = &((RataNode*)(void*)a)->exp_files[f];
                    e->dir = (uint32_t)wcslen(rata_text_w_get(e->dir)); e->name = rata_share_key(rata_text_get(e->name));
                }
            for (uint32_t k = 0u; k < rata_table_size(t); ++k) h = (h ^ a[k]) * 1099511628211ull;
            free(a);
        }
    }
    return h;
}
