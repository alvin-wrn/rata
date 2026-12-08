#ifndef RATA_LIBRARY_H
#define RATA_LIBRARY_H

/* Library: everything that can be put on the map, in the order a signal flows through it.
   Sources (audio inputs, apps, loopbacks, monitors, cameras, app windows), Process (audio
   and video processors), Mix (buses, layouts), Output (encoders, exports, speakers) and
   Presets (the user's own, then the others by category). A search field filters across all of
   them. Every entry is the Add action that makes its node, so the library, the Add menu and drag-and-drop all add nodes the same way. */

#include "common/rata_types.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"
#include "ui/rata_menu.h"
#include "ui/rata_svg_icons.h"
#include "ui/rata_textedit.h"

typedef enum RataLibSection {
    RATA_LIB_SOURCES = 0,
    RATA_LIB_PROCESS,
    RATA_LIB_MIX,
    RATA_LIB_OUTPUT,
    RATA_LIB_PRESETS,
    RATA_LIB_SECTION_COUNT
} RataLibSection;

typedef enum RataLibCtx {
    RATA_LIB_CTX_NONE = 0,
    RATA_LIB_CTX_BUS,       /* ctx_idx: bus index */
    RATA_LIB_CTX_LAYOUT,    /* ctx_idx: layout index */
    RATA_LIB_CTX_PRESET     /* ctx_idx: preset index */
} RataLibCtx;

typedef struct RataLibItem {
    RataMenuResult act;          /* what adding it does */
    RataNodeKind   kind;         /* node kind it makes */
    RataIconId     icon;
    COLORREF       col;
    char           name[96];     /* UTF-8 */
    wchar_t        meta[40];     /* right-hand detail */
    const char*    tags;         /* extra search words (lower case), NULL none */
    wchar_t        dev_id[256];  /* device entries: found again by id when dropped */
    int            on_map;       /* nodes of it on the map */
    uint8_t        ctx;          /* RataLibCtx */
    int16_t        ctx_idx;
    int16_t        group;
    bool           action_row;   /* "New bus...", "New layout..." */
} RataLibItem;

#define RATA_LIB_MAX_ITEMS 4096
#define RATA_LIB_MAX_ROWS  4200

typedef struct RataLibRow {
    RECT    r;
    uint8_t type;      /* 0 group header, 1 item, 2 empty-group text */
    int16_t group;
    int16_t item;
} RataLibRow;

typedef struct RataLibrary {
    bool        open;
    int         section;
    int         scroll[RATA_LIB_SECTION_COUNT + 1];   /* pixels; last = search results */
    wchar_t     search[64];
    RataTextEdit search_te;                           /* edits search */
    bool        search_focus;
    uint32_t    collapsed;                            /* bit per group */
    int         ctx_item;                             /* entry whose context menu is open, -1 */

    RECT        r_panel;
    RECT        r_close;
    RECT        r_search;
    RECT        r_search_clear;
    RECT        r_tabs[RATA_LIB_SECTION_COUNT];
    RECT        r_list;
    int         max_scroll;

    int         n_items;
    RataLibItem items[RATA_LIB_MAX_ITEMS];
    int         n_rows;
    RataLibRow  rows[RATA_LIB_MAX_ROWS];
} RataLibrary;

typedef struct RataLibFonts {
    HFONT title, bold, reg, sm, xs;
} RataLibFonts;

void rata_library_init(RataLibrary* lib);

/* Draws the panel at rect (or clears the hit boxes when closed) */
void rata_library_render(RataLibrary* lib, RataSurface* s, RECT rect, const RataAppState* st,
                         const RataTheme* th, const RataLibFonts* f, POINT mouse);

/* Entry under pt (only real entries, not headers), NULL when none */
const RataLibItem* rata_library_item_at(const RataLibrary* lib, POINT pt);
/* Group header under pt, -1 when none */
int  rata_library_header_at(const RataLibrary* lib, POINT pt);
void rata_library_toggle_group(RataLibrary* lib, int group);
void rata_library_scroll(RataLibrary* lib, int dy);
bool rata_library_searching(const RataLibrary* lib);
/* True when the shown entries include live device lists (apps / windows are polled then) */
bool rata_library_shows_sources(const RataLibrary* lib);

#endif
