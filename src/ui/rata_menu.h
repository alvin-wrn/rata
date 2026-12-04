#ifndef RATA_MENU_H
#define RATA_MENU_H

#include "common/rata_types.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

typedef enum RataMenuAction {
    RATA_ACT_NONE = 0,
    RATA_ACT_ZOOM_20,
    RATA_ACT_ZOOM_40,
    RATA_ACT_ZOOM_60,
    RATA_ACT_ZOOM_80,
    RATA_ACT_ZOOM_100,
    RATA_ACT_ZOOM_120,
    RATA_ACT_ZOOM_140,
    RATA_ACT_ZOOM_160,
    RATA_ACT_ZOOM_180,
    RATA_ACT_ZOOM_200,
    RATA_ACT_ZOOM_SET_VALUE,
    RATA_ACT_LOCATE_CENTER,
    RATA_ACT_LOCATE_LEFT,
    RATA_ACT_LOCATE_RIGHT,
    RATA_ACT_LOCATE_TOP,
    RATA_ACT_LOCATE_BOTTOM,
    RATA_ACT_VIEW_DOTS,
    RATA_ACT_VIEW_GRID
} RataMenuAction;

typedef enum RataMenuGroup {
    RATA_GRP_ROOT = 0,
    RATA_GRP_ORG,
    RATA_GRP_ZOOM,
    RATA_GRP_LOCATE,
    RATA_GRP_VIEW
} RataMenuGroup;

typedef struct RataMenuState {
    bool open;
    int  anchor_x;
    int  anchor_y;
    int  client_w;
    int  client_h;

    /* Active cascading path: level 0 = Root, level 1 = Org, level 2 = Leaf submenu */
    int  hov_row[3];
    int  open_sub[2]; /* submenu opened by level 0 / level 1 (-1 if none) */
    RECT panel_rc[3];
    bool panel_vis[3];
} RataMenuState;

void rata_menu_open(RataMenuState* m, int x, int y, int client_w, int client_h);
void rata_menu_close(RataMenuState* m);
bool rata_menu_on_move(RataMenuState* m, int x, int y);
RataMenuAction rata_menu_on_click(RataMenuState* m, int x, int y, bool* out_consumed);
void rata_menu_render(RataMenuState* m, RataSurface* s, const RataViewConfig* cfg, const RataTheme* th, HFONT font);

#endif
