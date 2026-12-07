#include "ui/rata_notes.h"
#include "ui/rata_canvas.h"
#include "ui/rata_svg_icons.h"
#include "ui/rata_uigpu.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <wctype.h>

#define CARD_W      240
#define CARD_GAP    6
#define CARD_PAD    8
#define ADD_H       26
#define INK         RGB(44, 38, 28)
#define INK_SOFT    RGB(110, 98, 78)
#define LINK_INK    RGB(24, 84, 178)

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
    for (int i = 0; i < RATA_MAX_NOTES; ++i) if (!st->notes[i].used && !st->notes[i].parked) return i;   /* parked: another variant position's */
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
    h->off   = 0;
    h->len   = 0;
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

static void note_wide(const char* s, wchar_t* out, int cap) {
    out[0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out, cap);
}

RECT rata_note_map_rect(const RataAppState* st, RECT vp, const RataNote* n) {
    float x0, y0, x1, y1;
    rata_canvas_world_to_screen(&st->cfg, vp, n->x, n->y, &x0, &y0);
    rata_canvas_world_to_screen(&st->cfg, vp, n->x + n->w, n->y + n->h, &x1, &y1);
    return (RECT){ (int)roundf(x0), (int)roundf(y0), (int)roundf(x1), (int)roundf(y1) };
}

bool rata_note_map_hits_rect(const RataAppState* st, RECT vp, const RataNote* n, RECT r) {
    if (!n->used || n->kind != RATA_NOTE_MAP || n->variant != rata_canvas_scope()) return false;
    RECT nr = rata_note_map_rect(st, vp, n), out;
    return IntersectRect(&out, &nr, &r) != 0;
}

/* ---- Text: title, wrapped text, links ------------------------------------------------------ */

static bool prefix_ci(const wchar_t* t, const wchar_t* p) {
    for (; *p; ++p, ++t) if (towlower(*t) != *p) return false;
    return true;
}

int rata_note_link_len(const wchar_t* t, int i) {
    if (i > 0 && !iswspace(t[i - 1]) && t[i - 1] != L'(' && t[i - 1] != L'[' && t[i - 1] != L'<' &&
        t[i - 1] != L'"' && t[i - 1] != L'\'') return 0;
    const wchar_t* p = t + i;
    int skip;
    if (prefix_ci(p, L"https://"))     skip = 8;
    else if (prefix_ci(p, L"http://")) skip = 7;
    else if (prefix_ci(p, L"www."))    skip = 4;
    else return 0;
    int n = 0;
    while (p[n] && !iswspace(p[n]) && p[n] != L'<' && p[n] != L'>' && p[n] != L'"') ++n;
    while (n > skip && wcschr(L".,;:!?)]}'", p[n - 1])) --n;
    return (n > skip) ? n : 0;
}

/* Where the text is drawn: local note units (origin top-left of the text box) to screen */
typedef struct NoteXf {
    float m11, m12, m21, m22, dx, dy;
} NoteXf;

static void xf_pt(const NoteXf* x, float u, float v, float* sx, float* sy) {
    *sx = u * x->m11 + v * x->m21 + x->dx;
    *sy = u * x->m12 + v * x->m22 + x->dy;
}

static RECT xf_rect(const NoteXf* x, float l, float t, float r, float b) {
    float px[4], py[4];
    xf_pt(x, l, t, &px[0], &py[0]);
    xf_pt(x, r, t, &px[1], &py[1]);
    xf_pt(x, l, b, &px[2], &py[2]);
    xf_pt(x, r, b, &px[3], &py[3]);
    float x0 = px[0], x1 = px[0], y0 = py[0], y1 = py[0];
    for (int k = 1; k < 4; ++k) {
        if (px[k] < x0) x0 = px[k];
        if (px[k] > x1) x1 = px[k];
        if (py[k] < y0) y0 = py[k];
        if (py[k] > y1) y1 = py[k];
    }
    return (RECT){ (int)floorf(x0), (int)floorf(y0), (int)ceilf(x1), (int)ceilf(y1) };
}

typedef struct NoteFlow {
    RataNotesUi*  ui;
    HDC           hdc;
    const NoteXf* xf;          /* NULL: measure only */
    int           width;
    int           max_h;       /* lines past it are not drawn */
    COLORREF      ink, link;
    int           layer, note, node;
    const char*   key;
    bool          links;       /* report link hits */
} NoteFlow;

static int text_w(HDC hdc, HFONT f, const wchar_t* s, int n) {
    if (n <= 0) return 0;
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, s, n, &sz);
    SelectObject(hdc, of);
    return (int)sz.cx;
}

static int font_h(HDC hdc, HFONT f) {
    TEXTMETRICW tm;
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, of);
    return (int)tm.tmHeight;
}

static void flow_piece(NoteFlow* fl, HFONT f, const wchar_t* s, int n, int x, int y, int lh, COLORREF col,
                       bool is_link, int off) {
    if (!fl->xf || y + lh > fl->max_h) return;
    HGDIOBJ of = SelectObject(fl->hdc, f);
    SetTextColor(fl->hdc, col);
    rata_text_out(fl->hdc, x, y, NULL, s, n);
    SelectObject(fl->hdc, of);
    if (is_link && fl->links && fl->ui->n_hits < RATA_NOTE_MAX_HITS) {
        RECT r = xf_rect(fl->xf, (float)x, (float)y, (float)(x + text_w(fl->hdc, f, s, n)), (float)(y + lh));
        RataNoteHit* h = &fl->ui->hits[fl->ui->n_hits++];
        h->r     = r;
        h->type  = RATA_NH_LINK;
        h->layer = (uint8_t)fl->layer;
        h->note  = (int16_t)fl->note;
        h->node  = (int16_t)fl->node;
        h->off   = (int16_t)off;
        h->len   = (int16_t)n;
        h->key[0] = '\0';
        if (fl->key) snprintf(h->key, sizeof(h->key), "%s", fl->key);
    }
}

/* Wraps t into lines of fl->width starting at y; draws when fl->xf is set. Links use the link font.
   Returns the bottom. */
static int flow_text(NoteFlow* fl, const wchar_t* t, HFONT f, HFONT f_link, int y, bool links) {
    HDC hdc = fl->hdc;
    int lh = font_h(hdc, f) + 1;
    int sp = text_w(hdc, f, L" ", 1);
    int len = (int)wcslen(t), x = 0, i = 0;
    int link_end = -1;
    while (i < len) {
        if (t[i] == L'\n') { x = 0; y += lh; ++i; continue; }
        if (t[i] == L' ' || t[i] == L'\t') { if (x > 0) x += sp; ++i; continue; }
        /* A word, split where a link starts or ends */
        int e = i;
        while (e < len && t[e] != L' ' && t[e] != L'\t' && t[e] != L'\n') ++e;
        int p = i;
        while (p < e) {
            bool in_link = false;
            int q = e;
            if (links && p < link_end) { in_link = true; q = (link_end < e) ? link_end : e; }
            else if (links) {
                int ll = rata_note_link_len(t, p);
                if (ll > 0) { link_end = p + ll; in_link = true; q = (link_end < e) ? link_end : e; }
            }
            HFONT pf = in_link ? f_link : f;
            int pw = text_w(hdc, pf, t + p, q - p);
            if (x > 0 && x + pw > fl->width) { x = 0; y += lh; }
            if (pw <= fl->width) {
                flow_piece(fl, pf, t + p, q - p, x, y, lh, in_link ? fl->link : fl->ink, in_link, p);
                x += pw;
                p = q;
                continue;
            }
            /* Longer than a line (long links): broken where the line ends */
            while (p < q) {
                int fit = 0;
                SIZE sz;
                HGDIOBJ of = SelectObject(hdc, pf);
                GetTextExtentExPointW(hdc, t + p, q - p, fl->width - x, &fit, NULL, &sz);
                SelectObject(hdc, of);
                if (fit < 1) {
                    if (x > 0) { x = 0; y += lh; continue; }
                    fit = 1;
                }
                flow_piece(fl, pf, t + p, fit, x, y, lh, in_link ? fl->link : fl->ink, in_link, p);
                x += text_w(hdc, pf, t + p, fit);
                p += fit;
                if (p < q) { x = 0; y += lh; }
            }
        }
        i = e;
    }
    return y + lh;
}

/* Title and text of a note; returns the height used */
static int flow_note(NoteFlow* fl, const RataNote* n, const wchar_t* placeholder) {
    RataNotesUi* ui = fl->ui;
    wchar_t title[RATA_NOTE_TITLE], text[RATA_NOTE_TEXT];
    note_wide(n->title, title, RATA_NOTE_TITLE);
    note_wide(n->text, text, RATA_NOTE_TEXT);
    int y = 0;
    if (fl->xf) SetBkMode(fl->hdc, TRANSPARENT);
    if (title[0]) {
        y = flow_text(fl, title, ui->f_note_title, ui->f_note_title, y, false);
        y += 3;
    }
    if (text[0]) {
        y = flow_text(fl, text, ui->f_note, ui->f_note_link, y, true);
    } else if (!title[0] && placeholder) {
        COLORREF ink = fl->ink;
        fl->ink = INK_SOFT;
        y = flow_text(fl, placeholder, ui->f_note, ui->f_note, y, false);
        fl->ink = ink;
    }
    return y;
}

static void set_xf(HDC hdc, const NoteXf* x) {
    SetGraphicsMode(hdc, GM_ADVANCED);
    XFORM xf = { x->m11, x->m12, x->m21, x->m22, x->dx, x->dy };
    SetWorldTransform(hdc, &xf);
}

static void clear_xf(HDC hdc) {
    ModifyWorldTransform(hdc, NULL, MWT_IDENTITY);
    SetGraphicsMode(hdc, GM_COMPATIBLE);
}

/* ---- Paper ------------------------------------------------------------------------------- */

static float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

static COLORREF mix(COLORREF a, COLORREF b, float t) {
    t = clampf(t, 0.0f, 1.0f);
    return RGB((int)(GetRValue(a) + (GetRValue(b) - GetRValue(a)) * t),
               (int)(GetGValue(a) + (GetGValue(b) - GetGValue(a)) * t),
               (int)(GetBValue(a) + (GetBValue(b) - GetBValue(a)) * t));
}

static float sd_box(float u, float v, float hw, float hh) {
    float qx = fabsf(u) - hw, qy = fabsf(v) - hh;
    float ox = qx > 0.0f ? qx : 0.0f, oy = qy > 0.0f ? qy : 0.0f;
    float in = qx > qy ? qx : qy;
    return sqrtf(ox * ox + oy * oy) + (in < 0.0f ? in : 0.0f);
}

/* Sticky note paper: square corners, a little tilted (ang), the bottom-right corner lifted and
   folded over, a soft shadow that grows under that corner. Centre and half sizes in pixels. */
static void draw_paper(RataSurface* s, float cx, float cy, float hw, float hh, float ang, float z,
                       COLORREF paper, bool sel, COLORREF sel_col, bool dark) {
    if (s->gpu) {
        RECT clip = { 0, 0, s->w, s->h };
        if (s->has_clip) clip = s->clip;
        rata_uigpu_paper(s->gpu, clip, cx, cy, hw, hh, ang, z, paper, sel, sel_col, dark ? 0.46f : 0.22f);
        return;
    }
    float ca = cosf(ang), sa = sinf(ang);
    float cut = 15.0f * z;
    if (cut < 6.0f) cut = 6.0f;
    if (cut > hw * 0.5f) cut = hw * 0.5f;
    if (cut > hh * 0.5f) cut = hh * 0.5f;
    float band   = 9.0f * z;
    float spread = 7.0f * z + 3.0f;
    float soff   = 2.5f * z + 1.0f;
    float sh_a   = dark ? 0.46f : 0.22f;
    float r_ext  = sqrtf(hw * hw + hh * hh) + spread + soff + 6.0f;
    RataSurface fine;
    const float k = (float)rata_surface_fine(s, &fine), ik = 1.0f / k;   /* pixels per unit */
    s = &fine;
    int x0 = (int)floorf((cx - r_ext) * k), x1 = (int)ceilf((cx + r_ext) * k);
    int y0 = (int)floorf((cy - r_ext) * k), y1 = (int)ceilf((cy + r_ext) * k);
    int cx0 = s->has_clip ? s->clip.left : 0, cy0 = s->has_clip ? s->clip.top : 0;
    int cx1 = s->has_clip ? s->clip.right : s->w, cy1 = s->has_clip ? s->clip.bottom : s->h;
    if (x0 < cx0) x0 = cx0;
    if (y0 < cy0) y0 = cy0;
    if (x1 > cx1) x1 = cx1;
    if (y1 > cy1) y1 = cy1;
    COLORREF top_col = shade(paper, 1.04f), bot_col = shade(paper, 0.94f);
    COLORREF edge    = shade(paper, 0.78f);
    const float k2 = 0.70710678f;
    float su = soff * sa, sv = soff * ca;      /* the shadow falls straight down on screen */
    for (int y = y0; y < y1; ++y) {
        for (int x = x0; x < x1; ++x) {
            float dx = ((float)x + 0.5f) * ik - cx, dy = ((float)y + 0.5f) * ik - cy;
            float u =  dx * ca + dy * sa;
            float v = -dx * sa + dy * ca;
            float dc = (u + v - (hw + hh - cut)) * k2;   /* > 0: past the fold */
            float db = sd_box(u, v, hw, hh);
            float dp = db > dc ? db : dc;                  /* paper */
            float cov = clampf(0.5f - dp * k, 0.0f, 1.0f);
            /* Shadow (only where the paper does not fully cover) */
            if (cov < 1.0f) {
                float ds = sd_box(u - su, v - sv, hw - 1.0f, hh - 1.0f);
                float a = (ds <= 0.0f) ? 1.0f : clampf(1.0f - ds / spread, 0.0f, 1.0f);
                a = a * a * sh_a;
                /* The lifted corner throws a longer shadow */
                float lu = u - (hw - cut * 0.35f) - 1.5f * z, lv = v - (hh - cut * 0.35f) - 3.5f * z;
                float dl = sqrtf(lu * lu + lv * lv);
                float a2 = clampf(1.0f - dl / (cut * 1.25f), 0.0f, 1.0f);
                a2 = a2 * a2 * sh_a * 0.9f;
                if (a2 > a) a = a2;
                rata_blend_px(s, x, y, RGB(0, 0, 0), a * (1.0f - cov));
            }
            if (cov <= 0.0f) continue;
            /* Paper: a touch lighter at the top, the adhesive strip, the flap and its shadow */
            float t = (v + hh) / (2.0f * hh);
            COLORREF col = mix(top_col, bot_col, t);
            if (v < -hh + band) col = shade(col, 0.965f);
            float dfl = fmaxf(fmaxf((hw - cut) - u, (hh - cut) - v), dc);   /* flap: < 0 inside */
            if (dfl <= 0.5f) {
                /* Back of the folded corner: darker at the fold, lit at the tip */
                float ft = clampf(-dc / (cut * k2), 0.0f, 1.0f);
                COLORREF fc = mix(shade(paper, 0.80f), shade(paper, 1.05f), ft);
                col = mix(col, fc, clampf(0.5f - dfl * k, 0.0f, 1.0f));
            } else if (dfl < 4.0f * z + 1.0f) {
                float q = 1.0f - dfl / (4.0f * z + 1.0f);
                col = shade(col, 1.0f - 0.16f * q * q);
            } else {
                /* The paper bends up towards that corner */
                float dist = -dc;
                float range = cut * 2.4f;
                if (dist < range) col = shade(col, 1.0f - 0.06f * (1.0f - dist / range));
            }
            if (dp > -1.2f) col = mix(col, edge, clampf((dp + 1.2f) / 1.2f, 0.0f, 1.0f) * 0.55f);
            rata_blend_px(s, x, y, col, cov);
            if (sel) {
                float ring = 1.0f - fabsf(dp + 1.0f) / 1.2f;
                if (ring > 0.0f) rata_blend_px(s, x, y, sel_col, ring);
            }
        }
    }
    if (sel) {
        /* Selection ring just outside the paper */
        for (int y = y0; y < y1; ++y) {
            for (int x = x0; x < x1; ++x) {
                float dx = ((float)x + 0.5f) * ik - cx, dy = ((float)y + 0.5f) * ik - cy;
                float u =  dx * ca + dy * sa;
                float v = -dx * sa + dy * ca;
                float dc = (u + v - (hw + hh - cut)) * k2;
                float db = sd_box(u, v, hw, hh);
                float dp = db > dc ? db : dc;
                if (dp <= 0.0f || dp > 3.5f) continue;
                rata_blend_px(s, x, y, sel_col, clampf(1.0f - fabsf(dp - 1.6f) / 1.6f, 0.0f, 1.0f));
            }
        }
    }
}

/* Small fixed tilt per note, so a wall of notes looks hand-placed */
static float note_tilt(int i) {
    static const float deg[8] = { -1.6f, 1.1f, -0.8f, 1.8f, -1.2f, 0.7f, 1.4f, -1.9f };
    return deg[(i * 5 + 3) & 7] * 3.14159265f / 180.0f;
}

/* ---- Map notes --------------------------------------------------------------------------- */

void rata_notes_draw_map(RataNotesUi* ui, RataSurface* s, RECT vp, const RataAppState* st, const RataTheme* th) {
    float z = st->cfg.zoom;
    bool dark = (st->cfg.theme == RATA_THEME_DARK);
    for (int i = 0; i < RATA_MAX_NOTES; ++i) {
        const RataNote* n = &st->notes[i];
        if (!n->used || n->kind != RATA_NOTE_MAP || n->variant != rata_canvas_scope()) continue;
        RECT rc = rata_note_map_rect(st, vp, n);
        if (rc.right < vp.left - 20 || rc.left > vp.right + 20 || rc.bottom < vp.top - 20 || rc.top > vp.bottom + 20) continue;
        bool sel = ui->sel_notes && ui->sel_notes[i];
        COLORREF paper = rata_note_color(n->color);
        float ang = note_tilt(i);
        float cx = (rc.left + rc.right) * 0.5f, cy = (rc.top + rc.bottom) * 0.5f;
        float hw = (rc.right - rc.left) * 0.5f, hh = (rc.bottom - rc.top) * 0.5f;
        draw_paper(s, cx, cy, hw, hh, ang, z, paper, sel, th->accent, dark);
        add_hit(ui, rc, RATA_NH_MAP, 0, i, -1, NULL);

        if (z >= 0.45f && rc.right - rc.left >= 60) {
            /* Text box in note units, turned and scaled with the paper */
            const float pad = 12.0f, top = 15.0f, cut = 15.0f;
            float ca = cosf(ang), sa = sinf(ang);
            NoteXf xf;
            xf.m11 = z * ca;  xf.m12 = z * sa;
            xf.m21 = -z * sa; xf.m22 = z * ca;
            float lu = -n->w * 0.5f + pad, lv = -n->h * 0.5f + top;   /* text origin from the centre */
            xf.dx = cx + z * (lu * ca - lv * sa);
            xf.dy = cy + z * (lu * sa + lv * ca);
            NoteFlow fl = { 0 };
            fl.ui = ui; fl.hdc = s->hdc; fl.xf = &xf;
            fl.width = (int)(n->w - pad * 2.0f);
            fl.max_h = (int)(n->h - top - cut * 0.6f);
            fl.ink = INK; fl.link = LINK_INK;
            fl.layer = 0; fl.note = i; fl.node = -1; fl.key = NULL; fl.links = true;
            GdiFlush();
            set_xf(s->hdc, &xf);
            flow_note(&fl, n, L"Double-click to write");
            clear_xf(s->hdc);
            GdiFlush();
        }
        /* The folded corner is the resize grip */
        int g = (int)roundf(18.0f * z);
        if (g < 12) g = 12;
        add_hit(ui, (RECT){ rc.right - g, rc.bottom - g, rc.right + 3, rc.bottom + 3 }, RATA_NH_MAP_RESIZE, 0, i, -1, NULL);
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
        int text_wd = CARD_W - CARD_PAD * 2 - 6 - 18;
        NoteFlow fl = { 0 };
        fl.ui = ui; fl.hdc = s->hdc; fl.xf = NULL;
        fl.width = text_wd; fl.max_h = 260;
        fl.ink = th->text; fl.link = th->accent_hi;
        fl.layer = layer; fl.note = i; fl.node = node; fl.key = key; fl.links = true;
        int th_px = flow_note(&fl, n, L"(empty)");
        if (th_px > 260) th_px = 260;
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
        add_hit(ui, rc, RATA_NH_CARD, layer, i, node, key);
        add_hit(ui, del, RATA_NH_CARD_DEL, layer, i, node, key);
        GdiFlush();
        NoteXf xf = { 1.0f, 0.0f, 0.0f, 1.0f, (float)(rc.left + 6 + CARD_PAD), (float)(rc.top + CARD_PAD) };
        fl.xf = &xf;
        set_xf(s->hdc, &xf);
        flow_note(&fl, n, L"(empty)");
        clear_xf(s->hdc);
        GdiFlush();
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
    if (!rata_canvas_node_shown(st, node)) return;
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
