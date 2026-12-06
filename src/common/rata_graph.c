#include "common/rata_graph.h"

#include <string.h>

/* ---------------------------------------------------------------------------------------------
   Pins
   --------------------------------------------------------------------------------------------- */

static int bus_channels(const RataAppState* st, uint32_t bus_id) {
    for (int i = 0; i < RATA_MAX_BUSES; ++i) {
        if (st->buses[i].used && st->buses[i].id == bus_id) {
            return (st->buses[i].routing == RATA_ROUTING_MONO) ? 1 : 2;
        }
    }
    return 2;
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
        case RATA_NODE_BUS:        nin = nout = bus_channels(st, st->nodes[node].bus_id); break;
        case RATA_NODE_SCREEN:     nout = 1; break;
        case RATA_NODE_LAYOUT:
        case RATA_NODE_VIDEO_PROC:
        case RATA_NODE_VIDEO_ENC:  nin = nout = 1; break;
        case RATA_NODE_AUDIO_PROC:
        case RATA_NODE_AUDIO_ENC:  nin = nout = 2; break;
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
    case RATA_NODE_VIDEO_ENC:  return RATA_MEDIA_VIDEO;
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

typedef struct EdgeSet {
    RataWire e[RATA_MAX_WIRES + 1];
    int      n;
} EdgeSet;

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
    if (sk == RATA_NODE_AUDIO_ENC || sk == RATA_NODE_VIDEO_ENC) {
        if (dk != RATA_NODE_EXPORT && dk != RATA_NODE_STREAM) return false; /* Encoders only feed exports */
        if (sk == RATA_NODE_AUDIO_ENC && dp != sp + 1) return false; /* L -> pin 1, R -> pin 2 */
    }
    if (dk == RATA_NODE_EXPORT || dk == RATA_NODE_STREAM) {
        if (dp == 0 && sk != RATA_NODE_VIDEO_ENC) return false;
        if (dp >= 1 && sk != RATA_NODE_AUDIO_ENC) return false;
    }
    return true;
}

static int edge_input_src(const EdgeSet* es, int node) {
    for (int i = 0; i < es->n; ++i) {
        if (es->e[i].dst_node == node) return es->e[i].src_node;
    }
    return -1;
}

static int upstream_root(const RataAppState* st, const EdgeSet* es, int src, int* procs, int max_procs, int* nprocs) {
    int tmp[RATA_GRAPH_MAX_CHAIN];
    int cnt = 0;
    int cur = src;
    for (int guard = 0; guard < RATA_GRAPH_MAX_CHAIN && node_ok(st, cur); ++guard) {
        RataNodeKind k = st->nodes[cur].kind;
        if (k != RATA_NODE_VIDEO_PROC) {
            break;
        }
        tmp[cnt++] = cur;
        cur = edge_input_src(es, cur);
    }
    int root = -1;
    if (node_ok(st, cur)) {
        RataNodeKind k = st->nodes[cur].kind;
        if (k == RATA_NODE_SCREEN || k == RATA_NODE_LAYOUT) root = cur;
    }
    if (nprocs) {
        int w = 0;
        for (int i = cnt - 1; i >= 0 && w < max_procs; --i) procs[w++] = tmp[i];
        *nprocs = w;
    }
    return root;
}

static bool layouts_ok(const RataAppState* st, const EdgeSet* es) {
    for (int i = 0; i < es->n; ++i) {
        int dn = es->e[i].dst_node;
        if (st->nodes[dn].kind != RATA_NODE_LAYOUT) continue;
        int root = upstream_root(st, es, es->e[i].src_node, NULL, 0, NULL);
        if (root >= 0 && st->nodes[root].kind == RATA_NODE_LAYOUT) return false;
    }
    return true;
}

static bool reaches(const RataAppState* st, const EdgeSet* es, int from, int to) {
    bool seen[RATA_MAX_NODES];
    int  stack[RATA_MAX_NODES];
    int  sp = 0;
    memset(seen, 0, sizeof(seen));
    stack[sp++] = from;
    seen[from] = true;
    while (sp > 0) {
        int n = stack[--sp];
        if (n == to) return true;
        for (int i = 0; i < es->n; ++i) {
            if (es->e[i].src_node != n) continue;
            int d = es->e[i].dst_node;
            if (st->nodes[d].kind == RATA_NODE_BUS) continue; /* Bus breaks the step order */
            if (!seen[d]) { seen[d] = true; stack[sp++] = d; }
        }
    }
    return false;
}

/* Checks the candidate wire against the edges already in es (es does not contain it). */
static bool wire_fits(const RataAppState* st, EdgeSet* es, int sn, int sp, int dn, int dp) {
    if (!wire_alone_ok(st, sn, sp, dn, dp)) return false;
    RataNodeKind dk = st->nodes[dn].kind;
    for (int i = 0; i < es->n; ++i) {
        const RataWire* w = &es->e[i];
        if (w->src_node == sn && w->src_pin == sp && w->dst_node == dn && w->dst_pin == dp) return false;
        if ((dk == RATA_NODE_VIDEO_PROC || dk == RATA_NODE_VIDEO_ENC) && w->dst_node == dn) return false;
    }
    if (dk != RATA_NODE_BUS && reaches(st, es, dn, sn)) return false;

    RataWire* nw = &es->e[es->n];
    memset(nw, 0, sizeof(*nw));
    nw->used = true;
    nw->src_node = sn; nw->src_pin = sp; nw->dst_node = dn; nw->dst_pin = dp;
    es->n++;
    bool ok = layouts_ok(st, es);
    es->n--;
    return ok;
}

static void edges_from_state(const RataAppState* st, EdgeSet* es) {
    es->n = 0;
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        if (!node_ok(st, wr->src_node) || !node_ok(st, wr->dst_node)) continue;
        es->e[es->n++] = *wr;
    }
}

bool rata_graph_can_connect(const RataAppState* st, int src_node, int src_pin, int dst_node, int dst_pin) {
    if (!node_ok(st, src_node) || !node_ok(st, dst_node)) return false;
    /* A variant's nodes reach the rest of the map only through its pins */
    if (st->nodes[src_node].variant != st->nodes[dst_node].variant) return false;
    return rata_graph_can_connect_any_scope(st, src_node, src_pin, dst_node, dst_pin);
}

bool rata_graph_can_connect_any_scope(const RataAppState* st, int src_node, int src_pin, int dst_node, int dst_pin) {
    if (!st) return false;
    EdgeSet es; /* ~8 KB on the stack: callable from any thread */
    edges_from_state(st, &es);
    return wire_fits(st, &es, src_node, src_pin, dst_node, dst_pin);
}

int rata_graph_prune_invalid(RataAppState* st) {
    if (!st) return 0;
    EdgeSet es;
    es.n = 0;
    int removed = 0;
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        if (wire_fits(st, &es, wr->src_node, wr->src_pin, wr->dst_node, wr->dst_pin)) {
            es.e[es.n++] = *wr;
        } else {
            wr->used = false;
            removed++;
        }
    }
    return removed;
}

/* ---------------------------------------------------------------------------------------------
   Queries
   --------------------------------------------------------------------------------------------- */

int rata_graph_topo_order(const RataNode* nodes, const RataWire* wires, int* out_order) {
    int  indeg[RATA_MAX_NODES];
    bool done[RATA_MAX_NODES];
    memset(indeg, 0, sizeof(indeg));
    memset(done, 0, sizeof(done));

    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
        const RataWire* wr = &wires[w];
        if (!wr->used) continue;
        if (wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES) continue;
        if (wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) continue;
        if (!nodes[wr->src_node].used || !nodes[wr->dst_node].used) continue;
        if (nodes[wr->dst_node].kind == RATA_NODE_BUS) continue;
        indeg[wr->dst_node]++;
    }

    int cnt = 0;
    bool progress = true;
    while (progress) {
        progress = false;
        for (int i = 0; i < RATA_MAX_NODES; ++i) {
            if (!nodes[i].used || done[i] || indeg[i] != 0) continue;
            done[i] = true;
            out_order[cnt++] = i;
            progress = true;
            for (int w = 0; w < RATA_MAX_WIRES; ++w) {
                const RataWire* wr = &wires[w];
                if (!wr->used || wr->src_node != i) continue;
                if (wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) continue;
                if (!nodes[wr->dst_node].used || nodes[wr->dst_node].kind == RATA_NODE_BUS) continue;
                indeg[wr->dst_node]--;
            }
        }
    }
    /* A cycle cannot be created through the UI; keep any leftover node processable anyway. */
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        if (nodes[i].used && !done[i]) out_order[cnt++] = i;
    }
    return cnt;
}

int rata_graph_video_upstream(const RataAppState* st, int src_node, int* out_procs, int max_procs, int* out_nprocs) {
    if (out_nprocs) *out_nprocs = 0;
    if (!st) return -1;
    EdgeSet es;
    edges_from_state(st, &es);
    return upstream_root(st, &es, src_node, out_procs, max_procs, out_nprocs);
}

int rata_graph_video_input(const RataAppState* st, int node) {
    if (!node_ok(st, node)) return -1;
    for (int w = 0; w < RATA_MAX_WIRES; ++w) {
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
        for (int w = 0; w < RATA_MAX_WIRES; ++w) {
            const RataWire* wr = &st->wires[w];
            if (!wr->used || wr->dst_node != export_node || !node_ok(st, wr->src_node)) continue;
            RataNodeKind sk = st->nodes[wr->src_node].kind;
            if (wr->dst_pin == 0 && sk == RATA_NODE_VIDEO_ENC && out_venc) add_unique_sorted(out_venc, &nv, max_each, wr->src_node);
            if (wr->dst_pin >= 1 && sk == RATA_NODE_AUDIO_ENC && out_aenc) add_unique_sorted(out_aenc, &na, max_each, wr->src_node);
        }
    }
    if (out_nv) *out_nv = nv;
    if (out_na) *out_na = na;
}
