#include "common/rata_graph.h"
#include "common/rata_node.h"
#include "common/rata_room.h"
#include "common/rata_variant.h"

#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------------------------------------
   Pins
   --------------------------------------------------------------------------------------------- */

const RataBus* rata_graph_bus(const RataAppState* st, uint32_t bus_id) {
    for (int i = 0; i < rata_top.buses; ++i) {
        if (st->buses[i].used && st->buses[i].id == bus_id) return &st->buses[i];
    }
    return NULL;
}

static int bus_pairs(const RataBus* b) {
    int ch = b->ch_to > b->ch_from ? b->ch_to : b->ch_from;
    return (ch + 1) / 2;
}

/* From this many pairs on they need more than the width of a card */
#define BUS_PITCH 34.0f          /* from one pair of channels to the next */
#define BUS_SIDE  7.0f           /* a channel from the middle of its pair */

float rata_graph_bus_w(const RataAppState* st, uint32_t bus_id) {
    const RataBus* b = rata_graph_bus(st, bus_id);
    float w = b ? (float)bus_pairs(b) * BUS_PITCH + 20.0f : 0.0f;
    return w > RATA_CARD_W ? w : RATA_CARD_W;
}

float rata_graph_pin_x(const RataAppState* st, int node, bool is_in, int pin) {
    const RataNode* nd = &st->nodes[node];
    int nin = 0, nout = 0;
    rata_graph_pin_counts(st, node, &nin, &nout);
    const int cnt = is_in ? nin : nout;
    if (nd->kind == RATA_NODE_BUS && (nin > 2 || nout > 2)) {    /* a channel is at the same place above and below */
        const RataBus* b = rata_graph_bus(st, nd->bus_id);
        const float mid = 0.5f * (float)((b ? bus_pairs(b) : 1) - 1);
        return 0.5f * nd->w + ((float)(pin / 2) - mid) * BUS_PITCH + (pin & 1 ? BUS_SIDE : -BUS_SIDE);
    }
    float frac = 0.50f;
    if (cnt == 3 && ((is_in && rata_node_is_export(nd->kind)) || rata_variant_is_special(nd->kind))) {
        frac = pin == 0 ? 0.16f : pin == 1 ? 0.68f : 0.86f;      /* video on the left, audio L and R on the right */
    } else if (is_in && pin == 2 && rata_node_has_sidechain(nd)) {
        frac = 0.90f;                                            /* apart from L and R, which stay where they are */
    } else if (cnt > 1) {
        frac = pin == 0 ? 0.34f : 0.66f;
    }
    return rata_pin_offset(nd, frac);
}

static bool node_ok(const RataAppState* st, int n) {
    return st && n >= 0 && n < RATA_MAX_NODES && st->nodes[n].used;
}

void rata_graph_pin_counts(const RataAppState* st, int node, int* out_in, int* out_out) {
    int nin = 0, nout = 0;
    if (node_ok(st, node)) {
        switch (st->nodes[node].kind) {
        case RATA_NODE_INPUT:
        case RATA_NODE_LOOPBACK:
        case RATA_NODE_APP:        nout = 2; break;
        case RATA_NODE_OUTPUT:     nin = 2; break;
        case RATA_NODE_BUS: {
            const RataBus* b = rata_graph_bus(st, st->nodes[node].bus_id);
            nin  = b ? b->ch_to : 2;
            nout = b ? b->ch_from : 2;
            break;
        }
        case RATA_NODE_SCREEN:     nout = 1; break;
        case RATA_NODE_LAYOUT:
        case RATA_NODE_VIDEO_PROC:
        case RATA_NODE_VIDEO_ENC:
        case RATA_NODE_IMAGE_ENC:  nin = nout = 1; break;
        case RATA_NODE_AUDIO_PROC: nin = rata_node_has_sidechain(&st->nodes[node]) ? 3 : 2; nout = 2; break;
        case RATA_NODE_AUDIO_ENC:
        case RATA_NODE_VOICE:      nin = nout = 2; break;
        case RATA_NODE_EXPORT:
        case RATA_NODE_STREAM:     nin = 3; break;
        case RATA_NODE_VARIANT:    nin = nout = RATA_VPORT_PINS; break;
        case RATA_NODE_VAR_IN:     nout = RATA_VPORT_PINS; break;
        case RATA_NODE_VAR_OUT:    nin = RATA_VPORT_PINS; break;
        default: break;
        }
    }
    if (out_in)  *out_in  = nin;
    if (out_out) *out_out = nout;
}

RataMedia rata_graph_pin_media(const RataAppState* st, int node, bool is_in, int pin) {
    int nin = 0, nout = 0;
    rata_graph_pin_counts(st, node, &nin, &nout);
    if (pin < 0 || pin >= (is_in ? nin : nout)) return RATA_MEDIA_NONE;
    switch (st->nodes[node].kind) {
    case RATA_NODE_SCREEN:
    case RATA_NODE_LAYOUT:
    case RATA_NODE_VIDEO_PROC:
    case RATA_NODE_VIDEO_ENC:
    case RATA_NODE_IMAGE_ENC:  return RATA_MEDIA_VIDEO;
    case RATA_NODE_EXPORT:
    case RATA_NODE_STREAM:
    case RATA_NODE_VARIANT:
    case RATA_NODE_VAR_IN:
    case RATA_NODE_VAR_OUT:    return (pin == 0) ? RATA_MEDIA_VIDEO : RATA_MEDIA_AUDIO;
    default:                   return RATA_MEDIA_AUDIO;
    }
}

/* ---------------------------------------------------------------------------------------------
   Rules. They run on an explicit edge list so the same code checks a proposed wire
   (existing wires + the new one) and prunes a loaded graph (wires kept so far).
   --------------------------------------------------------------------------------------------- */

typedef struct GEdge {
    int sn, sp, dn, dp;
    int next_out;      /* next edge that leaves sn, -1 */
    int next_in;       /* next edge that reaches dn, -1: in the order they were added */
} GEdge;

typedef struct EdgeSet {
    GEdge* e;
    int    n;
    int   *out, *in, *in_last;     /* per node: first edge that leaves it / first and last that reach it */
    int   *seen, *stack;           /* reaches() */
    int    stamp;
    void*  mem;
} EdgeSet;

static bool edges_open(EdgeSet* es, int cap) {
    size_t nn = (size_t)rata_top.nodes;
    memset(es, 0, sizeof(*es));
    es->mem = malloc((size_t)(cap + 1) * sizeof(GEdge) + 5u * (nn + 1u) * sizeof(int));
    if (!es->mem) return false;
    es->e       = (GEdge*)es->mem;
    es->out     = (int*)(es->e + cap + 1);
    es->in      = es->out + nn + 1u;
    es->in_last = es->in + nn + 1u;
    es->seen    = es->in_last + nn + 1u;
    es->stack   = es->seen + nn + 1u;
    memset(es->out,  0xFF, (nn + 1u) * sizeof(int));
    memset(es->in,   0xFF, (nn + 1u) * sizeof(int));
    memset(es->seen, 0,    (nn + 1u) * sizeof(int));
    return true;
}

static void edges_close(EdgeSet* es) { free(es->mem); }

static void edges_add(EdgeSet* es, int sn, int sp, int dn, int dp) {
    GEdge* e = &es->e[es->n];
    *e = (GEdge){ sn, sp, dn, dp, es->out[sn], -1 };
    es->out[sn] = es->n;
    if (es->in[dn] < 0) es->in[dn] = es->n; else es->e[es->in_last[dn]].next_in = es->n;
    es->in_last[dn] = es->n++;
}

static bool wire_alone_ok(const RataAppState* st, int sn, int sp, int dn, int dp) {
    if (!node_ok(st, sn) || !node_ok(st, dn) || sn == dn) return false;
    RataMedia ms = rata_graph_pin_media(st, sn, false, sp);
    RataMedia md = rata_graph_pin_media(st, dn, true, dp);
    if (ms == RATA_MEDIA_NONE || ms != md) return false;

    RataNodeKind sk = st->nodes[sn].kind;
    RataNodeKind dk = st->nodes[dn].kind;
    /* A variant's pins take port wires (rata_variant), never plain wires */
    if (sk == RATA_NODE_VARIANT || sk == RATA_NODE_VAR_IN || sk == RATA_NODE_VAR_OUT ||
        dk == RATA_NODE_VARIANT || dk == RATA_NODE_VAR_IN || dk == RATA_NODE_VAR_OUT) return false;
    if (sk == RATA_NODE_IMAGE_ENC && dk != RATA_NODE_EXPORT) return false;  /* An image is a file */
    if (rata_node_is_encoder(sk)) {
        if (dk != RATA_NODE_EXPORT && dk != RATA_NODE_STREAM) return false; /* Encoders only feed exports */
        if (sk == RATA_NODE_AUDIO_ENC && dp != sp + 1) return false; /* L -> pin 1, R -> pin 2 */
    }
    if (dk == RATA_NODE_EXPORT || dk == RATA_NODE_STREAM) {
        if (dp == 0 && !rata_node_is_venc(sk)) return false;
        if (dp >= 1 && sk != RATA_NODE_AUDIO_ENC) return false;
    }
    return true;
}

/* The Screen or Layout a Video Processor chain starts from, -1 */
static int edges_root(const RataAppState* st, const EdgeSet* es, int cur) {
    for (int guard = 0; guard < RATA_GRAPH_MAX_CHAIN && node_ok(st, cur); ++guard) {
        RataNodeKind k = st->nodes[cur].kind;
        if (k == RATA_NODE_SCREEN || k == RATA_NODE_LAYOUT) return cur;
        if (k != RATA_NODE_VIDEO_PROC || es->in[cur] < 0) return -1;
        cur = es->e[es->in[cur]].sn;
    }
    return -1;
}

static void seen_start(EdgeSet* es, int from) {
    es->stamp++;
    es->stack[0]   = from;
    es->seen[from] = es->stamp;
}

static bool reaches(const RataAppState* st, EdgeSet* es, int from, int to) {
    int sp = 1;
    seen_start(es, from);
    while (sp > 0) {
        int n = es->stack[--sp];
        if (n == to) return true;
        for (int i = es->out[n]; i >= 0; i = es->e[i].next_out) {
            int d = es->e[i].dn;
            if (st->nodes[d].kind == RATA_NODE_BUS || st->nodes[d].kind == RATA_NODE_VOICE) continue; /* what leaves them is not what enters */
            if (es->seen[d] != es->stamp) { es->seen[d] = es->stamp; es->stack[sp++] = d; }
        }
    }
    return false;
}

/* A Layout never shows another Layout: what leaves dn by Video Processors must not end in one */
static bool ends_in_layout(const RataAppState* st, EdgeSet* es, int dn) {
    int sp = 1;
    seen_start(es, dn);
    while (sp > 0) {
        int n = es->stack[--sp];
        if (st->nodes[n].kind == RATA_NODE_LAYOUT) return true;
        if (st->nodes[n].kind != RATA_NODE_VIDEO_PROC) continue;
        for (int i = es->out[n]; i >= 0; i = es->e[i].next_out) {
            int d = es->e[i].dn;
            if (es->seen[d] != es->stamp) { es->seen[d] = es->stamp; es->stack[sp++] = d; }
        }
    }
    return false;
}

/* Checks the candidate wire against the edges already in es (es does not contain it). */
static bool wire_fits(const RataAppState* st, EdgeSet* es, int sn, int sp, int dn, int dp) {
    if (!wire_alone_ok(st, sn, sp, dn, dp)) return false;
    RataNodeKind dk = st->nodes[dn].kind;
    for (int i = es->in[dn]; i >= 0; i = es->e[i].next_in) {
        const GEdge* w = &es->e[i];
        if (w->sn == sn && w->sp == sp && w->dp == dp) return false;
        if (dk == RATA_NODE_VIDEO_PROC || rata_node_is_venc(dk)) return false;
    }
    if (dk != RATA_NODE_BUS && dk != RATA_NODE_VOICE && reaches(st, es, dn, sn)) return false;
    if (rata_graph_pin_media(st, sn, false, sp) != RATA_MEDIA_VIDEO) return true;
    int root = edges_root(st, es, sn);
    return root < 0 || st->nodes[root].kind != RATA_NODE_LAYOUT || !ends_in_layout(st, es, dn);
}

bool rata_graph_can_connect(const RataAppState* st, int src_node, int src_pin, int dst_node, int dst_pin) {
    if (!node_ok(st, src_node) || !node_ok(st, dst_node)) return false;
    /* A variant's nodes reach the rest of the map only through its pins */
    if (st->nodes[src_node].variant != st->nodes[dst_node].variant) return false;
    return rata_graph_can_connect_any_scope(st, src_node, src_pin, dst_node, dst_pin);
}

bool rata_graph_can_connect_any_scope(const RataAppState* st, int src_node, int src_pin, int dst_node, int dst_pin) {
    if (!st || !wire_alone_ok(st, src_node, src_pin, dst_node, dst_pin)) return false;
    EdgeSet es;
    if (!edges_open(&es, rata_top.wires)) return false;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (wr->used && node_ok(st, wr->src_node) && node_ok(st, wr->dst_node)) edges_add(&es, wr->src_node, wr->src_pin, wr->dst_node, wr->dst_pin);
    }
    bool ok = wire_fits(st, &es, src_node, src_pin, dst_node, dst_pin);
    edges_close(&es);
    return ok;
}

int rata_graph_prune_invalid(RataAppState* st) {
    EdgeSet es;
    if (!st || !edges_open(&es, rata_top.wires)) return 0;
    int removed = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        if (wire_fits(st, &es, wr->src_node, wr->src_pin, wr->dst_node, wr->dst_pin)) {
            edges_add(&es, wr->src_node, wr->src_pin, wr->dst_node, wr->dst_pin);
        } else {
            wr->used = false;
            removed++;
        }
    }
    edges_close(&es);
    return removed;
}

/* ---------------------------------------------------------------------------------------------
   Queries
   --------------------------------------------------------------------------------------------- */

void rata_graph_topo_order(int n, const int* src, const int* dst, int n_edges, int* out_order, int* work) {
    /* work: how many edges a node waits for, where its own start, and the edges by their source */
    int* indeg = work;
    int* at    = work + n;
    int* by    = work + 2 * n + 1;
    memset(work, 0, (size_t)(2 * n + 1) * sizeof(int));
    for (int e = 0; e < n_edges; ++e) { indeg[dst[e]]++; at[src[e] + 1]++; }
    for (int i = 0; i < n; ++i) at[i + 1] += at[i];
    for (int e = n_edges - 1; e >= 0; --e) by[--at[src[e] + 1]] = dst[e];     /* [i + 1] is where i starts */

    int cnt = 0;
    for (int i = 0; i < n; ++i) if (indeg[i] == 0) out_order[cnt++] = i;
    for (int k = 0; k < cnt; ++k) {
        int i = out_order[k], end = i + 1 < n ? at[i + 2] : n_edges;
        for (int e = at[i + 1]; e < end; ++e) if (--indeg[by[e]] == 0) out_order[cnt++] = by[e];
    }
    /* A cycle cannot be created through the UI; keep any leftover node processable anyway. */
    for (int i = 0; i < n && cnt < n; ++i) if (indeg[i] > 0) out_order[cnt++] = i;
}

int rata_graph_video_upstream(const RataAppState* st, int src_node, int* out_procs, int max_procs, int* out_nprocs) {
    if (out_nprocs) *out_nprocs = 0;
    if (!st) return -1;
    int tmp[RATA_GRAPH_MAX_CHAIN];
    int cnt = 0, cur = src_node;
    for (int guard = 0; guard < RATA_GRAPH_MAX_CHAIN && node_ok(st, cur) && st->nodes[cur].kind == RATA_NODE_VIDEO_PROC; ++guard) {
        tmp[cnt++] = cur;
        cur = rata_graph_video_input(st, cur);
    }
    if (out_nprocs) {
        int w = 0;
        for (int i = cnt - 1; i >= 0 && w < max_procs; --i) out_procs[w++] = tmp[i];
        *out_nprocs = w;
    }
    if (!node_ok(st, cur)) return -1;
    RataNodeKind k = st->nodes[cur].kind;
    return (k == RATA_NODE_SCREEN || k == RATA_NODE_LAYOUT) ? cur : -1;
}

int rata_graph_video_input(const RataAppState* st, int node) {
    if (!node_ok(st, node)) return -1;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (wr->used && wr->dst_node == node && wr->dst_pin == 0 && node_ok(st, wr->src_node)) return wr->src_node;
    }
    return -1;
}

static void add_unique_sorted(int* arr, int* n, int max, int v) {
    for (int i = 0; i < *n; ++i) if (arr[i] == v) return;
    if (*n >= max) return;
    int i = *n;
    while (i > 0 && arr[i - 1] > v) { arr[i] = arr[i - 1]; --i; }
    arr[i] = v;
    (*n)++;
}

void rata_graph_export_encoders(const RataAppState* st, int export_node,
                                int* out_venc, int* out_nv, int* out_aenc, int* out_na, int max_each) {
    int nv = 0, na = 0;
    if (node_ok(st, export_node)) {
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* wr = &st->wires[w];
            if (!wr->used || wr->dst_node != export_node || !node_ok(st, wr->src_node)) continue;
            RataNodeKind sk = st->nodes[wr->src_node].kind;
            if (wr->dst_pin == 0 && rata_node_is_venc(sk) && out_venc) add_unique_sorted(out_venc, &nv, max_each, wr->src_node);
            if (wr->dst_pin >= 1 && sk == RATA_NODE_AUDIO_ENC && out_aenc) add_unique_sorted(out_aenc, &na, max_each, wr->src_node);
        }
    }
    if (out_nv) *out_nv = nv;
    if (out_na) *out_na = na;
}
