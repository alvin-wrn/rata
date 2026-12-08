#ifndef RATA_UNDO_H
#define RATA_UNDO_H

/* Undo / redo of everything the user builds: nodes and their settings, wires, notes, buses
   and layouts. Not recorded: the view (zoom, pan, theme), devices, selections.

   Each step is a snapshot of that part of the state that shares what did not change with the
   others. Changes are found by comparing, so
   every edit anywhere is undoable without the edit code knowing: once the state differs
   from the last recorded one and has stayed the same for a moment while nothing is being
   dragged, the old state becomes an undo step. A slider drag or a typed value is one step. */

#include <windows.h>
#include <stdbool.h>
#include "common/rata_types.h"

#define RATA_UNDO_MAX     1000
#define RATA_UNDO_BYTES   (256u * 1024u * 1024u)  /* older steps are dropped past it */
#define RATA_UNDO_SETTLE  350u                    /* ms the state must stay unchanged */

typedef struct RataUndoSnap RataUndoSnap;

typedef struct RataUndo {
    RataUndoSnap* base;        /* the state as last recorded */
    RataUndoSnap* pending;     /* a newer state, waiting to settle */
    DWORD         pending_since;
    RataUndoSnap* undo[RATA_UNDO_MAX];
    int           n_undo;
    RataUndoSnap* redo[RATA_UNDO_MAX];
    int           n_redo;
    size_t        bytes;       /* of all of them; what several share counts once */
} RataUndo;

void rata_undo_init(RataUndo* u, const RataAppState* st);
void rata_undo_free(RataUndo* u);

/* Call often. busy: something is being dragged or typed (the step is not closed yet);
   force: record a pending change now. True when a step was recorded. */
bool rata_undo_poll(RataUndo* u, const RataAppState* st, bool busy, DWORD now, bool force);

bool rata_undo_can_undo(const RataUndo* u);
bool rata_undo_can_redo(const RataUndo* u);

/* Puts the previous / next recorded state back into st (after recording any pending change).
   Live-only fields (bus and camera registration, a layout's solo view) are kept from st.
   False when there is nothing to undo / redo. The caller brings the engine up to date. */
bool rata_undo_undo(RataUndo* u, RataAppState* st);
bool rata_undo_redo(RataUndo* u, RataAppState* st);

/* Puts another state's map (an opened project) into st as one undoable step */
bool rata_undo_load(RataUndo* u, RataAppState* st, const RataAppState* from);

/* The current state becomes the recorded one without adding a step (after the caller's
   own adjustments to a restored state) */
void rata_undo_rebase(RataUndo* u, const RataAppState* st);

/* Someone else changed one item of a table (rata_tables.h) from `was` to `now`, NULL: it was not there,
   or is not any more. It becomes part of every step, so undoing only takes back what was done here. */
void rata_undo_merge(RataUndo* u, int t, int slot, const void* was, const void* now);
/* The next ids moved on because of them */
void rata_undo_ids(RataUndo* u, const RataAppState* st);

#endif
