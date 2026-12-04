#ifndef RATA_CANVAS_H
#define RATA_CANVAS_H

#include "common/rata_types.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

typedef struct RataCanvasAnim {
    bool  active;
    float target_zoom;
    float target_pan_x;
    float target_pan_y;
} RataCanvasAnim;

void rata_canvas_world_to_screen(const RataViewConfig* cfg, RECT vp, float wx, float wy, float* out_sx, float* out_sy);
void rata_canvas_screen_to_world(const RataViewConfig* cfg, RECT vp, float sx, float sy, float* out_wx, float* out_wy);

void rata_canvas_pan_by_pixels(RataViewConfig* cfg, RataCanvasAnim* anim, float dx_px, float dy_px);
void rata_canvas_zoom_at_screen(RataViewConfig* cfg, RataCanvasAnim* anim, RECT vp, float sx, float sy, float new_zoom);
void rata_canvas_animate_to(RataViewConfig* cfg, RataCanvasAnim* anim, float target_zoom, float target_px, float target_py);
bool rata_canvas_tick_anim(RataViewConfig* cfg, RataCanvasAnim* anim);

/* Returns true if nodes exist on map; if empty, animates to origin (0, 0) and returns false. */
bool rata_canvas_locate(RataViewConfig* cfg, RataCanvasAnim* anim, const RataNode* nodes, int max_nodes, RataLocateTarget target);

void rata_canvas_render(RataSurface* s, RECT vp, const RataViewConfig* cfg, const RataTheme* th);

#endif
