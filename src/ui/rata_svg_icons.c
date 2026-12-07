#include "ui/rata_svg_icons.h"

#include <ctype.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

typedef struct SvgPt {
    float x;
    float y;
} SvgPt;

#define MAX_SEG_PTS 512
#define MAX_SUBS    32

typedef struct SvgGeom {
    SvgPt pts[MAX_SEG_PTS];
    int   sub_start[MAX_SUBS];
    int   sub_len[MAX_SUBS];
    bool  sub_closed[MAX_SUBS];
    int   num_pts;
    int   num_subs;
} SvgGeom;

static void geom_begin_sub(SvgGeom* g, float x, float y) {
    if (g->num_subs >= MAX_SUBS || g->num_pts >= MAX_SEG_PTS) return;
    int idx = g->num_subs++;
    g->sub_start[idx]  = g->num_pts;
    g->sub_len[idx]    = 1;
    g->sub_closed[idx] = false;
    g->pts[g->num_pts++] = (SvgPt){ x, y };
}

static void geom_line_to(SvgGeom* g, float x, float y) {
    if (g->num_subs <= 0 || g->num_pts >= MAX_SEG_PTS) return;
    g->pts[g->num_pts++] = (SvgPt){ x, y };
    g->sub_len[g->num_subs - 1]++;
}

static void geom_cubic(SvgGeom* g, float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3) {
    const int steps = 10;
    for (int i = 1; i <= steps; ++i) {
        float t  = (float)i / (float)steps;
        float mt = 1.0f - t;
        float a = mt * mt * mt;
        float b = 3.0f * mt * mt * t;
        float c = 3.0f * mt * t * t;
        float d = t * t * t;
        geom_line_to(g,
                     a * x0 + b * x1 + c * x2 + d * x3,
                     a * y0 + b * y1 + c * y2 + d * y3);
    }
}

/* Standard W3C SVG elliptical arc to polyline segments */
static void geom_arc(SvgGeom* g, float x1, float y1, float rx, float ry, float x_rot_deg,
                     int large_arc, int sweep, float x2, float y2) {
    if (fabsf(x1 - x2) < 1e-4f && fabsf(y1 - y2) < 1e-4f) return;
    rx = fabsf(rx);
    ry = fabsf(ry);
    if (rx < 1e-4f || ry < 1e-4f) { geom_line_to(g, x2, y2); return; }

    double phi = (double)x_rot_deg * M_PI / 180.0;
    double cp = cos(phi), sp = sin(phi);
    double dx2 = 0.5 * ((double)x1 - (double)x2);
    double dy2 = 0.5 * ((double)y1 - (double)y2);
    double x1p =  cp * dx2 + sp * dy2;
    double y1p = -sp * dx2 + cp * dy2;

    double rx2 = (double)rx * (double)rx;
    double ry2 = (double)ry * (double)ry;
    double x1p2 = x1p * x1p, y1p2 = y1p * y1p;
    double lam = x1p2 / rx2 + y1p2 / ry2;
    if (lam > 1.0) {
        double s = sqrt(lam);
        rx *= (float)s; ry *= (float)s;
        rx2 = (double)rx * (double)rx;
        ry2 = (double)ry * (double)ry;
    }

    double num = rx2 * ry2 - rx2 * y1p2 - ry2 * x1p2;
    double den = rx2 * y1p2 + ry2 * x1p2;
    double k = (den > 1e-12 && num > 0.0) ? sqrt(num / den) : 0.0;
    if (large_arc == sweep) k = -k;

    double cxp =  k * (double)rx * y1p / (double)ry;
    double cyp = -k * (double)ry * x1p / (double)rx;
    double cx = cp * cxp - sp * cyp + 0.5 * ((double)x1 + (double)x2);
    double cy = sp * cxp + cp * cyp + 0.5 * ((double)y1 + (double)y2);

    double ux = (x1p - cxp) / (double)rx, uy = (y1p - cyp) / (double)ry;
    double vx = (-x1p - cxp) / (double)rx, vy = (-y1p - cyp) / (double)ry;
    double dot1 = ux, len1 = sqrt(ux * ux + uy * uy);
    double ang1 = acos(fmax(-1.0, fmin(1.0, dot1 / (len1 > 1e-12 ? len1 : 1.0))));
    if (uy < 0.0) ang1 = -ang1;

    double dot2 = ux * vx + uy * vy;
    double len2 = sqrt((ux * ux + uy * uy) * (vx * vx + vy * vy));
    double dang = acos(fmax(-1.0, fmin(1.0, dot2 / (len2 > 1e-12 ? len2 : 1.0))));
    if (ux * vy - uy * vx < 0.0) dang = -dang;
    if (!sweep && dang > 0.0) dang -= 2.0 * M_PI;
    if (sweep && dang < 0.0)  dang += 2.0 * M_PI;

    int segs = (int)ceil(fabs(dang) / (M_PI / 12.0));
    if (segs < 2) segs = 2;
    if (segs > 32) segs = 32;
    for (int i = 1; i <= segs; ++i) {
        double a = ang1 + dang * ((double)i / (double)segs);
        double ex = (double)rx * cos(a);
        double ey = (double)ry * sin(a);
        float px = (float)(cp * ex - sp * ey + cx);
        float py = (float)(sp * ex + cp * ey + cy);
        geom_line_to(g, px, py);
    }
}

static void skip_sep(const char** p) {
    while (**p && (isspace((unsigned char)**p) || **p == ',')) (*p)++;
}

static bool has_num(const char* p) {
    skip_sep(&p);
    return (*p == '-' || *p == '+' || *p == '.' || isdigit((unsigned char)*p));
}

static float read_num(const char** p) {
    skip_sep(p);
    char* end = NULL;
    float v = strtof(*p, &end);
    if (end == *p) return 0.0f;
    *p = end;
    return v;
}

static int read_flag(const char** p) {
    skip_sep(p);
    if (**p == '0' || **p == '1') {
        int v = **p - '0';
        (*p)++;
        return v;
    }
    return 0;
}

static void parse_svg_path(SvgGeom* g, const char* d, float ox, float oy, float scale) {
    memset(g, 0, sizeof(*g));
    const char* p = d;
    char cmd = 0;
    float cx = 0.0f, cy = 0.0f, sx = 0.0f, sy = 0.0f;

    while (*p) {
        skip_sep(&p);
        if (!*p) break;
        if (isalpha((unsigned char)*p)) {
            cmd = *p++;
        } else if (!cmd) {
            break;
        }

        if (cmd == 'Z' || cmd == 'z') {
            if (g->num_subs > 0) {
                g->sub_closed[g->num_subs - 1] = true;
            }
            cx = sx; cy = sy;
            cmd = 0;
            continue;
        }

        bool rel = islower((unsigned char)cmd) != 0;
        char ucmd = (char)toupper((unsigned char)cmd);

        if (ucmd == 'M') {
            float x = read_num(&p) + (rel ? cx : 0.0f);
            float y = read_num(&p) + (rel ? cy : 0.0f);
            cx = sx = x; cy = sy = y;
            geom_begin_sub(g, ox + cx * scale, oy + cy * scale);
            cmd = rel ? 'l' : 'L';
        } else if (ucmd == 'L') {
            float x = read_num(&p) + (rel ? cx : 0.0f);
            float y = read_num(&p) + (rel ? cy : 0.0f);
            cx = x; cy = y;
            geom_line_to(g, ox + cx * scale, oy + cy * scale);
        } else if (ucmd == 'H') {
            float x = read_num(&p) + (rel ? cx : 0.0f);
            cx = x;
            geom_line_to(g, ox + cx * scale, oy + cy * scale);
        } else if (ucmd == 'V') {
            float y = read_num(&p) + (rel ? cy : 0.0f);
            cy = y;
            geom_line_to(g, ox + cx * scale, oy + cy * scale);
        } else if (ucmd == 'C') {
            float x1 = read_num(&p) + (rel ? cx : 0.0f);
            float y1 = read_num(&p) + (rel ? cy : 0.0f);
            float x2 = read_num(&p) + (rel ? cx : 0.0f);
            float y2 = read_num(&p) + (rel ? cy : 0.0f);
            float x  = read_num(&p) + (rel ? cx : 0.0f);
            float y  = read_num(&p) + (rel ? cy : 0.0f);
            geom_cubic(g,
                       ox + cx * scale, oy + cy * scale,
                       ox + x1 * scale, oy + y1 * scale,
                       ox + x2 * scale, oy + y2 * scale,
                       ox + x  * scale, oy + y  * scale);
            cx = x; cy = y;
        } else if (ucmd == 'A') {
            float rx = read_num(&p);
            float ry = read_num(&p);
            float rot = read_num(&p);
            int fa = read_flag(&p);
            int fs = read_flag(&p);
            float x = read_num(&p) + (rel ? cx : 0.0f);
            float y = read_num(&p) + (rel ? cy : 0.0f);
            geom_arc(g,
                     ox + cx * scale, oy + cy * scale,
                     rx * scale, ry * scale, rot, fa, fs,
                     ox + x * scale, oy + y * scale);
            cx = x; cy = y;
        } else {
            break;
        }

        if (!has_num(p) && *p && !isalpha((unsigned char)*p)) p++;
    }
}

static float seg_dist(float px, float py, float x0, float y0, float x1, float y1) {
    float vx = x1 - x0, vy = y1 - y0;
    float l2 = vx * vx + vy * vy;
    if (l2 < 1e-6f) {
        float dx = px - x0, dy = py - y0;
        return sqrtf(dx * dx + dy * dy);
    }
    float t = ((px - x0) * vx + (py - y0) * vy) / l2;
    if (t < 0.0f) t = 0.0f; else if (t > 1.0f) t = 1.0f;
    float dx = px - (x0 + t * vx), dy = py - (y0 + t * vy);
    return sqrtf(dx * dx + dy * dy);
}

/* Coverage of each pixel of bounds, row by row */
static void geom_stroke(const SvgGeom* g, RECT bounds, float stroke_px, float* out) {
    float hw = 0.5f * stroke_px;

    for (int y = bounds.top; y < bounds.bottom; ++y) {
        float py = (float)y + 0.5f;
        for (int x = bounds.left; x < bounds.right; ++x) {
            float px = (float)x + 0.5f;
            float min_d = 1e9f;
            for (int si = 0; si < g->num_subs; ++si) {
                int st = g->sub_start[si];
                int ln = g->sub_len[si];
                if (ln < 1) continue;
                if (ln == 1) {
                    float d = seg_dist(px, py, g->pts[st].x, g->pts[st].y, g->pts[st].x, g->pts[st].y);
                    if (d < min_d) min_d = d;
                    continue;
                }
                for (int k = 0; k < ln - 1; ++k) {
                    float d = seg_dist(px, py, g->pts[st + k].x, g->pts[st + k].y,
                                       g->pts[st + k + 1].x, g->pts[st + k + 1].y);
                    if (d < min_d) min_d = d;
                }
                if (g->sub_closed[si]) {
                    float d = seg_dist(px, py, g->pts[st + ln - 1].x, g->pts[st + ln - 1].y,
                                       g->pts[st].x, g->pts[st].y);
                    if (d < min_d) min_d = d;
                }
            }
            float cov = 0.5f + hw - min_d;
            *out++ = cov <= 0.0f ? 0.0f : (cov > 1.0f ? 1.0f : cov);
        }
    }
}

static bool point_in_geom(const SvgGeom* g, float px, float py) {
    bool inside = false;
    for (int si = 0; si < g->num_subs; ++si) {
        int st = g->sub_start[si];
        int ln = g->sub_len[si];
        if (ln < 3) continue;
        for (int i = 0, j = ln - 1; i < ln; j = i++) {
            float xi = g->pts[st + i].x, yi = g->pts[st + i].y;
            float xj = g->pts[st + j].x, yj = g->pts[st + j].y;
            bool intersect = ((yi > py) != (yj > py)) &&
                             (px < (xj - xi) * (py - yi) / ((yj - yi) != 0.0f ? (yj - yi) : 1e-6f) + xi);
            if (intersect) inside = !inside;
        }
    }
    return inside;
}

static void geom_fill(const SvgGeom* g, RECT bounds, float* out) {
    static const float kOff[4] = { 0.125f, 0.375f, 0.625f, 0.875f };
    for (int y = bounds.top; y < bounds.bottom; ++y) {
        for (int x = bounds.left; x < bounds.right; ++x) {
            int hits = 0;
            for (int sy = 0; sy < 4; ++sy) {
                for (int sx = 0; sx < 4; ++sx) {
                    if (point_in_geom(g, (float)x + kOff[sx], (float)y + kOff[sy])) hits++;
                }
            }
            *out++ = (float)hits / 16.0f;
        }
    }
}

typedef struct SvgIconDef {
    const char* path_d;
    float       stroke_w; /* in 24x24 viewBox units */
    bool        filled;
} SvgIconDef;

static const SvgIconDef kIcons[RATA_ICON_COUNT] = {
    /* RATA_ICON_LOGO: Minimalist geometric RATA node-ear / radar emblem */
    { "M4 14 A8 8 0 0 1 20 14 L18 19 H6 Z M7 8 A2.5 2.5 0 1 1 11 5.5 M17 8 A2.5 2.5 0 1 0 13 5.5 M9 14 H10.8 L12 11.5 L13.2 16 L14.4 14 H15.5", 1.75f, false },
    /* RATA_ICON_SUN */
    { "M12 16 A4 4 0 1 0 12 8 A4 4 0 1 0 12 16 Z M12 2 V4 M12 20 V22 M4.93 4.93 L6.34 6.34 M17.66 17.66 L19.07 19.07 M2 12 H4 M20 12 H22 M6.34 17.66 L4.93 19.07 M19.07 4.93 L17.66 6.34", 1.85f, false },
    /* RATA_ICON_MOON */
    { "M20.985 12.486 A9 9 0 1 1 11.514 3.015 A7 7 0 0 0 20.985 12.486 Z", 1.85f, false },
    /* RATA_ICON_MINIMIZE */
    { "M6 12 H18", 1.8f, false },
    /* RATA_ICON_MAXIMIZE */
    { "M6.5 6.5 H17.5 V17.5 H6.5 Z", 1.7f, false },
    /* RATA_ICON_RESTORE */
    { "M8.5 8.5 H17.5 V17.5 H8.5 Z M6.5 14.5 V6.5 H14.5", 1.65f, false },
    /* RATA_ICON_CLOSE */
    { "M7 7 L17 17 M17 7 L7 17", 1.85f, false },
    /* RATA_ICON_CHECK */
    { "M5.5 12.5 L10 17 L18.5 7.5", 2.15f, false },
    /* RATA_ICON_CHEVRON_RIGHT */
    { "M9.5 6.5 L15 12 L9.5 17.5", 1.9f, false },
    /* RATA_ICON_CHEVRON_DOWN */
    { "M6.5 9.5 L12 15 L17.5 9.5", 1.9f, false },
    /* RATA_ICON_LAYERS */
    { "M12 3 L20 7.5 L12 12 L4 7.5 Z M4 12 L12 16.5 L20 12 M4 16.5 L12 21 L20 16.5", 1.7f, false },
    /* RATA_ICON_ZOOM */
    { "M11 18 A7 7 0 1 0 11 4 A7 7 0 1 0 11 18 Z M20 20 L16 16 M8.5 11 H13.5 M11 8.5 V13.5", 1.75f, false },
    /* RATA_ICON_LOCATE */
    { "M12 16 A4 4 0 1 0 12 8 A4 4 0 1 0 12 16 Z M12 2 V5 M12 19 V22 M2 12 H5 M19 12 H22", 1.75f, false },
    /* RATA_ICON_DOTS */
    { "M6 6 H6.01 M12 6 H12.01 M18 6 H18.01 M6 12 H6.01 M12 12 H12.01 M18 12 H18.01 M6 18 H6.01 M12 18 H12.01 M18 18 H18.01", 2.6f, false },
    /* RATA_ICON_GRID */
    { "M4 4 H20 V20 H4 Z M4 12 H20 M12 4 V20", 1.7f, false },
    /* RATA_ICON_PLUS */
    { "M12 5 V19 M5 12 H19", 1.95f, false },
    /* RATA_ICON_MIC */
    { "M12 3 A3 3 0 0 0 9 6 V11 A3 3 0 0 0 15 11 V6 A3 3 0 0 0 12 3 Z M5 11 A7 7 0 0 0 19 11 M12 18 V21 M8.5 21 H15.5", 1.75f, false },
    /* RATA_ICON_LOOPBACK */
    { "M17 2 L21 6 L17 10 M3 11 V9 A3 3 0 0 1 6 6 H21 M7 22 L3 18 L7 14 M21 13 V15 A3 3 0 0 1 18 18 H3", 1.75f, false },
    /* RATA_ICON_BUS */
    { "M5 6 H19 A2 2 0 0 1 21 8 V16 A2 2 0 0 1 19 18 H5 A2 2 0 0 1 3 16 V8 A2 2 0 0 1 5 6 Z M8 3 V6 M16 3 V6 M8 18 V21 M16 18 V21", 1.7f, false },
    /* RATA_ICON_SPEAKER */
    { "M11 5 L6 9 H2 V15 H6 L11 19 Z M15.5 8.5 A5 5 0 0 1 15.5 15.5 M18.5 5.5 A9 9 0 0 1 18.5 18.5", 1.75f, false },
    /* RATA_ICON_EDIT */
    { "M16.5 3.5 A2.1 2.1 0 0 1 19.5 6.5 L8 18 L3.5 19.5 L5 15 Z", 1.75f, false },
    /* RATA_ICON_TRASH */
    { "M4 6 H20 M9 6 V4 H15 V6 M7 6 V20 H17 V6 M10 10 V16 M14 10 V16", 1.75f, false },
    /* RATA_ICON_SCREEN */
    { "M3 5 H21 V16 H3 Z M8 20 H16 M12 16 V20 M12 10.5 A1.5 1.5 0 1 0 12 10.49", 1.75f, false },
    /* RATA_ICON_LAYOUT */
    { "M3 4 H21 V20 H3 Z M11 4 V20 M11 12 H21", 1.75f, false },
    /* RATA_ICON_CAMERA: video camera body + lens cone */
    { "M3 7 H15 V17 H3 Z M15 10.5 L21 7 V17 L15 13.5", 1.75f, false },
    /* RATA_ICON_WINDOW: app window with title bar */
    { "M3 4 H21 V20 H3 Z M3 8.5 H21 M6 6.25 H6.01 M8.5 6.25 H8.51", 1.75f, false },
    /* RATA_ICON_AUDIO: waveform bars */
    { "M3 12 H4 M7 8.5 V15.5 M11 4.5 V19.5 M15 7.5 V16.5 M19 10 V14 M20.5 12 H21", 1.85f, false },
    /* RATA_ICON_VIDEO: frame with play triangle */
    { "M3 5 H21 V19 H3 Z M10 9 L15 12 L10 15 Z", 1.75f, false },
    /* RATA_ICON_SLIDERS: processor (three faders) */
    { "M6 4 V20 M12 4 V20 M18 4 V20 M4 15 H8 M10 8 H14 M16 13 H20", 1.75f, false },
    /* RATA_ICON_ENCODER: chip with pins */
    { "M7 7 H17 V17 H7 Z M10 3 V7 M14 3 V7 M10 17 V21 M14 17 V21 M3 10 H7 M3 14 H7 M17 10 H21 M17 14 H21", 1.75f, false },
    /* RATA_ICON_EXPORT: tray with down arrow */
    { "M12 3 V15 M7.5 10.5 L12 15 L16.5 10.5 M4 15 V20 H20 V15", 1.85f, false },
    /* RATA_ICON_STREAM: broadcast (dot with radiating arcs) */
    { "M12 13.5 A1.5 1.5 0 1 0 12 10.5 A1.5 1.5 0 1 0 12 13.5 Z M8.5 8.5 A5 5 0 0 0 8.5 15.5 M15.5 8.5 A5 5 0 0 1 15.5 15.5 M5.5 5.5 A9 9 0 0 0 5.5 18.5 M18.5 5.5 A9 9 0 0 1 18.5 18.5", 1.75f, false },
    /* RATA_ICON_NOTE: sticky note with a folded corner and two text lines */
    { "M4 4 H20 V14 L14 20 H4 Z M14 20 V14 H20 M8 9 H16 M8 12.5 H12", 1.75f, false },
    /* RATA_ICON_PRESET: stacked cards (a saved group of nodes) */
    { "M7 8 H19 V20 H7 Z M4 16 V5 H15 M10 12 H16 M10 15.5 H14", 1.75f, false },
    /* RATA_ICON_SEARCH: magnifier */
    { "M10.5 17 A6.5 6.5 0 1 0 10.5 4 A6.5 6.5 0 1 0 10.5 17 Z M15.5 15.5 L20.5 20.5", 1.85f, false },
    /* RATA_ICON_SOURCES: plug (a signal coming in) */
    { "M9 3 V7 M15 3 V7 M6 7 H18 V11 A6 6 0 0 1 6 11 Z M12 17 V21", 1.75f, false },
    /* RATA_ICON_MIX: merging paths */
    { "M4 5 C10 5 10 12 15 12 H20 M4 19 C10 19 10 12 15 12 M17 9 L20 12 L17 15", 1.75f, false },
    /* RATA_ICON_SWAP: two arrows trading places */
    { "M4 8 H19 M15 4 L19 8 L15 12 M20 16 H5 M9 12 L5 16 L9 20", 1.75f, false },
    /* RATA_ICON_VARIANT: one path in, three to choose from, the middle one taken */
    { "M3 12 H9 M9 12 L14 6 H20 M9 12 L14 18 H20 M9 12 H20 M18 10 L20 12 L18 14", 1.75f, false },
    /* RATA_ICON_VAR_IN: what comes in from the map, going down into the variant */
    { "M12 3 V14 M7.5 9.5 L12 14 L16.5 9.5 M4 16 V20 H20 V16", 1.75f, false },
    /* RATA_ICON_VAR_OUT: what leaves to the map, coming down out of the variant */
    { "M4 8 V4 H20 V8 M12 10 V21 M7.5 16.5 L12 21 L16.5 16.5", 1.75f, false },
    /* RATA_ICON_AN_WAVE: oscilloscope trace */
    { "M2 12 H4.5 L6.5 7 L9 17 L11.5 4.5 L14 19.5 L16 8 L18 15 L19.5 12 H22", 1.75f, false },
    /* RATA_ICON_AN_SPECTRUM: a spectrum over a baseline */
    { "M3 20 H21 M3 16.5 C5.5 16.5 6 9 8.5 9 C10.5 9 10.5 13 12.5 13 C14.5 13 15 6 17 6 C19 6 19.5 12.5 21 15.5", 1.75f, false },
    /* RATA_ICON_AN_STEREO: goniometer, circle with the L and R diagonals */
    { "M3 12 A9 9 0 0 1 21 12 A9 9 0 0 1 3 12 Z M5.64 5.64 L18.36 18.36 M18.36 5.64 L5.64 18.36", 1.75f, false },
    /* RATA_ICON_AN_LOUDNESS: needle meter */
    { "M4.5 18 A9 9 0 1 1 19.5 18 M12 13.5 L16.5 8.5 M7.2 9.4 L8.4 10.4 M12 6 V7.6 M16.8 9.4 L15.6 10.4", 1.75f, false },
    /* RATA_ICON_AN_TUNER: tuning fork */
    { "M12 21 V13 M8 3 V9 A4 4 0 0 0 16 9 V3", 1.75f, false },
    /* RATA_ICON_AN_TONALITY: sharp sign (musical key) */
    { "M9.5 4 V20 M14.5 4 V20 M6.5 9.2 L17.5 7 M6.5 16.2 L17.5 14", 1.75f, false },
    /* RATA_ICON_AN_DIAGNOSIS: stethoscope */
    { "M5 3 H4 V8.5 A4.5 4.5 0 0 0 13 8.5 V3 H12 M8.5 13 V15.5 A5 5 0 0 0 18.5 15.5 V12.5 M16.3 10.3 A2.2 2.2 0 1 1 20.7 10.3 A2.2 2.2 0 1 1 16.3 10.3 Z", 1.75f, false },
    /* RATA_ICON_AN_MATCH: two waves, one under the other, becoming the same */
    { "M3 8 C5 3 7 3 9 8 C11 13 13 13 15 8 L17 8 H21 M3 17 C5 12 7 12 9 17 C11 22 13 22 15 17 L17 17 H21 M19 10.5 V14.5", 1.75f, false },
    /* RATA_ICON_AN_HISTOGRAM: bars over a baseline */
    { "M3 20 H21 M5 20 V16 M8 20 V11 M11 20 V6 M14 20 V9 M17 20 V14 M20 20 V17", 1.75f, false },
    /* RATA_ICON_AN_SCOPE: waveform monitor, a trace in a frame */
    { "M3 5 H21 V19 H3 Z M5.5 15 L8.5 10 L11 13 L14 8 L16.5 11.5 L18.5 9.5", 1.75f, false },
    /* RATA_ICON_AN_VECTOR: vectorscope, circle, crosshair and the skin line */
    { "M3 12 A9 9 0 0 1 21 12 A9 9 0 0 1 3 12 Z M12 6 V18 M6 12 H18 M12 12 L8.5 6.8", 1.75f, false },
    /* RATA_ICON_AN_PALETTE: three swatches of unequal width (proportions) under a hue arc */
    { "M3 15 H21 V20 H3 Z M11 15 V20 M17 15 V20 M5 10.5 A8 8 0 0 1 19 10.5 M12 4 V6.5", 1.75f, false },
    /* RATA_ICON_AN_ATTENTION: an eye over a gaze path of three fixations */
    { "M2.5 9 C6 3.5 18 3.5 21.5 9 C18 14.5 6 14.5 2.5 9 Z M12 7.2 A1.8 1.8 0 1 0 12 10.8 A1.8 1.8 0 1 0 12 7.2 Z M5 20 L11 17.5 L18 20.5", 1.75f, false }
};

void rata_draw_svg_icon(RataSurface* s, RataIconId id, RECT dst, float size_px, COLORREF col, float alpha) {
    if (!s || !s->px || id < 0 || id >= RATA_ICON_COUNT || size_px <= 0.0f || size_px > 400.0f || alpha <= 0.0f) return;
    float cx = 0.5f * (float)(dst.left + dst.right);
    float cy = 0.5f * (float)(dst.top  + dst.bottom);
    float ox = cx - 0.5f * size_px;
    float oy = cy - 0.5f * size_px;
    float scale = size_px / 24.0f;
    float stroke_px = kIcons[id].stroke_w * scale;
    if (stroke_px < 1.15f) stroke_px = 1.15f;
    RataSurface f;
    int k = rata_surface_fine(s, &f);
    if (k > 1) {
        s = &f;
        ox *= (float)k; oy *= (float)k; scale *= (float)k; size_px *= (float)k; stroke_px *= (float)k;
    }

    RECT bounds = {
        (int)floorf(ox - stroke_px - 2.0f),
        (int)floorf(oy - stroke_px - 2.0f),
        (int)ceilf(ox + size_px + stroke_px + 2.0f),
        (int)ceilf(oy + size_px + stroke_px + 2.0f)
    };

    /* Each icon is measured once for its size and its place within the pixel, then only blended */
    uint64_t key = ((uint64_t)(k - 1) << 60) | ((uint64_t)(id + 1) << 48) | ((uint64_t)(size_px * 4096.0f + 0.5f) << 24) |
                   ((uint64_t)((ox - floorf(ox)) * 4095.0f + 0.5f) << 12) | (uint64_t)((oy - floorf(oy)) * 4095.0f + 0.5f);
    if (rata_draw_kept_mask(s, key, bounds.left, bounds.top, col, alpha)) return;
    int w = bounds.right - bounds.left, h = bounds.bottom - bounds.top;
    float* cov = (float*)malloc((size_t)w * (size_t)h * sizeof(float));
    if (!cov) return;
    SvgGeom g;
    parse_svg_path(&g, kIcons[id].path_d, ox, oy, scale);
    if (kIcons[id].filled) geom_fill(&g, bounds, cov);
    else                   geom_stroke(&g, bounds, stroke_px, cov);
    rata_draw_mask(s, key, cov, w, h, bounds.left, bounds.top, col, alpha);
    free(cov);
}
