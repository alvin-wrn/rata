#include "common/rata_arrange.h"
#include "common/rata_graph.h"
#include "common/rata_node.h"
#include "common/rata_room.h"
#include "common/rata_variant.h"

#include <windows.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

/* World units. The steps are the ones of the presets: 196 across, 104 down for a common node */
#define GAP_X        28.0     /* between nodes of a row */
#define GAP_Y        36.0     /* between rows (the note tab of a node fits in it) */
#define GAP_WIRE     16.0     /* between a wire that passes a row and what is beside it */
#define GAP_NET      96.0     /* between networks */
#define GAP_NOTE_X   52.0     /* a note beside its network */
#define GAP_NOTE_Y   36.0     /* a note over or under its network */
#define GAP_NOTES    16.0     /* between notes */
#define NOTE_NEAR    80.0     /* a note this near belongs to the network (less than GAP_NET: see attach_notes) */
#define CLEAR_MOST   75000.0  /* what a wire may bend the rest for a free way: the square of how far, over all edges */
#define HUB_WORTH    0.9      /* a node leaves its chain for the middle when that is left of the bends */
#define NOT_STRAIGHT 40000.0  /* what a wire that is not straight counts, in the same measure */
#define STRAIGHTEN   40.0     /* a wire that misses by less is made straight when possible */
#define MAP_ASPECT   1.6      /* width / height the networks are packed for */

#define MAX_N        RATA_MAX_NODES
#define MAX_E        (RATA_MAX_WIRES + RATA_MAX_PORT_WIRES)
#define SOLVE_OPS    200000   /* work limits: a count, not a time, so the result is always the same */
#define ORDER_OPS    300000
#define CLEAR_OPS    60000
#define SIDE_OPS     300000

/* ---------------------------------------------------------------------------------------------
   The map as a graph
   --------------------------------------------------------------------------------------------- */

/* All the wires between two nodes. up is the node of the higher row (for a wire that closes a
   loop, the one it goes back to). mid_*: where its pins are on average, from the left side;
   off_*: the pins of the wire that is made straight, the one that leaves the nodes best lined up. */
typedef struct Edge {
    int    up, dn;
    double mid_up, mid_dn;
    double off_up, off_dn;
    double left;         /* its first pin */
    double spread;       /* from the first pin to the last */
    int    n;            /* wires */
    bool   back;         /* goes up the map */
    bool   minor;        /* sidechain or an analyzer at the end of nothing: never bends the main path */
} Edge;

/* A wire as it is drawn: from the bottom of node s to the top of node d, pins from their left sides */
typedef struct Line {
    int    edge, s, d;
    double os, od;
} Line;

#define CURVE_N 32

/* The whole map, or one network of it: its nodes and edges numbered from 0 in the same order, so
   the work on a network doesn't depend on how much there is around it */
typedef struct Graph {
    const RataAppState* st;
    int    n;            /* nodes */
    const RataNode* nd[MAX_N];
    int    in0[MAX_N + 1], out0[MAX_N + 1], in_e[MAX_E], out_e[MAX_E];   /* a network: the edges that reach and leave a node */
    int    n_lines;
    Line   line[MAX_E];
    double curve[CURVE_N + 1];   /* how far across a wire is, by how far down */
    bool   in[MAX_N];    /* nodes to arrange */
    int    n_edges;
    Edge   e[MAX_E];
    int    net[MAX_N];
    int    n_nets;
} Graph;

/* An element of a row: a node, or a place where a longer wire passes */
typedef struct Elem {
    int    node;         /* -1: a wire passes */
    int    row;
    double w;
} Elem;

/* A piece of an edge between two rows */
typedef struct Seg {
    int    u, v;         /* elements, upper and lower */
    double ou, ov;       /* straight when these are one over the other */
    double mu, mv;       /* order of the pins */
    int    n;
    int    edge;
    double want;         /* how far v should miss u: not 0 in a wire that bends over several rows */
    double pull;
} Seg;

typedef struct Net {
    int     n_rows;
    int     ne, ns;
    int     widest;      /* elements of the fullest row */
    Elem*   el;
    Seg*    sg;
    int    *up0, *up;    /* pieces that reach element i from above: up[up0[i] .. up0[i + 1]) */
    int    *dn0, *dn;
    int    *row0;        /* row r is cells row0[r] .. row0[r + 1] */
    int    *cell, *pos;  /* element in a cell; cell of an element within its row */
    int    *tmp, *tree;
    double *key;
    long    ops;

    int    *aup, *adn;   /* the piece that is straight above / below an element, -1 */
    int    *blk;         /* elements joined by straight pieces move as one block */
    double *off;         /* element x from the x of its block */
    double *X;
    int     nb;
    int    *bel0, *bel;  /* elements of a block */
    int    *mark, *set;
    int     stamp;
    int     first[MAX_E], last[MAX_E];   /* pieces of an edge, one after the other; first -1: not of this network */
    double  x[MAX_N], y[MAX_N];      /* the result, per node */
} Net;

static bool is_source(RataNodeKind k) {
    return rata_node_is_audio_source(k) || k == RATA_NODE_SCREEN || k == RATA_NODE_VAR_IN;
}

static bool is_sink(RataNodeKind k) {
    return k == RATA_NODE_OUTPUT || rata_node_is_export(k) || k == RATA_NODE_VAR_OUT;
}

/* Where a pin is along the node's edge: the same as rata_canvas_get_pin_pos */
static double pin_x(const RataAppState* st, int node, bool is_in, int pin) {
    const RataNode* nd = &st->nodes[node];
    int nin = 0, nout = 0;
    rata_graph_pin_counts(st, node, &nin, &nout);
    int cnt = is_in ? nin : nout;
    double f = 0.50;
    if (cnt == 3 && ((is_in && rata_node_is_export(nd->kind)) || rata_variant_is_special(nd->kind))) {
        f = pin == 0 ? 0.16 : pin == 1 ? 0.68 : 0.86;
    } else if (is_in && pin == 2 && rata_node_has_sidechain(nd)) {
        f = 0.90;
    } else if (cnt > 1) {
        f = pin == 0 ? 0.34 : 0.66;
    }
    return (double)rata_pin_offset(nd, (float)f);
}

typedef struct Link { int sn, sp, dn, dp; } Link;

static int cmp_link(const void* pa, const void* pb) {
    const Link* a = (const Link*)pa;
    const Link* b = (const Link*)pb;
    if (a->sn != b->sn) return a->sn < b->sn ? -1 : 1;
    if (a->dn != b->dn) return a->dn < b->dn ? -1 : 1;
    if (a->sp != b->sp) return a->sp < b->sp ? -1 : 1;
    if (a->dp != b->dp) return a->dp < b->dp ? -1 : 1;
    return 0;
}

static int add_link(const Graph* g, Link* l, int n, int sn, int sp, int dn, int dp) {
    if (sn < 0 || dn < 0 || sn >= MAX_N || dn >= MAX_N || sn == dn || !g->in[sn] || !g->in[dn]) return n;
    l[n] = (Link){ sn, sp, dn, dp };
    return n + 1;
}

/* Depth first from the sources: a wire back to a node of the present path closes a loop */
static void mark_back(Graph* g, int n, uint8_t* seen) {
    seen[n] = 1;
    for (int i = 0; i < g->n_edges; ++i) {
        Edge* e = &g->e[i];
        if (e->up != n) continue;
        if (seen[e->dn] == 1) e->back = true;
        else if (!seen[e->dn]) mark_back(g, e->dn, seen);
    }
    seen[n] = 2;
}

static void build_graph(Graph* g) {
    const RataAppState* st = g->st;
    Link l[MAX_E];
    int nl = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (wr->used && !wr->derived) nl = add_link(g, l, nl, wr->src_node, wr->src_pin, wr->dst_node, wr->dst_pin);
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        int sn, sp, dn, dp;
        if (!st->pwires[i].parked && rata_variant_pwire_ends(st, i, &sn, &sp, &dn, &dp)) nl = add_link(g, l, nl, sn, sp, dn, dp);
    }
    qsort(l, (size_t)nl, sizeof(l[0]), cmp_link);   /* the slots the wires are in don't matter */

    int outs[MAX_N] = { 0 }, ins[MAX_N] = { 0 };
    for (int i = 0; i < nl; ) {
        Edge* e = &g->e[g->n_edges++];
        memset(e, 0, sizeof(*e));
        e->up = l[i].sn;
        e->dn = l[i].dn;
        double best = 1e9, wu = 0.5 * st->nodes[e->up].w, wd = 0.5 * st->nodes[e->dn].w, u0 = 1e9, u1 = -1e9, d0 = 1e9, d1 = -1e9;
        bool side = rata_node_has_sidechain(&st->nodes[e->dn]);
        for (; i < nl && l[i].sn == e->up && l[i].dn == e->dn; ++i) {
            double u = pin_x(st, e->up, false, l[i].sp), d = pin_x(st, e->dn, true, l[i].dp);
            double miss = fabs((u - wu) - (d - wd));
            if (miss < best - 0.01) { best = miss; e->off_up = u; e->off_dn = d; }
            g->line[g->n_lines++] = (Line){ g->n_edges - 1, e->up, e->dn, u, d };
            e->mid_up += u; e->mid_dn += d; e->n++;
            u0 = fmin(u0, u); u1 = fmax(u1, u); d0 = fmin(d0, d); d1 = fmax(d1, d);
            if (l[i].dp != 2) side = false;
        }
        e->mid_up /= e->n;
        e->mid_dn /= e->n;
        e->left = u0;
        e->spread = fmax(u1 - u0, d1 - d0);
        e->minor  = side;
        outs[e->up]++;
        ins[e->dn]++;
    }
    for (int i = 0; i < g->n_edges; ++i) {
        Edge* e = &g->e[i];
        if (outs[e->dn] == 0 && outs[e->up] > 1 && rata_node_is_analyzer(&st->nodes[e->dn])) e->minor = true;
    }

    /* Networks */
    for (int i = 0; i < rata_top.nodes; ++i) g->net[i] = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!g->in[i] || g->net[i] >= 0) continue;
        int stack[MAX_N], sp = 0;
        stack[sp++] = i;
        g->net[i] = g->n_nets;
        while (sp > 0) {
            int n = stack[--sp];
            for (int k = 0; k < g->n_edges; ++k) {
                int o = g->e[k].up == n ? g->e[k].dn : g->e[k].dn == n ? g->e[k].up : -1;
                if (o >= 0 && g->net[o] < 0) { g->net[o] = g->n_nets; stack[sp++] = o; }
            }
        }
        g->n_nets++;
    }

    /* Loops: entered from a source when one leads there, else from a bus (it is what lets them exist) */
    uint8_t seen[MAX_N] = { 0 };
    for (int pass = 0; pass < 3; ++pass) {
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (!g->in[i] || seen[i]) continue;
            if (pass == 0 && ins[i] > 0) continue;
            if (pass == 1 && st->nodes[i].kind != RATA_NODE_BUS) continue;
            mark_back(g, i, seen);
        }
    }
    for (int i = 0; i < g->n_edges; ++i) {
        Edge* e = &g->e[i];
        if (!e->back) continue;
        int    t = e->up;      e->up = e->dn;         e->dn = t;
        double o = e->off_up;  e->off_up = e->off_dn; e->off_dn = o;
        double m = e->mid_up;  e->mid_up = e->mid_dn; e->mid_dn = m;
        e->minor = true;
    }
}

/* ---------------------------------------------------------------------------------------------
   Rows
   --------------------------------------------------------------------------------------------- */

/* Sources on row 0, sinks on the last; the others as low as their wires let them, then up where
   that makes the wires shorter. Returns the number of rows. */
static int assign_rows(const Graph* g, int net, int* row) {
    int depth[MAX_N], last = 0;
    bool fixed[MAX_N] = { false };
    for (int i = 0; i < g->n; ++i) depth[i] = 0;
    for (int pass = 0; pass < g->n; ++pass) {
        bool any = false;
        for (int k = 0; k < g->n_edges; ++k) {
            const Edge* e = &g->e[k];
            if (g->net[e->up] == net && depth[e->dn] < depth[e->up] + 1) { depth[e->dn] = depth[e->up] + 1; any = true; }
        }
        if (!any) break;
    }
    for (int i = 0; i < g->n; ++i) if (g->net[i] == net && depth[i] > last) last = depth[i];

    bool has_up[MAX_N] = { false }, has_dn[MAX_N] = { false };
    for (int k = 0; k < g->n_edges; ++k) { has_dn[g->e[k].up] = true; has_up[g->e[k].dn] = true; }
    for (int i = 0; i < g->n; ++i) {
        row[i] = last;
        if (g->net[i] != net) continue;
        if (is_source(g->nd[i]->kind) && !has_up[i]) fixed[i] = true;
        if (is_sink(g->nd[i]->kind) && !has_dn[i])   fixed[i] = true;
    }
    for (int pass = 0; pass < g->n; ++pass) {
        bool any = false;
        for (int k = 0; k < g->n_edges; ++k) {
            const Edge* e = &g->e[k];
            if (g->net[e->up] == net && row[e->up] > row[e->dn] - 1) { row[e->up] = row[e->dn] - 1; any = true; }
        }
        if (!any) break;
    }
    for (int i = 0; i < g->n; ++i) if (fixed[i] && !has_up[i]) row[i] = 0;

    /* A node goes up with the ones right over it, while the wires get shorter in total */
    bool in[MAX_N] = { false };
    int  set[MAX_N];
    for (int pass = 0; pass < 4 * g->n; ++pass) {
        bool any = false;
        for (int i = 0; i < g->n; ++i) {
            if (g->net[i] != net || fixed[i]) continue;
            int  n_set = 0, gain = 0;
            bool ok = true;
            in[i] = true;
            set[n_set++] = i;
            for (int a = 0; a < n_set && ok; ++a) {
                int n = set[a];
                if (row[n] == 0 || fixed[n]) { ok = false; break; }
                for (int k = g->in0[n]; k < g->in0[n + 1]; ++k) {
                    int u = g->e[g->in_e[k]].up;
                    if (row[u] == row[n] - 1 && !in[u]) { in[u] = true; set[n_set++] = u; }
                }
            }
            /* as long either way: a processor stays with its source, an encoder with its export */
            bool with_src = true;
            for (int a = 0; a < n_set && ok; ++a) {
                int n = set[a];
                for (int k = g->in0[n]; k < g->in0[n + 1]; ++k)   if (!in[g->e[g->in_e[k]].up])  gain++;
                for (int k = g->out0[n]; k < g->out0[n + 1]; ++k) if (!in[g->e[g->out_e[k]].dn]) gain--;
                if (g->nd[n]->kind != RATA_NODE_AUDIO_PROC && g->nd[n]->kind != RATA_NODE_VIDEO_PROC) with_src = false;
            }
            bool up = ok && gain >= 0 && (gain > 0 || with_src);
            for (int a = 0; a < n_set; ++a) {
                if (up) row[set[a]]--;
                in[set[a]] = false;
            }
            any = any || up;
        }
        if (!any) break;
    }

    /* Rows nobody is left on */
    int map[MAX_N + 1] = { 0 }, n_rows = 0;
    for (int i = 0; i < g->n; ++i) if (g->net[i] == net) map[row[i]] = 1;
    for (int r = 0; r <= last; ++r) { int used = map[r]; map[r] = n_rows; n_rows += used; }
    for (int i = 0; i < g->n; ++i) if (g->net[i] == net) row[i] = map[row[i]];
    return n_rows;
}

/* ---------------------------------------------------------------------------------------------
   Elements
   --------------------------------------------------------------------------------------------- */

static void net_free(Net* t) {
    if (!t) return;
    free(t->el);  free(t->sg);  free(t->up0); free(t->up);  free(t->dn0);  free(t->dn);  free(t->row0);
    free(t->cell); free(t->pos); free(t->tmp); free(t->tree); free(t->key); free(t->aup);  free(t->adn);
    free(t->blk); free(t->off); free(t->X);   free(t->bel0); free(t->bel); free(t->mark); free(t->set);
    free(t);
}

static Net* net_build(const Graph* g, int net) {
    int row[MAX_N], id[MAX_N];
    Net* t = (Net*)calloc(1, sizeof(*t));
    if (!t) return NULL;
    t->n_rows = assign_rows(g, net, row);
    for (int i = 0; i < g->n; ++i) if (g->net[i] == net) t->ne++;
    for (int k = 0; k < g->n_edges; ++k) {
        const Edge* e = &g->e[k];
        if (g->net[e->up] != net) continue;
        t->ns += row[e->dn] - row[e->up];
        t->ne += row[e->dn] - row[e->up] - 1;
    }
    size_t ne = (size_t)t->ne + 1, ns = (size_t)t->ns + 1;
    #define NEW(p, n) ((p) = calloc((n), sizeof(*(p))))
    if (!NEW(t->el, ne) || !NEW(t->sg, ns) || !NEW(t->up0, ne) || !NEW(t->up, ns) || !NEW(t->dn0, ne) || !NEW(t->dn, ns) ||
        !NEW(t->row0, (size_t)t->n_rows + 1) || !NEW(t->cell, ne) || !NEW(t->pos, ne) || !NEW(t->tmp, 2 * (ne + ns)) || !NEW(t->tree, 8 * ne + 1) ||
        !NEW(t->key, ne) || !NEW(t->aup, ne) || !NEW(t->adn, ne) || !NEW(t->blk, ne) || !NEW(t->off, ne) || !NEW(t->X, ne) ||
        !NEW(t->bel0, ne + 1) || !NEW(t->bel, ne) || !NEW(t->mark, ne) || !NEW(t->set, ne)) {
        net_free(t);
        return NULL;
    }
    #undef NEW

    int ne_ = 0, ns_ = 0;
    for (int k = 0; k < g->n_edges; ++k) t->first[k] = t->last[k] = -1;
    for (int i = 0; i < g->n; ++i) {
        if (g->net[i] != net) continue;
        id[i] = ne_;
        t->el[ne_++] = (Elem){ i, row[i], (double)g->nd[i]->w };
    }
    for (int k = 0; k < g->n_edges; ++k) {
        const Edge* e = &g->e[k];
        if (g->net[e->up] != net) continue;
        int    u  = id[e->up];
        t->first[k] = ns_;
        double ou = e->off_up, mu = e->mid_up;
        for (int r = row[e->up] + 1; r <= row[e->dn]; ++r) {
            int    v  = id[e->dn];
            double ov = e->off_dn, mv = e->mid_dn;
            if (r < row[e->dn]) {
                v  = ne_;
                ov = e->back ? 0.5 * e->spread : fmin(e->spread, e->off_up - e->left);
                mv = 0.0;
                t->el[ne_++] = (Elem){ -1, r, e->spread };
            }
            t->sg[ns_++] = (Seg){ u, v, ou, ov, mu, mv, e->n, k, 0.0, 1.0 };
            u = v; ou = ov; mu = mv;
        }
        t->last[k] = ns_ - 1;
    }
    for (int s = 0; s < t->ns; ++s) { t->dn0[t->sg[s].u + 1]++; t->up0[t->sg[s].v + 1]++; }
    for (int i = 0; i < t->ne; ++i) { t->dn0[i + 1] += t->dn0[i]; t->up0[i + 1] += t->up0[i]; }
    int* nd = t->tmp;
    int* nu = t->tmp + ne;
    for (int i = 0; i < t->ne; ++i) { nd[i] = t->dn0[i]; nu[i] = t->up0[i]; }
    for (int s = 0; s < t->ns; ++s) { t->dn[nd[t->sg[s].u]++] = s; t->up[nu[t->sg[s].v]++] = s; }
    for (int i = 0; i < t->ne; ++i) {
        for (int a = t->dn0[i] + 1; a < t->dn0[i + 1]; ++a) {   /* from the left pin to the right */
            int s = t->dn[a], b = a;
            while (b > t->dn0[i] && t->sg[t->dn[b - 1]].mu > t->sg[s].mu) { t->dn[b] = t->dn[b - 1]; --b; }
            t->dn[b] = s;
        }
        t->row0[t->el[i].row + 1]++;
    }
    for (int r = 0; r < t->n_rows; ++r) {
        if (t->row0[r + 1] > t->widest) t->widest = t->row0[r + 1];
        t->row0[r + 1] += t->row0[r];
    }
    return t;
}

/* ---------------------------------------------------------------------------------------------
   Order within the rows: few crossings
   --------------------------------------------------------------------------------------------- */

/* Order of the far ends of two pieces (side: -1 above, +1 below), by node and then by pin */
static int cmp_far(const Net* t, const Seg* a, const Seg* b, int side) {
    int    pa = t->pos[side < 0 ? a->u : a->v], pb = t->pos[side < 0 ? b->u : b->v];
    double oa = side < 0 ? a->mu : a->mv, ob = side < 0 ? b->mu : b->mv;
    if (pa != pb) return pa < pb ? -1 : 1;
    return oa < ob - 0.5 ? -1 : oa > ob + 0.5 ? 1 : 0;
}

/* Crossings of the wires of two elements of a row with a left of b, minus those with b left of a */
static long cross_diff(Net* t, int a, int b, int side) {
    long d = 0;
    const int* l0 = side < 0 ? t->up0 : t->dn0;
    const int* l  = side < 0 ? t->up  : t->dn;
    for (int i = l0[a]; i < l0[a + 1]; ++i) {
        for (int j = l0[b]; j < l0[b + 1]; ++j) {
            const Seg* sa = &t->sg[l[i]];
            const Seg* sb = &t->sg[l[j]];
            d += (long)cmp_far(t, sa, sb, side) * sa->n * sb->n;
        }
    }
    t->ops += 1 + (long)(l0[a + 1] - l0[a]) * (l0[b + 1] - l0[b]);
    return d;
}

/* Where a piece reaches the row below: cell and, within a node, the place of the pins */
static int low_key(const Net* t, const Seg* s) {
    int p = (int)(s->mv * 8.0 / (t->el[s->v].w + 1.0));
    return t->pos[s->v] * 8 + (p < 0 ? 0 : p > 7 ? 7 : p);
}

static long count_crossings(Net* t) {
    long c = 0;
    for (int r = 0; r + 1 < t->n_rows; ++r) {
        /* The pieces from row r by their upper end; each crosses the ones before it that end
           further right (sums by place in a binary indexed tree) */
        int  m = 8 * (t->row0[r + 2] - t->row0[r + 1]), seen = 0;
        int* sum = t->tree;
        memset(sum, 0, ((size_t)m + 1) * sizeof(int));
        for (int k = t->row0[r]; k < t->row0[r + 1]; ++k) {
            int e = t->cell[k];
            for (int i = t->dn0[e]; i < t->dn0[e + 1]; ) {
                int z = i;   /* pieces from the same pins (sorted by net_build) don't cross */
                for (; z < t->dn0[e + 1] && t->sg[t->dn[z]].mu <= t->sg[t->dn[i]].mu + 0.5; ++z) {
                    const Seg* s = &t->sg[t->dn[z]];
                    long q = 0;
                    for (int j = low_key(t, s) + 1; j > 0; j -= j & -j) q += sum[j];
                    c += (seen - q) * s->n;
                }
                for (; i < z; ++i) {
                    const Seg* s = &t->sg[t->dn[i]];
                    for (int j = low_key(t, s) + 1; j <= m; j += j & -j) sum[j] += s->n;
                    seen += s->n;
                    t->ops += 8;
                }
            }
        }
    }
    return c;
}
static void put(Net* t, int row, int k, int e) {
    t->cell[t->row0[row] + k] = e;
    t->pos[e] = k;
}

/* Neighbours trade places while that removes crossings. keep: nodes never pass other nodes */
static void exchange(Net* t, bool keep) {
    for (int pass = 0; pass < 24 && t->ops < ORDER_OPS; ++pass) {
        bool any = false;
        for (int r = 0; r < t->n_rows; ++r) {
            int n = t->row0[r + 1] - t->row0[r];
            for (int k = 0; k + 1 < n; ++k) {
                int a = t->cell[t->row0[r] + k], b = t->cell[t->row0[r] + k + 1];
                if (keep && t->el[a].node >= 0 && t->el[b].node >= 0) continue;
                if (cross_diff(t, a, b, -1) + cross_diff(t, a, b, +1) <= 0) continue;
                put(t, r, k, b);
                put(t, r, k + 1, a);
                any = true;
            }
        }
        if (!any) break;
    }
}

/* Mean place of the neighbours of an element on one side, -1 when there are none */
static double mean_far(const Net* t, int e, int side) {
    const int* l0 = side < 0 ? t->up0 : t->dn0;
    const int* l  = side < 0 ? t->up  : t->dn;
    double s = 0.0;
    int    n = 0;
    for (int i = l0[e]; i < l0[e + 1]; ++i) {
        const Seg* g = &t->sg[l[i]];
        int o = side < 0 ? g->u : g->v;
        s += g->n * (t->pos[o] + (side < 0 ? g->mu : g->mv) / (t->el[o].w + 1.0));
        n += g->n;
    }
    return n ? s / n : -1.0;
}

/* Sorts a row by its neighbours on one side; elements without any keep their cell */
static void sort_row(Net* t, int r, int side, bool flip) {
    int  n = t->row0[r + 1] - t->row0[r], m = 0;
    int* c = t->cell + t->row0[r];
    int* s = t->tmp;
    for (int k = 0; k < n; ++k) {
        int e = c[k];
        t->key[e] = mean_far(t, e, side);
        if (t->key[e] < 0.0) continue;
        int j = m++;
        while (j > 0 && (t->key[s[j - 1]] > t->key[e] + 1e-9 || (flip && t->key[s[j - 1]] > t->key[e] - 1e-9))) { s[j] = s[j - 1]; --j; t->ops++; }
        s[j] = e;
    }
    t->ops += n;
    for (int k = 0, j = 0; k < n; ++k) if (t->key[c[k]] >= 0.0) put(t, r, k, s[j++]);
}

/* Wires that pass get their place between the nodes of each row, whose order is given (rank):
   the best merge of both, going down or going up, and then neighbours trade places. What this
   gives depends on rank alone. */
static long order_wires_from(Net* t, const int* rank, int side) {
    for (int q = 0; q < t->n_rows; ++q) {
        int r = side < 0 ? q : t->n_rows - 1 - q;
        int n = t->row0[r + 1] - t->row0[r], na = 0, nw = 0;
        int* a = t->tmp;                 /* nodes */
        int* w = t->tmp + n;             /* wires, in the order they come */
        for (int i = 0; i < t->ne; ++i) {
            if (t->el[i].row != r) continue;
            if (t->el[i].node >= 0) {
                int j = na++;
                while (j > 0 && rank[a[j - 1]] > rank[i]) { a[j] = a[j - 1]; --j; }
                a[j] = i;
            } else {
                t->key[i] = q > 0 ? mean_far(t, i, side) : 0.0;
                int j = nw++;
                while (j > 0 && t->key[w[j - 1]] > t->key[i]) { w[j] = w[j - 1]; --j; }
                w[j] = i;
            }
        }
        t->ops += t->ne + nw;
        /* Every wire goes to the gap with the fewest crossings, not left of the wire before it */
        int from = 0, k = 0, done = 0;
        for (int i = 0; i < nw; ++i) {
            long c = 0, best = 0;
            int  at = from;
            for (int j = from; j < na; ++j) {
                c += cross_diff(t, a[j], w[i], side);
                if (c < best) { best = c; at = j + 1; }
            }
            from = at;
            while (done < at) put(t, r, k++, a[done++]);
            put(t, r, k++, w[i]);
        }
        while (done < na) put(t, r, k++, a[done++]);
    }
    exchange(t, true);
    return count_crossings(t);
}

static long order_wires(Net* t, const int* rank, int* keep) {
    long a = order_wires_from(t, rank, -1);
    if (a == 0) return a;
    memcpy(keep, t->cell, (size_t)t->ne * sizeof(int));
    long b = order_wires_from(t, rank, +1);
    if (b < a) return b;
    memcpy(t->cell, keep, (size_t)t->ne * sizeof(int));
    for (int r = 0; r < t->n_rows; ++r) for (int k = t->row0[r]; k < t->row0[r + 1]; ++k) t->pos[t->cell[k]] = k - t->row0[r];
    return a;
}

/* Sweeps down and up from the present order; the best order seen goes to best (node ranks) */
static void sweeps(Net* t, int* best, long* best_c) {
    int still = 0;
    for (int it = 0; it < 12 && still < 4 && *best_c > 0 && t->ops < ORDER_OPS; ++it) {
        bool flip = (it & 2) != 0;
        if (it & 1) for (int r = t->n_rows - 2; r >= 0; --r) sort_row(t, r, +1, flip);
        else        for (int r = 1; r < t->n_rows; ++r)      sort_row(t, r, -1, flip);
        if (it & 1) exchange(t, false);
        long c = count_crossings(t);
        still++;
        if (c < *best_c) {
            *best_c = c;
            still = 0;
            memcpy(best, t->pos, (size_t)t->ne * sizeof(int));
        }
    }
}

/* The nodes keep the left to right order they have on the map unless another has fewer crossings.
   Each step starts from the order alone and only a clearly better one is taken, so an arranged
   network is where the search ends and stays as it is. */
static bool order_net(const Graph* g, Net* t) {
    size_t n = (size_t)t->ne;
    int* mem = (int*)malloc((4 * n + 1) * sizeof(int));
    if (!mem) return false;
    int *rank = mem, *try_ = mem + n, *best = mem + 2 * n, *keep = mem + 3 * n;
    int idx[MAX_N], m = 0;
    for (int i = 0; i < t->ne; ++i) {
        rank[i] = 0;
        if (t->el[i].node < 0) continue;
        const RataNode* a = g->nd[t->el[i].node];
        int j = m++;
        while (j > 0) {
            const RataNode* b = g->nd[t->el[idx[j - 1]].node];
            float ca = a->x + 0.5f * a->w, cb = b->x + 0.5f * b->w;
            if (cb < ca || (cb == ca && b->y <= a->y)) break;
            idx[j] = idx[j - 1];
            --j;
        }
        idx[j] = i;
    }
    for (int k = 0; k < m; ++k) rank[idx[k]] = k;

    t->ops = 0;
    long cur = order_wires(t, rank, keep);
    int  starts = t->ne < 200 ? 12 : t->ne < 300 ? 4 : 2;
    for (int step = 0; step < 32 && cur > 0; ++step) {
        bool better = false;
        long worth  = 1 + cur / (t->ne < 300 ? 40 : 15);   /* in a tangle a few less are not worth moving everything */
        for (int start = 0; start < starts && !better; ++start) {
            /* From the present order, then from the order of the node slots, then from shuffled ones */
            t->ops = 0;
            for (int i = 0; i < t->ne; ++i) try_[i] = start == 0 ? rank[i] : start == 1 ? i : (int)((((uint32_t)(i + 1) * 2654435761u) ^ ((uint32_t)start * 40503u << 8)) * 2246822519u >> 12);
            long c = order_wires(t, try_, keep);
            memcpy(best, t->pos, n * sizeof(int));
            if (start == 0) c = cur;
            sweeps(t, best, &c);
            if (c > cur - worth) continue;
            t->ops = 0;
            c = order_wires(t, best, keep);
            if (c > cur - worth) continue;
            cur = c;
            memcpy(rank, t->pos, n * sizeof(int));
            better = true;
        }
        if (!better) break;
    }
    t->ops = 0;
    order_wires(t, rank, keep);
    free(mem);
    return true;
}

/* ---------------------------------------------------------------------------------------------
   Places within the rows: straight chains, the rest centered
   --------------------------------------------------------------------------------------------- */

static double elem_gap(const Net* t, int a, int b) {
    return t->el[a].node >= 0 && t->el[b].node >= 0 ? GAP_X : GAP_WIRE;
}

/* Makes a piece straight: one above and one below per element, never across another straight one */
static bool straighten(Net* t, int s) {
    const Seg* g = &t->sg[s];
    if (t->adn[g->u] >= 0 || t->aup[g->v] >= 0) return false;
    int r = t->el[g->u].row;
    for (int k = t->row0[r]; k < t->row0[r + 1]; ++k) {
        int a = t->adn[t->cell[k]];
        if (a < 0) continue;
        if ((t->pos[t->sg[a].u] < t->pos[g->u]) != (t->pos[t->sg[a].v] < t->pos[g->v])) return false;
    }
    t->adn[g->u] = s;
    t->aup[g->v] = s;
    return true;
}

/* All the pieces of an edge or none: the map draws a wire from end to end, not by the places kept for it */
static bool straighten_edge(Net* t, int k) {
    int s = t->first[k];
    while (s <= t->last[k] && straighten(t, s)) ++s;
    if (s > t->last[k]) return true;
    while (--s >= t->first[k]) { t->adn[t->sg[s].u] = -1; t->aup[t->sg[s].v] = -1; }
    return false;
}

/* A node a loop goes back from stands half a node to the side, or the wire would hide behind the chain */
static double loop_shift(const Graph* g, const Net* t, int k) {
    if (g->e[k].back) return 0.0;
    int v = t->sg[t->last[k]].v;
    for (int i = t->up0[v]; i < t->up0[v + 1]; ++i) if (g->e[t->sg[t->up[i]].edge].back) return 0.5 * t->el[v].w;
    return 0.0;
}

static double seg_miss(const Net* t, const Seg* s) {
    return (t->X[t->blk[s->v]] + t->off[s->v] + s->ov) - (t->X[t->blk[s->u]] + t->off[s->u] + s->ou);
}

/* From the first node of an edge to the last */
static double edge_miss(const Net* t, int k) {
    const Seg *a = &t->sg[t->first[k]], *b = &t->sg[t->last[k]];
    return (t->X[t->blk[b->v]] + t->off[b->v] + b->ov) - (t->X[t->blk[a->u]] + t->off[a->u] + a->ou);
}

/* Strongest at the full rows, where there is the least room: the rest is centered on them */
static double edge_pull(const Graph* g, const Net* t, int k) {
    int    a = t->el[t->sg[t->first[k]].u].row, b = t->el[t->sg[t->last[k]].v].row;
    double q = (double)(t->row0[a + 1] - t->row0[a]), r = (double)(t->row0[b + 1] - t->row0[b]);
    q = fmax(q, r) / t->widest;
    return (g->e[k].back ? 0.02 : g->e[k].minor ? 0.15 : 1.0) * fmax(0.05, q * q);
}

/* The places kept for a wire that bends stand in line at first (rigid: few things to move, soon
   settled); then they follow the curve the map draws, an S from pin to pin */
static void bend(const Graph* g, Net* t, bool rigid) {
    for (int k = 0; k < g->n_edges; ++k) {
        if (t->first[k] < 0) continue;
        int    n = t->last[k] - t->first[k] + 1;
        double d = n > 1 ? edge_miss(t, k) : 0.0, at = 0.0;
        for (int i = 0; i < n; ++i) {
            Seg*   s = &t->sg[t->first[k] + i];
            double q = (double)(i + 1) / n, to = rigid ? 0.5 * d * (i < n - 1 ? 1.0 : 2.0) : d * q * q * (3.0 - 2.0 * q);
            s->want = n > 1 ? to - at : loop_shift(g, t, k);
            s->pull = n > 1 ? (rigid ? 0.5 : 2.0) : edge_pull(g, t, k);
            at = to;
        }
    }
}

/* Free room between two elements side by side (b right of a) */
static double room(const Net* t, int a, int b) {
    return (t->X[t->blk[b]] + t->off[b]) - (t->X[t->blk[a]] + t->off[a] + t->el[a].w + elem_gap(t, a, b));
}

static int beside(const Net* t, int e, int dir) {
    int r = t->el[e].row, k = t->pos[e] + dir;
    return k < 0 || k >= t->row0[r + 1] - t->row0[r] ? -1 : t->cell[t->row0[r] + k];
}

static void make_blocks(Net* t) {
    t->nb = 0;
    int k = 0;
    for (int i = 0; i < t->ne; ++i) {
        if (t->aup[i] >= 0) continue;
        t->bel0[t->nb] = k;
        double off = 0.0;
        for (int e = i; ; ) {
            t->blk[e] = t->nb;
            t->off[e] = off;
            t->bel[k++] = e;
            int s = t->adn[e];
            if (s < 0) break;
            off += t->sg[s].ou - t->sg[s].ov;
            e = t->sg[s].v;
        }
        t->nb++;
    }
    t->bel0[t->nb] = k;
}

/* Pushes blocks right until everything has its gap. whole: only whole steps */
static void push_right(Net* t, bool whole) {
    for (int pass = 0; pass <= t->nb; ++pass) {
        bool any = false;
        for (int r = 0; r < t->n_rows; ++r) {
            for (int k = t->row0[r]; k + 1 < t->row0[r + 1]; ++k) {
                int a = t->cell[k], b = t->cell[k + 1];
                double m = room(t, a, b);
                if (m >= -1e-7) continue;
                t->X[t->blk[b]] += whole ? ceil(-m - 1e-7) : -m;
                any = true;
            }
        }
        t->ops += t->ne;
        if (!any) break;
    }
}

/* Moves a block (with the ones it touches on that side; dir 0: with all it touches) to where its
   wires pull the least. Returns how far it went. */
static double relax(const Graph* g, Net* t, int b, int dir, double step) {
    int n = 0;
    t->stamp++;
    t->mark[b] = t->stamp;
    t->set[n++] = b;
    double free_l = 1e30, free_r = 1e30, W = 0.0, P = 0.0;
    for (int i = 0; i < n; ++i) {
        for (int k = t->bel0[t->set[i]]; k < t->bel0[t->set[i] + 1]; ++k) {
            for (int side = -1; side <= 1; side += 2) {
                if (dir == -side) continue;
                int e = t->bel[k], o = beside(t, e, side);
                if (o < 0 || t->mark[t->blk[o]] == t->stamp) continue;
                if ((side > 0 ? room(t, e, o) : room(t, o, e)) < 1e-6) { t->mark[t->blk[o]] = t->stamp; t->set[n++] = t->blk[o]; }
            }
        }
    }
    for (int i = 0; i < n; ++i) {
        for (int k = t->bel0[t->set[i]]; k < t->bel0[t->set[i] + 1]; ++k) {
            int e = t->bel[k], l = beside(t, e, -1), r = beside(t, e, +1);
            if (l >= 0 && t->mark[t->blk[l]] != t->stamp) free_l = fmin(free_l, room(t, l, e));
            if (r >= 0 && t->mark[t->blk[r]] != t->stamp) free_r = fmin(free_r, room(t, e, r));
            for (int j = t->up0[e]; j < t->up0[e + 1]; ++j) {
                const Seg* s = &t->sg[t->up[j]];
                if (t->mark[t->blk[s->u]] == t->stamp) continue;
                W += s->pull; P -= s->pull * (seg_miss(t, s) - s->want);
                int a = t->blk[t->sg[t->first[s->edge]].u];
                if (t->el[s->u].node < 0 && t->el[e].node >= 0 && t->mark[a] != t->stamp) {
                    double w = edge_pull(g, t, s->edge);
                    W += w; P -= w * (edge_miss(t, s->edge) - loop_shift(g, t, s->edge));
                }
            }
            for (int j = t->dn0[e]; j < t->dn0[e + 1]; ++j) {
                const Seg* s = &t->sg[t->dn[j]];
                if (t->mark[t->blk[s->v]] == t->stamp) continue;
                W += s->pull; P += s->pull * (seg_miss(t, s) - s->want);
                int b_ = t->blk[t->sg[t->last[s->edge]].v];
                if (t->el[s->v].node < 0 && t->el[e].node >= 0 && t->mark[b_] != t->stamp) {
                    double w = edge_pull(g, t, s->edge);
                    W += w; P += w * (edge_miss(t, s->edge) - loop_shift(g, t, s->edge));
                }
            }
            t->ops += 4 + t->up0[e + 1] - t->up0[e] + t->dn0[e + 1] - t->dn0[e];
        }
    }
    if (W <= 0.0) return 0.0;
    double d = step * P / W;
    if (dir > 0 && d < 0.0) d = 0.0;
    if (dir < 0 && d > 0.0) d = 0.0;
    d = fmax(-fmax(free_l, 0.0), fmin(fmax(free_r, 0.0), d));
    if (fabs(d) < 1e-4) return 0.0;
    for (int i = 0; i < n; ++i) t->X[t->set[i]] += d;
    return fabs(d);
}

static void solve(const Graph* g, Net* t, bool rigid, long ops) {
    for (int it = 0; it < 100 && t->ops < ops; ++it) {
        double most = 0.0, step = it < 40 ? 1.5 : 1.0;   /* further than needed at first: it settles sooner */
        bend(g, t, rigid);
        for (int k = 0; k < t->nb && t->ops < ops; ++k) {
            int b = (it & 1) ? t->nb - 1 - k : k;
            most = fmax(most, relax(g, t, b, -1, step));
            most = fmax(most, relax(g, t, b, +1, step));
            most = fmax(most, relax(g, t, b, 0, step));
        }
        if (most < 0.1) break;
    }
}

/* The passing places of every bent wire in one line, where no straight wire is in the way; and apart again */
static void line_up(const Graph* g, Net* t) {
    for (int k = 0; k < g->n_edges; ++k) {
        for (int s = t->first[k] + 1; t->first[k] >= 0 && s < t->last[k]; ++s) straighten(t, s);
    }
}

static bool loose_bends(Net* t, int n_edges) {
    bool any = false;
    for (int k = 0; k < n_edges; ++k) {
        if (t->first[k] < 0 || t->last[k] == t->first[k] || t->adn[t->sg[t->first[k]].u] == t->first[k]) continue;
        for (int s = t->first[k] + 1; s < t->last[k]; ++s) {
            if (t->adn[t->sg[s].u] == s) t->adn[t->sg[s].u] = t->aup[t->sg[s].v] = -1;
        }
        any = true;
    }
    return any;
}

/* New blocks after a change of what is straight, from where everything is */
static void rebuild(Net* t) {
    for (int i = 0; i < t->ne; ++i) t->key[i] = t->X[t->blk[i]] + t->off[i];
    make_blocks(t);
    for (int b = 0; b < t->nb; ++b) t->X[b] = t->key[t->bel[t->bel0[b]]];
    push_right(t, false);
}

static void place_net(const Graph* g, Net* t) {
    int in[MAX_N] = { 0 }, out[MAX_N] = { 0 };
    for (int k = 0; k < g->n_edges; ++k) if (!g->e[k].minor) { out[g->e[k].up]++; in[g->e[k].dn]++; }
    for (int i = 0; i < t->ne; ++i) t->aup[i] = t->adn[i] = -1;

    /* Straight from the start: chains, then the wires that pass rows, the longest first */
    for (int k = 0; k < g->n_edges; ++k) {
        const Edge* e = &g->e[k];
        if (t->first[k] >= 0 && !e->minor && out[e->up] == 1 && in[e->dn] == 1 && loop_shift(g, t, k) == 0.0) straighten_edge(t, k);
    }
    for (int len = t->n_rows; len > 1; --len) {
        for (int k = 0; k < g->n_edges; ++k) {
            if (t->first[k] < 0 || t->last[k] - t->first[k] + 1 != len || g->e[k].minor || loop_shift(g, t, k) != 0.0) continue;
            if (t->adn[t->sg[t->first[k]].u] < 0) straighten_edge(t, k);
        }
    }
    line_up(g, t);
    make_blocks(t);
    for (int b = 0; b < t->nb; ++b) t->X[b] = 0.0;
    push_right(t, false);
    t->ops = 0;
    solve(g, t, true, SOLVE_OPS / 2);

    /* What is almost straight becomes straight; the second time with the bends as they are drawn */
    for (int phase = 0; phase < 2; ++phase) {
        bool rigid = phase == 0;
        if (!rigid) {
            if (!loose_bends(t, g->n_edges)) break;
            rebuild(t);
            solve(g, t, rigid, SOLVE_OPS);
        }
        for (int round = 0; round < 4; ++round) {
            bool any = false;
            if (rigid) loose_bends(t, g->n_edges);
            for (int lim = 1; lim <= 4; ++lim) {
                for (int k = 0; k < g->n_edges; ++k) {
                    if (t->first[k] < 0 || t->adn[t->sg[t->first[k]].u] == t->first[k] || g->e[k].back || loop_shift(g, t, k) != 0.0) continue;
                    if (fabs(edge_miss(t, k)) <= STRAIGHTEN * 0.25 * lim && straighten_edge(t, k)) any = true;
                }
            }
            if (rigid) line_up(g, t);
            rebuild(t);
            if (!any) break;
            solve(g, t, rigid, rigid ? SOLVE_OPS / 2 : SOLVE_OPS);
        }
    }
    for (int b = 0; b < t->nb; ++b) t->X[b] = floor(t->X[b] + 0.5);
    push_right(t, true);

    double x0 = 1e30;
    for (int i = 0; i < t->ne; ++i) if (t->el[i].node >= 0) x0 = fmin(x0, t->X[t->blk[i]] + t->off[i]);
    for (int i = 0; i < t->ne; ++i) if (t->el[i].node >= 0) t->x[t->el[i].node] = t->X[t->blk[i]] + t->off[i] - x0;
}

/* ---------------------------------------------------------------------------------------------
   The wires as they are drawn: none behind a node
   --------------------------------------------------------------------------------------------- */

/* Something that has its place in a row: a node, or a straight wire that passes (it goes with node) */
typedef struct Spot {
    int    node, edge;   /* edge -1: the node itself */
    double dx, w;
} Spot;

/* Nodes that are straight one under the other move together: they have the same group */
typedef struct Pose {
    double x[MAX_N], y[MAX_N];
    int    grp[MAX_N];
    int    n_grp;
    int    chain[MAX_N]; /* the groups before any node left its own: called by the first node */
    int    over;         /* wires behind nodes: 2 for every one and node, 1 when it only passes too near */
    int    cross;        /* wires that cross */
    int    braid;        /* wires that cross where they leave or reach the same node: left and right of two pairs */
    double bend;
} Pose;

static void pose_copy(Pose* d, const Pose* s, int n) {
    memcpy(d->x,     s->x,     (size_t)n * sizeof(d->x[0]));
    memcpy(d->y,     s->y,     (size_t)n * sizeof(d->y[0]));
    memcpy(d->grp,   s->grp,   (size_t)n * sizeof(d->grp[0]));
    memcpy(d->chain, s->chain, (size_t)n * sizeof(d->chain[0]));
    d->n_grp = s->n_grp;
    d->over  = s->over;
    d->cross = s->cross;
    d->braid = s->braid;
    d->bend  = s->bend;
}

typedef struct Hit { int line, node; } Hit;

#define MAX_HITS 48
#define MAX_PAIRS (1 << 20)

typedef struct Fix {
    const Graph* g;
    Net*   t;
    int    n;
    int    node[MAX_N];  /* of the network */
    int    row[MAX_N];
    Spot*  spot;
    int*   row0;
    Hit*   pair;         /* wires and the nodes at their height, the only ones they can be behind */
    int    n_pairs;
    Hit    hit[MAX_HITS];
    int    n_hits;
    long   ops;
} Fix;

static void fill_curve(Graph* g) {
    /* Down by 0.52 of the height and then across (wire curve of rata_canvas.c) */
    g->curve[0] = 0.0;
    g->curve[CURVE_N] = 1.0;
    for (int i = 1; i < CURVE_N; ++i) {
        double a = 0.0, b = 1.0, t = 0.5;
        for (int k = 0; k < 24; ++k) {
            double m = 1.0 - t, y = 3.0 * m * m * t * 0.52 + 3.0 * m * t * t * 0.48 + t * t * t;
            if (y < (double)i / CURVE_N) a = t; else b = t;
            t = 0.5 * (a + b);
        }
        g->curve[i] = t * t * (3.0 - 2.0 * t);
    }
}

static double across(const Graph* g, double q) {
    q = fmax(0.0, fmin(1.0, q)) * CURVE_N;
    int i = q >= CURVE_N ? CURVE_N - 1 : (int)q;
    return g->curve[i] + (q - i) * (g->curve[i + 1] - g->curve[i]);
}

static void place_rows(const Graph* g, const Net* t, const double* x, double* y) {
    double top = 0.0;
    for (int r = 0; r < t->n_rows; ++r) {
        /* Wires that go far to the side get more height, or they would lie almost flat */
        double h = 0.0, far_ = 0.0;
        for (int k = t->row0[r]; k < t->row0[r + 1]; ++k) {
            int e = t->cell[k], nd = t->el[e].node;
            if (nd < 0) continue;
            y[nd] = top;
            h = fmax(h, (double)g->nd[nd]->h);
            for (int j = t->dn0[e]; j < t->dn0[e + 1]; ++j) {
                int k_ = t->sg[t->dn[j]].edge;
                const Edge* d = &g->e[k_];
                if (t->last[k_] == t->first[k_]) far_ = fmax(far_, fabs(x[d->dn] + d->off_dn - x[d->up] - d->off_up));
            }
        }
        top += ceil(h) + GAP_Y + floor(fmin(84.0, fmax(0.0, 0.12 * (far_ - 200.0))));
    }
}

/* The stretch of a wire beside a node: how far across it is at both ends. False: not at its height */
static bool beside_node(const Graph* g, const Pose* p, const Line* l, int n, double* q0, double* q1) {
    double y0 = p->y[l->s] + g->nd[l->s]->h, y1 = p->y[l->d];
    double a = fmax(y0, p->y[n]), b = fmin(y1, p->y[n] + g->nd[n]->h);
    if (b <= a) return false;
    *q0 = across(g, (a - y0) / (y1 - y0));
    *q1 = across(g, (b - y0) / (y1 - y0));
    return true;
}

/* 2: the wire is behind the node, 1: too near it */
static int behind(const Graph* g, const Pose* p, const Line* l, int n) {
    double x0 = p->x[l->s] + l->os, x1 = p->x[l->d] + l->od, q0, q1;
    double near_ = 0.5 * GAP_WIRE, lo = p->x[n], hi = p->x[n] + g->nd[n]->w;
    if (!g->e[l->edge].back) {
        if (fmax(x0, x1) <= lo - near_ || fmin(x0, x1) >= hi + near_ || !beside_node(g, p, l, n, &q0, &q1)) return 0;
        double a = x0 + (x1 - x0) * q0, b = x0 + (x1 - x0) * q1;
        double in = fmin(fmax(a, b) - lo, hi - fmin(a, b));
        return in > 0.0 ? 2 : in > -near_ ? 1 : 0;
    }
    /* A wire that goes up leaves downwards and comes from above */
    double y0 = p->y[l->s] + g->nd[l->s]->h, y1 = p->y[l->d], dy = fmax(38.0, 0.52 * fabs(y1 - y0));
    for (int i = 1; i < 16; ++i) {
        double t = i / 16.0, m = 1.0 - t;
        double x = x0 + (x1 - x0) * t * t * (3.0 - 2.0 * t);
        double y = m * m * m * y0 + 3.0 * m * m * t * (y0 + dy) + 3.0 * m * t * t * (y1 - dy) + t * t * t * y1;
        if (x > lo && x < hi && y > p->y[n] && y < p->y[n] + g->nd[n]->h) return 2;
    }
    return 0;
}

static bool find_pairs(Fix* f) {
    const Graph* g = f->g;
    int* row = f->row;
    for (int i = 0; i < f->t->ne; ++i) if (f->t->el[i].node >= 0) row[f->t->el[i].node] = f->t->el[i].row;
    int cap = 0;
    for (int i = 0; i < g->n_lines; ++i) {
        const Line* l = &g->line[i];
        if (f->t->first[l->edge] < 0) continue;
        bool back = g->e[l->edge].back;
        for (int k = 0; k < f->n; ++k) {
            int n = f->node[k];
            if (n == l->s || n == l->d) continue;
            if (!back && (row[n] < row[l->s] || row[n] >= row[l->d])) continue;
            if (!back && row[n] == row[l->s] && g->nd[n]->h <= g->nd[l->s]->h) continue;
            if (f->n_pairs == cap) {
                if (cap >= MAX_PAIRS) return true;    /* the rest is too far to look at */
                cap = cap ? 2 * cap : 1024;
                Hit* h = (Hit*)realloc(f->pair, (size_t)cap * sizeof(Hit));
                if (!h) { free(f->pair); f->pair = NULL; return false; }
                f->pair = h;
            }
            f->pair[f->n_pairs++] = (Hit){ i, n };
        }
    }
    return true;
}

static int count_over(Fix* f, const Pose* p, bool keep) {
    const Graph* g = f->g;
    int c = 0;
    if (keep) f->n_hits = 0;
    for (int i = 0; i < f->n_pairs; ++i) {
        const Line* l = &g->line[f->pair[i].line];
        int b = behind(g, p, l, f->pair[i].node);
        if (!b) continue;
        c += b;
        if (keep && f->n_hits < MAX_HITS && !g->e[l->edge].back) f->hit[f->n_hits++] = f->pair[i];
    }
    f->ops += f->n_pairs;
    return c;
}
/* Crossings of the wires that go down. Both are lines x(y): they cross where their order changes. */
static void count_cross(Fix* f, Pose* p) {
    const Graph* g = f->g;
    double x0[MAX_E], x1[MAX_E], y0[MAX_E], y1[MAX_E];
    int    id[MAX_E], n = 0;
    p->cross = p->braid = 0;
    for (int i = 0; i < g->n_lines; ++i) {
        const Line* l = &g->line[i];
        if (f->t->first[l->edge] < 0 || g->e[l->edge].back) continue;
        x0[n] = p->x[l->s] + l->os; y0[n] = p->y[l->s] + g->nd[l->s]->h;
        x1[n] = p->x[l->d] + l->od; y1[n] = p->y[l->d];
        id[n] = i;
        for (int j = 0; j < n; ++j) {
            f->ops++;
            if (fmax(x0[j], x1[j]) < fmin(x0[n], x1[n]) || fmax(x0[n], x1[n]) < fmin(x0[j], x1[j])) continue;
            double a = fmax(y0[j], y0[n]), b = fmin(y1[j], y1[n]);
            if (b <= a) continue;
            int steps = y0[j] == y0[n] && y1[j] == y1[n] ? 1 : 8, was = 0;
            for (int k = 0; k <= steps; ++k) {
                double y = a + (b - a) * k / steps;
                double d = x0[n] + (x1[n] - x0[n]) * across(g, (y - y0[n]) / (y1[n] - y0[n])) -
                           x0[j] - (x1[j] - x0[j]) * across(g, (y - y0[j]) / (y1[j] - y0[j]));
                int now = d > 0.5 ? 1 : d < -0.5 ? -1 : 0;
                if (now && was && now != was) {
                    const Line* o = &g->line[id[j]];
                    if (o->s == l->s || o->d == l->d) p->braid++; else p->cross++;
                    break;
                }
                if (now) was = now;
            }
            f->ops += steps;
        }
        n++;
    }
}

/* Not worse: no more crossings, and a pair that gets braided only to bring a wire out from behind a node */
static bool no_worse(const Pose* q, const Pose* p) {
    return q->over <= p->over && q->cross <= p->cross && q->over + 2 * q->braid <= p->over + 2 * p->braid;
}

/* How far the wires go to the side, and that they are not straight */
static double count_bend(const Fix* f, const Pose* p) {
    const Graph* g = f->g;
    double s = 0.0;
    for (int k = 0; k < g->n_edges; ++k) {
        if (f->t->first[k] < 0) continue;
        const Edge* e = &g->e[k];
        double d = p->x[e->dn] + e->off_dn - p->x[e->up] - e->off_up;
        if (!e->back) d = fmax(0.0, fabs(d) - loop_shift(g, f->t, k));
        s += (e->back ? 0.02 : e->minor ? 0.15 : 1.0) * (d * d + (fabs(d) > 0.05 ? NOT_STRAIGHT : 0.0));
    }
    return s;
}

/* Moves the group of a node, and what is in its way on that side */
static bool shove(Fix* f, Pose* p, int node, double by) {
    int dir = by > 0.0 ? 1 : -1, b = p->grp[node];
    for (int k = 0; k < f->n; ++k) if (p->grp[f->node[k]] == b) p->x[f->node[k]] += by;
    for (int pass = 0; pass <= f->n; ++pass) {
        bool any = false;
        for (int r = 0; r < f->t->n_rows; ++r) {
            int n = f->row0[r + 1] - f->row0[r];
            const Spot* a = NULL;
            for (int k = 0; k < n; ++k) {
                const Spot* c = &f->spot[dir > 0 ? f->row0[r] + k : f->row0[r + 1] - 1 - k];
                if (c->edge >= 0 && p->grp[f->g->e[c->edge].up] != p->grp[f->g->e[c->edge].dn]) continue;   /* not straight any more */
                if (a) {
                    const Spot *l = dir > 0 ? a : c, *q = dir > 0 ? c : a;
                    double m = p->x[q->node] + q->dx - p->x[l->node] - l->dx - l->w - (l->edge < 0 && q->edge < 0 ? GAP_X : GAP_WIRE);
                    if (m < -1e-6) {
                        int o = p->grp[c->node];
                        if (o == b || o == p->grp[a->node]) return false;
                        for (int i = 0; i < f->n; ++i) if (p->grp[f->node[i]] == o) p->x[f->node[i]] += dir * ceil(-m - 1e-6);
                        any = true;
                    }
                }
                a = c;
            }
            f->ops += n;
        }
        if (!any) return true;
    }
    return false;
}

/* How far node m (the node in the way, or an end of the wire) has to go for the wires of an edge to
   pass on one side of n. 0: they do; over 1e6: it can't be done so. side +1: they pass right of n. */
static double need(const Fix* f, const Pose* p, int edge, int n, int m, int side) {
    const Graph* g = f->g;
    double most = 0.0;
    for (int i = 0; i < g->n_lines; ++i) {
        const Line* l = &g->line[i];
        double q[2];
        if (l->edge != edge || !beside_node(g, p, l, n, &q[0], &q[1])) continue;
        double x0 = p->x[l->s] + l->os, x1 = p->x[l->d] + l->od;
        for (int k = 0; k < 2; ++k) {
            double x = x0 + (x1 - x0) * q[k];
            double d = side > 0 ? p->x[n] + g->nd[n]->w + GAP_WIRE - x : x - (p->x[n] - GAP_WIRE);
            double w = m == n ? 1.0 : m == l->d ? q[k] : 1.0 - q[k];
            if (d > 0.0) most = fmax(most, w < 0.05 ? 1e9 : d / w);
        }
    }
    return ceil(most - 1e-6);
}

/* Gives every wire that is behind a node a free way beside it: the node, or an end of the wire, goes
   aside as far as the curve needs, with what it meets. Only what adds no crossing; the way that
   bends the least. */
static void clear_wires(Fix* f, Pose* p) {
    const Graph* g = f->g;
    for (int round = 0; round < 8; ++round) {
        bool any = false;
        if (count_over(f, p, true) == 0) return;
        for (int h = 0; h < f->n_hits; ++h) {
            const Line* l = &g->line[f->hit[h].line];
            int    n = f->hit[h].node;
            Pose   best;
            double best_c = CLEAR_MOST;
            if (!behind(g, p, l, n)) continue;   /* clear by now */
            for (int c = 0; c < 18; ++c) {
                if (f->ops > CLEAR_OPS) return;
                int  m = c / 6 == 0 ? n : c / 6 == 1 ? l->d : l->s, side = (c & 1) ? 1 : -1, part = c % 6 / 2;
                Pose q;
                pose_copy(&q, p, g->n);
                if (part) {   /* out of its chain: on its own, or with the stretch beside the wire (an end: with what goes on from it) */
                    int in = 0, out = 0;
                    for (int i = 0; i < f->n; ++i) {
                        int  o = f->node[i];
                        bool with = m == n ? f->row[o] > f->row[l->s] && f->row[o] < f->row[l->d] : m == l->d ? f->row[o] >= f->row[m] : f->row[o] <= f->row[m];
                        if (p->grp[o] != p->grp[m]) continue;
                        if (o == m || (part == 2 && with)) { q.grp[o] = q.n_grp; in++; } else out++;
                    }
                    if (!out || (part == 2 && in == 1)) continue;
                    q.n_grp++;
                }                bool ok = false;
                for (int k = 0; k < 4; ++k) {
                    double d = need(f, &q, l->edge, n, m, side);
                    f->ops += g->n_lines / 4;
                    if (d <= 0.0) { ok = true; break; }
                    if (d > 800.0 || !shove(f, &q, m, (m == n ? -side : side) * d)) break;
                    place_rows(g, f->t, q.x, q.y);
                }
                if (!ok) continue;
                q.over = count_over(f, &q, false);
                if (q.over >= p->over) continue;
                q.bend = count_bend(f, &q);
                double cost = (q.bend - p->bend) / (p->over - q.over);
                if (cost >= best_c) continue;
                count_cross(f, &q);
                if (!no_worse(&q, p)) continue;
                best_c = cost;
                pose_copy(&best, &q, g->n);
            }
            if (best_c < CLEAR_MOST) { pose_copy(p, &best, g->n); any = true; }
        }
        if (!any) return;
    }
}
/* After that: every group where its wires bend the least, as long as nothing gets worse */
static void settle(Fix* f, Pose* p) {
    const Graph* g = f->g;
    for (int pass = 0; pass < 6 && f->ops < 2 * CLEAR_OPS; ++pass) {
        bool any = false;
        for (int i = 0; i < f->n && f->ops < 2 * CLEAR_OPS; ++i) {
            int  b = p->grp[f->node[i]];
            bool first = true;
            for (int k = 0; k < i && first; ++k) first = p->grp[f->node[k]] != b;
            if (!first) continue;
            double P = 0.0, W = 0.0;
            for (int k = 0; k < g->n_edges; ++k) {
                const Edge* e = &g->e[k];
                if (f->t->first[k] < 0 || (p->grp[e->up] == b) == (p->grp[e->dn] == b)) continue;
                double w = e->back ? 0.02 : e->minor ? 0.15 : 1.0, d = p->x[e->dn] + e->off_dn - p->x[e->up] - e->off_up;
                W += w; P += p->grp[e->up] == b ? w * d : -w * d;
            }
            /* To the middle of what pulls, part of the way, or so that a wire that almost is gets straight */
            double to[3 + 8];
            int    n_to = 0;
            for (double part = 1.0; W > 0.0 && part > 0.2; part *= 0.5) to[n_to++] = floor(part * P / W + 0.5);
            for (int k = 0; k < g->n_edges && n_to < 3 + 8; ++k) {
                const Edge* e = &g->e[k];
                if (f->t->first[k] < 0 || e->back || (p->grp[e->up] == b) == (p->grp[e->dn] == b)) continue;
                double d = p->x[e->dn] + e->off_dn - p->x[e->up] - e->off_up;
                if (fabs(d) > 0.05 && fabs(d) <= STRAIGHTEN) to[n_to++] = p->grp[e->up] == b ? d : -d;
            }
            for (int c = 0; c < n_to; ++c) {
                double by = to[c];
                if (by == 0.0) continue;
                Pose q;
                pose_copy(&q, p, g->n);
                if (!shove(f, &q, f->node[i], by)) continue;
                q.bend = count_bend(f, &q);
                if (q.bend > 0.995 * p->bend - 1.0) continue;
                place_rows(g, f->t, q.x, q.y);
                q.over = count_over(f, &q, false);
                if (q.over > p->over) continue;
                count_cross(f, &q);
                if (!no_worse(&q, p)) continue;
                pose_copy(p, &q, g->n);
                any = true;
                break;
            }
        }
        if (!any) break;
    }
}

static void tidy(Fix* f, Pose* p) {
    int was = p->over;
    if (was == 0) return;
    clear_wires(f, p);
    if (p->over < was) settle(f, p);
}

/* A node that feeds many, or that many feed, stands over their middle when its chain holds it far to
   the side: one straight wire less, and all the others shorter */
static bool center_hubs(Fix* f, Pose* p) {
    const Graph* g = f->g;
    bool any = false;
    for (int i = 0; i < f->n; ++i) {
        int    n = f->node[i], up = 0, dn = 0, others = 0;
        double P = 0.0, W = 0.0;
        for (int k = 0; k < f->n; ++k) if (f->node[k] != n && p->grp[f->node[k]] == p->grp[n]) others++;
        for (int k = 0; k < g->n_edges; ++k) {
            const Edge* e = &g->e[k];
            if (f->t->first[k] < 0 || (e->up != n && e->dn != n)) continue;
            double w = e->back ? 0.02 : e->minor ? 0.15 : 1.0, d = p->x[e->dn] + e->off_dn - p->x[e->up] - e->off_up;
            W += w; P += e->up == n ? w * d : -w * d;
            if (e->up == n) dn++; else up++;
        }
        if (!others || (up > 0 && dn > 0) || up + dn < 4) continue;
        double by = floor(P / W + 0.5);
        Pose   q;
        pose_copy(&q, p, g->n);
        if (fabs(by) < g->nd[n]->w) continue;
        q.grp[n] = q.n_grp++;
        if (!shove(f, &q, n, by)) continue;
        q.bend = count_bend(f, &q);
        if (q.bend > HUB_WORTH * p->bend) continue;
        pose_copy(p, &q, g->n);
        any = true;
    }
    if (any) {
        place_rows(g, f->t, p->x, p->y);
        p->over = count_over(f, p, false);
        count_cross(f, p);
    }
    return any;
}

/* Places for the order and the sides t has, wires clear of the nodes; with the hubs in the middle when that is no worse */
static bool finish_sides(const Graph* g, Net* t, Pose* p) {
    Fix f = { .g = g, .t = t };
    place_net(g, t);
    f.spot = (Spot*)malloc(((size_t)t->ne + 1) * sizeof(Spot));
    f.row0 = (int*)malloc(((size_t)t->n_rows + 1) * sizeof(int));
    if (!f.spot || !f.row0) { free(f.spot); free(f.row0); return false; }
    int ns = 0;
    for (int b = 0; b < g->n; ++b) p->grp[b] = p->chain[b] = -1;
    for (int r = 0; r < t->n_rows; ++r) {
        f.row0[r] = ns;
        for (int k = t->row0[r]; k < t->row0[r + 1]; ++k) {
            int e = t->cell[k], n = t->el[e].node;
            if (n >= 0) {
                f.node[f.n++] = n;
                p->x[n] = t->x[n];
                f.spot[ns++] = (Spot){ n, -1, 0.0, t->el[e].w };
                int top = t->bel[t->bel0[t->blk[e]]];
                for (int i = t->bel0[t->blk[e]]; t->el[top].node < 0; ++i) top = t->bel[i];   /* the first node of the block */
                p->grp[n] = p->chain[n] = t->el[top].node;
            } else {
                int k_ = t->sg[t->up[t->up0[e]]].edge, s = t->first[k_], u = g->e[k_].up;
                if (t->adn[t->sg[s].u] != s) continue;   /* it bends: it has no fixed place */
                f.spot[ns++] = (Spot){ u, k_, t->X[t->blk[e]] + t->off[e] - t->X[t->blk[t->sg[s].u]] - t->off[t->sg[s].u], t->el[e].w };
            }
        }
    }
    f.row0[t->n_rows] = ns;
    if (!find_pairs(&f)) { free(f.spot); free(f.row0); return false; }
    p->n_grp = g->n;
    place_rows(g, t, p->x, p->y);
    p->over  = count_over(&f, p, false);
    count_cross(&f, p);
    p->bend  = count_bend(&f, p);
    Pose q;
    pose_copy(&q, p, g->n);
    tidy(&f, p);
    if (t->ops + f.ops < SIDE_OPS / 2 && center_hubs(&f, &q)) {
        t->ops += f.ops;
        f.ops = 0;
        tidy(&f, &q);
        if (no_worse(&q, p) && q.bend < p->bend) pose_copy(p, &q, g->n);
    }
    t->ops += f.ops;
    free(f.spot);
    free(f.row0);
    free(f.pair);
    return true;
}

static void set_order(Net* t, const int* cell) {
    memcpy(t->cell, cell, (size_t)t->ne * sizeof(int));
    for (int r = 0; r < t->n_rows; ++r) for (int k = t->row0[r]; k < t->row0[r + 1]; ++k) t->pos[t->cell[k]] = k - t->row0[r];
}

/* An edge passes on the other side of a chain it is next to. False: it isn't, all along */
static bool change_side(Net* t, const int* chain, int edge, int c) {
    int dir = 0;
    for (int pass = 0; pass < 2; ++pass) {
        for (int s = t->first[edge]; s < t->last[edge]; ++s) {
            int e = t->sg[s].v, r = t->el[e].row;
            for (int k = t->row0[r]; k < t->row0[r + 1]; ++k) {
                int o = t->cell[k];
                if (t->el[o].node < 0 || chain[t->el[o].node] != c) continue;
                int d = t->pos[o] - t->pos[e];
                if (pass == 0) {
                    if ((d != 1 && d != -1) || (dir && d != dir)) return false;
                    dir = d;
                } else {
                    put(t, r, t->pos[e] + dir, e);
                    put(t, r, t->pos[e] - dir, o);
                }
                break;
            }
        }
    }
    return dir != 0;
}

/* The network with the order its nodes have: the sides where the long wires pass, places, wires clear
   of the nodes. Leaves the order as it was; what this gives depends on that alone. */
static bool finish_net(const Graph* g, Net* t, Pose* p) {
    t->ops = 0;
    if (!finish_sides(g, t, p)) return false;
    long ops = t->ops, one = ops;   /* what another try takes, more or less */
    if (p->over == 0 || ops + one > SIDE_OPS) return true;
    size_t n   = (size_t)t->ne;
    int*   mem = (int*)malloc((2 * n + 1) * sizeof(int));
    Pose*  q   = (Pose*)malloc(sizeof(Pose));
    bool   ok  = mem && q, better = true;
    if (ok) memcpy(mem, t->cell, n * sizeof(int));
    while (ok && better && p->over > 0) {
        int* cell = mem + n;
        memcpy(cell, t->cell, n * sizeof(int));
        long cur = count_crossings(t);
        better = false;
        for (int k = 0; k < g->n_edges && ok && !better; ++k) {
            if (t->first[k] < 0 || t->first[k] == t->last[k] || g->e[k].back) continue;
            for (int b = 0; b < g->n && ok && !better && ops + one < SIDE_OPS; ++b) {
                if (g->net[b] != g->net[g->e[k].up] || p->chain[b] != b || !change_side(t, p->chain, k, b)) continue;
                t->ops = 0;
                if (count_crossings(t) <= cur) {
                    ok = finish_sides(g, t, q);
                    better = ok && no_worse(q, p) && q->over < p->over && q->bend < p->bend + CLEAR_MOST * (p->over - q->over);
                }
                ops += t->ops;
                if (better) pose_copy(p, q, g->n); else set_order(t, cell);
            }
        }
    }
    if (ok) set_order(t, mem);
    t->ops = ops;
    free(mem);
    free(q);
    return ok;
}

static bool layout_net(const Graph* g, Net* t) {
    Pose* p  = (Pose*)calloc(1, sizeof(Pose));
    bool  ok = p && order_net(g, t) && finish_net(g, t, p);
    double x0 = 1e30;
    for (int i = 0; ok && i < t->ne; ++i) if (t->el[i].node >= 0) x0 = fmin(x0, p->x[t->el[i].node]);
    for (int i = 0; ok && i < t->ne; ++i) {
        int n = t->el[i].node;
        if (n >= 0) { t->x[n] = p->x[n] - x0; t->y[n] = p->y[n]; }
    }
    free(p);
    return ok;
}
/* ---------------------------------------------------------------------------------------------
   Networks and notes on the map
   --------------------------------------------------------------------------------------------- */

typedef struct Box { double x0, y0, x1, y1; } Box;

static const Box kNoBox = { 1e30, 1e30, -1e30, -1e30 };

static void box_add(Box* b, double x, double y, double w, double h) {
    b->x0 = fmin(b->x0, x);     b->y0 = fmin(b->y0, y);
    b->x1 = fmax(b->x1, x + w); b->y1 = fmax(b->y1, y + h);
}

static double box_dist(const Box* b, const RataNote* n) {
    double dx = fmax(0.0, fmax(b->x0 - (n->x + n->w), n->x - b->x1));
    double dy = fmax(0.0, fmax(b->y0 - (n->y + n->h), n->y - b->y1));
    return hypot(dx, dy);
}

/* One network, or the block of nodes without wires */
typedef struct Block {
    Box    old;        /* its nodes, as they are on the map */
    double w, h;       /* its nodes, arranged */
    Box    full;       /* with its notes, from the corner of its nodes */
    int    cls;        /* audio, both, video; the loose nodes last */
    int    rank;       /* place in the reading order of the map */
    int    order;
    double x, y;       /* corner of its nodes */
} Block;

typedef struct Plan {
    Block  b[MAX_N + 1];
    int    n;
    int    of[MAX_N];                 /* block of a node */
    double x[MAX_N], y[MAX_N];        /* node within its block */
    int    note_of[RATA_MAX_NOTES];   /* block of a note, -1: it stays */
    double nx[RATA_MAX_NOTES], ny[RATA_MAX_NOTES];
} Plan;

/* Audio sources, processors, analyzers, ends; then the same for video; exports and variants last */
static int loose_group(const RataNode* nd) {
    switch (nd->kind) {
    case RATA_NODE_INPUT:
    case RATA_NODE_LOOPBACK:
    case RATA_NODE_APP:        return 0;
    case RATA_NODE_AUDIO_PROC: return rata_node_is_analyzer(nd) ? 2 : 1;
    case RATA_NODE_BUS:
    case RATA_NODE_OUTPUT:
    case RATA_NODE_AUDIO_ENC:  return 3;
    case RATA_NODE_SCREEN:     return 4;
    case RATA_NODE_VIDEO_PROC: return rata_node_is_analyzer(nd) ? 6 : 5;
    case RATA_NODE_LAYOUT:
    case RATA_NODE_VIDEO_ENC:  return 7;
    default:                   return 8;
    }
}

/* Processors of one family together, in the order of the Add menu (rata_catalog) */
static int loose_key(const RataNode* nd) {
    static const uint8_t audio[RATA_APROC_COUNT] = {
        [RATA_APROC_GATE] = 1, [RATA_APROC_COMPRESSOR] = 2, [RATA_APROC_LIMITER] = 3, [RATA_APROC_TRANSIENT] = 4,
        [RATA_APROC_NORMALIZE] = 5, [RATA_APROC_GAIN] = 6, [RATA_APROC_DENOISE] = 7,
        [RATA_APROC_EQ] = 8, [RATA_APROC_FILTER] = 9, [RATA_APROC_MIC] = 10,
        [RATA_APROC_OVERDRIVE] = 11, [RATA_APROC_DISTORTION] = 12, [RATA_APROC_FUZZ] = 13,
        [RATA_APROC_MODULATION] = 14, [RATA_APROC_DELAY] = 15, [RATA_APROC_REVERB] = 16,
        [RATA_APROC_AUTOTUNE] = 17, [RATA_APROC_PITCH] = 18, [RATA_APROC_VIBRATO] = 19, [RATA_APROC_VOCODER] = 27,
        [RATA_APROC_WAVEFORM] = 20, [RATA_APROC_SPECTRUM] = 21, [RATA_APROC_STEREO] = 22,
        [RATA_APROC_LOUDNESS] = 23, [RATA_APROC_TONALITY] = 24, [RATA_APROC_DIAGNOSIS] = 26, [RATA_APROC_MATCH] = 26, [RATA_APROC_TUNER] = 25
    };
    int k = loose_group(nd) * 10000 + (int)nd->kind * 100;
    if (nd->kind == RATA_NODE_AUDIO_PROC && nd->proc_type >= 0 && nd->proc_type < RATA_APROC_COUNT) k += audio[nd->proc_type];
    if (nd->kind == RATA_NODE_VIDEO_PROC) k += nd->proc_type;
    return k;
}

/* Nodes without wires: a column per kind, long ones broken */
static void place_loose(const RataAppState* st, Plan* p, int b) {
    int idx[MAX_N], n = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (p->of[i] != b) continue;
        int j = n++;
        while (j > 0 && loose_key(&st->nodes[idx[j - 1]]) > loose_key(&st->nodes[i])) { idx[j] = idx[j - 1]; --j; }
        idx[j] = i;
    }
    int rows = 4;
    while (rows * rows < 2 * n) rows++;
    double x = 0.0, y = 0.0, w = 0.0;
    int in_col = 0;
    for (int k = 0; k < n; ++k) {
        const RataNode* nd = &st->nodes[idx[k]];
        if (k > 0 && (in_col == rows || loose_group(nd) != loose_group(&st->nodes[idx[k - 1]]))) {
            x += ceil(w) + GAP_X;
            y = w = 0.0;
            in_col = 0;
        }
        p->x[idx[k]] = x;
        p->y[idx[k]] = y;
        y += ceil((double)nd->h) + GAP_Y;
        w = fmax(w, (double)nd->w);
        in_col++;
    }
}

/* A note within NOTE_NEAR of a node, or else of a whole network, belongs to it. Once arranged
   everything else is at least GAP_NET away from it: the answer is the same the next time. */
static void attach_notes(const Graph* g, const bool* move, const Box* nets, Plan* p) {
    const RataAppState* st = g->st;
    for (int k = 0; k < rata_top.notes; ++k) {
        p->note_of[k] = -1;
        if (!move[k]) continue;
        double best = NOTE_NEAR;
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (!g->in[i]) continue;
            Box b = kNoBox;
            box_add(&b, st->nodes[i].x, st->nodes[i].y, st->nodes[i].w, st->nodes[i].h);
            double d = box_dist(&b, &st->notes[k]);
            if (d < best) { best = d; p->note_of[k] = g->net[i]; }
        }
        if (p->note_of[k] >= 0) continue;
        for (int n = 0; n < g->n_nets; ++n) {
            double d = box_dist(&nets[n], &st->notes[k]);
            if (d < best) { best = d; p->note_of[k] = n; }
        }
    }
    /* And the notes beside those */
    for (bool any = true; any; ) {
        int add[RATA_MAX_NOTES];
        any = false;
        for (int k = 0; k < rata_top.notes; ++k) {
            add[k] = -1;
            if (!move[k] || p->note_of[k] >= 0) continue;
            double best = NOTE_NEAR;
            for (int o = 0; o < rata_top.notes; ++o) {
                if (p->note_of[o] < 0) continue;
                Box b = kNoBox;
                box_add(&b, st->notes[o].x, st->notes[o].y, st->notes[o].w, st->notes[o].h);
                double d = box_dist(&b, &st->notes[k]);
                if (d < best) { best = d; add[k] = p->note_of[o]; }
            }
        }
        for (int k = 0; k < rata_top.notes; ++k) if (add[k] >= 0) { p->note_of[k] = add[k]; any = true; }
    }
}

/* Notes of a block go to the side they are on now, level with the node they are nearest to */
static void place_notes(const RataAppState* st, Plan* p, int b) {
    Block* bk = &p->b[b];
    int    idx[RATA_MAX_NOTES], n = 0, side[RATA_MAX_NOTES];
    double turn[RATA_MAX_NOTES];   /* order in which they take their place: from the network outwards, from the top down */
    for (int k = 0; k < rata_top.notes; ++k) {
        if (p->note_of[k] != b) continue;
        const RataNote* t = &st->notes[k];
        int    near_ = -1;
        double best = 1e30;
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (p->of[i] != b) continue;
            Box c = kNoBox;
            box_add(&c, st->nodes[i].x, st->nodes[i].y, st->nodes[i].w, st->nodes[i].h);
            double d = box_dist(&c, t);
            if (d < best) { best = d; near_ = i; }
        }
        double x = floor(p->x[near_] + (double)t->x - (double)st->nodes[near_].x + 0.5);
        double y = floor(p->y[near_] + (double)t->y - (double)st->nodes[near_].y + 0.5);
        /* 0 right, 1 left, 2 over, 3 under */
        if (t->x >= bk->old.x1)             side[k] = 0;
        else if (t->x + t->w <= bk->old.x0) side[k] = 1;
        else if (t->y + t->h <= bk->old.y0) side[k] = 2;
        else if (t->y >= bk->old.y1)        side[k] = 3;
        else side[k] = t->x + 0.5 * t->w >= 0.5 * (bk->old.x0 + bk->old.x1) ? 0 : 1;
        if (side[k] >= 2) {
            x = fmax(0.0, fmin(x, floor(bk->w - t->w)));
            turn[k] = side[k] == 2 ? -(y + t->h) : y;
            y = side[k] == 2 ? -GAP_NOTE_Y - ceil(t->h) : ceil(bk->h) + GAP_NOTE_Y;
        } else {
            turn[k] = y;
            x = side[k] == 0 ? ceil(bk->w) + GAP_NOTE_X : -GAP_NOTE_X - ceil(t->w);
            y = fmax(-(double)ceil(t->h), fmin(y, ceil(bk->h)));
        }
        p->nx[k] = x;
        p->ny[k] = y;
        int j = n++;
        while (j > 0 && (side[idx[j - 1]] > side[k] || (side[idx[j - 1]] == side[k] && turn[idx[j - 1]] > turn[k]))) { idx[j] = idx[j - 1]; --j; }
        idx[j] = k;
    }
    /* Those in the way of another go on past it: down at the sides, outwards over and under */
    for (int a = 0; a < n; ++a) {
        int k = idx[a];
        for (int guard = 0; guard <= a; ++guard) {
            bool hit = false;
            for (int c = 0; c < a && !hit; ++c) {
                int o = idx[c];
                if (p->nx[k] >= p->nx[o] + st->notes[o].w + GAP_NOTES || p->nx[o] >= p->nx[k] + st->notes[k].w + GAP_NOTES) continue;
                if (p->ny[k] >= p->ny[o] + st->notes[o].h + GAP_NOTES || p->ny[o] >= p->ny[k] + st->notes[k].h + GAP_NOTES) continue;
                p->ny[k] = side[k] == 2 ? p->ny[o] - GAP_NOTES - ceil(st->notes[k].h) : p->ny[o] + ceil(st->notes[o].h) + GAP_NOTES;
                hit = true;
            }
            if (!hit) break;
        }
    }
    bk->full = (Box){ 0.0, 0.0, bk->w, bk->h };
    for (int a = 0; a < n; ++a) box_add(&bk->full, p->nx[idx[a]], p->ny[idx[a]], st->notes[idx[a]].w, st->notes[idx[a]].h);
}

/* Reading order of the map: rows of blocks, each from left to right */
static void rank_blocks(Plan* p) {
    int idx[MAX_N + 1], n = p->n;
    for (int i = 0; i < n; ++i) {
        int j = i;
        while (j > 0 && p->b[idx[j - 1]].old.y0 > p->b[i].old.y0) { idx[j] = idx[j - 1]; --j; }
        idx[j] = i;
    }
    for (int a = 0; a < n; ) {
        int z = a + 1;
        while (z < n && p->b[idx[z]].old.y0 < p->b[idx[a]].old.y1) z++;
        for (int i = a + 1; i < z; ++i) {
            int v = idx[i], j = i;
            while (j > a && (p->b[idx[j - 1]].old.x0 > p->b[v].old.x0 || (p->b[idx[j - 1]].old.x0 == p->b[v].old.x0 && idx[j - 1] > v))) { idx[j] = idx[j - 1]; --j; }
            idx[j] = v;
        }
        a = z;
    }
    for (int i = 0; i < n; ++i) p->b[idx[i]].rank = i;

    /* The media in the order they come first; the loose nodes after everything */
    int first[4] = { 1000, 1000, 1000, 1001 };
    for (int i = 0; i < n; ++i) if (p->b[i].cls < 3 && p->b[i].rank < first[p->b[i].cls]) first[p->b[i].cls] = p->b[i].rank;
    for (int i = 0; i < n; ++i) p->b[i].order = first[p->b[i].cls] * 1000 + p->b[i].rank;
}

/* Rows no wider than max_w. Returns the size of the whole */
static void pack_rows(Plan* p, const int* idx, double max_w, double* out_w, double* out_h) {
    double y = 0.0, w = 0.0;
    for (int a = 0; a < p->n; ) {
        double x = 0.0, over = 0.0, under = 0.0;
        int z = a;
        for (; z < p->n; ++z) {
            Block* b = &p->b[idx[z]];
            double bw = ceil(b->full.x1) - floor(b->full.x0);
            if (z > a && x + bw > max_w + 0.5) break;
            b->x  = x - floor(b->full.x0);
            x    += bw + GAP_NET;
            over  = fmax(over, ceil(-b->full.y0));
            under = fmax(under, ceil(b->full.y1));
        }
        for (int i = a; i < z; ++i) p->b[idx[i]].y = y + over;   /* the first nodes of a row are level */
        w  = fmax(w, x - GAP_NET);
        y += over + under + GAP_NET;
        a  = z;
    }
    *out_w = w;
    *out_h = y - GAP_NET;
}

static void pack(Plan* p) {
    int idx[MAX_N + 1];
    for (int i = 0; i < p->n; ++i) {
        int j = i;
        while (j > 0 && p->b[idx[j - 1]].order > p->b[i].order) { idx[j] = idx[j - 1]; --j; }
        idx[j] = i;
    }
    /* Every width a row can have; the one that shows the map largest in a window */
    double best = 1e30, best_w = 1e30, w, h;
    for (int a = 0; a < p->n; ++a) {
        double x = -GAP_NET;
        for (int z = a; z < p->n; ++z) {
            x += GAP_NET + ceil(p->b[idx[z]].full.x1) - floor(p->b[idx[z]].full.x0);
            if (a > 0 && z - a > 12) break;
            pack_rows(p, idx, x, &w, &h);
            double s = fmax(w / MAP_ASPECT, h) + 0.02 * (w / MAP_ASPECT + h);
            if (s < best - 0.5 || (s < best + 0.5 && x > best_w)) { best = fmin(s, best); best_w = x; }
        }
    }
    pack_rows(p, idx, best_w, &w, &h);
}

/* ---------------------------------------------------------------------------------------------
   Keeping clear of what stays
   --------------------------------------------------------------------------------------------- */

/* Nearest place to (*x, *y) for a w x h box outside the n boxes of ob. For every x worth trying
   (as it is, just left or right of a box) the nearest free y. */
static void find_free(const Box* ob, int n, double w, double h, double* x, double* y) {
    double bx = *x, by = *y, best = 1e60;
    for (int c = -1; c < 2 * n; ++c) {
        double cx = c < 0 ? *x : (c & 1) ? ceil(ob[c / 2].x1) : floor(ob[c / 2].x0 - w);
        double dx = cx - *x;
        if (dx * dx >= best) continue;
        double up = *y, dn = *y;         /* the free places over and under */
        for (int pass = 0; pass <= n; ++pass) {
            bool any = false;
            for (int i = 0; i < n; ++i) {
                if (cx >= ob[i].x1 || cx + w <= ob[i].x0) continue;
                if (up < ob[i].y1 && up + h > ob[i].y0) { up = floor(ob[i].y0 - h); any = true; }
                if (dn < ob[i].y1 && dn + h > ob[i].y0) { dn = ceil(ob[i].y1);      any = true; }
            }
            if (!any) break;
        }
        double cy = *y - up <= dn - *y ? up : dn, d = dx * dx + (cy - *y) * (cy - *y);
        if (d < best) { best = d; bx = cx; by = cy; }
    }
    *x = bx;
    *y = by;
}

/* --------------------------------------------------------------------------------------------- */

/* Network `net` of g on its own. num: where a node of g is kept in it */
static void take_net(const Graph* g, int net, Graph* s, int* num) {
    s->st = g->st;
    s->n = s->n_edges = s->n_lines = 0;
    s->n_nets = 1;
    memcpy(s->curve, g->curve, sizeof(s->curve));
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (g->net[i] != net) continue;
        num[i] = s->n;
        s->nd[s->n]    = &g->st->nodes[i];
        s->in[s->n]    = true;
        s->net[s->n++] = 0;
    }
    for (int k = 0, l = 0; k < g->n_edges; ++k) {
        const Edge* e = &g->e[k];
        bool own = g->net[e->up] == net;
        for (; l < g->n_lines && g->line[l].edge == k; ++l) {
            if (!own) continue;
            Line c = g->line[l];
            c.edge = s->n_edges;
            c.s = num[c.s];
            c.d = num[c.d];
            s->line[s->n_lines++] = c;
        }
        if (!own) continue;
        Edge c = *e;
        c.up = num[c.up];
        c.dn = num[c.dn];
        s->e[s->n_edges++] = c;
    }
    memset(s->in0,  0, (size_t)(s->n + 1) * sizeof(int));
    memset(s->out0, 0, (size_t)(s->n + 1) * sizeof(int));
    for (int k = 0; k < s->n_edges; ++k) { s->in0[s->e[k].dn + 1]++; s->out0[s->e[k].up + 1]++; }
    for (int i = 0; i < s->n; ++i) { s->in0[i + 1] += s->in0[i]; s->out0[i + 1] += s->out0[i]; }
    for (int k = s->n_edges - 1; k >= 0; --k) { s->in_e[--s->in0[s->e[k].dn + 1]] = k; s->out_e[--s->out0[s->e[k].up + 1]] = k; }
    /* now [i + 1] is where i starts */
    for (int i = 0; i < s->n; ++i) { s->in0[i] = s->in0[i + 1]; s->out0[i] = s->out0[i + 1]; }
    s->in0[s->n] = s->out0[s->n] = s->n_edges;
}

static bool arrange(Graph* g, Graph* one, Plan* p, RataAppState* st, uint8_t scope, const bool* sel_nodes, const bool* sel_notes) {
    int count = 0;
    g->st = st;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        g->in[i] = nd->used && nd->variant == scope && (!sel_nodes || sel_nodes[i]);
        if (g->in[i]) count++;
    }
    if (count == 0) return false;
    build_graph(g);
    fill_curve(g);

    bool on_map[RATA_MAX_NOTES], move[RATA_MAX_NOTES];
    for (int k = 0; k < rata_top.notes; ++k) {
        const RataNote* t = &st->notes[k];
        on_map[k] = t->used && t->kind == RATA_NOTE_MAP && t->variant == scope;
        move[k]   = on_map[k] && (!sel_nodes || (sel_notes && sel_notes[k]));
    }
    Box nets[MAX_N];
    int size[MAX_N] = { 0 };
    for (int n = 0; n < g->n_nets; ++n) nets[n] = kNoBox;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!g->in[i]) continue;
        size[g->net[i]]++;
        box_add(&nets[g->net[i]], st->nodes[i].x, st->nodes[i].y, st->nodes[i].w, st->nodes[i].h);
    }
    attach_notes(g, move, nets, p);

    /* Blocks: the networks, the single nodes with a note beside them, the rest of the single nodes */
    int  blk[MAX_N], num[MAX_N], loose = -1;
    bool noted[MAX_N] = { false };
    for (int k = 0; k < rata_top.notes; ++k) if (p->note_of[k] >= 0) noted[p->note_of[k]] = true;
    for (int n = 0; n < g->n_nets; ++n) {
        if (size[n] > 1 || noted[n]) { blk[n] = p->n; p->b[p->n++].old = nets[n]; }
        else blk[n] = -1;
    }
    for (int n = 0; n < g->n_nets; ++n) {
        if (blk[n] >= 0) continue;
        if (loose < 0) { loose = p->n++; p->b[loose].old = kNoBox; p->b[loose].cls = 3; }
        blk[n] = loose;
        box_add(&p->b[loose].old, nets[n].x0, nets[n].y0, nets[n].x1 - nets[n].x0, nets[n].y1 - nets[n].y0);
    }
    for (int k = 0; k < rata_top.notes; ++k) if (p->note_of[k] >= 0) p->note_of[k] = blk[p->note_of[k]];
    for (int i = 0; i < rata_top.nodes; ++i) p->of[i] = g->in[i] ? blk[g->net[i]] : -1;

    for (int n = 0; n < g->n_nets; ++n) {
        if (blk[n] == loose) continue;
        take_net(g, n, one, num);
        Net* t = net_build(one, 0);
        if (!t || !layout_net(one, t)) { net_free(t); return false; }
        bool audio = false, video = false;
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (g->net[i] != n) continue;
            p->x[i] = t->x[num[i]];
            p->y[i] = t->y[num[i]];
            int lg = loose_group(&st->nodes[i]);
            if (lg < 4) audio = true; else if (lg < 8) video = true;
        }
        p->b[blk[n]].cls = video ? (audio ? 1 : 2) : 0;
        net_free(t);
    }
    if (loose >= 0) place_loose(st, p, loose);
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (p->of[i] < 0) continue;
        Block* b = &p->b[p->of[i]];
        b->w = fmax(b->w, p->x[i] + st->nodes[i].w);
        b->h = fmax(b->h, p->y[i] + st->nodes[i].h);
    }
    for (int b = 0; b < p->n; ++b) place_notes(st, p, b);
    rank_blocks(p);
    pack(p);

    /* The whole stays centered where it was, beside what it would cover */
    Box was = kNoBox, now = kNoBox;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (p->of[i] < 0) continue;
        const RataNode* nd = &st->nodes[i];
        box_add(&was, nd->x, nd->y, nd->w, nd->h);
        box_add(&now, p->b[p->of[i]].x + p->x[i], p->b[p->of[i]].y + p->y[i], nd->w, nd->h);
    }
    for (int k = 0; k < rata_top.notes; ++k) {
        if (p->note_of[k] < 0) continue;
        const RataNote* t = &st->notes[k];
        box_add(&was, t->x, t->y, t->w, t->h);
        box_add(&now, p->b[p->note_of[k]].x + p->nx[k], p->b[p->note_of[k]].y + p->ny[k], t->w, t->h);
    }
    double w = now.x1 - now.x0, h = now.y1 - now.y0;
    double x = floor(0.5 * (was.x0 + was.x1 - w) + 0.5), y = floor(0.5 * (was.y0 + was.y1 - h) + 0.5);

    for (int i = 0; i < rata_top.nodes; ++i) {
        /* Inside a variant its input stays in place: all the positions share it */
        if (p->of[i] < 0 || st->nodes[i].kind != RATA_NODE_VAR_IN) continue;
        x = floor(st->nodes[i].x - (p->b[p->of[i]].x + p->x[i] - now.x0) + 0.5);
        y = floor(st->nodes[i].y - (p->b[p->of[i]].y + p->y[i] - now.y0) + 0.5);
    }

    Box ob[MAX_N + RATA_MAX_NOTES];
    int no = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || nd->variant != scope || p->of[i] >= 0) continue;
        ob[no++] = (Box){ nd->x - GAP_X, nd->y - GAP_Y, nd->x + nd->w + GAP_X, nd->y + nd->h + GAP_Y };
    }
    for (int k = 0; k < rata_top.notes; ++k) {
        if (!on_map[k] || p->note_of[k] >= 0) continue;
        const RataNote* t = &st->notes[k];
        double gx = move[k] ? GAP_NET : GAP_X, gy = move[k] ? GAP_NET : GAP_Y;
        ob[no++] = (Box){ t->x - gx, t->y - gy, t->x + t->w + gx, t->y + t->h + gy };
    }
    find_free(ob, no, w, h, &x, &y);

    bool moved = false;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (p->of[i] < 0) continue;
        float nx = (float)(x - now.x0 + p->b[p->of[i]].x + p->x[i]), ny = (float)(y - now.y0 + p->b[p->of[i]].y + p->y[i]);
        if (st->nodes[i].x != nx || st->nodes[i].y != ny) moved = true;
        st->nodes[i].x = nx;
        st->nodes[i].y = ny;
    }
    for (int k = 0; k < rata_top.notes; ++k) {
        if (p->note_of[k] < 0) continue;
        float nx = (float)(x - now.x0 + p->b[p->note_of[k]].x + p->nx[k]), ny = (float)(y - now.y0 + p->b[p->note_of[k]].y + p->ny[k]);
        if (st->notes[k].x != nx || st->notes[k].y != ny) moved = true;
        st->notes[k].x = nx;
        st->notes[k].y = ny;
    }
    return moved;
}

typedef struct Job {
    RataAppState* st;
    uint8_t       scope;
    const bool   *nodes, *notes;
    bool          moved;
} Job;

static DWORD WINAPI arrange_thread(LPVOID arg) {
    Job*   j = (Job*)arg;
    Graph* g = (Graph*)calloc(1, sizeof(*g));
    Graph* o = (Graph*)calloc(1, sizeof(*o));
    Plan*  p = (Plan*)calloc(1, sizeof(*p));
    j->moved = g && o && p && arrange(g, o, p, j->st, j->scope, j->nodes, j->notes);
    free(g);
    free(o);
    free(p);
    return 0;
}

/* On a thread of its own for its stack: the tables are as big as the biggest map */
bool rata_arrange(RataAppState* st, uint8_t scope, const bool* sel_nodes, const bool* sel_notes) {
    if (!st) return false;
    Job    j = { st, scope, sel_nodes, sel_notes, false };
    HANDLE h = CreateThread(NULL, 64u << 20, arrange_thread, &j, STACK_SIZE_PARAM_IS_A_RESERVATION, NULL);
    if (!h) return false;
    WaitForSingleObject(h, INFINITE);
    CloseHandle(h);
    return j.moved;
}
