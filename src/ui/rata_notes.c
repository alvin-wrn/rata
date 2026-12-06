#include "ui/rata_notes.h"
#include "ui/rata_canvas.h"
#include "ui/rata_svg_icons.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CARD_W      240
#define CARD_GAP    6
#define CARD_PAD    8
#define ADD_H       26
#define INK         RGB(44, 38, 28)
#define INK_SOFT    RGB(110, 98, 78)

COLORREF rata_note_color(int c) {
    static const COLORREF k[RATA_NOTE_COLORS] = {
        RGB(255, 221, 117),   /* amber */
        RGB(255, 172, 190),   /* rose */
        RGB(150, 204, 255),   /* sky */
        RGB(152, 228, 178),   /* mint */
        RGB(206, 182, 255)    /* lilac */
    };
    return (c >= 0 && c < RATA_NOTE_COLORS) ? k[c] : k[0];
}

const wchar_t* rata_note_color_name(int c) {
    static const wchar_t* const k[RATA_NOTE_COLORS] = { L"Amber", L"Rose", L"Sky", L"Mint", L"Lilac" };
    return (c >= 0 && c < RATA_NOTE_COLORS) ? k[c] : k[0];
}

static COLORREF shade(COLORREF c, float f) {
    int r = (int)(GetRValue(c) * f), g = (int)(GetGValue(c) * f), b = (int)(GetBValue(c) * f);
    return RGB(r > 255 ? 255 : r, g > 255 ? 255 : g, b > 255 ? 255 : b);
}

static bool note_matches(const RataNote* n, int kind, int node, const char* key) {
    if (!n->used || n->kind != kind) return false;
    if (kind == RATA_NOTE_MAP) return true;
    if (n->node != node) return false;
    return kind != RATA_NOTE_PARAM || (key && strcmp(n->key, key) == 0);
}

int rata_notes_count(const RataAppState* st, int kind, int node, const char* key) {
    int c = 0;
    for (int i = 0; i < RATA_MAX_NOTES; ++i) if (note_matches(&st->notes[i], kind, node, key)) c++;
    return c;
}

int rata_notes_first(const RataAppState* st, int kind, int node, const char* key) {
    for (int i = 0; i < RATA_MAX_NOTES; ++i) if (note_matches(&st->notes[i], kind, node, key)) return i;
    return -1;
}

int rata_notes_free_slot(const RataAppState* st) {
    for (int i = 0; i < RATA_MAX_NOTES; ++i) if (!st->notes[i].used) return i;
    return -1;
}

const char* rata_note_key_label(const char* key) {
    if (key && key[0] == '#' && key[1] == ' ') return key + 2;
    return key ? key : "";
}

void rata_notes_begin_frame(RataNotesUi* ui) {
    ui->n_hits = 0;
}

static void add_hit(RataNotesUi* ui, RECT r, int type, int layer, int note, int node, const char* key) {
    if (ui->n_hits >= RATA_NOTE_MAX_HITS) return;
    RataNoteHit* h = &ui->hits[ui->n_hits++];
    h->r     = r;
    h->type  = (uint8_t)type;
    h->layer = (uint8_t)layer;
    h->note  = (int16_t)note;
    h->node  = (int16_t)node;
    h->key[0] = '\0';
    if (key) snprintf(h->key, sizeof(h->key), "%s", key);
}

const RataNoteHit* rata_notes_hit(const RataNotesUi* ui, POINT pt, int layer) {
    for (int i = ui->n_hits - 1; i >= 0; --i) {
        const RataNoteHit* h = &ui->hits[i];
        if (h->layer == layer && PtInRect(&h->r, pt)) return h;
    }
    return NULL;
}

const RataNoteAnchor* rata_notes_anchor_at(const RataNotesUi* ui, POINT pt) {
    for (int i = 0; i < ui->n_anchors; ++i) {
        RECT r = ui->anchors[i].r;
        if (PtInRect(&r, pt) && PtInRect(&ui->anchor_clip, pt)) return &ui->anchors[i];
    }
    return NULL;
}

const RataNoteAnchor* rata_notes_anchor_find(const RataNotesUi* ui, const char* key) {
    for (int i = 0; i < ui->n_anchors; ++i) if (strcmp(ui->anchors[i].key, key) == 0) return &ui->anchors[i];
    return NULL;
}

static void note_wide(const RataNote* n, wchar_t* out, int cap) {
    out[0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, n->text, -1, out, cap);
}

RECT rata_note_map_rect(const RataAppState* st, RECT vp, const RataNote* n) {
    float x0, y0, x1, y1;
    rata_canvas_world_to_screen(&st->cfg, vp, n->x, n->y, &x0, &y0);
    rata_canvas_world_to_screen(&st->cfg, vp, n->x + n->w, n->y + n->h, &x1, &y1);
    return (RECT){ (int)roundf(x0), (int)roundf(y0), (int)roundf(x1), (int)roundf(y1) };
}

bool rata_note_map_hits_rect(const RataAppState* st, RECT vp, const RataNote* n, RECT r) {
    if (!n->used || n->kind != RATA_NOTE_MAP) return false;
    RECT nr = rata_note_map_rect(st, vp, n), out;
    return IntersectRect(&out, &nr, &r) != 0;
}

/* ---- Map notes --------------------------------------------------------------------------- */

void rata_notes_draw_map(RataNotesUi* ui, RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th) {
    float z = st->cfg.zoom;
    bool dark = (st->cfg.theme == RATA_THEME_DARK);
    for (int i = 0; i < RATA_MAX_NOTES; ++i) {
        const RataNote* n = &st->notes[i];
        if (!n->used || n->kind != RATA_NOTE_MAP) continue;
        RECT rc = rata_note_map_rect(st, vp, n);
        if (rc.right < vp.left || rc.left > vp.right || rc.bottom < vp.top || rc.top > vp.bottom) continue;
        bool sel = ui->sel_notes && ui->sel_notes[i];
        bool hov = PtInRect(&rc, ui->mouse);
        COLORREF paper = rata_note_color(n->color);
        float rad = 3.0f * z;
        if (rad < 2.0f) rad = 2.0f;

        rata_draw_soft_shadow(s, rc, rad, 9.0f * z + 2.0f, 3.0f * z + 1.0f, dark ? 0.42f : 0.18f);
        if (sel) {
            RECT o = { rc.left - 2, rc.top - 2, rc.right + 2, rc.bottom + 2 };
            rata_fill_round_rect(s, o, rad + 2.0f, th->accent, th->accent, 0.0f);
        }
        rata_fill_round_rect(s, rc, rad, paper, shade(paper, 0.80f), 0.6f);
        /* Adhesive band */
        int band = (int)roundf(9.0f * z);
        if (band < 4) band = 4;
        rata_fill_rect(s, (RECT){ rc.left + 1, rc.top + 1, rc.right - 1, rc.top + band }, shade(paper, 0.90f), 1.0f);

        if (z >= 0.45f && rc.right - rc.left >= 60) {
            int pad = (int)roundf(10.0f * z);
            if (pad < 5) pad = 5;
            RECT tr = { rc.left + pad, rc.top + band + pad / 2, rc.right - pad, rc.bottom - pad / 2 };
            wchar_t w[RATA_NOTE_TEXT];
            note_wide(n, w, RATA_NOTE_TEXT);
            GdiFlush();
            if (w[0]) rata_draw_text_wrap(s->hdc, tr, w, INK, ui->f_sm);
            else      rata_draw_text_wrap(s->hdc, tr, L"Double-click to write", INK_SOFT, ui->f_sm);
            GdiFlush();
        }
        add_hit(ui, rc, RATA_NH_MAP, 0, i, -1, NULL);
        if (sel || hov) {
            /* Resize grip */
            float gx = (float)rc.right - 4.0f, gy = (float)rc.bottom - 4.0f;
            for (int k = 1; k <= 3; ++k) {
                float d = 3.5f * (float)k;
                rata_draw_line_aa(s, gx - d, gy, gx, gy - d, 1.2f, shade(paper, 0.55f), 0.9f);
            }
            add_hit(ui, (RECT){ rc.right - 14, rc.bottom - 14, rc.right + 2, rc.bottom + 2 }, RATA_NH_MAP_RESIZE, 0, i, -1, NULL);
        }
    }
}

/* ---- Tabs and unfolded lists ------------------------------------------------------------- */

/* Draws a list of the notes of (kind, node, key) as cards from (x, y) downward, then "Add note".
   Returns the bottom. */
static int draw_cards(RataNotesUi* ui, RataSurface* s, RECT clip, int x, int y, int layer,
                      const RataAppState* st, const RataTheme* th, int kind, int node, const char* key) {
    bool dark = (st->cfg.theme == RATA_THEME_DARK);
    rata_surface_set_clip(s, clip);
    for (int i = 0; i < RATA_MAX_NOTES; ++i) {
        const RataNote* n = &st->notes[i];
        if (!note_matches(n, kind, node, key)) continue;
        wchar_t w[RATA_NOTE_TEXT];
        note_wide(n, w, RATA_NOTE_TEXT);
        int text_w = CARD_W - CARD_PAD * 2 - 6 - 18;
        int th_px = rata_measure_text_wrap(s->hdc, w[0] ? w : L"(empty)", ui->f_sm, text_w);
        if (th_px > 220) th_px = 220;
        int ch = th_px + CARD_PAD * 2;
        if (ch < 32) ch = 32;
        RECT rc = { x, y, x + CARD_W, y + ch };
        bool hov = PtInRect(&rc, ui->mouse);
        rata_draw_soft_shadow(s, rc, 6.0f, 10.0f, 3.0f, dark ? 0.40f : 0.16f);
        rata_fill_round_rect(s, rc, 6.0f, hov ? th->bg_hover : th->bg_surface, th->border_strong, 0.85f);
        rata_fill_round_rect(s, (RECT){ rc.left + 1, rc.top + 1, rc.left + 6, rc.bottom - 1 }, 2.5f,
                             rata_note_color(n->color), rata_note_color(n->color), 0.0f);
        RECT del = { rc.right - 22, rc.top + 5, rc.right - 6, rc.top + 21 };
        bool hdel = PtInRect(&del, ui->mouse);
        if (hdel) rata_fill_round_rect(s, del, 4.0f, th->danger, th->danger, 0.0f);
        rata_draw_svg_icon(s, RATA_ICON_CLOSE, del, 11.0f, hdel ? RGB(255, 255, 255) : th->text_muted, hov ? 1.0f : 0.55f);
        GdiFlush();
        RECT tr = { rc.left + 6 + CARD_PAD, rc.top + CARD_PAD, rc.right - CARD_PAD - 18, rc.bottom - CARD_PAD + 2 };
        rata_draw_text_wrap(s->hdc, tr, w[0] ? w : L"(empty)", w[0] ? th->text : th->text_muted, ui->f_sm);
        GdiFlush();
        add_hit(ui, rc, RATA_NH_CARD, layer, i, node, key);
        add_hit(ui, del, RATA_NH_CARD_DEL, layer, i, node, key);
        y = rc.bottom + CARD_GAP;
    }
    RECT ar = { x, y, x + CARD_W, y + ADD_H };
    bool hov = PtInRect(&ar, ui->mouse);
    rata_fill_round_rect(s, ar, 6.0f, hov ? th->accent_soft : th->bg_chrome, hov ? th->accent : th->border, 0.8f);
    rata_draw_svg_icon(s, RATA_ICON_PLUS, (RECT){ ar.left + 8, ar.top, ar.left + 24, ar.bottom }, 12.0f, th->accent_hi, 1.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ ar.left + 28, ar.top, ar.right - 8, ar.bottom }, L"Add note",
                   hov ? th->accent_hi : th->text_soft, ui->f_sm, DT_LEFT | DT_VCENTER);
    GdiFlush();
    add_hit(ui, ar, RATA_NH_CARD_ADD, layer, -1, node, key);
    rata_surface_clear_clip(s);
    return ar.bottom;
}

static void tab_geom(RECT node_rc, float z, RECT* out) {
    int tw = (int)roundf(30.0f * z), tl = (int)roundf(16.0f * z), off = (int)roundf(14.0f * z);
    if (tw < 24) tw = 24;
    if (tl < 12) tl = 12;
    if (off < 8) off = 8;
    *out = (RECT){ node_rc.left + off, node_rc.bottom - 10, node_rc.left + off + tw, node_rc.bottom + tl };
}

void rata_notes_draw_node_tab(RataNotesUi* ui, RataSurface* s, RECT node_rc, float z, int node,
                              const RataAppState* st, const RataTheme* th) {
    (void)th;
    int cnt = rata_notes_count(st, RATA_NOTE_NODE, node, NULL);
    if (cnt <= 0) return;
    int first = rata_notes_first(st, RATA_NOTE_NODE, node, NULL);
    COLORREF col = rata_note_color(st->notes[first].color);
    RECT tr;
    tab_geom(node_rc, z, &tr);
    bool open = (ui->open_node == node);
    if (open) tr.bottom += 3;
    RECT vis = { tr.left, node_rc.bottom, tr.right, tr.bottom };
    bool hov = PtInRect(&vis, ui->mouse);
    rata_draw_soft_shadow(s, tr, 4.0f, 5.0f, 2.0f, 0.30f);
    rata_fill_round_rect(s, tr, 4.0f, hov ? shade(col, 1.06f) : col, shade(col, 0.75f), 0.7f);
    if (vis.bottom - vis.top >= 11) {
        wchar_t c[8];
        swprintf(c, 8, L"%d", cnt);
        GdiFlush();
        rata_draw_text(s->hdc, vis, c, INK, ui->f_sm, DT_CENTER | DT_VCENTER);
        GdiFlush();
    }
    add_hit(ui, vis, RATA_NH_NODE_TAB, 0, -1, node, NULL);
}

void rata_notes_draw_node_list(RataNotesUi* ui, RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th) {
    int node = ui->open_node;
    if (node < 0 || node >= RATA_MAX_NODES || !st->nodes[node].used) return;
    const RataNode* nd = &st->nodes[node];
    float x0, y0, x1, y1;
    rata_canvas_world_to_screen(&st->cfg, vp, nd->x, nd->y, &x0, &y0);
    rata_canvas_world_to_screen(&st->cfg, vp, nd->x + nd->w, nd->y + nd->h, &x1, &y1);
    RECT nrc = { (int)roundf(x0), (int)roundf(y0), (int)roundf(x1), (int)roundf(y1) };
    RECT tr;
    tab_geom(nrc, st->cfg.zoom, &tr);
    draw_cards(ui, s, vp, tr.left, tr.bottom + 6, 0, st, th, RATA_NOTE_NODE, node, NULL);
}

void rata_notes_draw_param(RataNotesUi* ui, RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th) {
    int node = ui->anchor_node;
    if (node < 0 || node >= RATA_MAX_NODES || !st->nodes[node].used || ui->n_anchors == 0) return;
    int x_edge = ui->insp_left;
    RECT clip = { vp.left, ui->anchor_clip.top, x_edge, ui->anchor_clip.bottom };
    const RataNoteAnchor* open_a = NULL;
    for (int a = 0; a < ui->n_anchors; ++a) {
        const RataNoteAnchor* an = &ui->anchors[a];
        if (rata_notes_anchor_find(ui, an->key) != an) continue;       /* first label of a key only */
        bool open = (ui->open_param_node == node && strcmp(ui->open_param_key, an->key) == 0);
        if (open) open_a = an;
        int cnt = rata_notes_count(st, RATA_NOTE_PARAM, node, an->key);
        if (cnt <= 0) continue;
        int cy = (an->r.top + an->r.bottom) / 2;
        RECT tr = { x_edge - (open ? 26 : 22), cy - 9, x_edge + 8, cy + 9 };
        if (tr.bottom <= clip.top || tr.top >= clip.bottom) continue;
        int first = rata_notes_first(st, RATA_NOTE_PARAM, node, an->key);
        COLORREF col = rata_note_color(st->notes[first].color);
        RECT vis = { tr.left, tr.top, x_edge, tr.bottom };
        bool hov = PtInRect(&vis, ui->mouse);
        rata_surface_set_clip(s, clip);
        rata_draw_soft_shadow(s, tr, 4.0f, 5.0f, 1.0f, 0.30f);
        rata_fill_round_rect(s, tr, 4.0f, hov ? shade(col, 1.06f) : col, shade(col, 0.75f), 0.7f);
        rata_fill_rect(s, (RECT){ x_edge - 2, tr.top, x_edge, tr.bottom }, RGB(0, 0, 0), 0.18f);   /* tucked under the panel */
        wchar_t c[8];
        swprintf(c, 8, L"%d", cnt);
        GdiFlush();
        rata_draw_text(s->hdc, vis, c, INK, ui->f_sm, DT_CENTER | DT_VCENTER);
        GdiFlush();
        rata_surface_clear_clip(s);
        RECT hit;
        IntersectRect(&hit, &vis, &clip);
        add_hit(ui, hit, RATA_NH_PARAM_TAB, 1, -1, node, an->key);
    }
    if (open_a) {
        int top = open_a->r.top - 2;
        if (top < clip.top) top = clip.top;
        RECT lc = { vp.left, vp.top, x_edge - 2, vp.bottom };
        draw_cards(ui, s, lc, x_edge - 30 - CARD_W, top, 1, st, th, RATA_NOTE_PARAM, node, open_a->key);
    }
}
