#ifndef RATA_CATALOG_H
#define RATA_CATALOG_H

/* The processor catalog the library and the menus share: which types are active processors
   (they change the signal) and which are analyzers (they only look at it), in what order, by
   family, and with which icon. */

#include "common/rata_types.h"
#include "ui/rata_svg_icons.h"

/* Types of `kind` (RATA_NODE_AUDIO_PROC or RATA_NODE_VIDEO_PROC), processors or analyzers, in
   catalog order. Returns how many were written. */
int            rata_catalog_list(RataNodeKind kind, bool analyzers, int* out, int cap);
const wchar_t* rata_catalog_family(RataNodeKind kind, int type);
/* Families in one list share an id; menus put a separator where it changes. */
int            rata_catalog_family_id(RataNodeKind kind, int type);
RataIconId     rata_catalog_icon(RataNodeKind kind, int type);

#endif
