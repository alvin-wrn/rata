#ifndef RATA_VARIANT_H
#define RATA_VARIANT_H

/* Variants: a box around some nodes with several positions. Every position keeps its own
   nodes, settings and wiring; switching swaps what is inside the box while the rest of the
   map stays as it is. The box reaches the map through its ports (top: video in, audio in
   L/R; bottom: the same three out). A port pin joins the port wires that reach it from
   outside with the port wires that leave it inside: the engine plays plain wires made from
   them (derived wires), the map draws the port wires.

   The nodes of positions that are not active are parked: their slot stays taken (parked)
   while used is false, so the engines and the map skip them. Slot finders must ask
   rata_node_slot_free / rata_wire_slot_free instead of testing used. */

#include "rata_types.h"
#include "rata_graph.h"

/* World geometry of the box */
#define RATA_VAR_PAD_X     36.0f
#define RATA_VAR_PAD_TOP   66.0f   /* port pins on the edge, then the header row */
#define RATA_VAR_PAD_BOT   40.0f
#define RATA_VAR_MIN_W     340.0f
#define RATA_VAR_MIN_H     190.0f
#define RATA_VAR_HEADER_Y  14.0f   /* header row top, from the box top */
#define RATA_VAR_HEADER_H  28.0f
#define RATA_VAR_NAME_X    14.0f   /* name, then the position tabs and the + tab */
#define RATA_VAR_NAME_W    124.0f
#define RATA_VAR_TAB_W     24.0f   /* narrowest tab (its number) */
#define RATA_VAR_TAB_CHAR  7.0f    /* tab width per character of a position name */
#define RATA_VAR_TAB_GAP   4.0f

/* World rectangle of position tab k in the header (k == n_pos: the + tab); a named position
   gets a wider tab */
void      rata_variant_tab_rect(const RataVariant* va, int k, float* x, float* y, float* w, float* h);
/* Label of position k: its name, else its number */
void      rata_variant_pos_label(const RataVariant* va, int k, char* out, int cap);

/* Resize edges, as given to rata_variant_resize */
#define RATA_VAR_EDGE_L 1
#define RATA_VAR_EDGE_R 2
#define RATA_VAR_EDGE_T 4
#define RATA_VAR_EDGE_B 8
/* Moves the given edges of the box to the world point; the box never gets smaller than what
   it holds, nor than its header */
void      rata_variant_resize(RataAppState* st, int v, int edges, float wx, float wy);

bool      rata_variant_kind_ok(RataNodeKind k);
bool      rata_node_slot_free(const RataAppState* st, int i);
bool      rata_wire_slot_free(const RataAppState* st, int i);
bool      rata_note_slot_free(const RataAppState* st, int i);
/* A map note dropped on the map: inside a box it belongs to its active position, outside to none */
void      rata_variant_note_place(RataAppState* st, int note);
RataMedia rata_variant_port_media(int pin);
/* Variant slot of a node (used or parked), -1 when it belongs to none */
int       rata_variant_of_node(const RataAppState* st, int node);
/* World position of a port pin: side 0 the input port on top, 1 the output port at the bottom */
void      rata_variant_port_world(const RataAppState* st, int v, int side, int pin, float* wx, float* wy);
/* Topmost variant whose box holds the world point, -1 when none */
int       rata_variant_at_point(const RataAppState* st, float wx, float wy);

/* Makes the derived wires again from the port wires (after writing back the settings the
   map changed on them). Returns how many port wire pairs were refused by the graph rules. */
int       rata_variant_rebuild(RataAppState* st);
/* Copies the settings of the derived wires (Layout views edited on the map) to their port wires */
void      rata_variant_writeback(RataAppState* st);
/* Changes whenever a rebuild is due (port wires, membership, positions, the plain wiring) */
uint32_t  rata_variant_signature(const RataAppState* st);
/* Grows the box to hold the nodes of the active position (a new box: fits it around them) */
void      rata_variant_fit(RataAppState* st, int v);
/* Moves the box with every node and map note of every position */
void      rata_variant_move(RataAppState* st, int v, float dx, float dy);

/* Creates a variant from the selected nodes (and selected map notes, optional); the wires
   that crossed the selection become port wires. Returns the variant slot, or -1 with *err set. */
int       rata_variant_create(RataAppState* st, const bool* sel_nodes, const bool* sel_notes, const char** err);
/* Removes the box and keeps the nodes of the active position, joined again to the map by
   plain wires where the ports joined them. The other positions are dropped. */
bool      rata_variant_dissolve(RataAppState* st, int v);
/* A new position starting as a copy of the active one; it becomes the active one */
bool      rata_variant_add_position(RataAppState* st, int v, const char** err);
bool      rata_variant_switch(RataAppState* st, int v, int pos);
bool      rata_variant_delete_position(RataAppState* st, int v, int pos);

/* Wires a node pin to a port pin. A node of the variant gets an inner port wire (input port
   -> its input, its output -> output port), any other node an outer one (its output -> input
   port, output port -> its input). */
bool      rata_variant_connect(RataAppState* st, int v, int side, int pin, int node, bool node_is_in,
                               int node_pin, const char** err);
/* Inside the box, an input port pin straight to an output port pin */
bool      rata_variant_connect_through(RataAppState* st, int v, int in_pin, int out_pin, const char** err);
/* A node without wires dropped inside the box joins its active position */
bool      rata_variant_join(RataAppState* st, int v, int node);
/* Removes a port wire */
void      rata_variant_remove_pwire(RataAppState* st, int pw);

#endif
