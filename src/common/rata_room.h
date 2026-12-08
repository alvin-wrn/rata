#ifndef RATA_ROOM_H
#define RATA_ROOM_H

/* How large each node is on the map, and the room the others give it.

   All the nodes are cards of one size, except the analyzers: what they see is in the node, so each is as large as that
   needs (with the settings it has now). */

#include "rata_types.h"

#define RATA_CARD_W       168.0f
#define RATA_CARD_H       68.0f
#define RATA_ROOM_HEAD    26.0f   /* of an analyzer: its name, above what it sees */
#define RATA_ROOM_SCALE   0.6f    /* what it sees is laid out in units of its own, this large on the map */
#define RATA_PICTURE_H    200     /* the picture of a Monitor or an Attention goes in this height, whatever its shape */

/* The size of a node, in map units */
void rata_node_room(const RataAppState* st, const RataNode* nd, float* w, float* h);

/* A pin at the fraction f of a card's edge, from the left side of the node: wider nodes keep their pins as close
   together as a card's, in the middle, so what comes from a card goes straight down */
static inline float rata_pin_offset(const RataNode* nd, float f) {
    return nd->w > RATA_CARD_W ? 0.5f * nd->w + (f - 0.5f) * RATA_CARD_W : f * nd->w;
}

/* Gives every node its size. One that grows does it around its middle, downwards, and what was beside or below it (notes
   too) moves away as much as needed: rows stay rows, columns stay columns and no gap that was free gets covered. One that
   shrinks moves nothing. Every map and every position of a variant by itself. True when some size changed. */
bool rata_make_room(RataAppState* st);

#endif
