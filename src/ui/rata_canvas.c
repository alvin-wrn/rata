#include "ui/rata_canvas.h"
#include "ui/rata_svg_icons.h"

#include <math.h>
#include <stdio.h>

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

static const RataBus* find_bus_by_id(const RataAppState* st, uint32_t bus_id) {
    if (!st) return NULL;
    for (int i = 0; i < RATA_MAX_BUSES; ++i) {
        if (st->buses[i].used && st->buses[i].id == bus_id) return &st->buses[i];
    }
    return NULL;
}

int rata_canvas_hit_node(const RataAppState* st, RECT vp, int sx, int sy) {
    if (!st) return -1;
    POINT pt = { sx, sy };
    for (int i = RATA_MAX_NODES - 1; i >= 0; --i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        float x0, y0, x1, y1;
        rata_canvas_world_to_screen(&st->cfg, vp, nd->x, nd->y, &x0, &y0);
        rata_canvas_world_to_screen(&st->cfg, vp, nd->x + nd->w, nd->y + nd->h, &x1, &y1);
        RECT rc = { (int)roundf(x0), (int)roundf(y0), (int)roundf(x1), (int)roundf(y1) };
        if (PtInRect(&rc, pt)) return i;
    }
    return -1;
}

static void draw_grid_pattern(RataSurface* s, RECT vp, const RataViewConfig* cfg, const RataTheme* th) {
    float wx0, wy0, wx1, wy1;
    rata_canvas_screen_to_world(cfg, vp, (float)vp.left,  (float)vp.top,    &wx0, &wy0);
    rata_canvas_screen_to_world(cfg, vp, (float)vp.right, (float)vp.bottom, &wx1, &wy1);

    float step = RATA_GRID_STEP;
    float screen_step = step * cfg->zoom;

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

static void draw_pin(RataSurface* s, float cx, float cy, float r, COLORREF col, const RataTheme* th) {
    rata_draw_circle_aa(s, cx, cy, r + 1.5f, th->bg_canvas, 0.95f);
    rata_draw_circle_aa(s, cx, cy, r, col, 1.0f);
}

static void render_nodes(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th, int sel_node, HFONT f_bold, HFONT f_sm) {
    const RataViewConfig* cfg = &st->cfg;
    bool is_dark = (cfg->theme == RATA_THEME_DARK);
    float z = cfg->zoom;

    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;

        float sx0, sy0, sx1, sy1;
        rata_canvas_world_to_screen(cfg, vp, nd->x, nd->y, &sx0, &sy0);
        rata_canvas_world_to_screen(cfg, vp, nd->x + nd->w, nd->y + nd->h, &sx1, &sy1);

        RECT rc = { (int)roundf(sx0), (int)roundf(sy0), (int)roundf(sx1), (int)roundf(sy1) };
        if (rc.right < vp.left - 24 || rc.left > vp.right + 24 ||
            rc.bottom < vp.top - 24 || rc.top > vp.bottom + 24) continue;

        bool sel = (i == sel_node);
        float rad = 9.0f * z;
        if (rad < 4.0f) rad = 4.0f;

        rata_draw_soft_shadow(s, rc, rad, 11.0f * z + 3.0f, 3.0f * z, is_dark ? 0.38f : 0.14f);
        rata_fill_round_rect(s, rc, rad,
                             sel ? th->accent_soft : th->bg_surface,
                             sel ? th->accent : th->border_strong,
                             sel ? 0.95f : 0.85f);

        RataIconId ic = RATA_ICON_MIC;
        COLORREF kind_col = RGB(74, 222, 128);
        const char* kind_lbl = "INPUT";
        bool has_top_pins = false;
        bool has_bot_pins = false;
        bool mono_pins    = false;

        if (nd->kind == RATA_NODE_INPUT) {
            ic = RATA_ICON_MIC;
            kind_col = is_dark ? RGB(74, 222, 128) : RGB(22, 163, 74);
            kind_lbl = "INPUT";
            has_bot_pins = true;
        } else if (nd->kind == RATA_NODE_LOOPBACK) {
            ic = RATA_ICON_LOOPBACK;
            kind_col = is_dark ? RGB(56, 189, 248) : RGB(2, 132, 199);
            kind_lbl = "LOOPBACK";
            has_bot_pins = true;
        } else if (nd->kind == RATA_NODE_BUS) {
            ic = RATA_ICON_BUS;
            kind_col = th->accent_hi;
            const RataBus* b = find_bus_by_id(st, nd->bus_id);
            mono_pins = (b && b->routing == RATA_ROUTING_MONO);
            kind_lbl = mono_pins ? "APP BUS · MONO" : "APP BUS · STEREO";
            has_top_pins = true; /* Top = Input connectors (To App) */
            has_bot_pins = true; /* Bottom = Output connectors (From App) */
        } else if (nd->kind == RATA_NODE_OUTPUT) {
            ic = RATA_ICON_SPEAKER;
            kind_col = is_dark ? RGB(251, 146, 60) : RGB(234, 88, 12);
            kind_lbl = "OUTPUT";
            has_top_pins = true;
        }

        int cw = rc.right - rc.left;
        int ch = rc.bottom - rc.top;
        if (cw >= 72 && ch >= 32) {
            int pad = (int)roundf(10.0f * z);
            if (pad < 5) pad = 5;
            int isz = (int)roundf(18.0f * z);
            if (isz < 11) isz = 11;
            RECT ir = { rc.left + pad, rc.top + pad, rc.left + pad + isz + 4, rc.top + pad + isz + 4 };
            rata_draw_svg_icon(s, ic, ir, (float)isz, kind_col, 1.0f);

            GdiFlush();
            if (z >= 0.45f) {
                RECT tr_kind = { ir.right + 4, rc.top + pad - 1, rc.right - pad, rc.top + pad + isz + 2 };
                rata_draw_text_utf8(s->hdc, tr_kind, kind_lbl, kind_col, f_sm, DT_LEFT | DT_VCENTER);

                RECT tr_name = { rc.left + pad, rc.top + ch / 2, rc.right - pad, rc.bottom - pad + 2 };
                rata_draw_text_utf8(s->hdc, tr_name, nd->name, th->text, f_bold, DT_LEFT | DT_VCENTER);
            }
            GdiFlush();
        }

        /* Connector pins: TOP = inputs, BOTTOM = outputs */
        float pin_r = 4.0f * z;
        if (pin_r < 2.5f) pin_r = 2.5f;
        if (pin_r > 5.5f) pin_r = 5.5f;

        if (has_top_pins) {
            if (mono_pins) {
                draw_pin(s, 0.5f * (sx0 + sx1), sy0, pin_r, th->accent_hi, th);
            } else {
                draw_pin(s, sx0 + 0.34f * (sx1 - sx0), sy0, pin_r, th->accent_hi, th);
                draw_pin(s, sx0 + 0.66f * (sx1 - sx0), sy0, pin_r, th->accent_hi, th);
            }
        }
        if (has_bot_pins) {
            if (mono_pins) {
                draw_pin(s, 0.5f * (sx0 + sx1), sy1, pin_r, kind_col, th);
            } else {
                draw_pin(s, sx0 + 0.34f * (sx1 - sx0), sy1, pin_r, kind_col, th);
                draw_pin(s, sx0 + 0.66f * (sx1 - sx0), sy1, pin_r, kind_col, th);
            }
        }
    }
}

void rata_canvas_render(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th, int sel_node, HFONT f_bold, HFONT f_sm) {
    if (!s || !st || !th) return;
    const RataViewConfig* cfg = &st->cfg;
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

    render_nodes(s, vp, st, th, sel_node, f_bold, f_sm);
}
