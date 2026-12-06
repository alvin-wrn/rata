#ifndef RATA_SVG_ICONS_H
#define RATA_SVG_ICONS_H

#include "ui/rata_draw.h"

typedef enum RataIconId {
    RATA_ICON_LOGO = 0,
    RATA_ICON_SUN,
    RATA_ICON_MOON,
    RATA_ICON_MINIMIZE,
    RATA_ICON_MAXIMIZE,
    RATA_ICON_RESTORE,
    RATA_ICON_CLOSE,
    RATA_ICON_CHECK,
    RATA_ICON_CHEVRON_RIGHT,
    RATA_ICON_CHEVRON_DOWN,
    RATA_ICON_LAYERS,
    RATA_ICON_ZOOM,
    RATA_ICON_LOCATE,
    RATA_ICON_DOTS,
    RATA_ICON_GRID,
    RATA_ICON_PLUS,
    RATA_ICON_MIC,
    RATA_ICON_LOOPBACK,
    RATA_ICON_BUS,
    RATA_ICON_SPEAKER,
    RATA_ICON_EDIT,
    RATA_ICON_TRASH,
    RATA_ICON_SCREEN,
    RATA_ICON_LAYOUT,
    RATA_ICON_CAMERA,
    RATA_ICON_WINDOW,
    RATA_ICON_AUDIO,
    RATA_ICON_VIDEO,
    RATA_ICON_SLIDERS,
    RATA_ICON_ENCODER,
    RATA_ICON_EXPORT,
    RATA_ICON_STREAM,
    RATA_ICON_NOTE,
    RATA_ICON_PRESET,
    RATA_ICON_SEARCH,
    RATA_ICON_SOURCES,
    RATA_ICON_MIX,
    RATA_ICON_SWAP,
    RATA_ICON_COUNT
} RataIconId;

/* Renders a 24x24 viewBox SVG icon centered into `dst` with anti-aliased vector strokes/fills. */
void rata_draw_svg_icon(RataSurface* s, RataIconId id, RECT dst, float size_px, COLORREF col, float alpha);

#endif
