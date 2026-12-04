#include "ui/rata_canvas.h"

#include <math.h>

static float clamp_zoom(float z) {
    if (!isfinite(z)) return 1.0f;
    if (z < RATA_ZOOM_MIN) return RATA_ZOOM_MIN;
    if (z > RATA_ZOOM_MAX) return RATA_ZOOM_MAX;
    return z;
}

void rata_canvas_world_to_screen(const RataViewConfig* cfg, RECT vp, float wx, float wy, float* out_sx, float* out_sy) {
    float cx = 0.5f * (float)(vp.left + vp.right);
    float cy = 0.5f * (float)(vp.top  + vp.bottom);
    if (out_sx) *out_sx = cx + (wx - cfg->pan_x) * cfg->zoom;
    if (out_sy) *out_sy = cy + (wy - cfg->pan_y) * cfg->zoom;
}

void rata_canvas_screen_to_world(const RataViewConfig* cfg, RECT vp, float sx, float sy, float* out_wx, float* out_wy) {
    float cx = 0.5f * (float)(vp.left + vp.right);
    float cy = 0.5f * (float)(vp.top  + vp.bottom);
    float z = (cfg->zoom > 0.001f) ? cfg->zoom : 1.0f;
    if (out_wx) *out_wx = cfg->pan_x + (sx - cx) / z;
    if (out_wy) *out_wy = cfg->pan_y + (sy - cy) / z;
}

void rata_canvas_pan_by_pixels(RataViewConfig* cfg, RataCanvasAnim* anim, float dx_px, float dy_px) {
    if (!cfg) return;
    if (anim) anim->active = false;
    float z = (cfg->zoom > 0.001f) ? cfg->zoom : 1.0f;
    cfg->pan_x -= dx_px / z;
    cfg->pan_y -= dy_px / z;
}

void rata_canvas_zoom_at_screen(RataViewConfig* cfg, RataCanvasAnim* anim, RECT vp, float sx, float sy, float new_zoom) {
    if (!cfg) return;
    if (anim) anim->active = false;
    float wx = 0.0f, wy = 0.0f;
    rata_canvas_screen_to_world(cfg, vp, sx, sy, &wx, &wy);

    cfg->zoom = clamp_zoom(new_zoom);
    float cx = 0.5f * (float)(vp.left + vp.right);
    float cy = 0.5f * (float)(vp.top  + vp.bottom);
    cfg->pan_x = wx - (sx - cx) / cfg->zoom;
    cfg->pan_y = wy - (sy - cy) / cfg->zoom;
}

void rata_canvas_animate_to(RataViewConfig* cfg, RataCanvasAnim* anim, float target_zoom, float target_px, float target_py) {
    if (!cfg) return;
    target_zoom = clamp_zoom(target_zoom);
    if (!anim) {
        cfg->zoom  = target_zoom;
        cfg->pan_x = target_px;
        cfg->pan_y = target_py;
        return;
    }
    anim->active       = true;
    anim->target_zoom  = target_zoom;
    anim->target_pan_x = target_px;
    anim->target_pan_y = target_py;
}

bool rata_canvas_tick_anim(RataViewConfig* cfg, RataCanvasAnim* anim) {
    if (!cfg || !anim || !anim->active) return false;
    const float alpha = 0.28f;
    float dz = anim->target_zoom  - cfg->zoom;
    float dx = anim->target_pan_x - cfg->pan_x;
    float dy = anim->target_pan_y - cfg->pan_y;

    if (fabsf(dz) < 0.001f && fabsf(dx) < 0.25f && fabsf(dy) < 0.25f) {
        cfg->zoom  = anim->target_zoom;
        cfg->pan_x = anim->target_pan_x;
        cfg->pan_y = anim->target_pan_y;
        anim->active = false;
        return true;
    }

    cfg->zoom  += dz * alpha;
    cfg->pan_x += dx * alpha;
    cfg->pan_y += dy * alpha;
    return true;
}

bool rata_canvas_locate(RataViewConfig* cfg, RataCanvasAnim* anim, const RataNode* nodes, int max_nodes, RataLocateTarget target) {
    if (!cfg) return false;
    int top_i = -1, bot_i = -1, left_i = -1, right_i = -1;
    float min_x = 0.0f, max_x = 0.0f, min_y = 0.0f, max_y = 0.0f;
    int count = 0;

    if (nodes) {
        for (int i = 0; i < max_nodes; ++i) {
            if (!nodes[i].used) continue;
            float cx = nodes[i].x + 0.5f * nodes[i].w;
            float cy = nodes[i].y + 0.5f * nodes[i].h;
            float x0 = nodes[i].x, x1 = nodes[i].x + nodes[i].w;
            float y0 = nodes[i].y, y1 = nodes[i].y + nodes[i].h;
            if (count == 0) {
                min_x = x0; max_x = x1;
                min_y = y0; max_y = y1;
                top_i = bot_i = left_i = right_i = i;
            } else {
                if (x0 < min_x) min_x = x0;
                if (x1 > max_x) max_x = x1;
                if (y0 < min_y) min_y = y0;
                if (y1 > max_y) max_y = y1;
                if (cy < nodes[top_i].y   + 0.5f * nodes[top_i].h)   top_i   = i;
                if (cy > nodes[bot_i].y   + 0.5f * nodes[bot_i].h)   bot_i   = i;
                if (cx < nodes[left_i].x  + 0.5f * nodes[left_i].w)  left_i  = i;
                if (cx > nodes[right_i].x + 0.5f * nodes[right_i].w) right_i = i;
            }
            count++;
        }
    }

    if (count == 0) {
        rata_canvas_animate_to(cfg, anim, cfg->zoom, 0.0f, 0.0f);
        return false;
    }

    float tx = 0.5f * (min_x + max_x);
    float ty = 0.5f * (min_y + max_y);
    int idx = -1;
    if (target == RATA_LOCATE_TOP)         idx = top_i;
    else if (target == RATA_LOCATE_BOTTOM) idx = bot_i;
    else if (target == RATA_LOCATE_LEFT)   idx = left_i;
    else if (target == RATA_LOCATE_RIGHT)  idx = right_i;

    if (idx >= 0) {
        tx = nodes[idx].x + 0.5f * nodes[idx].w;
        ty = nodes[idx].y + 0.5f * nodes[idx].h;
    }

    rata_canvas_animate_to(cfg, anim, cfg->zoom, tx, ty);
    return true;
}

static void draw_grid_pattern(RataSurface* s, RECT vp, const RataViewConfig* cfg, const RataTheme* th) {
    float wx0, wy0, wx1, wy1;
    rata_canvas_screen_to_world(cfg, vp, (float)vp.left,  (float)vp.top,    &wx0, &wy0);
    rata_canvas_screen_to_world(cfg, vp, (float)vp.right, (float)vp.bottom, &wx1, &wy1);

    float step = RATA_GRID_STEP;
    float screen_step = step * cfg->zoom;

    /* Avoid dense visual clutter below 50% zoom by drawing major steps solidly and fading minor steps. */
    float minor_alpha = 1.0f;
    if (screen_step < 14.0f) {
        minor_alpha = (screen_step - 5.0f) / 9.0f;
        if (minor_alpha < 0.0f) minor_alpha = 0.0f;
        if (minor_alpha > 1.0f) minor_alpha = 1.0f;
    }

    int gx0 = (int)floorf(wx0 / step) - 1;
    int gx1 = (int)ceilf(wx1 / step)  + 1;
    int gy0 = (int)floorf(wy0 / step) - 1;
    int gy1 = (int)ceilf(wy1 / step)  + 1;

    if (cfg->show_grid) {
        for (int gx = gx0; gx <= gx1; ++gx) {
            bool major = ((gx % 4) == 0);
            if (!major && minor_alpha <= 0.02f) continue;
            float sx = 0.0f;
            rata_canvas_world_to_screen(cfg, vp, (float)gx * step, 0.0f, &sx, NULL);
            int ix = (int)roundf(sx);
            if (ix < vp.left || ix >= vp.right) continue;
            COLORREF col = major ? th->grid_major : th->grid_minor;
            float a = major ? 1.0f : minor_alpha;
            rata_fill_rect(s, (RECT){ ix, vp.top, ix + 1, vp.bottom }, col, a);
        }
        for (int gy = gy0; gy <= gy1; ++gy) {
            bool major = ((gy % 4) == 0);
            if (!major && minor_alpha <= 0.02f) continue;
            float sy = 0.0f;
            rata_canvas_world_to_screen(cfg, vp, 0.0f, (float)gy * step, NULL, &sy);
            int iy = (int)roundf(sy);
            if (iy < vp.top || iy >= vp.bottom) continue;
            COLORREF col = major ? th->grid_major : th->grid_minor;
            float a = major ? 1.0f : minor_alpha;
            rata_fill_rect(s, (RECT){ vp.left, iy, vp.right, iy + 1 }, col, a);
        }
    }

    if (cfg->show_dots) {
        float dot_r_minor = 0.85f + 0.35f * cfg->zoom;
        if (dot_r_minor > 1.55f) dot_r_minor = 1.55f;
        float dot_r_major = dot_r_minor + 0.55f;

        for (int gy = gy0; gy <= gy1; ++gy) {
            bool major_y = ((gy % 4) == 0);
            float wy = (float)gy * step;
            float sy = 0.0f;
            rata_canvas_world_to_screen(cfg, vp, 0.0f, wy, NULL, &sy);
            if (sy < (float)vp.top - 3.0f || sy > (float)vp.bottom + 3.0f) continue;

            for (int gx = gx0; gx <= gx1; ++gx) {
                bool major = major_y && ((gx % 4) == 0);
                if (!major && minor_alpha <= 0.03f) continue;
                float wx = (float)gx * step;
                float sx = 0.0f;
                rata_canvas_world_to_screen(cfg, vp, wx, wy, &sx, NULL);
                if (sx < (float)vp.left - 3.0f || sx > (float)vp.right + 3.0f) continue;

                float r = major ? dot_r_major : dot_r_minor;
                COLORREF col = major ? th->dot_major : th->dot_minor;
                float a = major ? 0.95f : (0.85f * minor_alpha);
                rata_draw_circle_aa(s, sx, sy, r, col, a);
            }
        }
    }
}

void rata_canvas_render(RataSurface* s, RECT vp, const RataViewConfig* cfg, const RataTheme* th) {
    if (!s || !cfg || !th) return;
    rata_fill_rect(s, vp, th->bg_canvas, 1.0f);

    if (cfg->show_grid || cfg->show_dots) {
        draw_grid_pattern(s, vp, cfg, th);
    }

    /* Subtle world origin (0, 0) reference reticle */
    float ox = 0.0f, oy = 0.0f;
    rata_canvas_world_to_screen(cfg, vp, 0.0f, 0.0f, &ox, &oy);
    if (ox >= (float)vp.left - 24.0f && ox <= (float)vp.right + 24.0f &&
        oy >= (float)vp.top  - 24.0f && oy <= (float)vp.bottom + 24.0f) {
        float arm = 10.0f;
        rata_draw_line_aa(s, ox - arm, oy, ox - 3.0f, oy, 1.25f, th->accent, 0.55f);
        rata_draw_line_aa(s, ox + 3.0f, oy, ox + arm, oy, 1.25f, th->accent, 0.55f);
        rata_draw_line_aa(s, ox, oy - arm, ox, oy - 3.0f, 1.25f, th->accent, 0.55f);
        rata_draw_line_aa(s, ox, oy + 3.0f, ox, oy + arm, 1.25f, th->accent, 0.55f);
        rata_draw_circle_aa(s, ox, oy, 2.0f, th->accent, 0.75f);
    }
}
