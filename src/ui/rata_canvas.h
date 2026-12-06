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

/* What a point hits on a variant box */
typedef enum RataVarHitKind {
    RATA_VHIT_NONE = 0,
    RATA_VHIT_HEADER,    /* the header row (drag moves the box, right-click its menu) */
    RATA_VHIT_TAB,       /* position tab `tab` */
    RATA_VHIT_ADD,       /* the + tab: new position */
    RATA_VHIT_RESIZE,    /* an edge or corner: tab holds the RATA_VAR_EDGE_* flags */
    RATA_VHIT_PORT,      /* port pin: side 0 input (top), 1 output (bottom), pin 0 video, 1/2 audio L/R */
    RATA_VHIT_BODY       /* inside the box, on nothing else */
} RataVarHitKind;

typedef struct RataVarHit {
    int kind;            /* RataVarHitKind */
    int var;
    int tab;
    int side;
    int pin;
} RataVarHit;

typedef struct RataCanvasOverlay {
    const bool* sel_nodes;     /* size RATA_MAX_NODES */
    const bool* sel_wires;     /* size RATA_MAX_WIRES */
    int         hov_wire;
    int         hov_pin_node;
    bool        hov_pin_in;
    int         hov_pin_idx;

    bool        wiring;
    int         wire_src_node;
    bool        wire_src_is_in;
    int         wire_src_pin;
    int         mouse_x;
    int         mouse_y;

    bool            marquee;
    RECT            marq_rc;

    /* Variants */
    int         sel_pwire;      /* selected port wire, -1 none */
    int         hov_pwire;
    RataVarHit  hov_var;        /* header element / port pin under the mouse */
    bool        wire_from_port; /* wiring starts at a port pin (wire_port_*) instead of a node pin */
    int         wire_port_var;
    int         wire_port_side;
    int         wire_port_pin;

    struct RataNotesUi* notes; /* Optional: map notes, node note tabs and their unfolded lists */

    const uint32_t* bg_px;     /* Optional pre-scaled BGRA pixels (size bg_w * bg_h covering vp) */
    int             bg_w;
    int             bg_h;
} RataCanvasOverlay;

void rata_canvas_world_to_screen(const RataViewConfig* cfg, RECT vp, float wx, float wy, float* out_sx, float* out_sy);
void rata_canvas_screen_to_world(const RataViewConfig* cfg, RECT vp, float sx, float sy, float* out_wx, float* out_wy);

void rata_canvas_pan_by_pixels(RataViewConfig* cfg, RataCanvasAnim* anim, float dx_px, float dy_px);
void rata_canvas_zoom_at_screen(RataViewConfig* cfg, RataCanvasAnim* anim, RECT vp, float sx, float sy, float new_zoom);
void rata_canvas_animate_to(RataViewConfig* cfg, RataCanvasAnim* anim, float target_zoom, float target_px, float target_py);
bool rata_canvas_tick_anim(RataViewConfig* cfg, RataCanvasAnim* anim);

bool rata_canvas_locate(RataViewConfig* cfg, RataCanvasAnim* anim, const RataNode* nodes, int max_nodes, RataLocateTarget target);
bool rata_canvas_organize_selected(RataAppState* st, const bool* sel_nodes, RataLocateTarget dir);

void rata_canvas_node_pin_counts(const RataAppState* st, int node_idx, int* out_in_cnt, int* out_out_cnt);
bool rata_canvas_get_pin_pos(const RataAppState* st, RECT vp, int node_idx, bool is_in, int pin_idx, float* out_sx, float* out_sy);
bool rata_canvas_hit_pin(const RataAppState* st, RECT vp, int sx, int sy, int* out_node, bool* out_is_in, int* out_pin);
int  rata_canvas_hit_node(const RataAppState* st, RECT vp, int sx, int sy);
int  rata_canvas_hit_wire(const RataAppState* st, RECT vp, int sx, int sy);
bool rata_canvas_node_hits_rect(const RataAppState* st, RECT vp, int node_idx, RECT r);
bool rata_canvas_wire_hits_rect(const RataAppState* st, RECT vp, int wire_idx, RECT r);

/* Device node whose device is not on this machine (enumerated devices only): it has to be replaced */
bool rata_canvas_node_missing(const RataAppState* st, int node_idx);

bool rata_canvas_add_wire(RataAppState* st, int src_node, int src_pin, int dst_node, int dst_pin);

/* Variants: screen position of a port pin, what a point hits on the boxes (ports first,
   then the header elements, then the body), the port wire under a point */
void rata_canvas_port_pos(const RataAppState* st, RECT vp, int v, int side, int pin, float* out_sx, float* out_sy);
bool rata_canvas_hit_variant(const RataAppState* st, RECT vp, int sx, int sy, RataVarHit* out);
int  rata_canvas_hit_pwire(const RataAppState* st, RECT vp, int sx, int sy);

void rata_canvas_render(RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th,
                        const RataCanvasOverlay* ov, HFONT f_bold, HFONT f_sm);

#endif
