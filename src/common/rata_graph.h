#ifndef RATA_GRAPH_H
#define RATA_GRAPH_H

/* Node graph rules: pins, media types, which wires are allowed, processing order and
   upstream/downstream queries. Shared by the canvas, the config loader and the engines. */

#include "rata_types.h"

typedef enum RataMedia {
    RATA_MEDIA_NONE  = 0,
    RATA_MEDIA_AUDIO = 1,
    RATA_MEDIA_VIDEO = 2
} RataMedia;

#define RATA_GRAPH_MAX_CHAIN 256

const RataBus* rata_graph_bus(const RataAppState* st, uint32_t bus_id);    /* NULL: there is none with that id */
float     rata_graph_bus_w(const RataAppState* st, uint32_t bus_id);       /* width of its nodes: that of a card, more when its channels need it */
float     rata_graph_pin_x(const RataAppState* st, int node, bool is_in, int pin);   /* of a pin, from the left edge of the node */
void      rata_graph_pin_counts(const RataAppState* st, int node, int* out_in, int* out_out);
RataMedia rata_graph_pin_media(const RataAppState* st, int node, bool is_in, int pin);

/* True when a new wire src_node:src_pin -> dst_node:dst_pin is allowed (media types,
   per-kind rules, single-input pins, duplicates, no Layout inside a Layout, no cycles). */
bool rata_graph_can_connect(const RataAppState* st, int src_node, int src_pin, int dst_node, int dst_pin);
/* The same rules without the variant scope check (both ends in one scope): the wires a
   variant makes from its port wires cross it on purpose. */
bool rata_graph_can_connect_any_scope(const RataAppState* st, int src_node, int src_pin, int dst_node, int dst_pin);

/* Removes every wire that is no longer valid (bad indices, rules). Returns removed count. */
int  rata_graph_prune_invalid(RataAppState* st);

/* Processing order of nodes 0 .. n-1 so that every node comes after the nodes feeding it, from
   the edges src[e] -> dst[e] that order them (leave out wires into a Bus: it is read at the start
   of a step and written at the end). Works on bare arrays so engines can run it on their
   snapshots. out_order takes n entries, work 2 * n + 1 + n_edges. */
void rata_graph_topo_order(int n, const int* src, const int* dst, int n_edges, int* out_order, int* work);

/* Walks upstream from src_node through Video Processors. Writes the processors in
   processing order (closest to the root first) and returns the root node (Screen or
   Layout), or -1 when the chain is open. */
int  rata_graph_video_upstream(const RataAppState* st, int src_node, int* out_procs, int max_procs, int* out_nprocs);

/* Source node of the single wire into a video input pin (pin 0), or -1. */
int  rata_graph_video_input(const RataAppState* st, int node);

/* Encoders wired into an Export node (no duplicates, ascending node index). */
void rata_graph_export_encoders(const RataAppState* st, int export_node,
                                int* out_venc, int* out_nv, int* out_aenc, int* out_na, int max_each);

#endif
