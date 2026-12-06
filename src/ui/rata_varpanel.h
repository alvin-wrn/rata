#ifndef RATA_VARPANEL_H
#define RATA_VARPANEL_H

/* The floating panel that shows the inside of a variant: a frame over the dimmed main map with
   a header (variant name, close), the map of the inside (drawn by rata_canvas in `map`) and a
   bar with the positions (name, key; click switches, the key part sets the key, + adds one).
   This module lays it out, draws its chrome and says what a point hits; rata_window acts. */

#include "common/rata_types.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

typedef enum RataVarPanelPart {
    RATA_VP_NONE = 0,
    RATA_VP_OUTSIDE,     /* the dimmed map around the panel */
    RATA_VP_FRAME,       /* header or bar background */
    RATA_VP_MAP,         /* the inside map */
    RATA_VP_CLOSE,
    RATA_VP_NAME,        /* the variant name in the header */
    RATA_VP_CHIP,        /* position `pos`: its name part */
    RATA_VP_KEY,         /* position `pos`: its key part */
    RATA_VP_ADD          /* the + chip */
} RataVarPanelPart;

typedef struct RataVarPanelHit {
    int part;            /* RataVarPanelPart */
    int pos;
} RataVarPanelHit;

typedef struct RataVarPanel {
    RECT frame, header, name, close, map, bar;
    RECT chip[RATA_VARIANT_MAX_POS];   /* whole chip (name part + key part) */
    RECT key[RATA_VARIANT_MAX_POS];    /* key part */
    RECT add;
    int  n_chips;
} RataVarPanel;

/* Lays the panel out inside the canvas area; text is measured with hdc */
void            rata_varpanel_layout(RataVarPanel* p, RECT canvas, const RataVariant* va, HDC hdc,
                                     HFONT f_label, HFONT f_key);
RataVarPanelHit rata_varpanel_hit(const RataVarPanel* p, POINT pt);
/* Dims the main map and draws the panel's shadow (before the inside map is drawn in p->map) */
void            rata_varpanel_render_back(RataSurface* s, const RataVarPanel* p, RECT canvas, const RataTheme* th);
/* Header and positions bar (after the inside map). capture_pos: the position whose key is
   being typed, -1 none. */
void            rata_varpanel_render_chrome(RataSurface* s, const RataVarPanel* p, const RataVariant* va,
                                            const RataTheme* th, HFONT f_bold, HFONT f_sm, HFONT f_reg,
                                            RataVarPanelHit hov, int capture_pos);

#endif
