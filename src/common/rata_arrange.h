#ifndef RATA_ARRANGE_H
#define RATA_ARRANGE_H

/* Automatic arrangement of a map.

   Pins are on the top (inputs) and bottom (outputs) edges of the nodes, so the signal runs down:
   sources on the first row, outputs and exports on the last, everything else as near to them as
   the wiring allows. Nodes joined by wires make a network. Each network is laid out on its own
   (few crossings, chains truly straight: pin over pin) and the networks go side by side with a
   wider gap, the ones of the same medium together, in the order they are now on the map. Nodes
   without wires end in one block, by family. Notes beside a network move with it; the others
   stay where they are and nothing is put over them.

   Arranging an arranged map changes nothing. */

#include "rata_types.h"

/* Arranges the nodes of the map `scope` (0 the main map, v + 1 the inside of variant v) around
   their present center. sel_nodes (RATA_MAX_NODES): only those, clear of all the others, with the
   map notes of sel_notes (RATA_MAX_NOTES); both NULL: the whole map. Only positions change.
   True when something moved. */
bool rata_arrange(RataAppState* st, uint8_t scope, const bool* sel_nodes, const bool* sel_notes);

#endif
