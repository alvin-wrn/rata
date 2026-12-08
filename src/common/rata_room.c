#include "rata_room.h"
#include "rata_fx.h"
#include "rata_node.h"
#include "rata_graph.h"
#include <math.h>
#include <stdlib.h>

/* In the units of what an analyzer sees */
#define AN_W     340.0f
#define AN_WIDE  680.0f          /* Diagnosis and Match: graph and advice side by side */

#define GAP_X    40.0f           /* at most this much is kept free beside and below */
#define GAP_Y    60.0f

static bool on(const RataNode* nd, int p) { return nd->fx.val[p] >= 0.5f; }

void rata_node_room(const RataAppState* st, const RataNode* nd, float* w, float* h) {
    const float* v = nd->fx.val;
    int body = 0;
    *w = nd->w; *h = nd->h;
    if (nd->kind == RATA_NODE_BUS) { *w = rata_graph_bus_w(st, nd->bus_id); return; }
    if (nd->kind != RATA_NODE_AUDIO_PROC && nd->kind != RATA_NODE_VIDEO_PROC) return;
    *w = RATA_CARD_W; *h = RATA_CARD_H;
    if (!rata_node_is_analyzer(nd)) return;
    *w = AN_W;
    if (nd->kind == RATA_NODE_AUDIO_PROC) switch (nd->proc_type) {
    case RATA_APROC_TUNER:     body = 90; break;
    case RATA_APROC_WAVEFORM:  body = 224; break;
    case RATA_APROC_SPECTRUM:  body = ((int)v[RATA_ASPC_VIEW] == RATA_ASPC_VIEW_BOTH ? 310 : 234) + ((int)v[RATA_ASPC_CHANNELS] != RATA_ASPC_CH_SUM ? 14 : 0); break;
    case RATA_APROC_STEREO:    body = ((int)v[RATA_AST_VIEW] == RATA_AST_VIEW_POLAR ? 216 : 324) + (on(nd, RATA_AST_BANDS) ? 66 : 0); break;
    case RATA_APROC_LOUDNESS:  body = 306; break;
    case RATA_APROC_TONALITY:  body = 218 + (on(nd, RATA_ATON_MICRO) ? 18 : 0); break;
    case RATA_APROC_DIAGNOSIS: body = 430; *w = AN_WIDE; break;
    case RATA_APROC_MATCH:     body = 370; *w = AN_WIDE; break;
    default: break;
    } else switch (nd->proc_type) {
    case RATA_VPROC_HISTOGRAM:   body = 286; break;
    case RATA_VPROC_WAVEFORM:    body = on(nd, RATA_VWF_TALL) ? 290 : 200; break;
    case RATA_VPROC_VECTORSCOPE: body = 324; break;
    case RATA_VPROC_PALETTE:     body = 314; break;
    case RATA_VPROC_ATTENTION:   body = RATA_PICTURE_H + 68 + (on(nd, RATA_VAT_BALANCE) ? 18 : 0) + (on(nd, RATA_VAT_LEVEL) ? 18 : 0); break;
    case RATA_VPROC_ASSIST:      body = RATA_PICTURE_H + 88 + (on(nd, RATA_VAS_FALSE) ? 28 : 0); break;
    default: break;
    }
    *w = roundf(*w * RATA_ROOM_SCALE);
    *h = RATA_ROOM_HEAD + roundf((float)body * RATA_ROOM_SCALE);
}

/* A node or a map note, as it was (o) and as it will be */
typedef struct Item { float *px, *py, ox, oy, ow, oh, x, y, w, h; int node; } Item;

static bool lap(float a0, float a1, float b0, float b1) { return a0 < b1 - 0.5f && b0 < a1 - 0.5f; }

static int cmp_x(const void* a, const void* b) {
    const Item *p = (const Item*)a, *q = (const Item*)b;
    float d = (p->ox + 0.5f * p->ow) - (q->ox + 0.5f * q->ow);
    return d < 0.0f ? -1 : d > 0.0f ? 1 : 0;
}
static int cmp_y(const void* a, const void* b) {
    const Item *p = (const Item*)a, *q = (const Item*)b;
    return p->oy < q->oy ? -1 : p->oy > q->oy ? 1 : 0;
}

static int g_into[RATA_MAX_NODES];      /* the last item of scope_room whose wires come from this node */

static void scope_room(const RataAppState* st, Item* it, int n) {
    /* columns: those with the same middle move together, to the right */
    qsort(it, (size_t)n, sizeof(*it), cmp_x);
    for (int a = 0, b; a < n; a = b) {
        float c = it[a].ox + 0.5f * it[a].ow, push = 0.0f;
        for (b = a + 1; b < n && it[b].ox + 0.5f * it[b].ow - c < 0.6f; ) ++b;
        for (int j = a; j < b; ++j)
            for (int i = 0; i < a; ++i) {
                float gap = it[j].ox - (it[i].ox + it[i].ow);
                if (gap < -0.5f || !lap(it[i].oy, it[i].oy + it[i].oh, it[j].oy, it[j].oy + it[j].oh)) continue;
                push = fmaxf(push, it[i].x + it[i].w + fminf(gap, GAP_X) - it[j].x);
            }
        for (int j = a; j < b; ++j) it[j].x += push;
    }
    /* rows: those with the same top move together, down */
    qsort(it, (size_t)n, sizeof(*it), cmp_y);
    for (int i = 0; i < rata_top.nodes; ++i) g_into[i] = -1;
    for (int a = 0, b; a < n; a = b) {
        float push = 0.0f;
        for (b = a + 1; b < n && it[b].oy - it[a].oy < 0.6f; ) ++b;
        for (int j = a; j < b; ++j) {
            for (int w = 0; w < rata_top.wires && it[j].node >= 0; ++w)
                if (st->wires[w].used && st->wires[w].dst_node == it[j].node) g_into[st->wires[w].src_node] = j;
            for (int i = 0; i < a; ++i) {
                float gap = it[j].oy - (it[i].oy + it[i].oh);
                if (gap < -0.5f * fminf(it[i].oh, it[j].oh)) continue;      /* one over the other: so it was put */
                bool under = lap(it[i].x, it[i].x + it[i].w, it[j].x, it[j].x + it[j].w);
                if (!under && it[i].node >= 0) under = g_into[it[i].node] == j;
                if (under) push = fmaxf(push, it[i].y + it[i].h + (gap < 0.0f ? 24.0f : fminf(gap, GAP_Y)) - it[j].y);
            }
        }
        for (int j = a; j < b; ++j) it[j].y += push;
    }
    for (int i = 0; i < n; ++i) { *it[i].px = it[i].x; *it[i].py = it[i].y; }
}

bool rata_make_room(RataAppState* st) {
    static Item it[RATA_MAX_NODES + RATA_MAX_NOTES];
    bool changed = false;
    for (int s = 0; s < rata_top.nodes; ++s) {
        RataNode* a = &st->nodes[s];
        float w, h;
        if (!a->used && !a->parked) continue;
        rata_node_room(st, a, &w, &h);
        if (w == a->w && h == a->h) continue;
        /* all of the map or of the position this one is in, at once */
        int  n = 0;
        bool grows = false;
        for (int i = 0; i < rata_top.nodes; ++i) {
            RataNode* nd = &st->nodes[i];
            if ((!nd->used && !nd->parked) || nd->variant != a->variant || (a->variant && nd->vpos != a->vpos && !nd->var_ref)) continue;
            rata_node_room(st, nd, &w, &h);
            it[n++] = (Item){ &nd->x, &nd->y, nd->x, nd->y, nd->w, nd->h, nd->x + 0.5f * (nd->w - w), nd->y, w, h, i };
            grows |= w > nd->w || h > nd->h;
            nd->w = w; nd->h = h;
        }
        for (int i = 0; i < rata_top.notes; ++i) {
            RataNote* q = &st->notes[i];
            if ((!q->used && !q->parked) || q->kind != RATA_NOTE_MAP || q->variant != a->variant || (a->variant && q->vpos != a->vpos)) continue;
            it[n++] = (Item){ &q->x, &q->y, q->x, q->y, q->w, q->h, q->x, q->y, q->w, q->h, -1 };
        }
        if (grows) scope_room(st, it, n);
        else for (int i = 0; i < n; ++i) *it[i].px = it[i].x;
        changed = true;
    }
    return changed;
}
