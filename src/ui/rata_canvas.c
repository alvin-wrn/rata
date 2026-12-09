#include "ui/rata_canvas.h"
#include "ui/rata_analyzer.h"
#include "ui/rata_catalog.h"
#include "ui/rata_svg_icons.h"
#include "common/rata_graph.h"
#include "common/rata_variant.h"
#include "video/rata_screen.h"
#include "video/rata_export.h"
#include "video/rata_stream.h"
#include "common/rata_node.h"
#include "net/rata_share.h"
#include "ui/rata_notes.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* The map shown: 0 the main map, v + 1 the inside of variant v */
static uint8_t g_scope;

void rata_canvas_set_scope(uint8_t scope) { g_scope = scope; }
uint8_t rata_canvas_scope(void) { return g_scope; }

bool rata_canvas_node_shown(const RataAppState* st, int i) {
    if (!st || i < 0 || i >= RATA_MAX_NODES || !st->nodes[i].used || st->nodes[i].variant != g_scope) return false;
    /* The Group Voice of everyone is only theirs, and only there while there is a group */
    return st->nodes[i].kind != RATA_NODE_VOICE || (rata_share_now() && rata_share_mine(st->nodes[i].owner) && !st->nodes[i].hidden);
}

/* Of whom the node is, when it is not of this computer */
bool rata_canvas_node_elsewhere(const RataAppState* st, const RataNode* nd, int* who) {
    RataOwner o = nd->owner;
    if (nd->kind == RATA_NODE_BUS) {
        const RataBus* b = rata_graph_bus(st, nd->bus_id);
        if (!b) return false;
        o = b->owner;
    } else if (!rata_node_owned(nd->kind)) return false;
    if (rata_share_mine(o)) return false;
    *who = rata_share_owner(rata_share_now(), o);
    return true;
}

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
            if (!nodes[i].used || nodes[i].variant != g_scope || nodes[i].kind == RATA_NODE_VOICE) continue;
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

bool rata_canvas_organize_selected(RataAppState* st, const bool* sel_nodes, RataLocateTarget dir) {
    if (!st || !sel_nodes) return false;

    float sx0 = 0.0f, sy0 = 0.0f, sx1 = 0.0f, sy1 = 0.0f;
    float ux0 = 0.0f, uy0 = 0.0f, ux1 = 0.0f, uy1 = 0.0f;
    int s_cnt = 0, u_cnt = 0;

    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i)) continue;
        float x0 = nd->x, y0 = nd->y, x1 = nd->x + nd->w, y1 = nd->y + nd->h;
        if (sel_nodes[i]) {
            if (s_cnt == 0) { sx0 = x0; sy0 = y0; sx1 = x1; sy1 = y1; }
            else {
                if (x0 < sx0) sx0 = x0;
                if (y0 < sy0) sy0 = y0;
                if (x1 > sx1) sx1 = x1;
                if (y1 > sy1) sy1 = y1;
            }
            s_cnt++;
        } else {
            if (u_cnt == 0) { ux0 = x0; uy0 = y0; ux1 = x1; uy1 = y1; }
            else {
                if (x0 < ux0) ux0 = x0;
                if (y0 < uy0) uy0 = y0;
                if (x1 > ux1) ux1 = x1;
                if (y1 > uy1) uy1 = y1;
            }
            u_cnt++;
        }
    }
    if (s_cnt == 0) return false;

    float scx = 0.5f * (sx0 + sx1);
    float scy = 0.5f * (sy0 + sy1);
    float dx = 0.0f, dy = 0.0f;

    if (dir == RATA_LOCATE_CENTER || u_cnt == 0) {
        /* Map center (0, 0) is fixed: Center always moves here; all dirs move here when all nodes are selected. */
        dx = 0.0f - scx;
        dy = 0.0f - scy;
    } else {
        const float gap = 40.0f;
        float ucx = 0.5f * (ux0 + ux1);
        float ucy = 0.5f * (uy0 + uy1);
        switch (dir) {
            case RATA_LOCATE_LEFT:   dx = (ux0 - gap) - sx1; dy = ucy - scy; break;
            case RATA_LOCATE_RIGHT:  dx = (ux1 + gap) - sx0; dy = ucy - scy; break;
            case RATA_LOCATE_TOP:    dx = ucx - scx;         dy = (uy0 - gap) - sy1; break;
            case RATA_LOCATE_BOTTOM: dx = ucx - scx;         dy = (uy1 + gap) - sy0; break;
            default:                 dx = 0.0f - scx;        dy = 0.0f - scy; break;
        }
    }

    for (int i = 0; i < rata_top.nodes; ++i) {
        if (rata_canvas_node_shown(st, i) && sel_nodes[i]) {
            st->nodes[i].x += dx;
            st->nodes[i].y += dy;
        }
    }
    return true;
}

void rata_canvas_node_pin_counts(const RataAppState* st, int node_idx, int* out_in_cnt, int* out_out_cnt) {
    rata_graph_pin_counts(st, node_idx, out_in_cnt, out_out_cnt);
}

bool rata_canvas_get_pin_pos(const RataAppState* st, RECT vp, int node_idx, bool is_in, int pin_idx, float* out_sx, float* out_sy) {
    int nin = 0, nout = 0;
    rata_canvas_node_pin_counts(st, node_idx, &nin, &nout);
    int cnt = is_in ? nin : nout;
    if (cnt <= 0 || pin_idx < 0 || pin_idx >= cnt) return false;

    const RataNode* nd = &st->nodes[node_idx];
    float wx = nd->x + rata_graph_pin_x(st, node_idx, is_in, pin_idx);
    float wy = is_in ? nd->y : (nd->y + nd->h);
    rata_canvas_world_to_screen(&st->cfg, vp, wx, wy, out_sx, out_sy);
    return true;
}

bool rata_canvas_hit_pin(const RataAppState* st, RECT vp, int sx, int sy, int* out_node, bool* out_is_in, int* out_pin) {
    if (!st) return false;
    float best_d2 = 121.0f; /* 11 px hit radius */
    bool found = false;

    for (int i = rata_top.nodes - 1; i >= 0; --i) {
        if (!rata_canvas_node_shown(st, i)) continue;
        int nin = 0, nout = 0;
        rata_canvas_node_pin_counts(st, i, &nin, &nout);

        for (int p = 0; p < nin; ++p) {
            float px, py;
            if (rata_canvas_get_pin_pos(st, vp, i, true, p, &px, &py)) {
                float dx = (float)sx - px, dy = (float)sy - py;
                float d2 = dx * dx + dy * dy;
                if (d2 <= best_d2) {
                    best_d2 = d2; found = true;
                    if (out_node)  *out_node  = i;
                    if (out_is_in) *out_is_in = true;
                    if (out_pin)   *out_pin   = p;
                }
            }
        }
        for (int p = 0; p < nout; ++p) {
            float px, py;
            if (rata_canvas_get_pin_pos(st, vp, i, false, p, &px, &py)) {
                float dx = (float)sx - px, dy = (float)sy - py;
                float d2 = dx * dx + dy * dy;
                if (d2 <= best_d2) {
                    best_d2 = d2; found = true;
                    if (out_node)  *out_node  = i;
                    if (out_is_in) *out_is_in = false;
                    if (out_pin)   *out_pin   = p;
                }
            }
        }
    }
    return found;
}

int rata_canvas_hit_node(const RataAppState* st, RECT vp, int sx, int sy) {
    if (!st) return -1;
    POINT pt = { sx, sy };
    for (int i = rata_top.nodes - 1; i >= 0; --i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i)) continue;
        float x0, y0, x1, y1;
        rata_canvas_world_to_screen(&st->cfg, vp, nd->x, nd->y, &x0, &y0);
        rata_canvas_world_to_screen(&st->cfg, vp, nd->x + nd->w, nd->y + nd->h, &x1, &y1);
        RECT rc = { (int)roundf(x0), (int)roundf(y0), (int)roundf(x1), (int)roundf(y1) };
        if (PtInRect(&rc, pt)) return i;
    }
    return -1;
}

static void calc_wire_bezier(float x0, float y0, float x1, float y1, float zoom,
                             float* c1x, float* c1y, float* c2x, float* c2y) {
    float dy = fabsf(y1 - y0) * 0.52f;
    float min_arc = 38.0f * zoom;
    if (dy < min_arc) dy = min_arc;
    *c1x = x0;
    *c1y = y0 + dy;
    *c2x = x1;
    *c2y = y1 - dy;
}

static void eval_bezier(float x0, float y0, float c1x, float c1y, float c2x, float c2y, float x1, float y1,
                        float t, float* ox, float* oy) {
    float mt = 1.0f - t;
    float a = mt * mt * mt;
    float b = 3.0f * mt * mt * t;
    float c = 3.0f * mt * t * t;
    float d = t * t * t;
    *ox = a * x0 + b * c1x + c * c2x + d * x1;
    *oy = a * y0 + b * c1y + c * c2y + d * y1;
}

static float seg_dist2(float px, float py, float x0, float y0, float x1, float y1) {
    float vx = x1 - x0, vy = y1 - y0;
    float l2 = vx * vx + vy * vy;
    if (l2 <= 1e-5f) {
        float dx = px - x0, dy = py - y0;
        return dx * dx + dy * dy;
    }
    float t = ((px - x0) * vx + (py - y0) * vy) / l2;
    if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
    float dx = px - (x0 + t * vx), dy = py - (y0 + t * vy);
    return dx * dx + dy * dy;
}

/* A plain wire of this map (derived wires are drawn as their port wires) */
static bool wire_shown(const RataAppState* st, int w) {
    const RataWire* wr = &st->wires[w];
    return wr->used && !wr->derived && rata_canvas_node_shown(st, wr->src_node) && rata_canvas_node_shown(st, wr->dst_node);
}

int rata_canvas_hit_wire(const RataAppState* st, RECT vp, int sx, int sy) {
    if (!st) return -1;
    float best_d2 = 64.0f; /* 8 px hit radius */
    int best = -1;

    for (int w = rata_top.wires - 1; w >= 0; --w) {
        const RataWire* wr = &st->wires[w];
        if (!wire_shown(st, w)) continue;
        float x0, y0, x1, y1;
        if (!rata_canvas_get_pin_pos(st, vp, wr->src_node, false, wr->src_pin, &x0, &y0)) continue;
        if (!rata_canvas_get_pin_pos(st, vp, wr->dst_node, true,  wr->dst_pin, &x1, &y1)) continue;

        float c1x, c1y, c2x, c2y;
        calc_wire_bezier(x0, y0, x1, y1, st->cfg.zoom, &c1x, &c1y, &c2x, &c2y);

        float px = x0, py = y0;
        const int steps = 18;
        for (int s = 1; s <= steps; ++s) {
            float nx, ny;
            eval_bezier(x0, y0, c1x, c1y, c2x, c2y, x1, y1, (float)s / (float)steps, &nx, &ny);
            float d2 = seg_dist2((float)sx, (float)sy, px, py, nx, ny);
            if (d2 < best_d2) { best_d2 = d2; best = w; }
            px = nx; py = ny;
        }
    }
    return best;
}

bool rata_canvas_node_hits_rect(const RataAppState* st, RECT vp, int node_idx, RECT r) {
    if (!rata_canvas_node_shown(st, node_idx)) return false;
    const RataNode* nd = &st->nodes[node_idx];
    float x0, y0, x1, y1;
    rata_canvas_world_to_screen(&st->cfg, vp, nd->x, nd->y, &x0, &y0);
    rata_canvas_world_to_screen(&st->cfg, vp, nd->x + nd->w, nd->y + nd->h, &x1, &y1);
    return (x0 < (float)r.right && x1 > (float)r.left && y0 < (float)r.bottom && y1 > (float)r.top);
}

bool rata_canvas_wire_hits_rect(const RataAppState* st, RECT vp, int wire_idx, RECT r) {
    if (!st || wire_idx < 0 || wire_idx >= RATA_MAX_WIRES || !wire_shown(st, wire_idx)) return false;
    const RataWire* wr = &st->wires[wire_idx];
    float x0, y0, x1, y1;
    if (!rata_canvas_get_pin_pos(st, vp, wr->src_node, false, wr->src_pin, &x0, &y0)) return false;
    if (!rata_canvas_get_pin_pos(st, vp, wr->dst_node, true,  wr->dst_pin, &x1, &y1)) return false;

    float c1x, c1y, c2x, c2y;
    calc_wire_bezier(x0, y0, x1, y1, st->cfg.zoom, &c1x, &c1y, &c2x, &c2y);

    const int steps = 16;
    for (int s = 0; s <= steps; ++s) {
        float px, py;
        eval_bezier(x0, y0, c1x, c1y, c2x, c2y, x1, y1, (float)s / (float)steps, &px, &py);
        if (px >= (float)r.left && px <= (float)r.right && py >= (float)r.top && py <= (float)r.bottom) {
            return true;
        }
    }
    return false;
}

bool rata_canvas_add_wire(RataAppState* st, int src_node, int src_pin, int dst_node, int dst_pin) {
    if (!rata_graph_can_connect(st, src_node, src_pin, dst_node, dst_pin)) return false;
    bool is_video_wire = (st->nodes[dst_node].kind == RATA_NODE_LAYOUT);
    int max_z = -1;
    for (int w = 0; w < rata_top.wires; ++w) {
        if (!st->wires[w].used) continue;
        if (st->wires[w].src_node == src_node && st->wires[w].src_pin == src_pin &&
            st->wires[w].dst_node == dst_node && st->wires[w].dst_pin == dst_pin) {
            return false;
        }
        if (is_video_wire && st->wires[w].dst_node == dst_node &&
            st->wires[w].vid_z > max_z) {
            max_z = st->wires[w].vid_z;
        }
    }
    int w = rata_take_wire_slot(st);
    if (w < 0) return false;
    RataWire nw;
    memset(&nw, 0, sizeof(nw));
    nw.used       = true;
    nw.src_node   = src_node;
    nw.src_pin    = src_pin;
    nw.dst_node   = dst_node;
    nw.dst_pin    = dst_pin;
    nw.vid_w      = 1.0f;
    nw.vid_h      = 1.0f;
    nw.vid_aspect = RATA_ASP_FREE;
    nw.vid_fit    = RATA_SCR_FIT;
    nw.vid_z      = is_video_wire ? (max_z + 1) : 0;
    nw.variant    = st->nodes[src_node].variant;   /* a wire inside a variant belongs to its position */
    nw.vpos       = st->nodes[src_node].vpos;
    nw.pw_owner   = -1;
    st->wires[w]  = nw;
    return true;
}

/* ---- Variants: port wires and the position tabs of a Variant node ---- */

/* Screen ends of a port wire shown on this map: (x0, y0) the source end, (x1, y1) the destination end */
static bool pwire_ends(const RataAppState* st, RECT vp, int i, float* x0, float* y0, float* x1, float* y1) {
    if (st->pwires[i].parked) return false;
    int sn, sp, dn, dp;
    if (!rata_variant_pwire_ends(st, i, &sn, &sp, &dn, &dp)) return false;
    if (!rata_canvas_node_shown(st, sn) || !rata_canvas_node_shown(st, dn)) return false;
    if (!rata_canvas_get_pin_pos(st, vp, sn, false, sp, x0, y0)) return false;
    return rata_canvas_get_pin_pos(st, vp, dn, true, dp, x1, y1);
}

int rata_canvas_hit_pwire(const RataAppState* st, RECT vp, int sx, int sy) {
    if (!st) return -1;
    float best_d2 = 64.0f;
    int best = -1;
    for (int i = 0; i < rata_top.pwires; ++i) {
        float x0, y0, x1, y1;
        if (!pwire_ends(st, vp, i, &x0, &y0, &x1, &y1)) continue;
        float c1x, c1y, c2x, c2y;
        calc_wire_bezier(x0, y0, x1, y1, st->cfg.zoom, &c1x, &c1y, &c2x, &c2y);
        float px = x0, py = y0;
        for (int s = 1; s <= 18; ++s) {
            float nx, ny;
            eval_bezier(x0, y0, c1x, c1y, c2x, c2y, x1, y1, (float)s / 18.0f, &nx, &ny);
            float d2 = seg_dist2((float)sx, (float)sy, px, py, nx, ny);
            if (d2 < best_d2) { best_d2 = d2; best = i; }
            px = nx; py = ny;
        }
    }
    return best;
}

bool rata_canvas_pwire_hits_rect(const RataAppState* st, RECT vp, int i, RECT r) {
    if (!st || i < 0 || i >= RATA_MAX_PORT_WIRES || !st->pwires[i].used) return false;
    float x0, y0, x1, y1;
    if (!pwire_ends(st, vp, i, &x0, &y0, &x1, &y1)) return false;
    float c1x, c1y, c2x, c2y;
    calc_wire_bezier(x0, y0, x1, y1, st->cfg.zoom, &c1x, &c1y, &c2x, &c2y);
    for (int s = 0; s <= 16; ++s) {
        float px, py;
        eval_bezier(x0, y0, c1x, c1y, c2x, c2y, x1, y1, (float)s / 16.0f, &px, &py);
        if (px >= (float)r.left && px <= (float)r.right && py >= (float)r.top && py <= (float)r.bottom) return true;
    }
    return false;
}

/* World rectangle of position tab k on a Variant node: a row along its bottom */
static void var_tab_world(const RataNode* nd, int n_pos, int k, float* x, float* y, float* w, float* h) {
    const float pad = 10.0f, gap = 3.0f, max_w = 34.0f;
    float tw = (nd->w - 2.0f * pad - (float)(n_pos - 1) * gap) / (float)(n_pos > 0 ? n_pos : 1);
    if (tw > max_w) tw = max_w;
    *x = nd->x + pad + (float)k * (tw + gap);
    *y = nd->y + nd->h - 30.0f;
    *w = tw;
    *h = 20.0f;
}

static RECT var_tab_rect(const RataAppState* st, RECT vp, int node, int k) {
    const RataNode* nd = &st->nodes[node];
    int v = (int)nd->var_ref - 1;
    float x, y, w, h, x0, y0, x1, y1;
    var_tab_world(nd, st->variants[v].n_pos, k, &x, &y, &w, &h);
    rata_canvas_world_to_screen(&st->cfg, vp, x, y, &x0, &y0);
    rata_canvas_world_to_screen(&st->cfg, vp, x + w, y + h, &x1, &y1);
    return (RECT){ (int)roundf(x0), (int)roundf(y0), (int)roundf(x1), (int)roundf(y1) };
}

bool rata_canvas_hit_var_tab(const RataAppState* st, RECT vp, int sx, int sy, int* out_node, int* out_pos) {
    if (!st) return false;
    POINT pt = { sx, sy };
    int i = rata_canvas_hit_node(st, vp, sx, sy);
    if (i < 0 || st->nodes[i].kind != RATA_NODE_VARIANT) return false;
    int v = (int)st->nodes[i].var_ref - 1;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return false;
    for (int k = 0; k < st->variants[v].n_pos; ++k) {
        RECT r = var_tab_rect(st, vp, i, k);
        if (PtInRect(&r, pt)) {
            if (out_node) *out_node = i;
            if (out_pos) *out_pos = k;
            return true;
        }
    }
    return false;
}

/* ---- What is drawn from how far ----
   A detail goes when it is too small to be seen as one, and fades on the way there. */

/* The zoom that decides it: with the map at Low it is as if seen from further away */
static float detail_zoom(const RataViewConfig* cfg) {
    return cfg->perf_detail == RATA_DETAIL_FULL ? 10.0f : cfg->perf_detail == RATA_DETAIL_LOW ? 0.5f * cfg->zoom : cfg->zoom;
}

static COLORREF rata_mix_color(COLORREF a, COLORREF b, float t) {
    int v[3];
    for (int c = 0; c < 3; ++c) {
        float x = (float)((a >> (8 * c)) & 255u), y = (float)((b >> (8 * c)) & 255u);
        v[c] = (int)(x + (y - x) * t + 0.5f);
    }
    return RGB(v[0], v[1], v[2]);
}

/* 0 from `out` on, 1 from `in` on */
static float detail_fade(float z, float out, float in) {
    float t = (z - out) / (in - out);
    return t <= 0.0f ? 0.0f : t >= 1.0f ? 1.0f : t * t * (3.0f - 2.0f * t);
}

static void draw_grid_pattern(RataSurface* s, RECT vp, const RataViewConfig* cfg, const RataTheme* th) {
    float wx0, wy0, wx1, wy1;
    rata_canvas_screen_to_world(cfg, vp, (float)vp.left,  (float)vp.top,    &wx0, &wy0);
    rata_canvas_screen_to_world(cfg, vp, (float)vp.right, (float)vp.bottom, &wx1, &wy1);

    float step = RATA_GRID_STEP;
    while (step * cfg->zoom < 5.0f) step *= 4.0f;       /* from here on only its major lines were left */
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

static void draw_bezier_wire(RataSurface* s, float x0, float y0, float x1, float y1, float zoom,
                             float thickness, COLORREF col, float alpha, bool dashed) {
    float c1x, c1y, c2x, c2y;
    calc_wire_bezier(x0, y0, x1, y1, zoom, &c1x, &c1y, &c2x, &c2y);

    /* One stroke, with as many pieces as keep it within a tenth of a pixel of the curve */
    float ax = x0 - 2.0f * c1x + c2x, ay = y0 - 2.0f * c1y + c2y, bx = c1x - 2.0f * c2x + x1, by = c1y - 2.0f * c2y + y1;
    float bend = sqrtf(fmaxf(ax * ax + ay * ay, bx * bx + by * by));
    int steps = (int)ceilf(sqrtf(bend * 7.5f));
    if (steps < 3)   steps = 3;
    if (steps > 256) steps = 256;
    const int dashes = 11;                                          /* as long as the gaps */
    if (dashed) steps = (steps + 2 * dashes - 1) / (2 * dashes);    /* pieces of each dash */
    for (int d = 0; d < (dashed ? dashes : 1); ++d) {
        float t0 = dashed ? (float)d / (float)dashes : 0.0f, len = dashed ? 0.5f / (float)dashes : 1.0f;
        rata_path_start();
        for (int i = 0; i <= steps; ++i) {
            float px, py;
            eval_bezier(x0, y0, c1x, c1y, c2x, c2y, x1, y1, t0 + len * (float)i / (float)steps, &px, &py);
            rata_path_to(px, py);
        }
        rata_path_stroke(s, thickness, col, alpha);
    }
}

/* One wire as the map draws it: video red, audio amber, muted dashed with a MUTE badge */
static void draw_styled_wire(RataSurface* s, const RataAppState* st, const RataTheme* th, HFONT f_sm,
                             float x0, float y0, float x1, float y1, bool sel, bool hov, bool muted, bool is_vid) {
    float z = st->cfg.zoom;
    RataWire tmp;
    memset(&tmp, 0, sizeof(tmp));
    tmp.muted = muted;
    const RataWire* wr = &tmp;
    {
        if (sel) {
            draw_bezier_wire(s, x0, y0, x1, y1, z, 5.4f, th->accent_hi, wr->muted ? 0.32f : 0.20f, false);
        }

        COLORREF vid_col = (st->cfg.theme == RATA_THEME_DARK) ? RGB(244, 63, 94) : RGB(225, 29, 72);
        COLORREF col = wr->muted
            ? (sel ? th->danger : (hov ? th->text_soft : th->text_muted))
            : (is_vid ? ((sel || hov) ? RGB(251, 113, 133) : vid_col) : ((sel || hov) ? th->accent_hi : th->accent));
        float thick = wr->muted
            ? (sel ? 3.0f : (hov ? 2.7f : 2.1f))
            : ((sel || hov) ? 2.8f : 2.1f);
        if (!sel && !hov) thick *= 0.5f + 0.5f * detail_fade(detail_zoom(&st->cfg), 0.08f, 0.30f);
        float alpha = wr->muted
            ? (sel ? 0.98f : (hov ? 0.85f : 0.55f))
            : ((sel || hov) ? 1.0f : 0.85f);
        draw_bezier_wire(s, x0, y0, x1, y1, z, thick, col, alpha, wr->muted);

        if (wr->muted && (sel || hov || detail_zoom(&st->cfg) >= 0.30f)) {
            float c1x, c1y, c2x, c2y, mx, my;
            calc_wire_bezier(x0, y0, x1, y1, z, &c1x, &c1y, &c2x, &c2y);
            eval_bezier(x0, y0, c1x, c1y, c2x, c2y, x1, y1, 0.5f, &mx, &my);
            RECT mr = { (int)mx - 20, (int)my - 9, (int)mx + 20, (int)my + 9 };
            if (sel) {
                RECT mr_ring = { mr.left - 2, mr.top - 2, mr.right + 2, mr.bottom + 2 };
                rata_fill_round_rect(s, mr_ring, 5.5f, th->accent_hi, th->accent_hi, 0.0f);
            }
            rata_fill_round_rect(s, mr, 4.0f, th->danger, th->danger, 0.0f);
            GdiFlush();
            rata_draw_text(s->hdc, mr, L"MUTE", RGB(255, 255, 255), f_sm, DT_CENTER | DT_VCENTER);
            GdiFlush();
        }
    }
}

/* The curve stays inside the box of its four points */
static bool wire_in_view(RECT vp, float x0, float y0, float x1, float y1, float zoom) {
    float c1x, c1y, c2x, c2y;
    const float m = 24.0f;                                      /* its thickness and the MUTE tag */
    calc_wire_bezier(x0, y0, x1, y1, zoom, &c1x, &c1y, &c2x, &c2y);
    return fmaxf(x0, x1) > (float)vp.left - m && fminf(x0, x1) < (float)vp.right + m &&
           fmaxf(fmaxf(y0, y1), fmaxf(c1y, c2y)) > (float)vp.top - m && fminf(fminf(y0, y1), fminf(c1y, c2y)) < (float)vp.bottom + m;
}

static void render_wires(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th,
                         const RataCanvasOverlay* ov, HFONT f_sm) {
    float z = st->cfg.zoom;
    bool  one = detail_zoom(&st->cfg) < 0.16f;                  /* L and R have come together: the second is not seen */
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wire_shown(st, w)) continue;
        bool sel = ov && ov->sel_wires && ov->sel_wires[w];
        bool hov = ov && (ov->hov_wire == w);
        if (one && w > 0 && !sel && !hov && wr[-1].used && wr[-1].src_node == wr->src_node && wr[-1].dst_node == wr->dst_node && wr[-1].muted == wr->muted && wire_shown(st, w - 1)) continue;
        float x0, y0, x1, y1;
        if (!rata_canvas_get_pin_pos(st, vp, wr->src_node, false, wr->src_pin, &x0, &y0)) continue;
        if (!rata_canvas_get_pin_pos(st, vp, wr->dst_node, true,  wr->dst_pin, &x1, &y1)) continue;
        if (!wire_in_view(vp, x0, y0, x1, y1, z)) continue;
        bool is_vid = (rata_graph_pin_media(st, wr->src_node, false, wr->src_pin) == RATA_MEDIA_VIDEO);
        draw_styled_wire(s, st, th, f_sm, x0, y0, x1, y1, sel, hov, wr->muted, is_vid);
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        float x0, y0, x1, y1;
        if (!pwire_ends(st, vp, i, &x0, &y0, &x1, &y1) || !wire_in_view(vp, x0, y0, x1, y1, z)) continue;
        const RataPortWire* p = &st->pwires[i];
        bool sel = ov && ov->sel_pwires && ov->sel_pwires[i];
        bool hov = ov && ov->hov_pwire == i;
        draw_styled_wire(s, st, th, f_sm, x0, y0, x1, y1, sel, hov, p->props.muted,
                         rata_variant_port_media(p->port_pin) == RATA_MEDIA_VIDEO);
    }

    if (ov && ov->wiring) {
        float x0, y0;
        if (rata_canvas_get_pin_pos(st, vp, ov->wire_src_node, ov->wire_src_is_in, ov->wire_src_pin, &x0, &y0)) {
            float x1 = (float)ov->mouse_x, y1 = (float)ov->mouse_y;
            if (ov->wire_src_is_in) {
                draw_bezier_wire(s, x1, y1, x0, y0, z, 2.4f, th->accent_hi, 0.95f, false);
            } else {
                draw_bezier_wire(s, x0, y0, x1, y1, z, 2.4f, th->accent_hi, 0.95f, false);
            }
        }
    }
}

/* A Sidechain pin is a ring: its sound steers the processor, it is not heard */
static void draw_sidechain_pin(RataSurface* s, float cx, float cy, float r, bool highlight, const RataTheme* th, bool is_dark) {
    COLORREF col = is_dark ? RGB(251, 191, 36) : RGB(180, 83, 9);
    float    g   = highlight ? 1.5f : 0.0f;
    rata_draw_circle_aa(s, cx, cy, r + 1.6f + g, th->bg_canvas, 0.95f);
    rata_draw_circle_aa(s, cx, cy, r + g, col, 1.0f);
    rata_draw_circle_aa(s, cx, cy, (r + g) * 0.5f, th->bg_canvas, 1.0f);
}

/* What the pin under the mouse is for, when its look alone does not say it */
static void draw_pin_tip(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th,
                         const RataCanvasOverlay* ov, HFONT f_sm) {
    if (!ov || ov->hov_pin_node < 0 || ov->hov_pin_node >= RATA_MAX_NODES || !rata_canvas_node_shown(st, ov->hov_pin_node)) return;
    const RataNode* nd = &st->nodes[ov->hov_pin_node];
    float px, py;
    if (!rata_canvas_get_pin_pos(st, vp, ov->hov_pin_node, ov->hov_pin_in, ov->hov_pin_idx, &px, &py)) return;
    wchar_t bus[96];
    const wchar_t* tip = NULL;
    if (nd->kind == RATA_NODE_BUS) {
        int nin, nout;
        rata_canvas_node_pin_counts(st, ov->hov_pin_node, &nin, &nout);
        if (nin <= 2 && nout <= 2) return;
        swprintf(bus, 96, L"%ls %d \u00B7 Shift: connect the rest in order", ov->hov_pin_in ? L"To the program, channel" : L"From the program, channel", ov->hov_pin_idx + 1);
        tip = bus;
    } else if (ov->hov_pin_in && ov->hov_pin_idx == 2 && rata_node_has_sidechain(nd)) {
        tip = nd->proc_type == RATA_APROC_DIAGNOSIS ? L"Reference: the sound before the path that is measured"
            : nd->proc_type == RATA_APROC_MATCH ? L"The second sound: the target, or the base"
            : nd->proc_type == RATA_APROC_VOCODER ? L"The instrument, when it is set to Sidechain" : L"Sidechain: this sound controls the gain";
    }
    if (!tip) return;
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(s->hdc, f_sm);
    GetTextExtentPoint32W(s->hdc, tip, (int)wcslen(tip), &sz);
    SelectObject(s->hdc, of);
    int w = (int)sz.cx + 16, h = (int)sz.cy + 8;
    int x = (int)px + 12, y = (int)py - h - 8;
    if (x + w > vp.right - 4) x = vp.right - 4 - w;
    if (x < vp.left + 4)      x = vp.left + 4;
    if (y < vp.top + 4)       y = (int)py + 12;
    RECT r = { x, y, x + w, y + h };
    rata_fill_round_rect(s, r, 5.0f, th->bg_surface, th->border_strong, 0.95f);
    GdiFlush();
    rata_draw_text(s->hdc, r, tip, th->text, f_sm, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

static void draw_pin(RataSurface* s,float cx, float cy, float r, COLORREF col, bool highlight, const RataTheme* th) {
    rata_draw_circle_aa(s, cx, cy, r + (highlight ? 3.0f : 1.6f), th->bg_canvas, 0.95f);
    rata_draw_circle_aa(s, cx, cy, r + (highlight ? 1.5f : 0.0f), highlight ? th->accent_hi : col, 1.0f);
}

bool rata_canvas_node_missing(const RataAppState* st, int idx) {
    if (!st || idx < 0 || idx >= RATA_MAX_NODES || !st->nodes[idx].used) return false;
    const RataNode* nd = &st->nodes[idx];
    int who;
    if (rata_canvas_node_elsewhere(st, nd, &who)) return who < 0;
    const RataDeviceList* d = &st->devs;
    bool audio_known = (d->num_inputs + d->num_outputs) > 0;
    switch (nd->kind) {
    case RATA_NODE_INPUT:
        if (!audio_known || !nd->dev_id[0] || rata_node_is_media(nd)) return false;
        for (uint32_t i = 0; i < d->num_inputs; ++i) if (wcscmp(d->inputs[i].id, nd->dev_id) == 0) return false;
        return true;
    case RATA_NODE_OUTPUT:
        if (!audio_known || !nd->dev_id[0]) return false;
        for (uint32_t i = 0; i < d->num_outputs; ++i) if (wcscmp(d->outputs[i].id, nd->dev_id) == 0) return false;
        return true;
    case RATA_NODE_LOOPBACK:
        if (!audio_known || !nd->dev_id[0] || wcscmp(nd->dev_id, L"SYSTEM_LOOPBACK") == 0) return false;
        for (uint32_t i = 0; i < d->num_outputs; ++i) if (wcscmp(d->outputs[i].id, nd->dev_id) == 0) return false;
        return true;
    case RATA_NODE_SCREEN:
        /* Apps and their windows come and go: only monitors and cameras count as hardware */
        if (d->num_screens == 0) return false;
        if (wcsncmp(nd->dev_id, L"MON:", 4) != 0 && wcsncmp(nd->dev_id, L"CAM:", 4) != 0) return false;
        for (uint32_t i = 0; i < d->num_screens; ++i) if (_wcsicmp(d->screens[i].id, nd->dev_id) == 0) return false;
        return true;
    default:
        return false;
    }
}

/* The position tabs along the bottom of a Variant node: the active one filled, a key mark under
   a position that has a key */
static void render_var_tabs(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th,
                            const RataCanvasOverlay* ov, int node, HFONT f_sm) {
    int v = (int)st->nodes[node].var_ref - 1;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return;
    const RataVariant* va = &st->variants[v];
    for (int k = 0; k < va->n_pos; ++k) {
        RECT tr = var_tab_rect(st, vp, node, k);
        if (tr.right - tr.left < 4) continue;
        bool act = (k == va->active);
        bool hov = ov && ov->hov_tab_node == node && ov->hov_tab == k;
        COLORREF fill = act ? th->accent : (hov ? th->bg_hover : th->bg_surface);
        rata_fill_round_rect(s, tr, 4.0f, fill, act ? th->accent : th->border, act ? 0.0f : 1.0f);
        if (tr.right - tr.left >= 12 && tr.bottom - tr.top >= 10) {
            char lbl[RATA_VARIANT_POS_NAME];
            rata_variant_pos_label(va, k, lbl, (int)sizeof(lbl));
            RECT lr = { tr.left + 2, tr.top, tr.right - 2, tr.bottom };
            GdiFlush();
            rata_draw_text_utf8(s->hdc, lr, lbl, act ? th->accent_text : (hov ? th->text : th->text_soft), f_sm,
                                DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            GdiFlush();
        }
        if (va->hotkey[k]) {
            float cx = 0.5f * (float)(tr.left + tr.right);
            rata_draw_line_aa(s, cx - 3.0f, (float)tr.bottom - 2.5f, cx + 3.0f, (float)tr.bottom - 2.5f, 1.3f,
                              act ? th->accent_text : th->accent, 0.9f);
        }
    }
}

/* Fonts of the cards, one per pixel height, made when first needed. They follow the zoom but stay
   readable: 11 to 42 px (the kind label a little smaller). */
#define CARD_FONT_MAX 42
static HFONT g_card_font[2][CARD_FONT_MAX + 1];

static HFONT card_font(bool bold, float px, HFONT fallback) {
    int h = (int)roundf(px), lo = bold ? 11 : 10;
    if (h < lo) h = lo;
    if (h > CARD_FONT_MAX) h = CARD_FONT_MAX;
    HFONT* f = &g_card_font[bold ? 1 : 0][h];
    if (!*f) *f = CreateFontW(h, 0, 0, 0, bold ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
    return *f ? *f : fallback;
}

void rata_canvas_free_fonts(void) {
    for (int b = 0; b < 2; ++b) {
        for (int h = 0; h <= CARD_FONT_MAX; ++h) {
            if (g_card_font[b][h]) DeleteObject(g_card_font[b][h]);
            g_card_font[b][h] = NULL;
        }
    }
}

#define AN_ZOOM_MIN 0.30f       /* from further away an analyzer is its name */

RECT rata_canvas_an_box(const RataNode* nd) {
    return (RECT){ 0, 0, (LONG)(nd->w / RATA_ROOM_SCALE + 0.5f), (LONG)((nd->h - RATA_ROOM_HEAD) / RATA_ROOM_SCALE + 0.5f) };
}

/* The corner of that box on the screen */
static void an_origin(const RataAppState* st, RECT vp, int node, float* x, float* y) {
    rata_canvas_world_to_screen(&st->cfg, vp, st->nodes[node].x, st->nodes[node].y + RATA_ROOM_HEAD, x, y);
    *x = floorf(*x + 0.5f);          /* as rata_view_begin does */
    *y = floorf(*y + 0.5f);
}

POINT rata_canvas_an_point(const RataAppState* st, RECT vp, int node, int sx, int sy) {
    float ox, oy, z = st->cfg.zoom * RATA_ROOM_SCALE;
    an_origin(st, vp, node, &ox, &oy);
    return (POINT){ (LONG)floorf(((float)sx + 0.5f - ox) / z), (LONG)floorf(((float)sy + 0.5f - oy) / z) };
}

bool rata_canvas_an_visible(const RataAppState* st, RECT vp, int node) {
    const RataNode* nd = &st->nodes[node];
    if (!rata_canvas_node_shown(st, node) || !rata_node_is_analyzer(nd) || st->cfg.zoom < AN_ZOOM_MIN) return false;
    float x0, y0, x1, y1;
    rata_canvas_world_to_screen(&st->cfg, vp, nd->x, nd->y, &x0, &y0);
    rata_canvas_world_to_screen(&st->cfg, vp, nd->x + nd->w, nd->y + nd->h, &x1, &y1);
    return x1 > (float)vp.left && x0 < (float)vp.right && y1 > (float)vp.top && y0 < (float)vp.bottom;
}

#define AN_HEAD_SCALE 0.8f      /* the name, between that of a card and the rest */

/* The inside of an analyzer: its name and, below, what it sees */
static void render_analyzer(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th, const RataCanvasOverlay* ov,
                            int node, RataIconId ic, COLORREF col, bool rests, HFONT f_bold, HFONT f_sm) {
    const RataNode* nd = &st->nodes[node];
    float ox, oy, z = st->cfg.zoom * AN_HEAD_SCALE;
    int   w = (int)(nd->w / AN_HEAD_SCALE), h = (int)(RATA_ROOM_HEAD / AN_HEAD_SCALE);
    rata_canvas_world_to_screen(&st->cfg, vp, nd->x, nd->y, &ox, &oy);
    RECT ir = { (int)(ox + 10.0f * z), (int)(oy + 8.0f * z), (int)(ox + 30.0f * z), (int)(oy + 28.0f * z) };
    rata_draw_svg_icon(s, ic, ir, 18.0f * z, col, 1.0f);
    rata_view_begin(s, ox, oy, z);
    rata_surface_set_clip(s, (RECT){ 0, 0, w, h });
    GdiFlush();
    int x1 = w - 12;
    const wchar_t* tag = nd->muted ? L"MUTE" : rests ? L"BYPASS" : rata_analyzer_frozen() ? L"FROZEN" : NULL;
    if (tag) {
        RECT br = { x1 - 54, 10, x1, 27 };
        COLORREF tc = nd->muted ? th->danger : rests ? RGB(217, 119, 6) : RGB(2, 132, 199);
        rata_fill_round_rect(s, br, 4.0f, tc, tc, 0.0f);
        rata_draw_text(s->hdc, br, tag, RGB(255, 255, 255), f_sm, DT_CENTER | DT_VCENTER);
        x1 = br.left - 8;
    }
    /* its type too, when it has another name */
    const char* type = nd->kind == RATA_NODE_AUDIO_PROC ? rata_audio_proc_name(nd->proc_type) : rata_video_proc_name(nd->proc_type);
    if (!tag && type && strncmp(nd->name, type, strlen(type)) != 0) {
        rata_draw_text_utf8(s->hdc, (RECT){ x1 - 76, 8, x1, 29 }, type, th->text_muted, f_sm, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
        x1 -= 80;
    }
    rata_draw_text_utf8(s->hdc, (RECT){ 36, 8, x1, 29 }, nd->name, nd->muted || rests ? th->text_muted : th->text, f_bold,
                        DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
    GdiFlush();
    rata_view_end(s);

    RECT box = rata_canvas_an_box(nd);
    an_origin(st, vp, node, &ox, &oy);
    rata_view_begin(s, ox, oy, st->cfg.zoom * RATA_ROOM_SCALE);
    rata_surface_set_clip(s, (RECT){ 0, -8, box.right, box.bottom });   /* the top label of a scale is half above */
    POINT m = { -10000, -10000 };
    if (ov->hov_an == node) m = rata_canvas_an_point(st, vp, node, ov->mouse_x, ov->mouse_y);
    rata_analyzer_draw(s, th, f_sm, ov->f_big, ov->audio, nd, node, box, m);
    rata_view_end(s);
}

static void render_nodes(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th,
                         const RataCanvasOverlay* ov, HFONT f_bold, HFONT f_sm) {
    const RataViewConfig* cfg = &st->cfg;
    bool is_dark = (cfg->theme == RATA_THEME_DARK);
    float z = cfg->zoom;
    HFONT v_bold = f_bold, v_sm = f_sm;
    f_bold = card_font(true,  14.0f * z, f_bold);
    f_sm   = card_font(false, 13.0f * z, f_sm);
    float bz = z > 1.0f ? z : 1.0f;   /* tags grow with their text */
    const float dz = detail_zoom(cfg);
    const float soft = detail_fade(dz, 0.20f, 0.34f), pins = detail_fade(dz, 0.16f, 0.26f);   /* shadows; pins */
    const bool  names = dz >= 0.24f;
    const float tint  = cfg->perf_detail == RATA_DETAIL_FULL ? 0.0f : 1.0f - detail_fade(dz, 0.18f, 0.34f);   /* cards take the color of their kind */

    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i)) continue;

        float sx0, sy0, sx1, sy1;
        rata_canvas_world_to_screen(cfg, vp, nd->x, nd->y, &sx0, &sy0);
        rata_canvas_world_to_screen(cfg, vp, nd->x + nd->w, nd->y + nd->h, &sx1, &sy1);

        RECT rc = { (int)roundf(sx0), (int)roundf(sy0), (int)roundf(sx1), (int)roundf(sy1) };
        if (rc.right < vp.left - 24 || rc.left > vp.right + 24 ||
            rc.bottom < vp.top - 24 || rc.top > vp.bottom + 24) continue;

        bool sel = (ov && ov->sel_nodes && ov->sel_nodes[i]);
        bool missing = rata_canvas_node_missing(st, i);
        float rad = 9.0f * z;
        if (rad < 4.0f) rad = 4.0f;

        /* Note tab first, so it sticks out from under the node */
        if (ov && ov->notes && dz >= 0.12f) rata_notes_draw_node_tab(ov->notes, s, rc, z, i, st, th);

        RataIconId ic = RATA_ICON_MIC;
        COLORREF kind_col = is_dark ? RGB(74, 222, 128) : RGB(22, 163, 74);
        const char* kind_lbl = "INPUT";
        char        bus_lbl[40];

        if (nd->kind == RATA_NODE_INPUT && rata_node_is_media(nd)) {
            ic = RATA_ICON_AN_WAVE;
            kind_lbl = nd->med.stop ? "AUDIO FILE \xC2\xB7 PAUSED" : "AUDIO FILE";
        } else if (nd->kind == RATA_NODE_LOOPBACK) {
            ic = RATA_ICON_LOOPBACK;
            kind_col = is_dark ? RGB(56, 189, 248) : RGB(2, 132, 199);
            kind_lbl = "LOOPBACK";
        } else if (nd->kind == RATA_NODE_APP) {
            ic = RATA_ICON_LAYERS;
            kind_col = is_dark ? RGB(45, 212, 191) : RGB(13, 148, 136);
            kind_lbl = "APP";
        } else if (nd->kind == RATA_NODE_BUS) {
            ic = RATA_ICON_BUS;
            kind_col = th->accent_hi;
            const RataBus* b = rata_graph_bus(st, nd->bus_id);
            if (b && b->ch_to != b->ch_from) snprintf(bus_lbl, sizeof(bus_lbl), "BUS · %u IN %u OUT", (unsigned)b->ch_to, (unsigned)b->ch_from);
            else if (b && b->ch_to > 2)      snprintf(bus_lbl, sizeof(bus_lbl), "APP BUS · %u CH", (unsigned)b->ch_to);
            else                             snprintf(bus_lbl, sizeof(bus_lbl), "APP BUS · %s", b && b->ch_to == 1 ? "MONO" : "STEREO");
            kind_lbl = bus_lbl;
        } else if (nd->kind == RATA_NODE_OUTPUT) {
            ic = RATA_ICON_SPEAKER;
            kind_col = is_dark ? RGB(251, 146, 60) : RGB(234, 88, 12);
            kind_lbl = "OUTPUT";
        } else if (nd->kind == RATA_NODE_VOICE) {
            ic = RATA_ICON_STREAM;
            kind_col = is_dark ? RGB(103, 232, 249) : RGB(8, 145, 178);
            kind_lbl = "MIC IN \xC2\xB7 OTHERS OUT";
        } else if (nd->kind == RATA_NODE_SCREEN) {
            ic = RATA_ICON_SCREEN;
            kind_col = is_dark ? RGB(244, 63, 94) : RGB(225, 29, 72);
            if (wcsncmp(nd->dev_id, L"WIN:", 4) == 0)      kind_lbl = "SCREEN \xC2\xB7 APP";
            else if (wcsncmp(nd->dev_id, L"CAM:", 4) == 0) { kind_lbl = "CAMERA"; ic = RATA_ICON_CAMERA; }
            else if (rata_node_is_media(nd))               kind_lbl = nd->med.stop ? "VIDEO FILE \xC2\xB7 PAUSED" : "VIDEO FILE";
            else if (wcsncmp(nd->dev_id, L"IMG:", 4) == 0) { kind_lbl = "IMAGE"; ic = RATA_ICON_LAYERS; }
            else if (wcsncmp(nd->dev_id, L"COL:", 4) == 0) { kind_lbl = "COLOR"; ic = RATA_ICON_AN_PALETTE; }
            else if (wcsncmp(nd->dev_id, L"TXT:", 4) == 0) { kind_lbl = "TEXT"; ic = RATA_ICON_EDIT; }
            else                                           kind_lbl = "SCREEN";
        } else if (nd->kind == RATA_NODE_LAYOUT) {
            ic = RATA_ICON_LAYOUT;
            kind_col = is_dark ? RGB(192, 132, 252) : RGB(147, 51, 234);
            kind_lbl = "LAYOUT";
        } else if (nd->kind == RATA_NODE_AUDIO_PROC) {
            ic = rata_catalog_icon(nd->kind, nd->proc_type);
            kind_col = is_dark ? RGB(250, 204, 21) : RGB(202, 138, 4);
            kind_lbl = rata_node_is_analyzer(nd) ? "AUDIO ANALYZER" : "AUDIO PROCESSOR";
        } else if (nd->kind == RATA_NODE_VIDEO_PROC) {
            ic = rata_catalog_icon(nd->kind, nd->proc_type);
            kind_col = is_dark ? RGB(244, 114, 182) : RGB(219, 39, 119);
            kind_lbl = rata_node_is_analyzer(nd) ? "VIDEO ANALYZER" : "VIDEO PROCESSOR";
        } else if (nd->kind == RATA_NODE_AUDIO_ENC) {
            ic = RATA_ICON_ENCODER;
            kind_col = is_dark ? RGB(129, 140, 248) : RGB(79, 70, 229);
            kind_lbl = "AUDIO ENCODER";
        } else if (nd->kind == RATA_NODE_VIDEO_ENC) {
            ic = RATA_ICON_ENCODER;
            kind_col = is_dark ? RGB(251, 113, 133) : RGB(190, 18, 60);
            kind_lbl = "VIDEO ENCODER";
        } else if (nd->kind == RATA_NODE_IMAGE_ENC) {
            ic = RATA_ICON_LAYERS;
            kind_col = is_dark ? RGB(253, 186, 116) : RGB(194, 65, 12);
            kind_lbl = "IMAGE ENCODER";
        } else if (nd->kind == RATA_NODE_EXPORT) {
            ic = RATA_ICON_EXPORT;
            kind_col = is_dark ? RGB(226, 232, 240) : RGB(51, 65, 85);
            kind_lbl = "FILE EXPORT";
        } else if (nd->kind == RATA_NODE_STREAM) {
            ic = RATA_ICON_STREAM;
            kind_col = is_dark ? RGB(163, 230, 53) : RGB(77, 124, 15);
            kind_lbl = "STREAM EXPORT";
        } else if (rata_variant_is_special(nd->kind)) {
            kind_col = is_dark ? RGB(103, 232, 249) : RGB(8, 145, 178);
            if (nd->kind == RATA_NODE_VARIANT)     { ic = RATA_ICON_VARIANT; kind_lbl = "VARIANT"; }
            else if (nd->kind == RATA_NODE_VAR_IN) { ic = RATA_ICON_VAR_IN;  kind_lbl = "VARIANT INPUT"; }
            else                                   { ic = RATA_ICON_VAR_OUT; kind_lbl = "VARIANT OUTPUT"; }
        }
        bool bypassed = nd->bypass && rata_node_can_bypass(nd);
        if (nd->muted || bypassed) kind_col = th->text_muted;

        RataExportStatus ex_st;
        bool is_rec = (nd->kind == RATA_NODE_EXPORT) && rata_export_is_recording(i);
        if (is_rec) rata_export_get_status(i, &ex_st);
        bool is_live = (nd->kind == RATA_NODE_STREAM) && rata_stream_is_live(i);

        if (soft > 0.0f) rata_draw_soft_shadow(s, rc, rad, 11.0f * z + 3.0f, 3.0f * z, (is_dark ? 0.38f : 0.14f) * soft);
        int  who = -1;
        char whose[96];
        const bool away = rata_canvas_node_elsewhere(st, nd, &who);
        if (away && who >= 0) {
            snprintf(whose, sizeof(whose), "%s \xC2\xB7 %s", kind_lbl, rata_share_person(rata_share_now(), who)->name);
            kind_lbl = whose;
            kind_col = (COLORREF)rata_share_color(who);
        }
        COLORREF edge = missing ? th->danger : (nd->muted ? (sel ? th->danger : th->border_strong) : (sel ? th->accent : th->border_strong));
        COLORREF fill = sel && !rata_node_is_analyzer(nd) ? th->accent_soft : th->bg_surface;
        if (tint > 0.0f) {
            fill = sel ? th->accent : rata_mix_color(fill, missing ? th->danger : is_rec || is_live ? RGB(239, 68, 68) : kind_col, 0.6f * tint);
            edge = sel ? th->accent_hi : rata_mix_color(edge, fill, tint);
        }
        if (rc.right - rc.left < 7 || rc.bottom - rc.top < 5) {
            rata_fill_rect(s, (RECT){ rc.left, rc.top, rc.right > rc.left ? rc.right : rc.left + 1, rc.bottom > rc.top ? rc.bottom : rc.top + 1 }, fill, 1.0f);
            continue;
        }
        rata_fill_round_rect(s, rc, rad, fill, edge, (sel || missing) ? 0.95f : (nd->muted ? 0.65f : 0.85f));

        int cw = rc.right - rc.left;
        int ch = rc.bottom - rc.top;
        if (ov && ov->f_big && z >= AN_ZOOM_MIN && rata_node_is_analyzer(nd)) {
            render_analyzer(s, vp, st, th, ov, i, ic, kind_col, bypassed, v_bold, v_sm);
        } else if (z < 0.55f) {
            /* Seen from far: the name alone, over the whole card */
            wchar_t wn[64];
            MultiByteToWideChar(CP_UTF8, 0, nd->name, -1, wn, 64);
            wn[63] = L'\0';
            RECT nr = { rc.left + 3, rc.top + 2, rc.right - 3, rc.bottom - 2 };
            if (nd->kind == RATA_NODE_VARIANT && st->variants[(nd->var_ref ? nd->var_ref : 1) - 1].used) nr.bottom = var_tab_rect(st, vp, i, 0).top;
            COLORREF nc = missing ? th->danger : (nd->muted || bypassed) ? th->text_muted : is_rec || is_live ? RGB(239, 68, 68) : th->text;
            if (names && cw >= 30 && nr.bottom - nr.top >= 10) {
                GdiFlush();
                int nh = rata_measure_text_wrap(s->hdc, wn, f_bold, nr.right - nr.left);
                if (nh <= nr.bottom - nr.top) {
                    nr.top += (nr.bottom - nr.top - nh) / 2;
                    rata_draw_text_wrap(s->hdc, nr, wn, nc, f_bold);
                } else {
                    rata_draw_text(s->hdc, nr, wn, nc, f_bold, DT_LEFT | DT_VCENTER);
                }
                GdiFlush();
            }
            if (names && nd->kind == RATA_NODE_VARIANT) render_var_tabs(s, vp, st, th, ov, i, f_sm);
        } else if (cw >= 72 && ch >= 32) {
            int pad = (int)roundf(10.0f * z);
            if (pad < 5) pad = 5;
            int isz = (int)roundf(18.0f * z);
            if (isz < 11) isz = 11;
            RECT ir = { rc.left + pad, rc.top + pad, rc.left + pad + isz + 4, rc.top + pad + isz + 4 };
            rata_draw_svg_icon(s, ic, ir, (float)isz, kind_col, nd->muted ? 0.60f : 1.0f);

            GdiFlush();
            if (z >= 0.45f) {
                /* Space for the badge drawn on the kind row (Bypass / Missing sit on the top edge instead) */
                int badge_reserve = ((nd->muted || is_rec || is_live) && cw >= 100) ? (int)(46.0f * bz) : 0;
                int lbl_r = rc.right - pad - badge_reserve;
                RECT tr_kind = { ir.right + 4, rc.top + pad - 1, lbl_r, rc.top + pad + isz + 2 };
                rata_draw_text_utf8(s->hdc, tr_kind, kind_lbl, kind_col, f_sm, DT_LEFT | DT_VCENTER);

                if (is_rec && cw >= 100) {
                    uint32_t sec = (uint32_t)(ex_st.elapsed_ms / 1000ULL);
                    wchar_t rec_lbl[20];
                    swprintf(rec_lbl, 20, L"\x25CF %02u:%02u", (unsigned)(sec / 60u), (unsigned)(sec % 60u));
                    RECT rr_rec = { rc.right - pad - (int)(48.0f * bz), rc.top + pad, rc.right - pad, rc.top + pad + (int)(16.0f * bz) };
                    rata_fill_round_rect(s, rr_rec, 4.0f, RGB(220, 38, 38), RGB(220, 38, 38), 0.0f);
                    GdiFlush();
                    rata_draw_text(s->hdc, rr_rec, rec_lbl, RGB(255, 255, 255), f_sm, DT_CENTER | DT_VCENTER);
                } else if (is_live && cw >= 100) {
                    RECT lr = { rc.right - pad - (int)(44.0f * bz), rc.top + pad, rc.right - pad, rc.top + pad + (int)(16.0f * bz) };
                    rata_fill_round_rect(s, lr, 4.0f, RGB(220, 38, 38), RGB(220, 38, 38), 0.0f);
                    GdiFlush();
                    rata_draw_text(s->hdc, lr, L"\x25CF LIVE", RGB(255, 255, 255), f_sm, DT_CENTER | DT_VCENTER);
                } else if (nd->muted && cw >= 100) {
                    RECT mr = { rc.right - pad - (int)(38.0f * bz), rc.top + pad, rc.right - pad, rc.top + pad + (int)(16.0f * bz) };
                    rata_fill_round_rect(s, mr, 4.0f, th->danger, th->danger, 0.0f);
                    GdiFlush();
                    rata_draw_text(s->hdc, mr, L"MUTE", RGB(255, 255, 255), f_sm, DT_CENTER | DT_VCENTER);
                }
                /* Bypass / Missing: a tag at the end of the name row, so the kind label keeps its whole row
                   and the pins on the edges stay clear */
                int name_r = rc.right - pad;
                if ((bypassed || missing) && cw >= 100) {
                    const wchar_t* tag = missing ? (away ? L"AWAY" : L"MISSING") : L"BYPASS";
                    COLORREF tc = missing ? th->danger : RGB(217, 119, 6);
                    SIZE tsz = { 0, 0 };
                    HGDIOBJ of = SelectObject(s->hdc, f_sm);
                    GetTextExtentPoint32W(s->hdc, tag, (int)wcslen(tag), &tsz);
                    SelectObject(s->hdc, of);
                    int th_px = tsz.cy + 2;
                    int tw_px = tsz.cx + 12;
                    int ncy   = (rc.top + ch / 2 + rc.bottom - pad + 2) / 2;
                    RECT br = { rc.right - pad - tw_px, ncy - th_px / 2, rc.right - pad, ncy - th_px / 2 + th_px };
                    rata_fill_round_rect(s, br, 4.0f, tc, tc, 0.0f);
                    GdiFlush();
                    rata_draw_text(s->hdc, br, tag, RGB(255, 255, 255), f_sm, DT_CENTER | DT_VCENTER);
                    name_r = br.left - 6;
                }

                RECT tr_name = { rc.left + pad, rc.top + ch / 2, name_r, rc.bottom - pad + 2 };
                if (nd->kind == RATA_NODE_VARIANT) {
                    RECT t0 = var_tab_rect(st, vp, i, 0);
                    tr_name.top    = tr_kind.bottom;
                    tr_name.bottom = t0.top - 1;
                }
                rata_draw_text_utf8(s->hdc, tr_name, nd->name, nd->muted ? th->text_muted : th->text, f_bold,
                                    DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
            }
            GdiFlush();
            if (nd->kind == RATA_NODE_VARIANT) render_var_tabs(s, vp, st, th, ov, i, f_sm);
        }

        if (pins <= 0.0f && !(ov && ov->hov_pin_node == i)) continue;
        int nin = 0, nout = 0;
        rata_canvas_node_pin_counts(st, i, &nin, &nout);
        float pin_r = 4.2f * z;
        if (pin_r < 2.8f) pin_r = 2.8f;
        if (pin_r > 5.8f) pin_r = 5.8f;
        if (pins < 1.0f && !(ov && ov->hov_pin_node == i)) pin_r *= pins;
        if (nd->kind == RATA_NODE_BUS && (nin > 2 || nout > 2) && pin_r > 5.4f * z) pin_r = 5.4f * z;   /* side by side */

        COLORREF vid_pin_col = is_dark ? RGB(244, 63, 94) : RGB(225, 29, 72);
        for (int p = 0; p < nin; ++p) {
            float px, py;
            if (rata_canvas_get_pin_pos(st, vp, i, true, p, &px, &py)) {
                bool hi = ov && ov->hov_pin_node == i && ov->hov_pin_in && ov->hov_pin_idx == p;
                COLORREF pc = (rata_graph_pin_media(st, i, true, p) == RATA_MEDIA_VIDEO) ? vid_pin_col : th->accent_hi;
                if (p == 2 && rata_node_has_sidechain(nd)) draw_sidechain_pin(s, px, py, pin_r, hi, th, is_dark);
                else                                       draw_pin(s, px, py, pin_r, pc, hi, th);
            }
        }
        for (int p = 0; p < nout; ++p) {
            float px, py;
            if (rata_canvas_get_pin_pos(st, vp, i, false, p, &px, &py)) {
                bool hi = ov && ov->hov_pin_node == i && !ov->hov_pin_in && ov->hov_pin_idx == p;
                COLORREF pc = (rata_graph_pin_media(st, i, false, p) == RATA_MEDIA_VIDEO) ? vid_pin_col
                            : (rata_node_is_audio_source(nd->kind) ? kind_col : th->accent_hi);
                draw_pin(s, px, py, pin_r, pc, hi, th);
            }
        }
    }
}

static void blit_bg_cover(RataSurface* s, RECT vp, const uint32_t* bg_px, int bw, int bh, uint32_t version, float opacity) {
    if (!s || !s->px || !bg_px || bw <= 0 || bh <= 0 || opacity <= 0.001f) return;
    int vw = vp.right - vp.left, vh = vp.bottom - vp.top;
    if (vw <= 0 || vh <= 0) return;
    float sc_x = (float)vw / (float)bw, sc_y = (float)vh / (float)bh;
    float sc   = (sc_x > sc_y) ? sc_x : sc_y;
    rata_draw_picture(s, vp, bg_px, bw, bh, version, 0.5f * ((float)bw - (float)vw / sc), 0.5f * ((float)bh - (float)vh / sc),
                      1.0f / sc, opacity);
}

void rata_canvas_render(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th,
                        const RataCanvasOverlay* ov, HFONT f_bold, HFONT f_sm) {
    if (!s || !st || !th) return;
    const RataViewConfig* cfg = &st->cfg;
    rata_fill_rect(s, vp, th->bg_canvas, 1.0f);

    if (ov && ov->bg_px && ov->bg_w > 0 && ov->bg_h > 0 && cfg->bg_opacity > 0.001f) {
        blit_bg_cover(s, vp, ov->bg_px, ov->bg_w, ov->bg_h, ov->bg_ver, cfg->bg_opacity);
    }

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

    if (ov && ov->notes) rata_notes_draw_map(ov->notes, s, vp, st, th);
    render_wires(s, vp, st, th, ov, f_sm);
    render_nodes(s, vp, st, th, ov, f_bold, f_sm);
    if (ov && ov->notes) rata_notes_draw_node_list(ov->notes, s, vp, st, th);
    draw_pin_tip(s, vp, st, th, ov, f_sm);

    if (ov && ov->marquee) {
        RECT mr = ov->marq_rc;
        if (mr.right > mr.left && mr.bottom > mr.top) {
            rata_fill_rect(s, mr, th->accent, 0.14f);
            rata_fill_rect(s, (RECT){ mr.left, mr.top, mr.right, mr.top + 1 }, th->accent_hi, 0.85f);
            rata_fill_rect(s, (RECT){ mr.left, mr.bottom - 1, mr.right, mr.bottom }, th->accent_hi, 0.85f);
            rata_fill_rect(s, (RECT){ mr.left, mr.top, mr.left + 1, mr.bottom }, th->accent_hi, 0.85f);
            rata_fill_rect(s, (RECT){ mr.right - 1, mr.top, mr.right, mr.bottom }, th->accent_hi, 0.85f);
        }
    }
}
