#ifndef RATA_TABLES_H
#define RATA_TABLES_H

/* What the user builds is seven tables of the state: nodes, wires, notes, port wires, buses, layouts
   and variants. Undo and the shared workspaces go over them without knowing what each one holds. */

#include "common/rata_types.h"

enum { RATA_T_NODES, RATA_T_WIRES, RATA_T_NOTES, RATA_T_PWIRES, RATA_T_BUSES, RATA_T_LAYOUTS, RATA_T_VARIANTS, RATA_T_COUNT };

uint32_t rata_table_size(int t);                                /* bytes of one item */
int      rata_table_cap(int t);
int      rata_table_top(int t);
void     rata_table_raise(int t, int slot);                     /* that slot is about to be used */
void*    rata_table_at(const RataAppState* st, int t, int i);
/* Parked ones (variant positions not shown) are part of the map too */
bool     rata_table_kept(const RataAppState* st, int t, int i);
void     rata_table_clear(RataAppState* st, int t, int i);

#endif
