#ifndef RATA_VARIANT_H
#define RATA_VARIANT_H

/* Variants: a group of nodes with several positions, shown on the main map as one Variant
   node. Every position keeps its own nodes, settings and wiring; switching swaps what is
   inside while the rest of the map stays as it is.

   The inside is a map of its own (the nodes whose variant is the slot + 1) with two fixed
   nodes: Variant In gives what reaches the Variant node's inputs, Variant Out takes what
   leaves by its outputs (video, audio L, audio R). The wires on those three nodes are port
   wires: an outer one joins a map node to the Variant node, an inner one joins Variant In
   or Variant Out to a node inside. The engine plays plain wires made from them (derived
   wires); the maps draw the port wires.

   The nodes of positions that are not active are parked: their slot stays taken (parked)
   while used is false, so the engines and the maps skip them. Slot finders must ask
   rata_node_slot_free / rata_wire_slot_free instead of testing used. */

#include "rata_types.h"
#include "rata_graph.h"

/* Variant, Variant In and Variant Out: the nodes a variant puts on the maps */
bool      rata_variant_is_special(RataNodeKind k);
/* Kinds a variant can hold: sources, processors and layouts */
bool      rata_variant_kind_ok(RataNodeKind k);
bool      rata_node_slot_free(const RataAppState* st, int i);
bool      rata_wire_slot_free(const RataAppState* st, int i);
bool      rata_note_slot_free(const RataAppState* st, int i);
/* A free slot of each table, -1 when full. rata_top covers it from then on. */
int       rata_take_node_slot(const RataAppState* st);
int       rata_take_wire_slot(const RataAppState* st);
int       rata_take_pwire_slot(const RataAppState* st);
int       rata_take_note_slot(const RataAppState* st);
int       rata_take_bus_slot(const RataAppState* st);
int       rata_take_layout_slot(const RataAppState* st);
int       rata_take_variant_slot(const RataAppState* st);
/* In a shared workspace everyone has slots of their own, 0 .. 15, so what two people add at once does not meet. -1: alone */
extern int rata_slot_lane;
/* A slot the caller chose is about to be used */
void      rata_top_raise(volatile int* top, int slot);
RataMedia rata_variant_port_media(int pin);
/* Label of position k: its name, else its number */
void      rata_variant_pos_label(const RataVariant* va, int k, char* out, int cap);

/* Variant slot of a node inside a variant (used or parked), -1 when it belongs to none */
int       rata_variant_of_node(const RataAppState* st, int node);
/* The Variant, Variant In or Variant Out node of variant v, -1 when missing */
int       rata_variant_node(const RataAppState* st, int v, RataNodeKind kind);
/* The port behind a pin of a Variant / Variant In / Variant Out node: false for any other pin */
bool      rata_variant_pin_port(const RataAppState* st, int node, bool is_in, int pin, int* v, int* side, bool* inner);
/* The ends of a port wire on the map that shows it: source node:pin -> destination node:pin */
bool      rata_variant_pwire_ends(const RataAppState* st, int pw, int* sn, int* sp, int* dn, int* dp);

/* Makes the derived wires again from the port wires (after writing back the settings the
   map changed on them); also puts back a missing Variant / Variant In / Variant Out node
   and drops the ones whose variant is gone. Returns how many port wire pairs were refused
   by the graph rules. */
int       rata_variant_rebuild(RataAppState* st);
/* Copies the settings of the derived wires (Layout views edited on the map) to their port wires */
void      rata_variant_writeback(RataAppState* st);
/* Changes whenever a rebuild is due (port wires, membership, positions, the plain wiring) */
uint32_t  rata_variant_signature(const RataAppState* st);

/* Creates a variant from the selected nodes (and selected map notes, optional); the wires
   that crossed the selection become port wires. Its Variant node takes the selection's
   place on the map. Returns the variant slot, or -1 with *err set. */
int       rata_variant_create(RataAppState* st, const bool* sel_nodes, const bool* sel_notes, const char** err);
/* Removes the variant and puts the nodes of the active position where its Variant node was,
   joined again to the map by plain wires where the ports joined them. The other positions
   are dropped. */
bool      rata_variant_dissolve(RataAppState* st, int v);
/* A new position starting as a copy of the active one; it becomes the active one */
bool      rata_variant_add_position(RataAppState* st, int v, const char** err);
bool      rata_variant_switch(RataAppState* st, int v, int pos);
bool      rata_variant_delete_position(RataAppState* st, int v, int pos);

/* A new wire src -> dst where one end at least is a pin of a Variant / Variant In / Variant
   Out node: it becomes a port wire (Variant In straight to Variant Out included). */
bool      rata_variant_connect_pins(RataAppState* st, int sn, int sp, int dn, int dp, const char** err);
/* A new node added inside variant v joins its active position */
bool      rata_variant_join(RataAppState* st, int v, int node);
/* Removes a port wire */
void      rata_variant_remove_pwire(RataAppState* st, int pw);

#endif
