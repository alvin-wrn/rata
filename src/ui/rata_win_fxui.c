/* The controls of the processors in the inspector: sliders, dials, wheels, curves, EQ bands, the dynamics
   graph, the reverb room designer, where Auto-Tune and Vocoder take their notes from, and the mouse on them. */
#include "ui/rata_win.h"

/* Audio Processor: type selector, then the controls of that processor only */
/* ---- Table-driven processors (Overdrive ... Transient Shaper) ------------------------------
   Everything is drawn from the processor's parameter table: a two-line row per numeric
   parameter (label + exact value; editable min, slider, editable max), a dropdown per choice,
   a pill per toggle and a point editor per curve. Hit boxes are indexed by parameter / curve. */

static bool fx_curve_is_drive_shape(const RataNode* nd, int c) {
    return (nd->proc_type == RATA_APROC_OVERDRIVE || nd->proc_type == RATA_APROC_DISTORTION ||
            nd->proc_type == RATA_APROC_FUZZ) && c == RATA_DRV_C_SHAPE;
}

/* Short number for the min / max boxes */
static void fx_fmt_short(float v, const char* unit, wchar_t* out, int cap) {
    if (unit && strcmp(unit, "Hz") == 0 && fabsf(v) >= 1000.0f) swprintf(out, (size_t)cap, L"%.4gk", (double)v * 0.001);
    else                                                        swprintf(out, (size_t)cap, L"%.4g", (double)v);
}

static float fx_curve_x_val(const RataEqCurve* c, int kind, float xn) {
    if (kind == RATA_FXC_EQ) {
        float a = c->x_min > 1.0f ? c->x_min : 1.0f;
        float b = c->x_max > a * 1.01f ? c->x_max : a * 1.01f;
        return a * expf(xn * logf(b / a));
    }
    return c->x_min + xn * (c->x_max - c->x_min);
}

static float fx_curve_x_norm(const RataEqCurve* c, int kind, float v) {
    if (kind == RATA_FXC_EQ) {
        float a = c->x_min > 1.0f ? c->x_min : 1.0f;
        float b = c->x_max > a * 1.01f ? c->x_max : a * 1.01f;
        return logf((v > 1.0f ? v : 1.0f) / a) / logf(b / a);
    }
    return (c->x_max - c->x_min > 1e-6f) ? (v - c->x_min) / (c->x_max - c->x_min) : 0.0f;
}

/* A whole number of few steps gets minus / plus buttons, a long one a slider */
static bool fx_is_stepper(const RataFxParamDesc* d) { return d->ui == RATA_FXW_STEPS && d->hard_hi - d->hard_lo <= 24.0f; }

/* Both ends of a range share one track */
static void fx_range_bounds(const RataFxSettings* fx, int i, float* lo, float* hi) {
    *lo = fminf(fx->lo[i], fx->lo[i + 1]);
    *hi = fmaxf(fx->hi[i], fx->hi[i + 1]);
}

static bool fx_is_tempo(const RataFxParamDesc* d) { return d->kind == RATA_FXP_NUM && d->unit && strcmp(d->unit, "BPM") == 0; }

static void fx_draw_btn(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* lbl, bool on, POINT mpt) {
    RataSurface* s = &ws->surf;
    rata_fill_round_rect(s, r, 5.0f, on ? th->accent : (PtInRect(&r, mpt) ? th->bg_hover : th->bg_chrome),
                         on ? th->accent_hi : th->border, on ? 0.0f : 0.7f);
    GdiFlush();
    rata_draw_text(s->hdc, r, lbl, on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
}

static void fx_draw_valbox(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* txt, COLORREF tc, POINT mpt) {
    RataSurface* s = &ws->surf;
    rata_fill_round_rect(s, r, 4.0f, th->bg_chrome, PtInRect(&r, mpt) ? th->accent : th->border, 0.75f);
    GdiFlush();
    rata_draw_text(s->hdc, r, txt, tc, ws->f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
}

static COLORREF fx_hue_col(float hue_deg, float sat, float val);
static void fx_draw_segments(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* const* names, int n, int cur, POINT mpt);
static bool eq_is_band_node(const RataNode* nd);
static int  eq_band_type(const RataFxSettings* fx, int b);
static void eq_band_pos(const RataFxSettings* fx, int b, RECT pr, float* x, float* y);
static int  eq_band_hit(const RataFxSettings* fx, RECT pr, POINT pt);
static int  fx_curve_hit(const RataEqCurve* ec, RECT pr, POINT pt);

static COLORREF eq_band_col(const RataWinState* ws, int b) {
    static const float kHue[RATA_EQ_NB] = { 0.0f, 32.0f, 55.0f, 110.0f, 165.0f, 205.0f, 265.0f, 315.0f };
    return ws->app->cfg.theme == RATA_THEME_DARK ? fx_hue_col(kHue[b], 0.62f, 1.0f) : fx_hue_col(kHue[b], 0.85f, 0.72f);
}

/* Numbers of a place on a curve, in its units */
static void fx_fmt_curve_x(int kind, float v, wchar_t* out, int cap) {
    if (kind == RATA_FXC_EQ && v >= 1000.0f)                     swprintf(out, (size_t)cap, L"%.2f kHz", (double)v * 0.001);
    else if (kind == RATA_FXC_EQ)                                swprintf(out, (size_t)cap, L"%.*f Hz", v < 100.0f ? 1 : 0, (double)v);
    else if (kind == RATA_FXC_HUE || kind == RATA_FXC_WAVE)      swprintf(out, (size_t)cap, L"%.0f\u00B0", (double)v);
    else                                                         swprintf(out, (size_t)cap, L"%.3f", (double)v);
}
static void fx_fmt_curve_y(int kind, float v, wchar_t* out, int cap) {
    if (kind == RATA_FXC_EQ)                                     swprintf(out, (size_t)cap, L"%+.1f dB", (double)v);
    else if (kind == RATA_FXC_HUE || kind == RATA_FXC_LUMA)      swprintf(out, (size_t)cap, L"%+.0f%%", (double)v);
    else                                                         swprintf(out, (size_t)cap, L"%.3f", (double)v);
}

/* The bands over the graph: response of the selected one, then every handle */
static void render_eq_bands(RataWinState* ws, const RataTheme* th, const RataNode* nd, RECT pr, const float* hz, int n, POINT mpt) {
    RataSurface* s = &ws->surf;
    const RataFxSettings* fx = &nd->fx;
    const RataEqCurve* ec = &fx->curve[RATA_EQ_C_DRAWN];
    int sel = (int)lroundf(fx->val[RATA_EQ_EDIT]);
    if (sel >= 0 && sel < RATA_EQ_NB && eq_band_type(fx, sel) != RATA_EQT_OFF) {
        static RataFxSettings one;
        static float db[RATA_RIGHT_MAX_W];
        one = *fx;
        for (int b = 0; b < RATA_EQ_NB; ++b) if (b != sel) one.val[RATA_EQ_BAND(b, RATA_EQB_TYPE)] = (float)RATA_EQT_OFF;
        if (rata_fx_filter_response(&one, nd->proc_type, RATA_EQ_C_DRAWN, 48000.0, hz, db, n)) {
            int zy = eq_y_to_py(pr, ec, 0.0f);
            for (int i = 0; i < n; ++i) {
                int yy = eq_y_to_py(pr, ec, db[i]), y0 = yy < zy ? yy : zy, y1 = yy < zy ? zy : yy;
                if (y1 > y0) rata_fill_rect(s, (RECT){ pr.left + i, y0, pr.left + i + 1, y1 }, eq_band_col(ws, sel), 0.20f);
            }
        }
    }
    int hov = (ws->eq_drag_pt >= 0 && ws->eq_drag_kind >= FX_DRAG_BAND) ? ws->eq_drag_kind - FX_DRAG_BAND : eq_band_hit(fx, pr, mpt);
    for (int k = 0; k <= RATA_EQ_NB; ++k) {   /* the selected one last, on top */
        int b = (k == RATA_EQ_NB) ? sel : k;
        if (b < 0 || b >= RATA_EQ_NB || (k < RATA_EQ_NB && b == sel) || eq_band_type(fx, b) == RATA_EQT_OFF) continue;
        float x, y;
        eq_band_pos(fx, b, pr, &x, &y);
        COLORREF col = fx->on ? eq_band_col(ws, b) : th->text_muted;
        if (rata_eqt_has_gain(eq_band_type(fx, b)) && fx->val[RATA_EQ_BAND(b, RATA_EQB_DYN)] >= 0.5f) {
            /* how far a dynamic band may go */
            float ey = (float)eq_y_to_py(pr, ec, fx->val[RATA_EQ_BAND(b, RATA_EQB_GAIN)] + fx->val[RATA_EQ_BAND(b, RATA_EQB_RANGE)]);
            rata_draw_line_aa(s, x, y, x, ey, 1.5f, col, 0.8f);
            rata_draw_line_aa(s, x - 5.0f, ey, x + 5.0f, ey, 1.5f, col, 0.9f);
        }
        if (b == sel) rata_draw_circle_aa(s, x, y, 10.5f, th->text, 0.9f);
        rata_draw_circle_aa(s, x, y, (b == hov) ? 9.5f : 8.5f, col, 1.0f);
        wchar_t t[4];
        swprintf(t, 4, L"%d", b + 1);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ (int)x - 10, (int)y - 9, (int)x + 11, (int)y + 9 }, t,
                       ws->app->cfg.theme == RATA_THEME_DARK ? RGB(16, 18, 24) : RGB(255, 255, 255), ws->f_xs, DT_CENTER | DT_VCENTER);
    }
}

static int render_fx_curve(RataWinState* ws, const RataTheme* th, const RataNode* nd, int c, bool spectrum,
                           int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    const RataFxDef* def = rata_node_fx_def(nd);
    const RataFxCurveDesc* cd = &def->curves[c];
    const RataEqCurve* ec = &nd->fx.curve[c];
    RataEqUiBoxes* bx = &ws->ih.fx_cv[c];
    int kind = cd->kind;
    bool active = nd->fx.on && ec->enabled;
    bool eq     = c == RATA_EQ_C_DRAWN && eq_is_band_node(nd), bands = eq && !ws->eq_draw;
    COLORREF curve_col = active ? th->accent_hi : th->text_muted;

    wchar_t title[64];
    swprintf(title, 64, L"%ls", wtxt(cd->label));
    bx->reset = (RECT){ px + pw - 68, y, px + pw - 14, y + 22 };
    if (eq) {
        static const wchar_t* const kMode[2] = { L"Bands", L"Draw" };
        bx->mode = (RECT){ px + 12, y, px + 132, y + 22 };
        fx_draw_segments(ws, th, bx->mode, kMode, 2, ws->eq_draw ? 1 : 0, mpt);
        bx->btn = (RECT){ px + 140, y, px + pw - (bands ? 14 : 74), y + 22 };
        fx_draw_btn(ws, th, bx->btn, ec->enabled ? L"Drawn curve: on" : L"Drawn curve: off", ec->enabled, mpt);
        if (bands) SetRectEmpty(&bx->reset);
    } else if (kind == RATA_FXC_EQ) {
        /* EQ curves are switched on and off; transfer and wave curves are blended by parameters */
        bx->btn = (RECT){ px + 12, y, px + 176, y + 22 };
        fx_draw_btn(ws, th, bx->btn, title, ec->enabled, mpt);
    } else {
        SetRectEmpty(&bx->btn);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 74, y + 22 }, title, th->text, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    }
    if (!bands) {
        rata_fill_round_rect(s, bx->reset, 5.0f, PtInRect(&bx->reset, mpt) ? th->bg_hover : th->bg_chrome, th->border, 0.7f);
        GdiFlush();
        rata_draw_text(s->hdc, bx->reset, L"Reset", th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    }

    y += 28;
    int gx = px + 12, gw = pw - 26, plot_h = (eq ? 168 : 128) + (pw - RATA_RIGHT_MIN_W) * 6 / 10;
    RECT pr = { gx + 48, y, gx + gw, y + plot_h };
    bx->plot = pr;
    bx->ymax = (RECT){ gx, pr.top, gx + 44, pr.top + 18 };
    bx->ymin = (RECT){ gx, pr.bottom - 18, gx + 44, pr.bottom };
    bool x_fixed = (kind != RATA_FXC_EQ && kind != RATA_FXC_TRANSFER);   /* phase, hue, 0..1 input */
    if (x_fixed) {
        SetRectEmpty(&bx->xmin);
        SetRectEmpty(&bx->xmax);
    } else {
        bx->xmin = (RECT){ pr.left, pr.bottom + 4, pr.left + 56, pr.bottom + 22 };
        bx->xmax = (RECT){ pr.right - 64, pr.bottom + 4, pr.right, pr.bottom + 22 };
    }
    rata_fill_round_rect(s, pr, 6.0f, th->bg_canvas, th->border, 0.9f);

    /* Live spectrum: shape only, it has no scale here (90 dB over the height, 3 dB per octave lifted) */
    static float uhz[RATA_RIGHT_MAX_W], udb[RATA_RIGHT_MAX_W];
    int un = pr.right - pr.left;
    if (un > RATA_RIGHT_MAX_W) un = RATA_RIGHT_MAX_W;
    for (int i = 0; i < un && kind == RATA_FXC_EQ; ++i) uhz[i] = fx_curve_x_val(ec, kind, (float)i / (float)(un - 1));
    if (spectrum) {
        ws->underlay = true;
        if (rata_underlay_spectrum(ws->audio, (int)(nd - ws->app->nodes), uhz, udb, un)) {
            for (int i = 1; i < un - 1; ++i) {
                float t = clampf_ui((udb[i] + 3.0f * log2f(uhz[i] / 1000.0f) + 90.0f) / 90.0f, 0.0f, 1.0f);
                int top = pr.bottom - 1 - (int)(t * (float)(plot_h - 2));
                if (top < pr.bottom - 1) rata_fill_rect(s, (RECT){ pr.left + i, top, pr.left + i + 1, pr.bottom - 1 }, th->text_muted, 0.22f);
            }
        }
    }

    /* Grid: lines at round values, with their numbers beside the plot */
    {
        static const float kStep[14] = { 0.05f, 0.1f, 0.25f, 0.5f, 1.0f, 2.0f, 3.0f, 6.0f, 12.0f, 20.0f, 25.0f, 50.0f, 100.0f, 200.0f };
        float span = ec->y_max - ec->y_min, st = 200.0f;
        for (int k = 0; k < 14; ++k) if (span / kStep[k] <= (float)plot_h / 24.0f) { st = kStep[k]; break; }
        for (int k = (int)ceilf(ec->y_min / st); (float)k * st <= ec->y_max; ++k) {
            float v = (float)k * st;
            int   gy = eq_y_to_py(pr, ec, v);
            if (gy <= pr.top + 2 || gy >= pr.bottom - 2) continue;
            if (k != 0) rata_fill_rect(s, (RECT){ pr.left + 1, gy, pr.right - 1, gy + 1 }, th->border, 0.45f);
            if (gy < pr.top + 26 || gy > pr.bottom - 26) continue;   /* the range boxes are there */
            wchar_t gl[16];
            swprintf(gl, 16, L"%.4g", (double)v);
            GdiFlush();
            rata_draw_text(s->hdc, (RECT){ gx, gy - 8, gx + 42, gy + 8 }, gl, th->text_muted, ws->f_xs, DT_RIGHT | DT_VCENTER);
        }
    }
    if (ec->y_min < 0.0f && ec->y_max > 0.0f) {
        int zy = eq_y_to_py(pr, ec, 0.0f);
        rata_fill_rect(s, (RECT){ pr.left + 1, zy, pr.right - 1, zy + 1 }, th->border_strong, 0.9f);
    }
    if (kind == RATA_FXC_EQ) {
        static const float kTickHz[8] = { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
        float fmin = ec->x_min > 5.0f ? ec->x_min : 5.0f;
        float fmax = ec->x_max > fmin + 10.0f ? ec->x_max : (fmin + 100.0f);
        float lspan = logf(fmax / fmin);
        for (int t = 0; t < 8; ++t) {
            if (kTickHz[t] <= fmin * 1.15f || kTickHz[t] >= fmax * 0.85f) continue;
            int tx = eq_x_to_px(pr, logf(kTickHz[t] / fmin) / (lspan > 1e-5f ? lspan : 1.0f));
            rata_fill_rect(s, (RECT){ tx, pr.top + 1, tx + 1, pr.bottom - 1 }, th->border, 0.45f);
            wchar_t gl[16];
            fx_fmt_short(kTickHz[t], "Hz", gl, 16);
            GdiFlush();
            rata_draw_text(s->hdc, (RECT){ tx - 20, pr.bottom - 15, tx + 21, pr.bottom - 1 }, gl, th->text_muted, ws->f_xs, DT_CENTER | DT_VCENTER);
        }
    } else if (kind == RATA_FXC_WAVE || kind == RATA_FXC_TONE || kind == RATA_FXC_LUMA) {
        for (int t = 1; t < 4; ++t) {
            int tx = eq_x_to_px(pr, (float)t * 0.25f);
            rata_fill_rect(s, (RECT){ tx, pr.top + 1, tx + 1, pr.bottom - 1 }, th->border, 0.45f);
        }
    } else if (kind == RATA_FXC_HUE) {
        /* Hue reference under the plot, ticks every 60 deg */
        for (int dx = 1; dx < pr.right - pr.left - 1; dx += 2) {
            float h6 = 6.0f * (float)dx / (float)(pr.right - pr.left - 1);
            float xx = 1.0f - fabsf(fmodf(h6, 2.0f) - 1.0f);
            float r = 0, g = 0, b = 0;
            int sx = (int)h6;
            if (sx == 0) { r = 1; g = xx; } else if (sx == 1) { r = xx; g = 1; } else if (sx == 2) { g = 1; b = xx; }
            else if (sx == 3) { g = xx; b = 1; } else if (sx == 4) { r = xx; b = 1; } else { r = 1; b = xx; }
            rata_fill_rect(s, (RECT){ pr.left + dx, pr.bottom - 5, pr.left + dx + 2, pr.bottom - 1 },
                           RGB((int)(r * 255.0f), (int)(g * 255.0f), (int)(b * 255.0f)), 0.85f);
        }
        for (int t = 1; t < 6; ++t) {
            int tx = eq_x_to_px(pr, (float)t / 6.0f);
            rata_fill_rect(s, (RECT){ tx, pr.top + 1, tx + 1, pr.bottom - 1 }, th->border, 0.45f);
        }
    } else if (ec->x_min < 0.0f && ec->x_max > 0.0f) {
        int tx = eq_x_to_px(pr, -ec->x_min / (ec->x_max - ec->x_min));
        rata_fill_rect(s, (RECT){ tx, pr.top + 1, tx + 1, pr.bottom - 1 }, th->border_strong, 0.7f);
    }

    int plot_w = pr.right - pr.left;
    if (plot_w > RATA_RIGHT_MAX_W) plot_w = RATA_RIGHT_MAX_W;

    /* Reference: what the processor actually does with this curve and the parameters */
    bool filt_ref = false;
    if (fx_curve_is_drive_shape(nd, c) && plot_w > 2) {
        RataDriveCurveParams cp;
        rata_drive_curve_params(&nd->fx, &cp);
        static float shp[256], wav[256];
        rata_curve_sample(&nd->fx.curve[RATA_DRV_C_SHAPE], shp, 256);
        rata_curve_sample(&nd->fx.curve[RATA_DRV_C_WAVE], wav, 256);
        const RataEqCurve* sc = &nd->fx.curve[RATA_DRV_C_SHAPE];
        rata_path_start();
        for (int dx = 0; dx < plot_w; ++dx) {
            float xn = (float)dx / (float)(plot_w - 1);
            double aux = 0.0;
            double yv = rata_drive_curve_eval(&cp, (double)fx_curve_x_val(ec, kind, xn),
                                              shp, 256, sc->x_min, sc->x_max, wav, 256, &aux);
            rata_path_to((float)(pr.left + dx), eq_y_to_pyf(pr, ec, (float)yv));
        }
        rata_path_stroke(s, 1.5f, th->text_soft, 0.55f);
    } else if (nd->proc_type == RATA_APROC_MIC && c == RATA_MIC_C_RESP && plot_w > 2) {
        static float hz[RATA_RIGHT_MAX_W + 1], db[RATA_RIGHT_MAX_W + 1];
        int n = plot_w;
        for (int dx = 0; dx < n; ++dx) hz[dx] = fx_curve_x_val(ec, kind, (float)dx / (float)(n - 1));
        hz[n] = 1000.0f;
        rata_mic_response(&nd->fx, 48000.0, hz, db, n + 1);
        float ref = db[n];
        rata_path_start();
        for (int dx = 0; dx < n; ++dx) rata_path_to((float)(pr.left + dx), eq_y_to_pyf(pr, ec, db[dx] - ref));
        rata_path_stroke(s, 1.5f, th->text_soft, 0.55f);
    } else if (kind == RATA_FXC_EQ && plot_w > 2) {
        /* The processor's own filters (cuts, tone stack) plus this curve: what the band really gets */
        static float hz[RATA_RIGHT_MAX_W], db[RATA_RIGHT_MAX_W];
        int n = plot_w;
        for (int dx = 0; dx < n; ++dx) hz[dx] = fx_curve_x_val(ec, kind, (float)dx / (float)(n - 1));
        if (rata_fx_filter_response(&nd->fx, nd->proc_type, c, 48000.0, hz, db, n)) {
            rata_path_start();
            for (int dx = 0; dx < n; ++dx) {
                float tot = db[dx] + (ec->enabled ? rata_eq_eval(ec, (float)dx / (float)(n - 1)) : 0.0f);
                rata_path_to((float)(pr.left + dx), eq_y_to_pyf(pr, ec, tot));
            }
            rata_path_stroke(s, bands ? 2.0f : 1.5f, bands ? (nd->fx.on ? th->accent_hi : th->text_muted) : th->text_soft, bands ? 0.95f : 0.55f);
            filt_ref = !bands;
        }
    }

    /* The drawn curve */
    int zy_clamp = eq_y_to_py(pr, ec, (ec->y_min < 0.0f && ec->y_max > 0.0f) ? 0.0f : ec->y_min);
    int full_w = pr.right - pr.left;
    rata_path_start();
    for (int dx = 0; dx < full_w && !bands; ++dx) {
        float xn = (float)dx / (float)(full_w > 1 ? full_w - 1 : 1);
        int cur_x = pr.left + dx;
        float yf = eq_y_to_pyf(pr, ec, rata_eq_eval(ec, xn));
        int cur_y = (int)roundf(yf);
        int y0 = cur_y < zy_clamp ? cur_y : zy_clamp;
        int y1 = cur_y > zy_clamp ? cur_y : zy_clamp;
        if ((kind == RATA_FXC_EQ || kind == RATA_FXC_HUE || kind == RATA_FXC_LUMA) && y1 > y0 && (dx & 1) == 0) {
            rata_fill_rect(s, (RECT){ cur_x, y0, cur_x + 1, y1 }, curve_col, 0.20f);
        }
        rata_path_to((float)cur_x, yf);
    }
    rata_path_stroke(s, 2.0f, curve_col, 0.95f);
    bool same = ws->cv_sel_node == (int)(nd - ws->app->nodes);
    int  psel = (same && !bands) ? (int)ws->cv_sel[c] - 1 : -1;
    if (psel >= ec->num_pts) psel = -1;
    if (bands) render_eq_bands(ws, th, nd, pr, uhz, un, mpt);
    for (int k = 0; k < ec->num_pts && !bands; ++k) {
        float px_k = (float)eq_x_to_px(pr, ec->pts[k].x_norm);
        float py_k = (float)eq_y_to_py(pr, ec, ec->pts[k].y_db);
        float ddx = (float)mpt.x - px_k, ddy = (float)mpt.y - py_k;
        bool hov = (ddx * ddx + ddy * ddy <= 64.0f) || (ws->eq_drag_kind == 10 + c && ws->eq_drag_pt == k);
        if (k == psel) rata_draw_circle_aa(s, px_k, py_k, 6.5f, th->text, 0.9f);
        if (hov) rata_draw_circle_aa(s, px_k, py_k, 7.0f, curve_col, 0.35f);
        rata_draw_circle_aa(s, px_k, py_k, hov ? 5.0f : 4.0f, hov ? th->text : curve_col, 1.0f);
    }

    /* Where the mouse (or what it holds) is, in numbers */
    bool held = ws->eq_drag_pt >= 0 && (ws->eq_drag_kind == 10 + c || (eq && ws->eq_drag_kind >= FX_DRAG_BAND));
    if (held || (PtInRect(&pr, mpt) && ws->insp_drag_slider == 0 && ws->eq_drag_pt < 0)) {
        float vx = fx_curve_x_val(ec, kind, clampf_ui((float)(mpt.x - pr.left) / (float)(pr.right - pr.left - 1), 0.0f, 1.0f));
        float vy = ec->y_min + clampf_ui((float)(pr.bottom - 1 - mpt.y) / (float)(pr.bottom - pr.top - 1), 0.0f, 1.0f) * (ec->y_max - ec->y_min);
        wchar_t rx[24], ry[40], rd[80];
        int b = !bands ? -1 : held ? ws->eq_drag_kind - FX_DRAG_BAND : eq_band_hit(&nd->fx, pr, mpt);
        int k = bands ? -1 : held ? ws->eq_drag_pt : fx_curve_hit(ec, pr, mpt);
        if (k >= 0 && k < ec->num_pts) { vx = fx_curve_x_val(ec, kind, ec->pts[k].x_norm); vy = ec->pts[k].y_db; }
        if (b >= 0 && b < RATA_EQ_NB)  { vx = nd->fx.val[RATA_EQ_BAND(b, RATA_EQB_FREQ)]; vy = nd->fx.val[RATA_EQ_BAND(b, RATA_EQB_GAIN)]; }
        fx_fmt_curve_x(kind, vx, rx, 24);
        fx_fmt_curve_y(kind, vy, ry, 40);
        if (b >= 0 && b < RATA_EQ_NB) {
            int bt = eq_band_type(&nd->fx, b);
            wchar_t q[24];
            if (rata_eqt_has_slope(bt)) rata_fx_format_value(&def->params[RATA_EQ_BAND(b, RATA_EQB_SLOPE)], nd->fx.val[RATA_EQ_BAND(b, RATA_EQB_SLOPE)], q, 24);
            else                        swprintf(q, 24, L"Q %.2f", (double)nd->fx.val[RATA_EQ_BAND(b, RATA_EQB_Q)]);
            if (rata_eqt_has_gain(bt)) swprintf(rd, 80, L"%d:  %ls  %ls  %ls", b + 1, rx, ry, q);
            else                       swprintf(rd, 80, L"%d:  %ls  %ls", b + 1, rx, q);
        } else {
            swprintf(rd, 80, L"%ls  %ls", rx, ry);
        }
        int rw = measure_text_w(s->hdc, ws->f_sm, rd) + 12;
        bool left = mpt.x > (pr.left + pr.right) / 2;   /* away from the mouse */
        RECT rr = left ? (RECT){ pr.left + 4, pr.top + 4, pr.left + 4 + rw, pr.top + 21 } : (RECT){ pr.right - 4 - rw, pr.top + 4, pr.right - 4, pr.top + 21 };
        rata_fill_round_rect(s, rr, 4.0f, th->bg_surface, th->border, 0.8f);
        GdiFlush();
        rata_draw_text(s->hdc, rr, rd, th->text, ws->f_sm, DT_CENTER | DT_VCENTER);
    }

    /* The selected point, to be read and typed */
    if (psel >= 0) {
        wchar_t tx[24], ty[40];
        fx_fmt_curve_x(kind, fx_curve_x_val(ec, kind, ec->pts[psel].x_norm), tx, 24);
        fx_fmt_curve_y(kind, ec->pts[psel].y_db, ty, 40);
        int mx = (pr.left + 60 + pr.right - 68) / 2;
        bx->pt_x = (RECT){ mx - 66, pr.bottom + 4, mx - 1, pr.bottom + 22 };
        bx->pt_y = (RECT){ mx + 1, pr.bottom + 4, mx + 66, pr.bottom + 22 };
        fx_draw_valbox(ws, th, bx->pt_x, tx, curve_col, mpt);
        fx_draw_valbox(ws, th, bx->pt_y, ty, curve_col, mpt);
    }

    /* Range boxes */
    wchar_t ey_hi[24], ey_lo[24], ex_lo[24], ex_hi[24];
    if (kind == RATA_FXC_EQ) {
        swprintf(ey_hi, 24, L"%+.0fdB", ec->y_max);
        swprintf(ey_lo, 24, L"%+.0fdB", ec->y_min);
        swprintf(ex_lo, 24, L"%.0f Hz", ec->x_min);
        if (ec->x_max >= 1000.0f) swprintf(ex_hi, 24, L"%.1f kHz", ec->x_max * 0.001f);
        else                      swprintf(ex_hi, 24, L"%.0f Hz", ec->x_max);
    } else {
        swprintf(ey_hi, 24, L"%+.2f", ec->y_max);
        swprintf(ey_lo, 24, L"%+.2f", ec->y_min);
        if (kind == RATA_FXC_HUE || kind == RATA_FXC_LUMA) {
            swprintf(ey_hi, 24, L"%+.0f%%", ec->y_max);
            swprintf(ey_lo, 24, L"%+.0f%%", ec->y_min);
        }
        if (kind == RATA_FXC_WAVE || kind == RATA_FXC_HUE) { swprintf(ex_lo, 24, L"0°"); swprintf(ex_hi, 24, L"360°"); }
        else if (kind == RATA_FXC_LUMA) { swprintf(ex_lo, 24, L"Dark"); swprintf(ex_hi, 24, L"Bright"); }
        else if (kind == RATA_FXC_TONE) { swprintf(ex_lo, 24, L"In 0"); swprintf(ex_hi, 24, L"In 1"); }
        else { swprintf(ex_lo, 24, L"in %+.2f", ec->x_min); swprintf(ex_hi, 24, L"in %+.2f", ec->x_max); }
    }
    fx_draw_valbox(ws, th, bx->ymax, ey_hi, th->text_soft, mpt);
    fx_draw_valbox(ws, th, bx->ymin, ey_lo, th->text_soft, mpt);
    if (x_fixed) {
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ pr.left, pr.bottom + 4, pr.left + 56, pr.bottom + 22 }, ex_lo, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ pr.right - 64, pr.bottom + 4, pr.right, pr.bottom + 22 }, ex_hi, th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    } else {
        fx_draw_valbox(ws, th, bx->xmin, ex_lo, th->text_soft, mpt);
        fx_draw_valbox(ws, th, bx->xmax, ex_hi, th->text_soft, mpt);
    }
    const wchar_t* hint = bands
        ? L"Dbl-click: new band  ·  Wheel: Q  ·  Right-click: off" : (kind == RATA_FXC_EQ)
        ? L"Click: add/drag  ·  Dbl-click: 0dB  ·  Right-click: del"
        : L"Click: add/drag  ·  Dbl-click: neutral  ·  Right-click: del";
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ gx, pr.bottom + 24, gx + gw, pr.bottom + 40 }, hint, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    if (fx_curve_is_drive_shape(nd, c) || filt_ref || (nd->proc_type == RATA_APROC_MIC && c == RATA_MIC_C_RESP)) {
        rata_draw_text(s->hdc, (RECT){ gx, pr.bottom + 40, gx + gw, pr.bottom + 56 },
                       fx_curve_is_drive_shape(nd, c) ? L"Grey: resulting clipper curve"
                       : eq       ? L"Grey: this curve plus the bands"
                       : filt_ref ? L"Grey: this curve plus the cut and tone controls"
                       : L"Grey: total mic response (rel. 1 kHz)",
                       th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        return pr.bottom + 60;
    }
    return pr.bottom + 44;
}

/* Slider of a table parameter: filled from zero when its range has both signs, with a tick
   there, and a small mark under the default value */
static void fx_draw_slider(RataWinState* ws, const RataTheme* th, RECT tr, const RataFxParamDesc* d,
                           float v, float lo, float hi, COLORREF col) {
    RataSurface* s = &ws->surf;
    float w = (float)(tr.right - tr.left);
    int   ky = (tr.top + tr.bottom) / 2;
    float t = rata_fx_to_norm(d, v, lo, hi), o = (lo < 0.0f && hi > 0.0f) ? rata_fx_to_norm(d, 0.0f, lo, hi) : 0.0f;
    rata_fill_round_rect(s, (RECT){ tr.left, ky - 2, tr.right, ky + 2 }, 2.0f, th->bg_chrome, th->border, 0.7f);
    if (o > 0.0f) {
        int ox = tr.left + (int)roundf(o * w);
        rata_fill_rect(s, (RECT){ ox, ky - 5, ox + 1, ky + 5 }, th->text_muted, 0.8f);
    }
    if (d->def >= lo && d->def <= hi && !(o > 0.0f && d->def == 0.0f)) {
        int dx = tr.left + (int)roundf(rata_fx_to_norm(d, d->def, lo, hi) * w);
        rata_fill_rect(s, (RECT){ dx, ky + 4, dx + 1, ky + 7 }, th->text_muted, 0.7f);
    }
    int x0 = tr.left + (int)roundf(fminf(o, t) * w), x1 = tr.left + (int)roundf(fmaxf(o, t) * w);
    if (x1 - x0 > 1) rata_fill_round_rect(s, (RECT){ x0, ky - 2, x1, ky + 2 }, x1 - x0 > 4 ? 2.0f : 0.0f, col, col, 0.0f);
    float kx = clampf_ui((float)tr.left + t * w, (float)tr.left + 4.0f, (float)tr.right - 4.0f);
    rata_draw_circle_aa(s, kx, (float)ky, 4.5f, th->text, 1.0f);
    rata_draw_circle_aa(s, kx, (float)ky, 2.2f, col, 1.0f);
}

/* Low and high end of one span: two numbers, one track with two handles */
static int render_fx_range(RataWinState* ws, const RataTheme* th, const RataFxSettings* fx, const RataFxDef* def,
                           int i, int px, int pw, int y, POINT mpt, COLORREF col) {
    RataSurface* s = &ws->surf;
    const RataFxParamDesc* d = &def->params[i];
    const RataFxParamDesc* d2 = &def->params[i + 1];
    int mid = px + pw / 2;
    wchar_t a[48], b[48], mn[24], mx[24];
    rata_fx_format_value(d, fx->val[i], a, 48);
    rata_fx_format_value(d2, fx->val[i + 1], b, 48);
    float lo, hi;
    fx_range_bounds(fx, i, &lo, &hi);
    fx_fmt_short(lo, d->unit, mn, 24);
    fx_fmt_short(hi, d2->unit, mx, 24);
    ws->ih.fx_val[i]     = (RECT){ px + 12, y + 20, px + 102, y + 40 };
    ws->ih.fx_val[i + 1] = (RECT){ px + pw - 104, y + 20, px + pw - 14, y + 40 };
    ws->ih.fx_min[i]     = (RECT){ px + 12, y + 44, px + 60, y + 62 };
    ws->ih.fx_max[i + 1] = (RECT){ px + pw - 62, y + 44, px + pw - 14, y + 62 };
    RECT tr = { px + 68, y + 45, px + pw - 70, y + 61 };
    ws->ih.fx_slider[i] = tr;
    fx_draw_valbox(ws, th, ws->ih.fx_val[i], a, col, mpt);
    fx_draw_valbox(ws, th, ws->ih.fx_val[i + 1], b, col, mpt);
    fx_draw_valbox(ws, th, ws->ih.fx_min[i], mn, th->text_muted, mpt);
    fx_draw_valbox(ws, th, ws->ih.fx_max[i + 1], mx, th->text_muted, mpt);

    float w = (float)(tr.right - tr.left);
    int   ky = (tr.top + tr.bottom) / 2;
    float x0 = (float)tr.left + rata_fx_to_norm(d, fx->val[i], lo, hi) * w;
    float x1 = (float)tr.left + rata_fx_to_norm(d, fx->val[i + 1], lo, hi) * w;
    rata_fill_round_rect(s, (RECT){ tr.left, ky - 2, tr.right, ky + 2 }, 2.0f, th->bg_chrome, th->border, 0.7f);
    if (x1 - x0 > 1.0f) rata_fill_rect(s, (RECT){ (int)x0, ky - 2, (int)x1, ky + 2 }, col, 1.0f);
    bool drag = ws->insp_drag_slider == 100 + i, hov = PtInRect(&tr, mpt);
    for (int k = 0; k < 2; ++k) {
        float kx = clampf_ui(k ? x1 : x0, (float)tr.left + 3.0f, (float)tr.right - 3.0f);
        bool on = drag ? (ws->fx_range_part == k || ws->fx_range_part == 2) : (hov && fabsf((float)mpt.x - kx) <= 8.0f);
        /* a handle with its flat side on the limit it sets */
        RECT h = k ? (RECT){ (int)kx - 1, ky - 7, (int)kx + 5, ky + 7 } : (RECT){ (int)kx - 5, ky - 7, (int)kx + 1, ky + 7 };
        rata_fill_round_rect(s, h, 2.0f, on ? th->text : col, th->text, 0.6f);
    }
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, mid - 4, y + 18 }, wtxt(d->label), th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    g_note_right = true;
    rata_draw_text(s->hdc, (RECT){ mid + 4, y, px + pw - 14, y + 18 }, wtxt(d2->label), th->text_soft, ws->f_sm, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
    g_note_right = false;
    return y + 68;
}

/* Label  [-] value [+] */
static int render_fx_steps(RataWinState* ws, const RataTheme* th, const RataFxSettings* fx, const RataFxParamDesc* d,
                           int i, int px, int pw, int y, POINT mpt, COLORREF col) {
    RataSurface* s = &ws->surf;
    wchar_t v[48];
    rata_fx_format_value(d, fx->val[i], v, 48);
    int r = px + pw - 14;
    ws->ih.fx_min[i] = (RECT){ r - 118, y + 1, r - 94, y + 21 };
    ws->ih.fx_val[i] = (RECT){ r - 90, y + 1, r - 28, y + 21 };
    ws->ih.fx_max[i] = (RECT){ r - 24, y + 1, r, y + 21 };
    fx_draw_btn(ws, th, ws->ih.fx_min[i], L"\u2212", false, mpt);
    fx_draw_btn(ws, th, ws->ih.fx_max[i], L"+", false, mpt);
    fx_draw_valbox(ws, th, ws->ih.fx_val[i], v, col, mpt);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, r - 124, y + 22 }, wtxt(d->label), th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return y + 28;
}

/* A choice with few, short names shows all of them at once. Returns 0 when they do not fit
   (a dropdown then), else the number of rows used; sets fx_ctl. */
static int fx_choice_rows(RataWinState* ws, const RataFxParamDesc* d, int i, int px, int pw, int y) {
    if (d->n_choices < 2 || d->n_choices > 9) return 0;
    int w = 0;
    for (int k = 0; k < d->n_choices; ++k) {
        int cw = measure_text_w(ws->surf.hdc, ws->f_sm, wtxt(d->choices[k]));
        if (cw > w) w = cw;
    }
    w = (w + 10) * d->n_choices;
    if (w <= pw - 138)                        { ws->ih.fx_ctl[i] = (RECT){ px + 124, y, px + pw - 14, y + 22 }; return 1; }
    if (w <= pw - 26 && d->n_choices <= 4)    { ws->ih.fx_ctl[i] = (RECT){ px + 12, y + 20, px + pw - 14, y + 42 }; return 2; }
    return 0;
}

static void fx_draw_segments(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* const* names, int n, int cur, POINT mpt) {
    RataSurface* s = &ws->surf;
    int w = r.right - r.left;
    int hov = PtInRect(&r, mpt) ? (int)(mpt.x - r.left) * n / w : -1;
    rata_fill_round_rect(s, r, 5.0f, th->bg_chrome, th->border, 0.7f);
    for (int k = 0; k < n; ++k) {
        RECT c = { r.left + k * w / n, r.top, r.left + (k + 1) * w / n, r.bottom };
        if (k == cur)      rata_fill_round_rect(s, c, 5.0f, th->accent, th->accent_hi, 0.0f);
        else if (k == hov) rata_fill_round_rect(s, c, 5.0f, th->bg_hover, th->bg_hover, 0.0f);
        else if (k > 0 && k - 1 != cur && k - 1 != hov) rata_fill_rect(s, (RECT){ c.left, c.top + 5, c.left + 1, c.bottom - 5 }, th->border, 0.8f);
    }
    GdiFlush();
    for (int k = 0; k < n; ++k) {
        RECT c = { r.left + k * w / n, r.top, r.left + (k + 1) * w / n, r.bottom };
        rata_draw_text(s->hdc, c, names[k], k == cur ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    }
}

/* ---- Non-slider controls (RataFxWidget) -------------------------------------------------
   Dial angles: degrees, 0 = up, clockwise positive. */

static bool fx_dial_geometric(const RataFxParamDesc* d) {
    return d->unit && strcmp(d->unit, "\xC2\xB0") == 0 && (d->hard_hi - d->hard_lo) <= 360.001f;
}

void fx_dial_pt(float cx, float cy, float r, float a_deg, float* x, float* y) {
    float a = a_deg * 3.14159265f / 180.0f;
    *x = cx + r * sinf(a);
    *y = cy - r * cosf(a);
}

static COLORREF fx_hue_col(float hue_deg, float sat, float val) {
    float h6 = fmodf(hue_deg / 60.0f, 6.0f);
    if (h6 < 0.0f) h6 += 6.0f;
    float xx = 1.0f - fabsf(fmodf(h6, 2.0f) - 1.0f), r = 0, g = 0, b = 0;
    int sx = (int)h6;
    if (sx == 0) { r = 1; g = xx; } else if (sx == 1) { r = xx; g = 1; } else if (sx == 2) { g = 1; b = xx; }
    else if (sx == 3) { g = xx; b = 1; } else if (sx == 4) { r = xx; b = 1; } else { r = 1; b = xx; }
    r = val * (1.0f - sat + sat * r); g = val * (1.0f - sat + sat * g); b = val * (1.0f - sat + sat * b);
    return RGB((int)(r * 255.0f + 0.5f), (int)(g * 255.0f + 0.5f), (int)(b * 255.0f + 0.5f));
}

void fx_arc(RataSurface* s, float cx, float cy, float r, float a0, float a1, float thick, COLORREF col, float alpha) {
    if (a1 < a0) { float t = a0; a0 = a1; a1 = t; }
    int n = (int)ceilf((a1 - a0) / 4.0f);
    if (n < 1) n = 1;
    rata_path_start();
    for (int k = 0; k <= n; ++k) {
        float qx, qy;
        fx_dial_pt(cx, cy, r, a0 + (a1 - a0) * (float)k / (float)n, &qx, &qy);
        rata_path_to(qx, qy);
    }
    rata_path_stroke(s, thick, col, alpha);
}

static float fx_ang_dist(float a, float b) {
    float d = fmodf(fabsf(a - b), 360.0f);
    return d > 180.0f ? 360.0f - d : d;
}

/* Value of a direction dial under the mouse (nearest end when outside its range) */
static float fx_dial_value_at(const RataFxParamDesc* d, RECT dr, POINT pt) {
    float cx = (float)(dr.left + dr.right) * 0.5f, cy = (float)(dr.top + dr.bottom) * 0.5f;
    float a = atan2f((float)pt.x - cx, -((float)pt.y - cy)) * 180.0f / 3.14159265f;
    if (d->hard_lo >= 0.0f && a < 0.0f) a += 360.0f;
    if (a < d->hard_lo || a > d->hard_hi) a = (fx_ang_dist(a, d->hard_lo) <= fx_ang_dist(a, d->hard_hi)) ? d->hard_lo : d->hard_hi;
    return a;
}

static int render_fx_dial(RataWinState* ws, const RataTheme* th, const RataFxSettings* fx, const RataFxParamDesc* d,
                          int i, int px, int pw, int y, POINT mpt, COLORREF col) {
    RataSurface* s = &ws->surf;
    wchar_t vtxt[48];
    rata_fx_format_value(d, fx->val[i], vtxt, 48);
    bool geo = fx_dial_geometric(d);
    const float R = 28.0f;
    float cx = (float)(px + pw - 14) - R - 8.0f, cy = (float)y + R + 6.0f;
    RECT dr = { (int)(cx - R - 5.0f), (int)(cy - R - 5.0f), (int)(cx + R + 6.0f), (int)(cy + R + 6.0f) };
    ws->ih.fx_slider[i] = dr;
    ws->ih.fx_val[i] = (RECT){ px + 12, y + 28, px + 104, y + 48 };
    fx_draw_valbox(ws, th, ws->ih.fx_val[i], vtxt, col, mpt);
    if (!geo) {
        wchar_t mn[24], mx[24];
        fx_fmt_short(fx->lo[i], d->unit, mn, 24);
        fx_fmt_short(fx->hi[i], d->unit, mx, 24);
        ws->ih.fx_min[i] = (RECT){ px + 12, y + 52, px + 56, y + 70 };
        ws->ih.fx_max[i] = (RECT){ px + 60, y + 52, px + 104, y + 70 };
        fx_draw_valbox(ws, th, ws->ih.fx_min[i], mn, th->text_muted, mpt);
        fx_draw_valbox(ws, th, ws->ih.fx_max[i], mx, th->text_muted, mpt);
    }
    bool hov = PtInRect(&dr, mpt) || ws->insp_drag_slider == 100 + i;
    rata_draw_circle_aa(s, cx, cy, R, hov ? th->border_strong : th->border, 1.0f);
    rata_draw_circle_aa(s, cx, cy, R - 1.3f, th->bg_canvas, 1.0f);
    float a_val;
    if (geo) {
        a_val = fx->val[i];
        bool full = (d->hard_hi - d->hard_lo) >= 359.0f;
        if (strstr(d->key, "hue") && d->hard_lo >= 0.0f) {
            /* hue picker: the ring shows the hue each direction selects */
            for (int a = 0; a < 360; a += 6) fx_arc(s, cx, cy, R - 5.0f, (float)a, (float)(a + 7), 5.0f, fx_hue_col((float)a, 1.0f, 0.95f), 0.95f);
        } else if (strstr(d->key, "hue")) {
            /* hue rotation: where red ends up */
            for (int a = -180; a < 180; a += 6) fx_arc(s, cx, cy, R - 5.0f, (float)a, (float)(a + 7), 4.0f, fx_hue_col((float)a, 0.75f, 0.85f), 0.8f);
        } else if (!full) {
            fx_arc(s, cx, cy, R - 5.0f, d->hard_lo, d->hard_hi, 3.0f, th->border, 0.9f);
            fx_arc(s, cx, cy, R - 5.0f, (d->hard_lo <= 0.0f && d->hard_hi >= 0.0f) ? 0.0f : d->hard_lo, a_val, 3.0f, col, 0.95f);
        } else {
            fx_arc(s, cx, cy, R - 5.0f, -180.0f, 180.0f, 2.0f, th->border, 0.9f);
        }
        for (int t = 0; t < 360; t += 45) {
            float x0, y0, x1, y1;
            fx_dial_pt(cx, cy, R - 1.5f, (float)t, &x0, &y0);
            fx_dial_pt(cx, cy, R + 3.0f, (float)t, &x1, &y1);
            rata_draw_line_aa(s, x0, y0, x1, y1, 1.0f, th->text_muted, (t % 90) ? 0.5f : 0.9f);
        }
    } else {
        float t = rata_fx_to_norm(d, fx->val[i], fx->lo[i], fx->hi[i]);
        float a0 = (fx->lo[i] < 0.0f && fx->hi[i] > 0.0f) ? -135.0f + 270.0f * rata_fx_to_norm(d, 0.0f, fx->lo[i], fx->hi[i]) : -135.0f;
        a_val = -135.0f + 270.0f * t;
        fx_arc(s, cx, cy, R - 5.0f, -135.0f, 135.0f, 3.0f, th->border, 0.9f);
        fx_arc(s, cx, cy, R - 5.0f, a0, a_val, 3.0f, col, 0.95f);
    }
    float ex, ey;
    fx_dial_pt(cx, cy, R - 10.0f, a_val, &ex, &ey);
    rata_draw_line_aa(s, cx, cy, ex, ey, 2.5f, hov ? th->text : col, 1.0f);
    rata_draw_circle_aa(s, cx, cy, 3.5f, hov ? th->text : col, 1.0f);
    rata_draw_circle_aa(s, ex, ey, 3.5f, hov ? th->text : col, 1.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 2, dr.left - 8, y + 24 }, wtxt(d->label), th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    rata_draw_text(s->hdc, (RECT){ px + 110, y + 28, dr.left - 6, y + 70 },
                   geo ? L"Drag around" : L"Drag up / down", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return dr.bottom + 6;
}

/* Two parameters (X = i, Y = i + 1) on one field */
static int render_fx_pad(RataWinState* ws, const RataTheme* th, const RataFxSettings* fx, const RataFxDef* def,
                         int i, int px, int pw, int y, POINT mpt, COLORREF col) {
    RataSurface* s = &ws->surf;
    const RataFxParamDesc* dx = &def->params[i];
    const RataFxParamDesc* dy = &def->params[i + 1];
    for (int k = 0; k < 2; ++k) {
        const RataFxParamDesc* d = k ? dy : dx;
        wchar_t vtxt[48], lb[80];
        rata_fx_format_value(d, fx->val[i + k], vtxt, 48);
        swprintf(lb, 80, L"%ls  (%ls)", wtxt(d->label), k ? L"Y" : L"X");
        ws->ih.fx_val[i + k] = (RECT){ px + pw - 104, y + 1, px + pw - 14, y + 21 };
        fx_draw_valbox(ws, th, ws->ih.fx_val[i + k], vtxt, col, mpt);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 110, y + 22 }, lb, th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 26;
    }
    int gx = px + 12;
    RECT pr = { gx + 48, y + 2, px + pw - 14, y + 142 };
    int w = pr.right - pr.left, h = pr.bottom - pr.top;
    ws->ih.fx_slider[i] = pr;
    ws->ih.fx_max[i + 1] = (RECT){ gx, pr.top, gx + 44, pr.top + 18 };
    ws->ih.fx_min[i + 1] = (RECT){ gx, pr.bottom - 18, gx + 44, pr.bottom };
    ws->ih.fx_min[i]     = (RECT){ pr.left, pr.bottom + 4, pr.left + 56, pr.bottom + 22 };
    ws->ih.fx_max[i]     = (RECT){ pr.right - 56, pr.bottom + 4, pr.right, pr.bottom + 22 };
    rata_fill_round_rect(s, pr, 6.0f, th->bg_canvas, th->border, 0.9f);

    if (strcmp(dx->key, "temperature") == 0) {
        /* what a neutral grey becomes under each balance */
        for (int cy = pr.top + 2; cy < pr.bottom - 2; cy += 6) {
            for (int cxp = pr.left + 2; cxp < pr.right - 2; cxp += 6) {
                float tx = (float)(cxp + 3 - pr.left) / (float)w, ty = (float)(pr.bottom - cy - 3) / (float)h;
                float t = rata_fx_from_norm(dx, tx, fx->lo[i], fx->hi[i]) * 0.01f;
                float m = rata_fx_from_norm(dy, ty, fx->lo[i + 1], fx->hi[i + 1]) * 0.01f;
                float r = fmaxf(0.0f, 1.0f + 0.25f * t), g = fmaxf(0.0f, 1.0f - 0.25f * m), b = fmaxf(0.0f, 1.0f - 0.25f * t);
                float l = 0.2126f * r + 0.7152f * g + 0.0722f * b;
                float k = 0.55f / (l > 0.05f ? l : 0.05f);
                COLORREF c = RGB((int)fminf(255.0f, r * k * 255.0f), (int)fminf(255.0f, g * k * 255.0f), (int)fminf(255.0f, b * k * 255.0f));
                rata_fill_rect(s, (RECT){ cxp, cy, cxp + 6 < pr.right - 2 ? cxp + 6 : pr.right - 2, cy + 6 < pr.bottom - 2 ? cy + 6 : pr.bottom - 2 }, c, 0.55f);
            }
        }
    } else if (strcmp(dx->key, "position") == 0) {
        /* the speaker seen from the side: the mic moves along the cone and away from it */
        RECT spk = { pr.left + 2, pr.bottom - 9, pr.right - 2, pr.bottom - 3 };
        rata_fill_rect(s, spk, th->border_strong, 0.9f);
        float t_edge = rata_fx_to_norm(dx, 100.0f, fx->lo[i], fx->hi[i]);
        int xe = pr.left + (int)(t_edge * (float)w);
        if (xe < pr.right - 2) rata_fill_rect(s, (RECT){ xe, pr.bottom - 13, pr.right - 2, pr.bottom - 3 }, th->text_muted, 0.6f);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ pr.left + 6, pr.bottom - 30, pr.left + 80, pr.bottom - 12 }, L"Cap", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        if (xe > pr.left + 60 && xe <= pr.right) {
            rata_draw_text(s->hdc, (RECT){ xe - 60, pr.bottom - 30, xe - 4, pr.bottom - 12 }, L"Edge", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
        }
    }
    for (int k = 1; k < 4; ++k) {
        rata_fill_rect(s, (RECT){ pr.left + w * k / 4, pr.top + 1, pr.left + w * k / 4 + 1, pr.bottom - 1 }, th->border, 0.45f);
        rata_fill_rect(s, (RECT){ pr.left + 1, pr.top + h * k / 4, pr.right - 1, pr.top + h * k / 4 + 1 }, th->border, 0.45f);
    }
    if (fx->lo[i] < 0.0f && fx->hi[i] > 0.0f) {
        int zx = pr.left + (int)(rata_fx_to_norm(dx, 0.0f, fx->lo[i], fx->hi[i]) * (float)w);
        rata_fill_rect(s, (RECT){ zx, pr.top + 1, zx + 1, pr.bottom - 1 }, th->border_strong, 0.8f);
    }
    if (fx->lo[i + 1] < 0.0f && fx->hi[i + 1] > 0.0f) {
        int zy = pr.bottom - (int)(rata_fx_to_norm(dy, 0.0f, fx->lo[i + 1], fx->hi[i + 1]) * (float)h);
        rata_fill_rect(s, (RECT){ pr.left + 1, zy, pr.right - 1, zy + 1 }, th->border_strong, 0.8f);
    }
    float tx = rata_fx_to_norm(dx, fx->val[i], fx->lo[i], fx->hi[i]);
    float ty = rata_fx_to_norm(dy, fx->val[i + 1], fx->lo[i + 1], fx->hi[i + 1]);
    float qx = (float)pr.left + 1.0f + tx * (float)(w - 2), qy = (float)pr.bottom - 1.0f - ty * (float)(h - 2);
    bool hov = PtInRect(&pr, mpt) || ws->insp_drag_slider == 100 + i;
    rata_draw_line_aa(s, qx, (float)pr.top + 2.0f, qx, (float)pr.bottom - 2.0f, 1.0f, col, 0.35f);
    rata_draw_line_aa(s, (float)pr.left + 2.0f, qy, (float)pr.right - 2.0f, qy, 1.0f, col, 0.35f);
    rata_draw_circle_aa(s, qx, qy, 8.0f, col, hov ? 0.35f : 0.2f);
    rata_draw_circle_aa(s, qx, qy, 5.0f, hov ? th->text : col, 1.0f);

    wchar_t a[24], b[24], c[24], e[24];
    fx_fmt_short(fx->hi[i + 1], dy->unit, a, 24);
    fx_fmt_short(fx->lo[i + 1], dy->unit, b, 24);
    fx_fmt_short(fx->lo[i], dx->unit, c, 24);
    fx_fmt_short(fx->hi[i], dx->unit, e, 24);
    fx_draw_valbox(ws, th, ws->ih.fx_max[i + 1], a, th->text_muted, mpt);
    fx_draw_valbox(ws, th, ws->ih.fx_min[i + 1], b, th->text_muted, mpt);
    fx_draw_valbox(ws, th, ws->ih.fx_min[i], c, th->text_muted, mpt);
    fx_draw_valbox(ws, th, ws->ih.fx_max[i], e, th->text_muted, mpt);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ pr.left + 60, pr.bottom + 4, pr.right - 60, pr.bottom + 22 }, L"Drag  ·  Dbl-click: default",
                   th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    return pr.bottom + 30;
}

/* Wheel geometry: the chroma of (R, G, B) as a point. Red is up, green lower left, blue lower right. */
static void fx_wheel_point(const RataFxSettings* fx, int ch, float* ox, float* oy) {
    float r = fx->val[ch], g = fx->val[ch + 1], b = fx->val[ch + 2];
    float x = r - 0.5f * (g + b), yv = (g - b) * 0.8660254f;
    float scale = fmaxf(fx->hi[ch], 0.05f);
    float mag = sqrtf(x * x + yv * yv) / scale, ang = atan2f(yv, x);   /* ang = hue */
    if (mag > 1.0f) mag = 1.0f;
    *ox = mag * cosf(ang + 1.5707963f);
    *oy = mag * sinf(ang + 1.5707963f);   /* up positive */
}

static void fx_wheel_set(RataFxSettings* fx, const RataFxDef* def, int ch, float ux, float uy) {
    float mag = sqrtf(ux * ux + uy * uy);
    if (mag > 1.0f) { ux /= mag; uy /= mag; mag = 1.0f; }
    float ang = atan2f(uy, ux) - 1.5707963f;
    float scale = fmaxf(fx->hi[ch], 0.05f);
    float x = mag * scale * cosf(ang), yv = mag * scale * sinf(ang);
    float m = (fx->val[ch] + fx->val[ch + 1] + fx->val[ch + 2]) / 3.0f;
    rata_fx_set_value(fx, def, ch,     m + 2.0f * x / 3.0f);
    rata_fx_set_value(fx, def, ch + 1, m - x / 3.0f + yv / 1.7320508f);
    rata_fx_set_value(fx, def, ch + 2, m - x / 3.0f - yv / 1.7320508f);
}

/* `count` consecutive wheel groups (master + R, G, B) starting at parameter `first`, two per row */
static int render_fx_wheels(RataWinState* ws, const RataTheme* th, const RataFxSettings* fx, const RataFxDef* def,
                            int first, int count, int px, int pw, int y, POINT mpt, COLORREF col) {
    RataSurface* s = &ws->surf;
    int cw = (pw - 26) / 2;
    int D = cw - 24;
    if (D > 116) D = 116;
    int cell_h = 22 + D + 8 + 26 + 26 + 10;
    for (int g = 0; g < count; ++g) {
        int i = first + 4 * g;
        const RataFxParamDesc* d = &def->params[i];
        int x0 = px + 12 + (g % 2) * cw, y0 = y + (g / 2) * cell_h;
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ x0, y0, x0 + cw - 6, y0 + 20 }, wtxt(d->label), th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        float R = (float)D * 0.5f, cx = (float)(x0 + (cw - 6) / 2), cy = (float)(y0 + 22) + R;
        RECT wr = { (int)(cx - R - 2.0f), (int)(cy - R - 2.0f), (int)(cx + R + 3.0f), (int)(cy + R + 3.0f) };
        ws->ih.fx_slider[i + 1] = wr;
        /* disk: hue by direction, saturation by distance */
        RataSurface fine;
        int k = rata_surface_fine(s, &fine);
        for (int py = wr.top * k; py < wr.bottom * k; ++py) {
            for (int pxx = wr.left * k; pxx < wr.right * k; ++pxx) {
                float ddx = ((float)pxx + 0.5f) / (float)k - cx, ddy = cy - ((float)py + 0.5f) / (float)k;
                float dist = sqrtf(ddx * ddx + ddy * ddy);
                float cov = (R - dist) * (float)k + 0.5f;
                if (cov < 0.0f) continue;
                if (cov > 1.0f) cov = 1.0f;
                float hue = (atan2f(ddy, ddx) - 1.5707963f) * 180.0f / 3.14159265f;
                float sat = dist / R;
                rata_blend_px(&fine, pxx, py, fx_hue_col(hue, 0.7f * sat, 0.30f + 0.25f * sat), cov);
            }
        }
        rata_draw_line_aa(s, cx - R + 4.0f, cy, cx + R - 4.0f, cy, 1.0f, th->border_strong, 0.5f);
        rata_draw_line_aa(s, cx, cy - R + 4.0f, cx, cy + R - 4.0f, 1.0f, th->border_strong, 0.5f);
        float ux, uy;
        fx_wheel_point(fx, i + 1, &ux, &uy);
        float qx = cx + ux * R, qy = cy - uy * R;
        bool hov = PtInRect(&wr, mpt) || ws->insp_drag_slider == 100 + i + 1;
        rata_draw_line_aa(s, cx, cy, qx, qy, 1.5f, th->text, 0.6f);
        rata_draw_circle_aa(s, qx, qy, hov ? 6.5f : 5.5f, th->text, 1.0f);
        rata_draw_circle_aa(s, qx, qy, hov ? 4.5f : 3.5f, col, 1.0f);

        /* master */
        int yb = y0 + 22 + D + 8;
        wchar_t vt[48];
        rata_fx_format_value(d, fx->val[i], vt, 48);
        ws->ih.fx_slider[i] = (RECT){ x0 + 2, yb + 6, x0 + cw - 66, yb + 16 };
        ws->ih.fx_val[i] = (RECT){ x0 + cw - 60, yb, x0 + cw - 8, yb + 20 };
        fx_draw_slider(ws, th, ws->ih.fx_slider[i], d, fx->val[i], fx->lo[i], fx->hi[i], col);
        fx_draw_valbox(ws, th, ws->ih.fx_val[i], vt, col, mpt);
        /* channels */
        int bw = (cw - 14) / 3;
        static const wchar_t* kCh[3] = { L"R", L"G", L"B" };
        for (int k = 0; k < 3; ++k) {
            wchar_t ct[32];
            swprintf(ct, 32, L"%ls %+.2f", kCh[k], (double)fx->val[i + 1 + k]);
            ws->ih.fx_val[i + 1 + k] = (RECT){ x0 + k * (bw + 2), yb + 26, x0 + k * (bw + 2) + bw, yb + 46 };
            fx_draw_valbox(ws, th, ws->ih.fx_val[i + 1 + k], ct, th->text_soft, mpt);
        }
    }
    return y + ((count + 1) / 2) * cell_h;
}

/* ---- Dragging ------------------------------------------------------------------------------
   Controls follow a virtual pointer (ws->vd_x, vd_y): the mouse itself, or a tenth of its
   movement while Shift is held. A handle that is grabbed stays under the mouse where it was
   taken, so pressing it never changes the value. */
bool key_down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

void vdrag_begin(RataWinState* ws, float x, float y) {
    ws->vd_x  = ws->vd_x0 = x;
    ws->vd_y  = ws->vd_y0 = y;
    ws->vd_px = ws->mouse_x;
    ws->vd_py = ws->mouse_y;
    ws->vd_fine = false;
}

void vdrag_move(RataWinState* ws, int x, int y) {
    float k = 1.0f;
    if (key_down(VK_SHIFT)) { k = 0.1f; ws->vd_fine = true; }
    ws->vd_x += (float)(x - ws->vd_px) * k;
    ws->vd_y += (float)(y - ws->vd_py) * k;
    ws->vd_px = x;
    ws->vd_py = y;
}

/* After fine movement the pointer is no longer over the handle: it must not run away past the ends */
void vdrag_keep_in(RataWinState* ws, RECT r) {
    if (!ws->vd_fine) return;
    ws->vd_x = clampf_ui(ws->vd_x, (float)r.left, (float)r.right);
    ws->vd_y = clampf_ui(ws->vd_y, (float)r.top, (float)r.bottom);
}

/* ---- Compressor / Limiter / Gate transfer graph ----------------------------------------------
   Input level across, output level up. Compressor: the corner is the threshold (drag it
   sideways), the segment above it sets the ratio (drag it up and down); makeup and mix move the
   whole curve. Limiter: the corner is where the input gain meets the ceiling (drag it anywhere:
   across = how hard it is driven, up = the ceiling). Gate: the corner is the threshold, the
   segment under it sets the ratio, a faint line marks where it closes again. The dot is the live detector level, the bar
   on the right the gain reduction. */
bool dyn_is_graph_node(const RataNode* nd) {
    return nd->kind == RATA_NODE_AUDIO_PROC &&
           (nd->proc_type == RATA_APROC_COMPRESSOR || nd->proc_type == RATA_APROC_LIMITER || nd->proc_type == RATA_APROC_GATE);
}

static void dyn_range(const RataNode* nd, float* lo, float* hi) {
    const float* v = nd->fx.val;
    if (nd->proc_type == RATA_APROC_COMPRESSOR) {
        float t = v[RATA_CMP_THRESH];
        *lo = -60.0f; *hi = 0.0f;
        if (t < -54.0f) *lo = 12.0f * floorf((t - 6.0f) / 12.0f);
        if (t > -6.0f)  *hi = 12.0f * ceilf((t + 6.0f) / 12.0f);
        if (v[RATA_CMP_UP_RANGE] > 0.0f && v[RATA_CMP_UP_THRESH] < *lo + 6.0f) *lo = 12.0f * floorf((v[RATA_CMP_UP_THRESH] - 6.0f) / 12.0f);
    } else if (nd->proc_type == RATA_APROC_GATE) {
        float t = v[RATA_GTE_THRESH];
        *lo = -96.0f; *hi = 0.0f;
        if (t < -78.0f) *lo = 12.0f * floorf((t - 18.0f) / 12.0f);
        if (t > -6.0f)  *hi = 12.0f * ceilf((t + 6.0f) / 12.0f);
    } else {
        float kx = v[RATA_LIM_CEILING] - v[RATA_LIM_INPUT];
        *lo = -48.0f; *hi = 6.0f;
        if (kx < -42.0f) *lo = 12.0f * floorf((kx - 6.0f) / 12.0f);
        if (kx > 0.0f)   *hi = 6.0f * ceilf((kx + 6.0f) / 6.0f);
    }
}

static float dyn_makeup(const float* v) {
    return v[RATA_CMP_MAKEUP] + ((v[RATA_CMP_AUTO_MAKEUP] >= 0.5f)
           ? rata_comp_auto_makeup(v[RATA_CMP_THRESH], v[RATA_CMP_RATIO], v[RATA_CMP_KNEE], v[RATA_CMP_RANGE]) : 0.0f);
}

/* Compressor: what the upward part adds at an input level */
static float dyn_up(const float* v, float x) {
    return v[RATA_CMP_UP_RANGE] > 0.0f ? rata_comp_curve_up(x, v[RATA_CMP_UP_THRESH], v[RATA_CMP_UP_RATIO], v[RATA_CMP_KNEE], v[RATA_CMP_UP_RANGE]) : 0.0f;
}

/* Steady-state output level (dB) for an input level (dB) */
static float dyn_out_db(const RataNode* nd, float x) {
    const float* v = nd->fx.val;
    if (nd->proc_type == RATA_APROC_LIMITER) return rata_lim_curve(x + v[RATA_LIM_INPUT], v[RATA_LIM_CEILING], v[RATA_LIM_KNEE]);
    bool gate = nd->proc_type == RATA_APROC_GATE;
    float wet = gate ? x + rata_gate_curve_gr(x, v[RATA_GTE_THRESH], v[RATA_GTE_RATIO], v[RATA_GTE_KNEE], v[RATA_GTE_RANGE])
                     : x + rata_comp_curve_gr(x, v[RATA_CMP_THRESH], v[RATA_CMP_RATIO], v[RATA_CMP_KNEE], v[RATA_CMP_RANGE]) + dyn_up(v, x) + dyn_makeup(v);
    float m = v[gate ? RATA_GTE_MIX : RATA_CMP_MIX] * 0.01f;
    if (m >= 0.999f) return wet;
    if (m < 0.0f) m = 0.0f;
    float lin = m * powf(10.0f, wet / 20.0f) + (1.0f - m) * powf(10.0f, x / 20.0f);
    return 20.0f * log10f(lin > 1e-9f ? lin : 1e-9f);
}

/* Gate: the grip on the segment under the threshold (its ratio) */
static void dyn_gate_grip(const float* v, float lo, float* gx, float* gy) {
    float drop = 0.5f * (v[RATA_GTE_THRESH] - lo);
    if (drop > 0.8f * v[RATA_GTE_RANGE]) drop = 0.8f * v[RATA_GTE_RANGE];
    float r = v[RATA_GTE_RATIO] > 1.0f ? v[RATA_GTE_RATIO] : 1.0f;
    *gx = v[RATA_GTE_THRESH] - drop / r;
    *gy = v[RATA_GTE_THRESH] - drop;
}

static int render_dyn_graph(RataWinState* ws, const RataTheme* th, const RataNode* nd, int px, int pw, int y,
                            POINT mpt, COLORREF col) {
    RataSurface* s = &ws->surf;
    const float* v = nd->fx.val;
    bool cmp = nd->proc_type == RATA_APROC_COMPRESSOR;
    bool gate = nd->proc_type == RATA_APROC_GATE;
    int idx = (int)(nd - ws->app->nodes);
    float lo, hi;
    dyn_range(nd, &lo, &hi);
    int side = pw - 74;
    if (side > 260) side = 260;
    if (side < 80) side = 80;
    RECT pr = { px + 38, y, px + 38 + side, y + side };
    RECT mr = { pr.right + 8, y, pr.right + 22, y + side };
    ws->ih.fx_dyn = pr;
    float span = hi - lo, sc = (float)(side - 1) / span;
#define DYN_X(db) ((float)pr.left + ((db) - lo) * sc)
#define DYN_Y(db) ((float)pr.bottom - 1.0f - ((db) - lo) * sc)

    rata_fill_round_rect(s, pr, 4.0f, th->bg_canvas, th->border, 0.8f);
    /* grid every 12 dB (6 dB when the span is short) */
    float step = (span <= 36.0f) ? 6.0f : 12.0f;
    GdiFlush();
    for (float g = ceilf(lo / step) * step; g <= hi + 0.01f; g += step) {
        int gx = (int)DYN_X(g), gy = (int)DYN_Y(g);
        bool zero = fabsf(g) < 0.01f;
        if (gx > pr.left && gx < pr.right - 1) rata_fill_rect(s, (RECT){ gx, pr.top + 1, gx + 1, pr.bottom - 1 }, zero ? th->border_strong : th->border, zero ? 0.9f : 0.45f);
        if (gy > pr.top && gy < pr.bottom - 1) rata_fill_rect(s, (RECT){ pr.left + 1, gy, pr.right - 1, gy + 1 }, zero ? th->border_strong : th->border, zero ? 0.9f : 0.45f);
        wchar_t gl[12];
        swprintf(gl, 12, L"%d", (int)g);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 6, gy - 8, pr.left - 4, gy + 8 }, gl, th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ gx - 20, pr.bottom + 2, gx + 20, pr.bottom + 18 }, gl, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
    /* unity line */
    rata_draw_line_aa(s, DYN_X(lo), DYN_Y(lo), DYN_X(hi), DYN_Y(hi), 1.0f, th->text_muted, 0.4f);

    /* knee band and corner */
    float kx = cmp ? v[RATA_CMP_THRESH] : gate ? v[RATA_GTE_THRESH] : v[RATA_LIM_CEILING] - v[RATA_LIM_INPUT];
    float kw = cmp ? v[RATA_CMP_KNEE] : gate ? v[RATA_GTE_KNEE] : v[RATA_LIM_KNEE];
    if (kw > 0.05f) {
        float a = fmaxf(lo, kx - 0.5f * kw), b = fminf(hi, kx + 0.5f * kw);
        if (b > a) rata_fill_rect(s, (RECT){ (int)DYN_X(a), pr.top + 1, (int)DYN_X(b) + 1, pr.bottom - 1 }, col, 0.10f);
    }
    if (kx > lo && kx < hi) rata_draw_line_aa(s, DYN_X(kx), (float)pr.top + 2.0f, DYN_X(kx), (float)pr.bottom - 2.0f, 1.0f, col, 0.35f);
    if (gate && v[RATA_GTE_HYST] > 0.05f && kx - v[RATA_GTE_HYST] > lo) {
        float hx = DYN_X(kx - v[RATA_GTE_HYST]);
        for (int dy = pr.top + 3; dy < pr.bottom - 4; dy += 8) rata_draw_line_aa(s, hx, (float)dy, hx, (float)dy + 4.0f, 1.0f, col, 0.45f);
    }
    if (cmp && v[RATA_CMP_UP_RANGE] > 0.0f && v[RATA_CMP_UP_THRESH] > lo && v[RATA_CMP_UP_THRESH] < hi) {   /* raised under here */
        float ux = DYN_X(v[RATA_CMP_UP_THRESH]);
        for (int dy = pr.top + 3; dy < pr.bottom - 4; dy += 8) rata_draw_line_aa(s, ux, (float)dy, ux, (float)dy + 4.0f, 1.0f, col, 0.45f);
    }
    if (!cmp && !gate) {
        float c = v[RATA_LIM_CEILING];
        if (c > lo && c < hi) rata_draw_line_aa(s, (float)pr.left + 2.0f, DYN_Y(c), (float)pr.right - 2.0f, DYN_Y(c), 1.0f, col, 0.35f);
    }

    /* the curve, clipped to the plot */
    rata_path_start();
    for (int k = 0; k <= side - 1; k += 2) {
        float xin = lo + (float)k / sc;
        float yo = dyn_out_db(nd, xin);
        if (yo < lo) yo = lo;
        if (yo > hi) yo = hi;
        rata_path_to(DYN_X(xin), DYN_Y(yo));
    }
    rata_path_stroke(s, 2.0f, col, 1.0f);

    /* handles: the corner, and (compressor) a ratio grip on the upper segment */
    bool drag = ws->insp_drag_slider == 31;
    bool hov = PtInRect(&pr, mpt) || drag;
    float cy_db = cmp ? v[RATA_CMP_THRESH] + dyn_up(v, v[RATA_CMP_THRESH]) + dyn_makeup(v) : gate ? kx : v[RATA_LIM_CEILING];
    if (kx >= lo && kx <= hi && cy_db >= lo && cy_db <= hi) {
        rata_draw_circle_aa(s, DYN_X(kx), DYN_Y(cy_db), 8.0f, col, hov ? 0.35f : 0.2f);
        rata_draw_circle_aa(s, DYN_X(kx), DYN_Y(cy_db), 5.0f, hov ? th->text : col, 1.0f);
    }
    if ((cmp && kx < hi - 2.0f) || gate) {
        float gx = kx + 0.6f * (hi - kx), gy = dyn_out_db(nd, gx);
        if (gate) dyn_gate_grip(v, lo, &gx, &gy);
        if (gy >= lo && gy <= hi) {
            rata_draw_circle_aa(s, DYN_X(gx), DYN_Y(gy), 4.5f, th->bg_canvas, 1.0f);
            rata_draw_circle_aa(s, DYN_X(gx), DYN_Y(gy), 4.5f, col, 0.9f);
            rata_draw_circle_aa(s, DYN_X(gx), DYN_Y(gy), 2.5f, th->bg_canvas, 1.0f);
        }
    }

    /* live level and gain reduction */
    float in_db = -120.0f, comp_gr = 0.0f, lim_gr = 0.0f;
    rata_audio_get_node_dyn_level(ws->audio, idx, &in_db);
    rata_audio_get_node_dynamics(ws->audio, idx, &comp_gr, &lim_gr);
    float gr = cmp ? comp_gr : lim_gr;
    if (nd->fx.on) {
        float xin = (cmp || gate) ? in_db : in_db - v[RATA_LIM_INPUT];
        if (xin > lo) {
            if (xin > hi) xin = hi;
            float yo = gate ? xin + gr : dyn_out_db(nd, xin);   /* an open gate leaves its curve */
            if (yo < lo) yo = lo;
            if (yo > hi) yo = hi;
            rata_draw_circle_aa(s, DYN_X(xin), DYN_Y(yo), 6.0f, th->text, 0.25f);
            rata_draw_circle_aa(s, DYN_X(xin), DYN_Y(yo), 3.5f, th->text, 1.0f);
        }
    } else {
        gr = 0.0f;
    }
    rata_fill_round_rect(s, mr, 3.0f, th->bg_canvas, th->border, 0.8f);
    const float gr_full = gate ? 60.0f : 24.0f;
    for (int t = (int)gr_full / 4; t < (int)gr_full; t += (int)gr_full / 4) {
        int ty = mr.top + 1 + (int)((float)t / gr_full * (float)(side - 2));
        rata_fill_rect(s, (RECT){ mr.left + 1, ty, mr.right - 1, ty + 1 }, th->border, 0.6f);
    }
    float depth = fminf(1.0f, -gr / gr_full);
    if (depth > 0.002f) rata_fill_rect(s, (RECT){ mr.left + 2, mr.top + 2, mr.right - 2, mr.top + 2 + (int)(depth * (float)(side - 4)) }, th->accent_hi, 0.9f);
#undef DYN_X
#undef DYN_Y

    int yt = pr.bottom + 20;
    wchar_t rd[96], gt[24];
    if (cmp) {
        if (v[RATA_CMP_RATIO] >= 99.5f) swprintf(rd, 96, L"Threshold %.1f dB  \u00B7  Ratio \u221E:1", (double)v[RATA_CMP_THRESH]);
        else swprintf(rd, 96, L"Threshold %.1f dB  \u00B7  Ratio %.2f:1", (double)v[RATA_CMP_THRESH], (double)v[RATA_CMP_RATIO]);
        if (v[RATA_CMP_UP_RANGE] > 0.0f) {
            size_t n = wcslen(rd);
            swprintf(rd + n, 96 - n, L"  \u00B7  Up %.1f dB", (double)v[RATA_CMP_UP_THRESH]);
        }
    } else if (gate) {
        swprintf(rd, 96, L"Opens %.1f dB  \u00B7  Closes %.1f dB", (double)v[RATA_GTE_THRESH], (double)(v[RATA_GTE_THRESH] - v[RATA_GTE_HYST]));
    } else {
        swprintf(rd, 96, L"Input %+.1f dB  \u00B7  Ceiling %.2f dB", (double)v[RATA_LIM_INPUT], (double)v[RATA_LIM_CEILING]);
    }
    swprintf(gt, 24, L"GR %.1f", (double)gr);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, yt, px + pw - 70, yt + 18 }, rd, col, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    rata_draw_text(s->hdc, (RECT){ px + pw - 70, yt, px + pw - 14, yt + 18 }, gt, th->text_soft, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, yt + 18, px + pw - 14, yt + 36 },
                   cmp ? L"Drag corner: threshold  \u00B7  above it: ratio  \u00B7  Dbl-click: default"
                   : gate ? L"Drag corner: threshold  \u00B7  under it: ratio  \u00B7  Dbl-click: default"
                       : L"Drag corner: drive (across) and ceiling (up)  \u00B7  Dbl-click: default",
                   th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return yt + 44;
}

/* Graph drag (insp_drag_slider = 31). The plot range is held for the whole drag. */
static float g_dyn_lo, g_dyn_hi;
static int   g_dyn_mode;   /* 0 threshold, 1 ratio, 2 limiter corner */

void dyn_graph_drag(RataWinState* ws, RataNode* nd, bool start) {
    const RataFxDef* def = rata_node_fx_def(nd);
    RECT pr = ws->ih.fx_dyn;
    int side = pr.right - pr.left;
    if (!def || side < 8) return;
    bool cmp = nd->proc_type == RATA_APROC_COMPRESSOR;
    RataFxSettings* fx = &nd->fx;
    if (start) dyn_range(nd, &g_dyn_lo, &g_dyn_hi);
    float sc = (float)(side - 1) / (g_dyn_hi - g_dyn_lo);
    vdrag_keep_in(ws, pr);
    float xd = g_dyn_lo + (ws->vd_x - (float)pr.left) / sc;
    float yd = g_dyn_lo + ((float)(pr.bottom - 1) - ws->vd_y) / sc;
    bool  fine = key_down(VK_SHIFT);
    if (cmp) {
        float t = fx->val[RATA_CMP_THRESH];
        if (start) {
            float cy = t + dyn_up(fx->val, t) + dyn_makeup(fx->val);
            float dx = ws->vd_x - ((float)pr.left + (t - g_dyn_lo) * sc);
            float dy = ws->vd_y - ((float)pr.bottom - 1.0f - (cy - g_dyn_lo) * sc);
            g_dyn_mode = (dx * dx + dy * dy <= 100.0f || xd <= t) ? 0 : 1;
            float ly = (float)pr.bottom - 1.0f - (cy + (xd - t) / fx->val[RATA_CMP_RATIO] - g_dyn_lo) * sc;
            if (g_dyn_mode == 0 && (fine || fabsf(dx) <= 10.0f))           { vdrag_begin(ws, ws->vd_x - dx, ws->vd_y); return; }
            if (g_dyn_mode == 1 && (fine || fabsf(ws->vd_y - ly) <= 10.0f)) { vdrag_begin(ws, ws->vd_x, ly); return; }
        }
        if (g_dyn_mode == 0) {
            rata_fx_set_value(fx, def, RATA_CMP_THRESH, roundf(xd * 10.0f) / 10.0f);
        } else {
            float dx = xd - t, dy = (yd - dyn_makeup(fx->val)) - t;
            if (dx < 0.5f) return;
            float r = (dy <= 0.01f * dx) ? 100.0f : dx / dy;
            if (r < 1.0f) r = 1.0f;
            if (r > 100.0f) r = 100.0f;
            rata_fx_set_value(fx, def, RATA_CMP_RATIO, roundf(r * 100.0f) / 100.0f);
        }
    } else if (nd->proc_type == RATA_APROC_GATE) {
        float t = fx->val[RATA_GTE_THRESH];
        if (start) {
            float gx, gy;
            dyn_gate_grip(fx->val, g_dyn_lo, &gx, &gy);
            float dc = (xd - t) * (xd - t) + (yd - t) * (yd - t);
            float dg = (xd - gx) * (xd - gx) + (yd - gy) * (yd - gy);
            g_dyn_mode = (yd < t && dg < dc) ? 1 : 0;
            float hx = (float)pr.left + ((g_dyn_mode ? gx : t) - g_dyn_lo) * sc;
            float hy = (float)pr.bottom - 1.0f - ((g_dyn_mode ? gy : t) - g_dyn_lo) * sc;
            if (fine || fabsf(ws->vd_x - hx) <= 10.0f) { vdrag_begin(ws, hx, hy); return; }
        }
        if (g_dyn_mode == 0) {
            rata_fx_set_value(fx, def, RATA_GTE_THRESH, roundf(xd * 10.0f) / 10.0f);
        } else {
            float dx = t - xd, dy = t - yd;
            if (dy < 0.5f) return;
            float r = (dx <= 0.01f * dy) ? 100.0f : dy / dx;
            if (r < 1.0f) r = 1.0f;
            if (r > 100.0f) r = 100.0f;
            rata_fx_set_value(fx, def, RATA_GTE_RATIO, roundf(r * 100.0f) / 100.0f);
        }
    } else {
        g_dyn_mode = 2;
        if (start) {
            float hx = (float)pr.left + (fx->val[RATA_LIM_CEILING] - fx->val[RATA_LIM_INPUT] - g_dyn_lo) * sc;
            float hy = (float)pr.bottom - 1.0f - (fx->val[RATA_LIM_CEILING] - g_dyn_lo) * sc;
            float gx = ws->vd_x - hx, gy = ws->vd_y - hy;
            if (fine || gx * gx + gy * gy <= 144.0f) { vdrag_begin(ws, hx, hy); return; }
        }
        float c = yd > 0.0f ? 0.0f : yd;
        c = roundf(c * 10.0f) / 10.0f;
        rata_fx_set_value(fx, def, RATA_LIM_CEILING, c);
        rata_fx_set_value(fx, def, RATA_LIM_INPUT, roundf((fx->val[RATA_LIM_CEILING] - xd) * 10.0f) / 10.0f);
    }
}

/* ---- Reverb room designer -------------------------------------------------------------------
   A room seen from above and behind: the source on the front wall, the listener as a ball.
   The room's corner sets Size (the geometric mean of width and depth) and Line Spread (the
   squared depth / width ratio: an elongated room spreads its path lengths); the listener's
   depth sets the Pre-Delay (near the source = the room answers late), its distance to a side
   wall the Early Size (near a wall = early reflections arrive sooner). The rays are the first
   reflections (as bright as Early Level); the walls show the absorption the Decay implies
   (Sabine). */
#define RVB_C 343.0f
static float g_rvb_k, g_rvb_ox, g_rvb_oy;   /* projection, held for the whole drag */
static int   g_rvb_mode;                    /* 0 corner, 1 listener */
static float g_rvb_side = 1.0f;             /* listener on the right (+1) or left (-1) half */

static bool rvb_is_room_node(const RataNode* nd) {
    return nd->kind == RATA_NODE_AUDIO_PROC && nd->proc_type == RATA_APROC_REVERB;
}

static void rvb_dims(const float* v, float* W, float* D, float* H) {
    float size = v[RATA_RVB_SIZE] > 0.1f ? v[RATA_RVB_SIZE] : 0.1f;
    float a = sqrtf(v[RATA_RVB_SPREAD] > 1.0f ? v[RATA_RVB_SPREAD] : 1.0f);   /* depth / width */
    *W = size / sqrtf(a);
    *D = size * sqrtf(a);
    *H = fminf(fmaxf(0.35f * size, 2.4f), 25.0f);
}

static float rvb_predelay_ms(const float* v) {
    return v[RATA_RVB_SYNC] >= 0.5f ? rata_fx_div_ms(v[RATA_RVB_BPM], (int)v[RATA_RVB_DIV]) : v[RATA_RVB_PREDELAY];
}

static float rvb_src_z(float D) { return 0.08f * D; }

/* Listener position (metres: x across from the centre, z from the front wall) */
static void rvb_listener(const float* v, float W, float D, float* x, float* z) {
    float xf = (100.0f - v[RATA_RVB_ER_SIZE]) / 80.0f;
    xf = fminf(fmaxf(xf, 0.0f), 0.95f);
    *x = g_rvb_side * xf * 0.5f * W;
    float zs = rvb_src_z(D), tmax = 2000.0f * D / RVB_C;
    float zf = 1.0f - fminf(fmaxf(rvb_predelay_ms(v) / tmax, 0.0f), 1.0f);
    *z = zs + zf * (D - zs) * 0.92f + 0.04f * (D - zs);
}

static void rvb_proj(float x, float z, float h, float* sx, float* sy) {
    *sx = g_rvb_ox + (x + z * 0.45f) * g_rvb_k;
    *sy = g_rvb_oy - (z * 0.55f + h * 0.62f) * g_rvb_k;
}

static void rvb_unproj(float sx, float sy, float* x, float* z) {
    *z = (g_rvb_oy - sy) / (0.55f * g_rvb_k);
    *x = (sx - g_rvb_ox) / g_rvb_k - *z * 0.45f;
}

static void rvb_fit(RECT area, float W, float D, float H) {
    float aw = (float)(area.right - area.left) - 36.0f, ah = (float)(area.bottom - area.top) - 30.0f;
    float k1 = aw / (W + D * 0.45f), k2 = ah / (D * 0.55f + H * 0.62f);
    g_rvb_k = fminf(k1, k2);
    g_rvb_ox = (float)(area.left + area.right) * 0.5f - (D * 0.45f * 0.5f) * g_rvb_k;
    g_rvb_oy = (float)area.bottom - 14.0f;
}

/* Convex quad, filled by scanning its bounding box */
static void rvb_quad(RataSurface* s, const float* qx, const float* qy, COLORREF col, float alpha) {
    float x0 = qx[0], x1 = qx[0], y0 = qy[0], y1 = qy[0];
    for (int i = 1; i < 4; ++i) { x0 = fminf(x0, qx[i]); x1 = fmaxf(x1, qx[i]); y0 = fminf(y0, qy[i]); y1 = fmaxf(y1, qy[i]); }
    float area = 0.0f;
    for (int i = 0; i < 4; ++i) { int j = (i + 1) & 3; area += qx[i] * qy[j] - qx[j] * qy[i]; }
    float sg = area >= 0.0f ? 1.0f : -1.0f;
    RataSurface fine;
    int k = rata_surface_fine(s, &fine);
    for (int yy = (int)y0 * k; yy < ((int)y1 + 1) * k; ++yy)
        for (int xx = (int)x0 * k; xx < ((int)x1 + 1) * k; ++xx) {
            float cx = ((float)xx + 0.5f) / (float)k, cy = ((float)yy + 0.5f) / (float)k;
            bool in = true;
            for (int i = 0; i < 4 && in; ++i) {
                int j = (i + 1) & 3;
                in = sg * ((qx[j] - qx[i]) * (cy - qy[i]) - (qy[j] - qy[i]) * (cx - qx[i])) >= 0.0f;
            }
            if (in) rata_blend_px(&fine, xx, yy, col, alpha);
        }
}

static int render_rvb_room(RataWinState* ws, const RataTheme* th, const RataNode* nd, int px, int pw, int y,
                           POINT mpt, COLORREF col) {
    RataSurface* s = &ws->surf;
    const float* v = nd->fx.val;
    float W, D, H;
    rvb_dims(v, &W, &D, &H);
    RECT area = { px + 12, y, px + pw - 14, y + 200 };
    ws->ih.fx_room = area;
    rata_fill_round_rect(s, area, 6.0f, th->bg_canvas, th->border, 0.9f);
    if (ws->insp_drag_slider != 32) rvb_fit(area, W, D, H);
    /* clip to the box inside the inspector's own clip, and put that one back afterwards */
    bool had_clip = s->has_clip;
    RECT old_clip = s->clip, rc = { area.left + 1, area.top + 1, area.right - 1, area.bottom - 1 };
    if (had_clip) IntersectRect(&rc, &rc, &old_clip);
    rata_surface_set_clip(s, rc);

    /* corners: floor f[i], ceiling c[i]; 0 front-left, 1 front-right, 2 back-right, 3 back-left */
    float cxw[4] = { -0.5f * W, 0.5f * W, 0.5f * W, -0.5f * W }, czw[4] = { 0.0f, 0.0f, D, D };
    float fx_[4], fy_[4], cx_[4], cy_[4];
    for (int i = 0; i < 4; ++i) { rvb_proj(cxw[i], czw[i], 0.0f, &fx_[i], &fy_[i]); rvb_proj(cxw[i], czw[i], H, &cx_[i], &cy_[i]); }

    /* absorption the decay implies (Sabine), shown as how solid the walls look */
    float t60 = fmaxf(v[RATA_RVB_DECAY], 0.05f);
    float vol = W * D * H, surf = 2.0f * (W * D + W * H + D * H);
    float absb = fminf(fmaxf(0.161f * vol / (surf * t60), 0.0f), 1.0f);
    float wall_a = 0.05f + 0.22f * absb;
    float q1x[4] = { fx_[3], fx_[2], cx_[2], cx_[3] }, q1y[4] = { fy_[3], fy_[2], cy_[2], cy_[3] };   /* back */
    float q2x[4] = { fx_[0], fx_[3], cx_[3], cx_[0] }, q2y[4] = { fy_[0], fy_[3], cy_[3], cy_[0] };   /* left */
    float q3x[4] = { fx_[1], fx_[2], cx_[2], cx_[1] }, q3y[4] = { fy_[1], fy_[2], cy_[2], cy_[1] };   /* right */
    rvb_quad(s, fx_, fy_, col, 0.07f);
    rvb_quad(s, q1x, q1y, th->text_soft, wall_a);
    rvb_quad(s, q2x, q2y, th->text_soft, wall_a * 0.8f);
    rvb_quad(s, q3x, q3y, th->text_soft, wall_a * 0.8f);
    for (int i = 0; i < 4; ++i) {
        int j = (i + 1) & 3;
        rata_draw_line_aa(s, fx_[i], fy_[i], fx_[j], fy_[j], 1.2f, th->border_strong, 0.9f);
        rata_draw_line_aa(s, cx_[i], cy_[i], cx_[j], cy_[j], 1.0f, th->border_strong, i == 0 ? 0.35f : 0.7f);
        rata_draw_line_aa(s, fx_[i], fy_[i], cx_[i], cy_[i], 1.0f, th->border_strong, i < 2 ? 0.45f : 0.7f);
    }

    /* source, listener, direct path and first reflections (left, right, back walls) */
    float zs = rvb_src_z(D), lx, lz;
    rvb_listener(v, W, D, &lx, &lz);
    float ssx, ssy, lsx, lsy;
    rvb_proj(0.0f, zs, 0.0f, &ssx, &ssy);
    rvb_proj(lx, lz, 0.0f, &lsx, &lsy);
    float er_a = fminf(fmaxf((v[RATA_RVB_ER_LEVEL] + 60.0f) / 66.0f, 0.0f), 1.0f) * 0.75f;
    float imx[3] = { -W, W, 0.0f }, imz[3] = { zs, zs, 2.0f * D - zs };   /* image sources */
    float er_ms = 1e9f;
    for (int k = 0; k < 3; ++k) {
        float t;   /* where the line image -> listener meets the wall */
        float wx, wz;
        if (k < 2) { float xw = k == 0 ? -0.5f * W : 0.5f * W; t = (xw - imx[k]) / (lx - imx[k]); wx = xw; wz = imz[k] + t * (lz - imz[k]); }
        else       { t = (D - imz[k]) / (lz - imz[k]); wz = D; wx = imx[k] + t * (lx - imx[k]); }
        float path = hypotf(lx - imx[k], lz - imz[k]);
        er_ms = fminf(er_ms, 1000.0f * (path - hypotf(lx, lz - zs)) / RVB_C);
        float wsx, wsy;
        rvb_proj(wx, wz, 0.0f, &wsx, &wsy);
        if (er_a > 0.01f) {
            rata_draw_line_aa(s, ssx, ssy, wsx, wsy, 1.0f, th->accent_hi, er_a * 0.7f);
            rata_draw_line_aa(s, wsx, wsy, lsx, lsy, 1.0f, th->accent_hi, er_a);
            rata_draw_circle_aa(s, wsx, wsy, 2.0f, th->accent_hi, er_a);
        }
    }
    rata_draw_line_aa(s, ssx, ssy, lsx, lsy, 1.0f, th->text_soft, 0.45f);
    rata_fill_round_rect(s, (RECT){ (int)ssx - 6, (int)ssy - 5, (int)ssx + 6, (int)ssy + 5 }, 2.0f, th->bg_chrome, th->text_soft, 0.9f);
    rata_draw_circle_aa(s, ssx, ssy, 2.0f, th->text_soft, 1.0f);

    bool drag = ws->insp_drag_slider == 32;
    float hx, hy;   /* corner handle */
    rvb_proj(0.5f * W, D, 0.0f, &hx, &hy);
    float dhx = (float)mpt.x - hx, dhy = (float)mpt.y - hy, dlx = (float)mpt.x - lsx, dly = (float)mpt.y - lsy;
    bool hov_c = (drag && g_rvb_mode == 0) || (!drag && dhx * dhx + dhy * dhy <= 100.0f);
    bool hov_l = (drag && g_rvb_mode == 1) || (!drag && !hov_c && dlx * dlx + dly * dly <= 100.0f);
    rata_draw_circle_aa(s, hx, hy, hov_c ? 7.0f : 5.5f, col, hov_c ? 0.4f : 0.25f);
    rata_draw_circle_aa(s, hx, hy, 3.5f, hov_c ? th->text : col, 1.0f);
    rata_draw_circle_aa(s, lsx, lsy + 1.5f, 7.5f, RGB(0, 0, 0), 0.25f);   /* shadow */
    rata_draw_circle_aa(s, lsx, lsy, hov_l ? 7.5f : 6.5f, hov_l ? th->text : col, 1.0f);
    rata_draw_circle_aa(s, lsx - 2.0f, lsy - 2.0f, 2.2f, RGB(255, 255, 255), 0.45f);
    if (had_clip) rata_surface_set_clip(s, old_clip); else rata_surface_clear_clip(s);

    int yt = area.bottom + 4;
    wchar_t t1[160], t2[160];
    swprintf(t1, 160, L"%.1f \u00D7 %.1f \u00D7 %.1f m  \u00B7  absorption %.2f  \u00B7  first reflection +%.0f ms",
             (double)W, (double)D, (double)H, (double)absb, (double)fmaxf(er_ms, 0.0f));
    swprintf(t2, 160, v[RATA_RVB_SYNC] >= 0.5f
                      ? L"Corner: size and shape  \u00B7  Ball: towards a wall = early size (pre-delay follows the tempo)"
                      : L"Corner: size and shape  \u00B7  Ball: depth = pre-delay, towards a wall = early size");
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, yt, px + pw - 14, yt + 18 }, t1, col, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    rata_draw_text(s->hdc, (RECT){ px + 12, yt + 18, px + pw - 14, yt + 36 }, t2, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    return yt + 44;
}

/* Room drag (insp_drag_slider = 32) */
void rvb_room_drag(RataWinState* ws, RataNode* nd, bool start) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def || g_rvb_k <= 0.0f) return;
    RataFxSettings* fx = &nd->fx;
    float W, D, H;
    rvb_dims(fx->val, &W, &D, &H);
    if (start) {
        float hx, hy, lsx, lsy, lx, lz;
        rvb_proj(0.5f * W, D, 0.0f, &hx, &hy);
        rvb_listener(fx->val, W, D, &lx, &lz);
        rvb_proj(lx, lz, 0.0f, &lsx, &lsy);
        float dc = (ws->vd_x - hx) * (ws->vd_x - hx) + (ws->vd_y - hy) * (ws->vd_y - hy);
        float dl = (ws->vd_x - lsx) * (ws->vd_x - lsx) + (ws->vd_y - lsy) * (ws->vd_y - lsy);
        g_rvb_mode = (dc <= 144.0f && dc <= dl) ? 0 : 1;
        if (g_rvb_mode == 0) { vdrag_begin(ws, hx, hy); return; }
        if (dl <= 144.0f || key_down(VK_SHIFT)) { vdrag_begin(ws, lsx, lsy); return; }
    }
    float x, z;
    rvb_unproj(ws->vd_x, ws->vd_y, &x, &z);
    if (g_rvb_mode == 0) {
        float w = fmaxf(2.0f * fabsf(x), 0.3f), d = fmaxf(z, 0.3f);
        if (d < w * 1.02f) d = w * 1.02f;   /* drawn deeper than wide */
        float size = sqrtf(w * d), a = d / w;
        rata_fx_set_value(fx, def, RATA_RVB_SIZE, roundf(size * 10.0f) / 10.0f);
        rata_fx_set_value(fx, def, RATA_RVB_SPREAD, roundf(a * a * 100.0f) / 100.0f);
    } else {
        g_rvb_side = x < 0.0f ? -1.0f : 1.0f;
        float xf = fminf(fabsf(x) / (0.5f * W), 0.95f);
        rata_fx_set_value(fx, def, RATA_RVB_ER_SIZE, roundf(100.0f - 80.0f * xf));
        if (fx->val[RATA_RVB_SYNC] < 0.5f) {
            float zs = rvb_src_z(D);
            float zf = ((z - zs) - 0.04f * (D - zs)) / (0.92f * (D - zs));
            zf = fminf(fmaxf(zf, 0.0f), 1.0f);
            rata_fx_set_value(fx, def, RATA_RVB_PREDELAY, roundf((1.0f - zf) * 2000.0f * D / RVB_C * 10.0f) / 10.0f);
        }
    }
}

/* ---- Where Auto-Tune and Vocoder take their notes from --------------------------------------- */

/* A note with decimals as text: "A3", or "A3 -12" with its cents */
static void note_text(float m, bool cents, wchar_t* o, int cap) {
    int n = (int)lroundf(m), c = (int)lroundf((m - (float)n) * 100.0f);
    if (cents && c) swprintf(o, (size_t)cap, L"%ls%d %+d", rata_notesrc_key_name(n), n / 12 - 1, c);
    else            swprintf(o, (size_t)cap, L"%ls%d", rata_notesrc_key_name(n), n / 12 - 1);
}

/* What it hears and what comes out. Auto-Tune: on a scale of one semitone each side of the note, the ring is
   the voice and the dot is the voice once corrected. */
static int render_notes_now(RataWinState* ws, const RataTheme* th, const RataNode* nd, const RataNoteStatus* q, int px, int pw, int y) {
    RataSurface* s = &ws->surf;
    const bool voc = nd->proc_type == RATA_APROC_VOCODER;
    wchar_t l[48] = L"", r[64] = L"", a[24];
    if (!nd->fx.on) wcscpy(l, L"Off");
    else if (nd->at_mode == RATA_AT_MIDI_FILE && !nd->at_midi_path[0]) wcscpy(l, L"Choose a MIDI file");
    else if (nd->at_mode == RATA_AT_MIDI_FILE && !q->playing) swprintf(l, 48, L"Waiting for sound above %.1f dB", (double)nd->at_midi_trig_db);
    else if (q->chord) { wcscpy(l, L"Hears a chord"); swprintf(r, 64, L"Moved %+.0f cents", (double)(q->shift * 100.0f)); }
    else {
        if (q->in > 0.0f) { note_text(q->in, true, a, 24); swprintf(l, 48, L"Hears %ls", a); }
        else wcscpy(l, L"Hears no note");
        if (q->note >= 0) {
            note_text((float)q->note, false, a, 24);
            if (!voc)              swprintf(r, 64, L"To %ls", a);
            else if (q->count > 1) swprintf(r, 64, L"Plays %d notes from %ls", q->count, a);
            else                   swprintf(r, 64, L"Plays %ls", a);
        } else if (nd->at_mode == RATA_AT_MIDI_IN)  wcscpy(r, L"No key is held");
        else if (nd->at_mode == RATA_AT_KEYBOARD)   wcscpy(r, L"Play with this window in front");
    }
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw / 2 + 10, y + 18 }, l, th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    rata_draw_text(s->hdc, (RECT){ px + pw / 2 + 10, y, px + pw - 14, y + 18 }, r, q->note >= 0 ? th->accent_hi : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
    y += 20;
    if (voc) return y + 4;
    const float x0 = (float)(px + 18), x1 = (float)(px + pw - 20), yc = (float)(y + 7);
    rata_fill_rect(s, (RECT){ px + 14, y + 6, px + pw - 16, y + 8 }, th->border, 0.9f);
    for (int k = 0; k <= 4; ++k) {
        int x = (int)(x0 + (x1 - x0) * (float)k / 4.0f), h = k == 2 ? 7 : 3;
        rata_fill_rect(s, (RECT){ x, y + 7 - h, x + 1, y + 7 + h }, k == 2 ? th->text_soft : th->border_strong, 1.0f);
    }
    if (nd->fx.on && q->in > 0.0f && q->note >= 0) {
        const float xi = x0 + (x1 - x0) * (0.5f + 0.5f * clampf_ui(q->in - (float)q->note, -1.0f, 1.0f));
        const float xo = x0 + (x1 - x0) * (0.5f + 0.5f * clampf_ui(q->out - (float)q->note, -1.0f, 1.0f));
        rata_draw_circle_aa(s, xi, yc, 5.0f, th->text_soft, 1.0f);
        rata_draw_circle_aa(s, xi, yc, 3.5f, th->bg_surface, 1.0f);
        rata_draw_circle_aa(s, xo, yc, 4.0f, th->accent_hi, 1.0f);
    }
    return y + 20;
}

/* Hum Removal: the mains it follows and how loud the hum it hears is, on a -90..0 dBFS scale */
static int render_hum(RataWinState* ws, const RataTheme* th, const RataNode* nd, int px, int pw, int y) {
    RataSurface* s = &ws->surf;
    RataNoteStatus q;
    rata_audio_get_node_notes(ws->audio, get_active_insp_node(ws), &q);
    const bool on = nd->fx.on, heard = on && q.in > 0.0f;
    wchar_t l[64] = L"", r[64] = L"";
    if (!on) wcscpy(l, L"Off");
    else if (!heard) wcscpy(l, lroundf(nd->fx.val[RATA_HUM_MAINS]) == RATA_HUMM_AUTO ? L"Listening for 50 or 60 Hz hum" : L"Starting");
    else {
        swprintf(l, 64, L"Mains %.2f Hz", (double)q.in);
        if (q.out > -150.0f) swprintf(r, 64, q.playing ? L"Hum %.0f dBFS  \u00B7  notes left alone" : L"Hum %.0f dBFS", (double)q.out);
    }
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw / 2 + 10, y + 18 }, l, heard ? th->accent_hi : th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    rata_draw_text(s->hdc, (RECT){ px + pw / 2 - 30, y, px + pw - 14, y + 18 }, r, th->text_soft, ws->f_sm, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
    y += 20;
    const int x0 = px + 14, x1 = px + pw - 16;
    rata_fill_rect(s, (RECT){ x0, y + 4, x1, y + 10 }, th->border, 0.9f);
    for (int k = 0; k <= 6; ++k) {
        const int x = x0 + (x1 - x0) * k / 6;
        rata_fill_rect(s, (RECT){ x, y + 11, x + 1, y + 14 }, th->border_strong, 1.0f);
    }
    if (heard && q.out > -90.0f) {
        const float f = clampf_ui((q.out + 90.0f) / 90.0f, 0.0f, 1.0f);
        rata_fill_rect(s, (RECT){ x0, y + 4, x0 + (int)((float)(x1 - x0) * f), y + 10 }, th->accent_hi, 1.0f);
    }
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ x0, y + 14, x0 + 60, y + 28 }, L"-90", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ (x0 + x1) / 2 - 30, y + 14, (x0 + x1) / 2 + 30, y + 28 }, L"-45 dBFS", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ x1 - 60, y + 14, x1, y + 28 }, L"0", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    return y + 34;
}

static void draw_at_channel(RataWinState* ws, const RataTheme* th, const RataNode* nd, RECT r, POINT mpt) {
    wchar_t t[16];
    if (nd->at_midi_ch) swprintf(t, 16, L"Ch %d ▾", nd->at_midi_ch);
    else                wcscpy(t, L"All ch ▾");
    ws->ih.r_insp_at_midi_ch = r;
    fx_draw_valbox(ws, th, r, t, nd->fx.on ? th->text : th->text_soft, mpt);
}

static int render_notes(RataWinState* ws, const RataTheme* th, const RataNode* nd, int px, int pw, int y, POINT mpt) {
    static const wchar_t* const kModes[RATA_AT_MODE_COUNT] = { L"All", L"Scale", L"MIDI File", L"MIDI Input", L"Keyboard" };
    RataSurface* s = &ws->surf;
    const COLORREF col = nd->fx.on ? th->accent_hi : th->text_muted;
    RataNoteStatus q;
    rata_audio_get_node_notes(ws->audio, get_active_insp_node(ws), &q);

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 18 }, L"Notes", th->accent_hi, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_fill_rect(s, (RECT){ px + 12, y + 19, px + pw - 14, y + 20 }, th->border, 0.8f);
    y += 26;
    ws->ih.r_insp_at_mode = (RECT){ px + 12, y, px + pw - 14, y + 24 };
    fx_draw_segments(ws, th, ws->ih.r_insp_at_mode, kModes, RATA_AT_MODE_COUNT, (int)nd->at_mode, mpt);
    y += 32;

    if (nd->at_mode == RATA_AT_SCALE) {
        wchar_t kl[24], sl[40];
        ws->ih.r_insp_at_key   = (RECT){ px + 12, y, px + 106, y + 22 };
        ws->ih.r_insp_at_scale = (RECT){ px + 112, y, px + pw - 14, y + 22 };
        swprintf(kl, 24, L"Key: %ls ▾", rata_notesrc_key_name(nd->at_key));
        swprintf(sl, 40, L"%ls ▾", rata_notesrc_scale_name(nd->at_scale));
        draw_insp_box(ws, th, ws->ih.r_insp_at_key, kl, false, mpt);
        draw_insp_box(ws, th, ws->ih.r_insp_at_scale, sl, false, mpt);
        y += 28;
    }
    if (nd->at_mode <= RATA_AT_SCALE) y = draw_at_piano(ws, th, nd, px, pw, y, nd->fx.on ? q.note : -1, mpt) + 8;
    else if (nd->at_mode == RATA_AT_MIDI_FILE) {
        wchar_t fl[80], tl[24], wl[24];
        const wchar_t* sl = wcsrchr(nd->at_midi_path, L'\\');
        if (nd->at_midi_path[0]) swprintf(fl, 80, L"%.48ls", sl ? sl + 1 : nd->at_midi_path);
        else                     wcscpy(fl, L"Load MIDI File (.mid)...");
        ws->ih.r_insp_at_midi_file   = (RECT){ px + 12, y, px + pw - 88, y + 22 };
        ws->ih.r_insp_at_trig_slider = (RECT){ px + 82, y + 31, px + pw - 80, y + 43 };
        ws->ih.r_insp_at_trig_val    = (RECT){ px + pw - 74, y + 27, px + pw - 14, y + 47 };
        ws->ih.r_insp_at_wait_slider = (RECT){ px + 82, y + 56, px + pw - 80, y + 68 };
        ws->ih.r_insp_at_wait_val    = (RECT){ px + pw - 74, y + 52, px + pw - 14, y + 72 };
        swprintf(tl, 24, L"%.1f dB", (double)nd->at_midi_trig_db);
        swprintf(wl, 24, L"%.2f s", (double)nd->at_midi_wait_s);
        draw_insp_box(ws, th, ws->ih.r_insp_at_midi_file, fl, false, mpt);
        draw_at_channel(ws, th, nd, (RECT){ px + pw - 82, y, px + pw - 14, y + 22 }, mpt);
        fx_draw_valbox(ws, th, ws->ih.r_insp_at_trig_val, tl, col, mpt);
        fx_draw_valbox(ws, th, ws->ih.r_insp_at_wait_val, wl, col, mpt);
        draw_insp_slider(ws, th, ws->ih.r_insp_at_trig_slider, nd->at_midi_trig_db, -60.0f, 0.0f, col);
        draw_insp_slider(ws, th, ws->ih.r_insp_at_wait_slider, nd->at_midi_wait_s, 0.05f, 5.0f, col);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 27, px + 80, y + 47 }, L"Start above", th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 52, px + 80, y + 72 }, L"Stop after", th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
        y += 80;
    } else if (nd->at_mode == RATA_AT_MIDI_IN) {
        wchar_t dl[80];
        if (nd->at_midi_in_name[0]) swprintf(dl, 80, L"%.30ls ▾", wtxt(nd->at_midi_in_name));
        else                        wcscpy(dl, L"First device found ▾");
        ws->ih.r_insp_at_midi_dev = (RECT){ px + 12, y, px + pw - 88, y + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_at_midi_dev, dl, false, mpt);
        draw_at_channel(ws, th, nd, (RECT){ px + pw - 82, y, px + pw - 14, y + 22 }, mpt);
        y += 30;
    } else {
        wchar_t ol[16], hl[64];
        RECT box = { px + 100, y, px + 134, y + 22 };
        ws->ih.r_insp_at_kbd_oct_dn = (RECT){ px + 76, y, px + 98, y + 22 };
        ws->ih.r_insp_at_kbd_oct_up = (RECT){ px + 136, y, px + 158, y + 22 };
        swprintf(ol, 16, L"%+d", nd->at_kbd_oct);
        swprintf(hl, 64, L"Q-P: from C%d   Z-/: from C%d", 3 + nd->at_kbd_oct, 4 + nd->at_kbd_oct);
        draw_insp_box(ws, th, ws->ih.r_insp_at_kbd_oct_dn, L"-", false, mpt);
        draw_insp_box(ws, th, ws->ih.r_insp_at_kbd_oct_up, L"+", false, mpt);
        rata_fill_round_rect(s, box, 4.0f, th->bg_chrome, th->border, 0.7f);
        GdiFlush();
        rata_draw_text(s->hdc, box, ol, col, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + 74, y + 22 }, L"Octave", th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 164, y, px + pw - 14, y + 22 }, hl, th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 30;
    }
    return render_notes_now(ws, th, nd, &q, px, pw, y) + 2;
}

bool notes_lbutton(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, POINT pt) {
    if (PtInRect(&ws->ih.r_insp_at_mode, pt)) {
        RECT r = ws->ih.r_insp_at_mode;
        int  k = (int)(pt.x - r.left) * RATA_AT_MODE_COUNT / (r.right - r.left);
        if (nd->at_mode == RATA_AT_KEYBOARD && k != RATA_AT_KEYBOARD) rata_audio_clear_kbd_notes(ws->audio);
        rata_node_set_at_mode(nd, (RataAtMode)k);
        rata_audio_sync(ws->audio);
        rata_config_save(ws->app);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    }
    if (nd->at_mode == RATA_AT_SCALE && PtInRect(&ws->ih.r_insp_at_key, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_AT_KEY, sni, ws->ih.r_insp_at_key, ws->w, ws->h, ws->app);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    }
    if (nd->at_mode == RATA_AT_SCALE && PtInRect(&ws->ih.r_insp_at_scale, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_AT_SCALE, sni, ws->ih.r_insp_at_scale, ws->w, ws->h, ws->app);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    }
    if ((nd->at_mode == RATA_AT_MIDI_FILE || nd->at_mode == RATA_AT_MIDI_IN) && PtInRect(&ws->ih.r_insp_at_midi_ch, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_AT_MIDI_CH, sni, ws->ih.r_insp_at_midi_ch, ws->w, ws->h, ws->app);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    }
    if (nd->at_mode == RATA_AT_MIDI_FILE) {
        if (PtInRect(&ws->ih.r_insp_at_midi_file, pt)) {
            wchar_t fbuf[260] = L"";
            if (nd->at_midi_path[0]) wcsncpy(fbuf, nd->at_midi_path, 259);
            OPENFILENAMEW ofn;
            memset(&ofn, 0, sizeof(ofn));
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner   = hwnd;
            ofn.lpstrFilter = L"MIDI Files (*.mid;*.midi)\0*.mid;*.midi\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile   = fbuf;
            ofn.nMaxFile    = 260;
            ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn)) {
                RataMidiSeq* test_seq = rata_midi_load_file(fbuf);
                if (test_seq) {
                    rata_midi_free_seq(test_seq);
                    wcsncpy(nd->at_midi_path, fbuf, 259);
                    nd->at_midi_path[259] = L'\0';
                    set_toast(ws, L"MIDI file loaded", 1600);
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                } else {
                    set_toast(ws, L"Invalid or unreadable MIDI file", 2200);
                }
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return true;
        }
        if (PtInRect(&ws->ih.r_insp_at_trig_val, pt)) {
            open_dsp_modal(ws, sni, DSP_PARAM_AT_TRIG, "Start Above (dB)", nd->at_midi_trig_db, 1);
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
        if (PtInRect(&ws->ih.r_insp_at_trig_slider, pt)) {
            int tw = ws->ih.r_insp_at_trig_slider.right - ws->ih.r_insp_at_trig_slider.left;
            float t = (tw > 1) ? ((float)(pt.x - ws->ih.r_insp_at_trig_slider.left) / (float)tw) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            nd->at_midi_trig_db = -60.0f + t * 60.0f;
            ws->insp_drag_slider = 16;
            SetCapture(hwnd);
            rata_audio_sync(ws->audio);
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
        if (PtInRect(&ws->ih.r_insp_at_wait_val, pt)) {
            open_dsp_modal(ws, sni, DSP_PARAM_AT_WAIT, "Stop After (s)", nd->at_midi_wait_s, 2);
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
        if (PtInRect(&ws->ih.r_insp_at_wait_slider, pt)) {
            int tw = ws->ih.r_insp_at_wait_slider.right - ws->ih.r_insp_at_wait_slider.left;
            float t = (tw > 1) ? ((float)(pt.x - ws->ih.r_insp_at_wait_slider.left) / (float)tw) : 0.0f;
            if (t < 0.0f) t = 0.0f;
            if (t > 1.0f) t = 1.0f;
            nd->at_midi_wait_s = 0.05f + t * 4.95f;
            ws->insp_drag_slider = 17;
            SetCapture(hwnd);
            rata_audio_sync(ws->audio);
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
    } else if (nd->at_mode == RATA_AT_MIDI_IN) {
        if (PtInRect(&ws->ih.r_insp_at_midi_dev, pt)) {
            rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_AT_MIDI_IN, sni, ws->ih.r_insp_at_midi_dev, ws->w, ws->h, ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
    } else if (nd->at_mode == RATA_AT_KEYBOARD) {
        if (PtInRect(&ws->ih.r_insp_at_kbd_oct_dn, pt)) {
            if (nd->at_kbd_oct > -2) {
                nd->at_kbd_oct--;
                rata_audio_clear_kbd_notes(ws->audio);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return true;
        }
        if (PtInRect(&ws->ih.r_insp_at_kbd_oct_up, pt)) {
            if (nd->at_kbd_oct < 2) {
                nd->at_kbd_oct++;
                rata_audio_clear_kbd_notes(ws->audio);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return true;
        }
    }

    if (PtInRect(&ws->ih.r_insp_at_piano, pt)) {
        uint16_t sc_mask = (nd->at_mode == RATA_AT_SCALE) ? rata_notesrc_scale_mask(nd->at_scale) : 0x0FFFu;
        int hit_pc = -1;
        for (int pc = 0; pc < 12; ++pc) {
            if (PtInRect(&ws->ih.r_insp_at_piano_key[pc], pt)) {
                hit_pc = pc;
                break;
            }
        }
        if (hit_pc >= 0) {
            bool allowed_in_mode = true;
            if (nd->at_mode == RATA_AT_SCALE) {
                int deg = ((hit_pc - nd->at_key) % 12 + 12) % 12;
                allowed_in_mode = ((sc_mask & (1u << deg)) != 0u);
            }
            if (allowed_in_mode) {
                uint16_t cur_mask = (nd->at_note_mask & 0x0FFFu);
                if (cur_mask == 0u) cur_mask = 0x0FFFu;
                uint16_t next_mask = cur_mask ^ (uint16_t)(1u << hit_pc);
                /* Keep at least 1 active note available inside the active mode/scale */
                bool any_left = false;
                for (int pc = 0; pc < 12; ++pc) {
                    if ((next_mask & (1u << pc)) == 0u) continue;
                    if (nd->at_mode == RATA_AT_CHROMATIC) { any_left = true; break; }
                    int deg = ((pc - nd->at_key) % 12 + 12) % 12;
                    if ((sc_mask & (1u << deg)) != 0u) { any_left = true; break; }
                }
                if (any_left) {
                    nd->at_note_mask = next_mask;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
        }
        return true;
    }
    return false;
}

bool notes_dblclk(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt) {
    if      (PtInRect(&ws->ih.r_insp_at_trig_slider, pt)) nd->at_midi_trig_db = -40.0f;
    else if (PtInRect(&ws->ih.r_insp_at_wait_slider, pt)) nd->at_midi_wait_s = 1.0f;
    else return false;
    rata_audio_sync(ws->audio);
    rata_config_save(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

int render_fx_inspector(RataWinState* ws, const RataTheme* th, const RataNode* nd,
                               int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return y;
    const RataFxSettings* fx = &nd->fx;
    COLORREF col = fx->on ? th->accent_hi : th->text_muted;

    if (nd->kind == RATA_NODE_SCREEN) {
        SetRectEmpty(&ws->ih.fx_on);      /* a source has no bypass */
    } else if (rata_node_is_analyzer(nd)) {
        /* passive: nothing to switch off; what it sees is in the node, on the map */
        SetRectEmpty(&ws->ih.fx_on);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 22 },
                       nd->kind == RATA_NODE_VIDEO_PROC ? L"Analyzer  \u00B7  the picture passes unchanged"
                                                        : L"Analyzer  \u00B7  the signal passes unchanged",
                       th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 28;
    } else {
        ws->ih.fx_on = (RECT){ px + 12, y, px + 176, y + 22 };
        fx_draw_btn(ws, th, ws->ih.fx_on, wtxt(nd->kind == RATA_NODE_VIDEO_PROC ? rata_video_proc_name(nd->proc_type)
                                                                                 : rata_audio_proc_name(nd->proc_type)), fx->on, mpt);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 182, y, px + pw - 14, y + 22 }, L"Dbl-click slider: default",
                       th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 30;
    }
    if (rata_node_has_notes(nd) && !(nd->proc_type == RATA_APROC_VOCODER && fx->val[RATA_VOC_P_CARRIER] > 2.5f)) y = render_notes(ws, th, nd, px, pw, y, mpt);
    if (nd->kind == RATA_NODE_AUDIO_PROC && nd->proc_type == RATA_APROC_HUM) y = render_hum(ws, th, nd, px, pw, y);
    if (eq_is_band_node(nd)) y = render_fx_curve(ws, th, nd, RATA_EQ_C_DRAWN, true, px, pw, y, mpt) + 6;
    if (dyn_is_graph_node(nd)) y = render_dyn_graph(ws, th, nd, px, pw, y, mpt, col);
    if (rvb_is_room_node(nd)) y = render_rvb_room(ws, th, nd, px, pw, y, mpt, col);

    const char* cur_sec = NULL;
    const char* drawn_sec = NULL;
    for (int i = 0; i < def->n_params && i < RATA_FX_MAX_PARAMS; ++i) {
        const RataFxParamDesc* d = &def->params[i];
        if (d->section) cur_sec = d->section;
        if (!rata_fx_param_visible(fx, def, i)) continue;
        if (cur_sec && cur_sec != drawn_sec) {
            y += 4;
            GdiFlush();
            rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 18 }, wtxt(cur_sec), th->accent_hi, ws->f_sm, DT_LEFT | DT_VCENTER);
            rata_fill_rect(s, (RECT){ px + 12, y + 19, px + pw - 14, y + 20 }, th->border, 0.8f);
            y += 26;
            drawn_sec = cur_sec;
        }
        if (d->kind == RATA_FXP_NUM) {
            if (d->ui == RATA_FXW_PAD_Y || d->ui == RATA_FXW_WHEEL_CH) continue;   /* drawn with their leader */
            if (d->ui == RATA_FXW_RANGE_HI && i > 0 && def->params[i - 1].ui == RATA_FXW_RANGE && rata_fx_param_visible(fx, def, i - 1)) continue;
            if (d->ui == RATA_FXW_RANGE && i + 1 < def->n_params && rata_fx_param_visible(fx, def, i + 1)) { y = render_fx_range(ws, th, fx, def, i, px, pw, y, mpt, col); continue; }
            if (fx_is_stepper(d)) { y = render_fx_steps(ws, th, fx, d, i, px, pw, y, mpt, col); continue; }
            if (d->ui == RATA_FXW_DIAL) { y = render_fx_dial(ws, th, fx, d, i, px, pw, y, mpt, col); continue; }
            if (d->ui == RATA_FXW_PAD && i + 1 < def->n_params) { y = render_fx_pad(ws, th, fx, def, i, px, pw, y, mpt, col) + 4; continue; }
            if (d->ui == RATA_FXW_WHEEL && i + 3 < def->n_params) {
                int cnt = 0;
                while (i + 4 * cnt + 3 < def->n_params && def->params[i + 4 * cnt].ui == RATA_FXW_WHEEL) cnt++;
                y = render_fx_wheels(ws, th, fx, def, i, cnt, px, pw, y, mpt, col) + 4;
                i += 4 * cnt - 1;
                continue;
            }
        }
        wchar_t vtxt[48];
        rata_fx_format_value(d, fx->val[i], vtxt, 48);
        RECT lbl = { px + 12, y, px + pw - 110, y + 22 };

        if (d->kind == RATA_FXP_CHOICE) {
            int rows = fx_choice_rows(ws, d, i, px, pw, y);
            ws->fx_seg[i] = rows > 0;
            if (i == RATA_EQ_EDIT && eq_is_band_node(nd)) {
                /* The bands as numbers in their colours; hollow: off */
                RECT r = { px + 12, y, px + pw - 14, y + 24 };
                int w = r.right - r.left, cur = (int)lroundf(fx->val[i]);
                ws->ih.fx_ctl[i] = r;
                ws->fx_seg[i]    = true;
                for (int k = 0; k < RATA_EQ_NB; ++k) {
                    RECT b = { r.left + k * w / RATA_EQ_NB + 1, r.top, r.left + (k + 1) * w / RATA_EQ_NB - 1, r.bottom };
                    bool on = eq_band_type(fx, k) != RATA_EQT_OFF;
                    wchar_t t[4];
                    swprintf(t, 4, L"%d", k + 1);
                    rata_fill_round_rect(s, b, 5.0f, k == cur ? th->bg_hover : th->bg_chrome, k == cur ? th->text : th->border, k == cur ? 0.95f : 0.7f);
                    if (on) rata_fill_rect(s, (RECT){ b.left + 5, b.bottom - 5, b.right - 5, b.bottom - 2 }, eq_band_col(ws, k), 1.0f);
                    GdiFlush();
                    rata_draw_text(s->hdc, b, t, on ? th->text : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
                }
                y += 30;
                continue;
            }
            if (rows) {
                static wchar_t nm[9][32];
                const wchar_t* names[9];
                for (int k = 0; k < d->n_choices; ++k) { swprintf(nm[k], 32, L"%.31ls", wtxt(d->choices[k])); names[k] = nm[k]; }
                fx_draw_segments(ws, th, ws->ih.fx_ctl[i], names, d->n_choices, (int)lroundf(fx->val[i]), mpt);
            } else {
                ws->ih.fx_ctl[i] = (RECT){ px + 124, y, px + pw - 14, y + 22 };
                wchar_t dl[64];
                swprintf(dl, 64, L"%ls ▾", vtxt);
                draw_insp_box(ws, th, ws->ih.fx_ctl[i], dl, false, mpt);
            }
            lbl.right = (rows == 2) ? px + pw - 14 : px + 120;
            if (rows == 2) lbl.bottom = y + 18;
            GdiFlush();
            rata_draw_text(s->hdc, lbl, wtxt(d->label), th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
            y += (rows == 2) ? 48 : 28;
        } else if (d->kind == RATA_FXP_TOGGLE) {
            bool on = fx->val[i] >= 0.5f;
            ws->ih.fx_ctl[i] = (RECT){ px + pw - 64, y + 1, px + pw - 14, y + 21 };
            rata_fill_round_rect(s, ws->ih.fx_ctl[i], 10.0f, on ? th->accent : (PtInRect(&ws->ih.fx_ctl[i], mpt) ? th->bg_hover : th->bg_chrome),
                                 on ? th->accent_hi : th->border, on ? 0.0f : 0.7f);
            float kx = on ? (float)(ws->ih.fx_ctl[i].right - 10) : (float)(ws->ih.fx_ctl[i].left + 10);
            rata_draw_circle_aa(s, kx, (float)(y + 11), 6.0f, on ? th->accent_text : th->text_muted, 1.0f);
            lbl.right = px + pw - 70;
            GdiFlush();
            rata_draw_text(s->hdc, lbl, wtxt(d->label), th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
            y += 28;
        } else {
            ws->ih.fx_val[i]    = (RECT){ px + pw - 104, y + 1, px + pw - 14, y + 21 };
            ws->ih.fx_min[i]    = (RECT){ px + 12, y + 24, px + 60, y + 42 };
            ws->ih.fx_slider[i] = (RECT){ px + 68, y + 27, px + pw - 70, y + 39 };
            ws->ih.fx_max[i]    = (RECT){ px + pw - 62, y + 24, px + pw - 14, y + 42 };
            wchar_t mn[24], mx[24];
            fx_fmt_short(fx->lo[i], d->unit, mn, 24);
            fx_fmt_short(fx->hi[i], d->unit, mx, 24);
            fx_draw_valbox(ws, th, ws->ih.fx_val[i], vtxt, col, mpt);
            fx_draw_valbox(ws, th, ws->ih.fx_min[i], mn, th->text_muted, mpt);
            fx_draw_valbox(ws, th, ws->ih.fx_max[i], mx, th->text_muted, mpt);
            fx_draw_slider(ws, th, ws->ih.fx_slider[i], d, fx->val[i], fx->lo[i], fx->hi[i], col);
            if (fx_is_tempo(d)) {
                ws->ih.fx_ctl[i]    = (RECT){ px + pw - 156, y + 1, px + pw - 110, y + 21 };
                ws->ih.fx_tempo_all = (RECT){ px + pw - 208, y + 1, px + pw - 162, y + 21 };
                draw_insp_box(ws, th, ws->ih.fx_ctl[i], L"Tap", false, mpt);
                draw_insp_box(ws, th, ws->ih.fx_tempo_all, L"To all", false, mpt);
                lbl.right = px + pw - 212;
            }
            GdiFlush();
            rata_draw_text(s->hdc, lbl, wtxt(d->label), th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
            y += 48;
        }
    }

    bool any_curve = false;
    for (int c = 0; c < def->n_curves && c < RATA_FX_MAX_CURVES; ++c) {
        if (!rata_fx_curve_visible(fx, def, c)) continue;
        if (c == RATA_EQ_C_DRAWN && eq_is_band_node(nd)) continue;   /* at the top */
        if (!any_curve) {
            y += 4;
            GdiFlush();
            rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 18 }, L"Curves", th->accent_hi, ws->f_sm, DT_LEFT | DT_VCENTER);
            rata_fill_rect(s, (RECT){ px + 12, y + 19, px + pw - 14, y + 20 }, th->border, 0.8f);
            y += 28;
            any_curve = true;
        }
        bool spec = nd->kind == RATA_NODE_AUDIO_PROC && def->curves[c].kind == RATA_FXC_EQ && !ws->underlay && !rata_node_is_analyzer(nd);
        y = render_fx_curve(ws, th, nd, c, spec, px, pw, y, mpt) + 10;
    }
    return y + 8;
}

/* Clamps one bound of a curve's plot range (which: 0 = y max, 1 = y min, 2 = x min, 3 = x max) */
void fx_set_curve_bound(RataEqCurve* c, int kind, int which, float v) {
    v = (float)round_half_up_val((double)v, 2);
    bool pct = (kind == RATA_FXC_HUE || kind == RATA_FXC_LUMA);
    float ylim = (kind == RATA_FXC_EQ) ? 60.0f : (pct ? 200.0f : 4.0f);
    float ygap = (kind == RATA_FXC_EQ) ? 2.0f : (pct ? 5.0f : 0.1f);
    if (which == 0) {
        if (v > ylim) v = ylim;
        if (v < c->y_min + ygap) v = c->y_min + ygap;
        c->y_max = v;
    } else if (which == 1) {
        if (v < -ylim) v = -ylim;
        if (v > c->y_max - ygap) v = c->y_max - ygap;
        c->y_min = v;
    } else if (kind == RATA_FXC_EQ) {
        if (which == 2) {
            if (v < 5.0f) v = 5.0f;
            if (v > c->x_max - 20.0f) v = c->x_max - 20.0f;
            c->x_min = v;
        } else {
            if (v > 23000.0f) v = 23000.0f;
            if (v < c->x_min + 20.0f) v = c->x_min + 20.0f;
            c->x_max = v;
        }
    } else if (kind == RATA_FXC_TRANSFER) {
        if (which == 2) {
            if (v < -16.0f) v = -16.0f;
            if (v > c->x_max - 0.1f) v = c->x_max - 0.1f;
            c->x_min = v;
        } else {
            if (v > 16.0f) v = 16.0f;
            if (v < c->x_min + 0.1f) v = c->x_min + 0.1f;
            c->x_max = v;
        }
    }
}

/* Typed position of a curve point: x between its neighbours (the ends stay at the ends) */
void fx_set_curve_point(RataEqCurve* c, int kind, int k, bool is_y, float v) {
    if (k < 0 || k >= c->num_pts) return;
    if (is_y) {
        c->pts[k].y_db = clampf_ui(v, c->y_min, c->y_max);
        if (rata_fx_curve_periodic(kind) && (k == 0 || k == c->num_pts - 1)) c->pts[0].y_db = c->pts[c->num_pts - 1].y_db = c->pts[k].y_db;
    } else if (k > 0 && k < c->num_pts - 1) {
        float lo = c->pts[k - 1].x_norm + 0.001f, hi = c->pts[k + 1].x_norm - 0.001f;
        if (lo < hi) c->pts[k].x_norm = clampf_ui(fx_curve_x_norm(c, kind, v), lo, hi);
    }
}

static void fx_modal_title(const RataFxParamDesc* d, const char* what, char* out, size_t cap) {
    if (d->unit && d->unit[0] && strcmp(d->unit, "\xC2\xB0") != 0) snprintf(out, cap, "%s%s (%s)", d->label, what, d->unit);
    else                                                           snprintf(out, cap, "%s%s", d->label, what);
}

/* A table-driven processor changed: audio engine or video chain picks it up */
void fx_notify(RataWinState* ws, int ni) {
    int kind = (ni >= 0 && ni < RATA_MAX_NODES) ? (int)ws->app->nodes[ni].kind : -1;
    if (kind == RATA_NODE_VIDEO_PROC)  refresh_video_node(ws->app, ni);
    else if (kind == RATA_NODE_SCREEN) sync_screen_node_preview_and_layouts(ws->app, ni);
    else rata_audio_sync(ws->audio);
}

static void fx_after_edit(HWND hwnd, RataWinState* ws, bool save) {
    fx_notify(ws, get_active_insp_node(ws));
    if (save) rata_config_save(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* A slider position as a value: exact at the ends and at zero, and no finer than one pixel can
   tell (dt = travel of a pixel), so a drag gives 250 Hz and not 249.37 */
static float fx_value_at(const RataFxParamDesc* d, float t, float lo, float hi, float dt, bool snap) {
    if (t <= 0.0f) return lo;
    if (t >= 1.0f) return hi;
    if (snap && lo < 0.0f && hi > 0.0f && fabsf(t - rata_fx_to_norm(d, 0.0f, lo, hi)) <= 3.0f * dt) return 0.0f;
    float v  = rata_fx_from_norm(d, t, lo, hi);
    float dv = 0.5f * fabsf(rata_fx_from_norm(d, t + dt, lo, hi) - rata_fx_from_norm(d, t - dt, lo, hi));
    if (!(dv > 1e-9f)) return v;
    double q = pow(10.0, floor(log10((double)dv)));
    return (float)(floor((double)v / q + 0.5) * q);
}

/* The low and high end of a RANGE never cross */
void fx_set_checked(RataFxSettings* fx, const RataFxDef* def, int i, float v) {
    if (def->params[i].ui == RATA_FXW_RANGE && i + 1 < def->n_params && v > fx->val[i + 1]) v = fx->val[i + 1];
    if (def->params[i].ui == RATA_FXW_RANGE_HI && i > 0 && v < fx->val[i - 1]) v = fx->val[i - 1];
    rata_fx_set_value(fx, def, i, v);
}

/* Sets parameter i (and its partners) from the mouse, by its control: slider, range, dial, pad
   or color wheel (i = first channel). start: the button just went down. */
static float g_fx_drag_norm0, g_fx_drag_norm1;   /* dial / range ends when the drag began */
static float g_fx_dial_a, g_fx_dial_v;           /* direction dial: last mouse angle, exact value */

static void fx_drag_param(RataWinState* ws, RataNode* nd, int i, bool start) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def || i < 0 || i >= def->n_params || i >= RATA_FX_MAX_PARAMS) return;
    const RataFxParamDesc* d = &def->params[i];
    RataFxSettings* fx = &nd->fx;
    RECT r = ws->ih.fx_slider[i];
    float w = (float)(r.right - r.left), h = (float)(r.bottom - r.top);
    if (w <= 2.0f || h <= 2.0f) return;
    bool fine = key_down(VK_SHIFT);
    float sp = fine ? 0.1f : 1.0f;
    if (d->ui == RATA_FXW_DIAL && fx_dial_geometric(d)) {
        float dx = (float)ws->mouse_x - 0.5f * (float)(r.left + r.right), dy = 0.5f * (float)(r.top + r.bottom) - (float)ws->mouse_y;
        if (dx * dx + dy * dy < 9.0f) return;   /* on the centre there is no direction */
        float a = atan2f(dx, dy) * 180.0f / 3.14159265f;
        if (start) {
            if (!fine && fx_ang_dist(a, fx->val[i]) > 15.0f) rata_fx_set_value(fx, def, i, roundf(fx_dial_value_at(d, r, (POINT){ ws->mouse_x, ws->mouse_y })));
            g_fx_dial_a = a;
            g_fx_dial_v = fx->val[i];
            return;
        }
        float da = fmodf(a - g_fx_dial_a + 540.0f, 360.0f) - 180.0f;
        g_fx_dial_a = a;
        g_fx_dial_v += da * sp;
        if (d->hard_hi - d->hard_lo >= 359.0f) {   /* a whole turn goes round */
            if (g_fx_dial_v > d->hard_hi) g_fx_dial_v -= 360.0f;
            if (g_fx_dial_v < d->hard_lo) g_fx_dial_v += 360.0f;
        }
        g_fx_dial_v = clampf_ui(g_fx_dial_v, d->hard_lo, d->hard_hi);
        rata_fx_set_value(fx, def, i, fine ? roundf(g_fx_dial_v * 10.0f) / 10.0f : roundf(g_fx_dial_v));
    } else if (d->ui == RATA_FXW_DIAL) {
        if (start) { g_fx_drag_norm0 = rata_fx_to_norm(d, fx->val[i], fx->lo[i], fx->hi[i]); return; }
        float t = g_fx_drag_norm0 + (ws->vd_y0 - ws->vd_y) / 200.0f;
        if (ws->vd_fine) {   /* back from the end at once */
            if (t > 1.0f) ws->vd_y = ws->vd_y0 - (1.0f - g_fx_drag_norm0) * 200.0f;
            if (t < 0.0f) ws->vd_y = ws->vd_y0 + g_fx_drag_norm0 * 200.0f;
        }
        rata_fx_set_value(fx, def, i, fx_value_at(d, t, fx->lo[i], fx->hi[i], sp / 200.0f, !fine));
    } else if (d->ui == RATA_FXW_PAD && i + 1 < def->n_params) {
        const RataFxParamDesc* d2 = &def->params[i + 1];
        if (start) {
            float hx = (float)r.left + 1.0f + rata_fx_to_norm(d, fx->val[i], fx->lo[i], fx->hi[i]) * (w - 2.0f);
            float hy = (float)r.bottom - 1.0f - rata_fx_to_norm(d2, fx->val[i + 1], fx->lo[i + 1], fx->hi[i + 1]) * (h - 2.0f);
            float gx = ws->vd_x - hx, gy = ws->vd_y - hy;
            if (fine || gx * gx + gy * gy <= 144.0f) { vdrag_begin(ws, hx, hy); return; }
        }
        vdrag_keep_in(ws, r);
        float px = ws->vd_x, py = ws->vd_y;
        if (key_down(VK_CONTROL)) {   /* one of the two only */
            if (fabsf(px - ws->vd_x0) >= fabsf(py - ws->vd_y0)) py = ws->vd_y0; else px = ws->vd_x0;
        }
        fx_set_checked(fx, def, i, fx_value_at(d, (px - (float)r.left - 1.0f) / (w - 2.0f), fx->lo[i], fx->hi[i], sp / w, !fine));
        fx_set_checked(fx, def, i + 1, fx_value_at(d2, ((float)r.bottom - 1.0f - py) / (h - 2.0f), fx->lo[i + 1], fx->hi[i + 1], sp / h, !fine));
    } else if (d->ui == RATA_FXW_WHEEL_CH && i + 2 < def->n_params) {
        float R = (w - 5.0f) * 0.5f, cx = (float)(r.left + r.right) * 0.5f, cy = (float)(r.top + r.bottom) * 0.5f;
        if (start) {
            float ux, uy;
            fx_wheel_point(fx, i, &ux, &uy);
            float hx = cx + ux * R, hy = cy - uy * R, gx = ws->vd_x - hx, gy = ws->vd_y - hy;
            if (fine || gx * gx + gy * gy <= 100.0f) { vdrag_begin(ws, hx, hy); return; }
        }
        vdrag_keep_in(ws, r);
        float ux = (ws->vd_x - cx) / R, uy = (cy - ws->vd_y) / R;
        if (!fine && ux * ux + uy * uy < (3.0f / R) * (3.0f / R)) ux = uy = 0.0f;   /* neutral is easy to find */
        fx_wheel_set(fx, def, i, ux, uy);
    } else if (d->ui == RATA_FXW_RANGE && i + 1 < def->n_params) {
        float lo, hi;
        fx_range_bounds(fx, i, &lo, &hi);
        float t0 = rata_fx_to_norm(d, fx->val[i], lo, hi), t1 = rata_fx_to_norm(d, fx->val[i + 1], lo, hi);
        float h0 = (float)r.left + t0 * w, h1 = (float)r.left + t1 * w;
        if (start) {
            float m = ws->vd_x;
            bool near0 = fabsf(m - h0) <= 8.0f, near1 = fabsf(m - h1) <= 8.0f;
            if (near0 && near1)     ws->fx_range_part = (m < 0.5f * (h0 + h1) || (h1 - h0 < 1.0f && t0 > 0.5f)) ? 0 : 1;
            else if (near0)         ws->fx_range_part = 0;
            else if (near1)         ws->fx_range_part = 1;
            else if (m > h0 && m < h1) ws->fx_range_part = 2;
            else                    ws->fx_range_part = (m < h0) ? 0 : 1;
            g_fx_drag_norm0 = t0;
            g_fx_drag_norm1 = t1;
            if (near0 || near1 || fine) { vdrag_begin(ws, ws->fx_range_part == 1 ? h1 : h0, ws->vd_y); return; }
            if (ws->fx_range_part == 2) return;
        }
        if (ws->fx_range_part == 2) {
            float dt = clampf_ui((ws->vd_x - ws->vd_x0) / w, -g_fx_drag_norm0, 1.0f - g_fx_drag_norm1);
            float v0 = fx_value_at(d, g_fx_drag_norm0 + dt, lo, hi, sp / w, !fine), v1 = fx_value_at(d, g_fx_drag_norm1 + dt, lo, hi, sp / w, !fine);
            if (v0 < fx->val[i]) { fx_set_checked(fx, def, i, v0); fx_set_checked(fx, def, i + 1, v1); }
            else                 { fx_set_checked(fx, def, i + 1, v1); fx_set_checked(fx, def, i, v0); }
        } else {
            vdrag_keep_in(ws, r);
            fx_set_checked(fx, def, i + ws->fx_range_part, fx_value_at(d, (ws->vd_x - (float)r.left) / w, lo, hi, sp / w, !fine));
        }
    } else {
        if (start) {
            float hx = (float)r.left + rata_fx_to_norm(d, fx->val[i], fx->lo[i], fx->hi[i]) * w;
            if (fine || fabsf(ws->vd_x - hx) <= 8.0f) { vdrag_begin(ws, hx, ws->vd_y); return; }
        }
        vdrag_keep_in(ws, r);
        rata_fx_set_value(fx, def, i, fx_value_at(d, (ws->vd_x - (float)r.left) / w, fx->lo[i], fx->hi[i], sp / w, !fine));
    }
}

/* Dragging the number itself: sideways, its whole range in 220 pixels */
static void fx_scrub_param(RataWinState* ws, RataNode* nd, int i) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def || i < 0 || i >= def->n_params || i >= RATA_FX_MAX_PARAMS) return;
    if (!ws->fx_scrubbing && abs(ws->mouse_x - (int)ws->vd_x0) < 4) return;   /* still a click */
    const RataFxParamDesc* d = &def->params[i];
    RataFxSettings* fx = &nd->fx;
    if (!ws->fx_scrubbing) {
        ws->fx_scrubbing = true;
        g_fx_drag_norm0  = rata_fx_to_norm(d, fx->val[i], fx->lo[i], fx->hi[i]);
        g_fx_dial_v      = fx->val[i];
        vdrag_begin(ws, (float)ws->mouse_x, (float)ws->mouse_y);
        return;
    }
    bool fine = key_down(VK_SHIFT);
    float dx = ws->vd_x - ws->vd_x0, sp = fine ? 0.1f : 1.0f;
    if (d->ui == RATA_FXW_STEPS && d->hard_hi - d->hard_lo <= 24.0f) {
        rata_fx_set_value(fx, def, i, g_fx_dial_v + dx / 12.0f);
    } else {
        float t = g_fx_drag_norm0 + dx / 220.0f;
        if (t > 1.0f) ws->vd_x = ws->vd_x0 + (1.0f - g_fx_drag_norm0) * 220.0f;
        if (t < 0.0f) ws->vd_x = ws->vd_x0 - g_fx_drag_norm0 * 220.0f;
        fx_set_checked(fx, def, i, fx_value_at(d, t, fx->lo[i], fx->hi[i], sp / 220.0f, !fine));
    }
}

/* Tap: the tempo of the last taps, from the second on; a pause of 2 s starts again */
static void tempo_tap(HWND hwnd, RataWinState* ws, int ni, int i, double ms) {
    RataNode* nd = &ws->app->nodes[ni];
    if (ws->tap_node != ni || (ws->n_taps > 0 && ms - ws->tap_ms[ws->n_taps - 1] > 2000.0)) ws->n_taps = 0;
    ws->tap_node = ni;
    if (ws->n_taps == 8) memmove(&ws->tap_ms[0], &ws->tap_ms[1], (size_t)(--ws->n_taps) * sizeof(ws->tap_ms[0]));
    ws->tap_ms[ws->n_taps++] = ms;
    double len = ms - ws->tap_ms[0];
    if (ws->n_taps < 2 || len < 1.0) { set_toast(ws, L"Keep tapping", 2000); InvalidateRect(hwnd, NULL, FALSE); return; }
    double bpm = 60000.0 * (double)(ws->n_taps - 1) / len;
    rata_fx_set_value(&nd->fx, rata_node_fx_def(nd), i, (float)(floor(bpm * 10.0 + 0.5) / 10.0));
    fx_after_edit(hwnd, ws, true);
}

/* One tempo for the whole project: every node that has one takes it, also where it now runs free
   and in the variant positions not shown */
static int tempo_to_all(HWND hwnd, RataWinState* ws, float bpm) {
    int n = 0;
    for (int k = 0; k < rata_top.nodes; ++k) {
        RataNode* nd = &ws->app->nodes[k];
        if ((!nd->used && !nd->parked) || nd->kind != RATA_NODE_AUDIO_PROC) continue;
        const RataFxDef* def = rata_node_fx_def(nd);
        bool has = nd->vib_on;
        if (has) nd->vib_rate_bpm = clampf_ui(bpm, 20.0f, 300.0f);
        for (int i = 0; def && i < def->n_params && i < RATA_FX_MAX_PARAMS; ++i) {
            if (fx_is_tempo(&def->params[i])) { rata_fx_set_value(&nd->fx, def, i, bpm); has = true; }
        }
        if (has) n++;
    }
    wchar_t t[80];
    swprintf(t, 80, L"%.4g BPM in %d node%ls", (double)bpm, n, n == 1 ? L"" : L"s");
    set_toast(ws, t, 2200);
    fx_after_edit(hwnd, ws, true);
    return n;
}

static double tap_now(void) {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* Over the control of parameter i. A slider's handle sticks out past its ends and its bar. */
static bool fx_on_slider(const RataWinState* ws, int i, POINT pt) {
    RECT r = ws->ih.fx_slider[i];
    if (IsRectEmpty(&r)) return false;
    if (r.bottom - r.top <= 14) InflateRect(&r, 6, 3);
    return PtInRect(&r, pt);
}

/* Ctrl + wheel over a control (fine = Shift): 1 % of its travel, one step, the next choice */
bool fx_wheel_at(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt, float notches, bool fine) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return false;
    RataFxSettings* fx = &nd->fx;
    for (int i = 0; i < def->n_params && i < RATA_FX_MAX_PARAMS; ++i) {
        const RataFxParamDesc* d = &def->params[i];
        if (!fx_on_slider(ws, i, pt) && !PtInRect(&ws->ih.fx_val[i], pt) && !PtInRect(&ws->ih.fx_ctl[i], pt)) continue;
        if (d->kind != RATA_FXP_NUM) {
            rata_fx_set_value(fx, def, i, fx->val[i] + (notches > 0.0f ? -1.0f : 1.0f));   /* up = the one above in the list */
            if (d->kind == RATA_FXP_TOGGLE) rata_fx_set_value(fx, def, i, notches > 0.0f ? 1.0f : 0.0f);
        } else if (d->ui == RATA_FXW_STEPS) {
            rata_fx_set_value(fx, def, i, fx->val[i] + (notches > 0.0f ? 1.0f : -1.0f));
        } else if (d->ui == RATA_FXW_WHEEL_CH && PtInRect(&ws->ih.fx_slider[i], pt)) {
            return false;   /* a colour has no up and down */
        } else {
            int k = i;
            if (d->ui == RATA_FXW_RANGE && fx_on_slider(ws, i, pt)) {   /* the nearer handle */
                RECT r = ws->ih.fx_slider[i];
                float lo, hi, m = (float)(pt.x - r.left) / (float)(r.right - r.left);
                fx_range_bounds(fx, i, &lo, &hi);
                if (fabsf(m - rata_fx_to_norm(d, fx->val[i + 1], lo, hi)) < fabsf(m - rata_fx_to_norm(d, fx->val[i], lo, hi))) k = i + 1;
            }
            const RataFxParamDesc* dk = &def->params[k];
            float st = fine ? 0.001f : 0.01f;
            float v;
            if (fx_dial_geometric(dk)) v = fx->val[k] + notches * (fine ? 0.1f : 1.0f);
            else {
                float t = rata_fx_to_norm(dk, fx->val[k], fx->lo[k], fx->hi[k]) + notches * st;
                v = fx_value_at(dk, t, fx->lo[k], fx->hi[k], st, false);
                /* the rounding must not hold the value where it is */
                if (v == fx->val[k]) v = rata_fx_from_norm(dk, t, fx->lo[k], fx->hi[k]);
            }
            float was = fx->val[k], one = powf(10.0f, -(float)(dk->dec < 2 ? dk->dec : 2));
            fx_set_checked(fx, def, k, v);
            /* Next to zero on a log scale a notch is less than the number shows: then its last digit */
            if (fabsf(fx->val[k] - was) < 0.5f * one && !fine && (notches > 0.0f ? was < fx->hi[k] : was > fx->lo[k]))
                fx_set_checked(fx, def, k, clampf_ui(was + (notches > 0.0f ? one : -one), fx->lo[k], fx->hi[k]));
        }
        fx_after_edit(hwnd, ws, true);
        return true;
    }
    return false;
}

/* ---- EQ bands on the graph -------------------------------------------------------------------
   Every band that is on has a numbered handle at its frequency and gain (0 dB for the types
   without one). Drag: frequency and gain; wheel: Q, or the slope of a cut; double-click: gain
   back to 0, or a new band where there is none; right-click: off. */
static bool eq_is_band_node(const RataNode* nd) { return nd->kind == RATA_NODE_AUDIO_PROC && nd->proc_type == RATA_APROC_EQ; }

static float* eq_band_val(RataFxSettings* fx, int b, int p) { return &fx->val[RATA_EQ_BAND(b, p)]; }

static int eq_band_type(const RataFxSettings* fx, int b) { return (int)lroundf(fx->val[RATA_EQ_BAND(b, RATA_EQB_TYPE)]); }

static void eq_band_pos(const RataFxSettings* fx, int b, RECT pr, float* x, float* y) {
    const RataEqCurve* ec = &fx->curve[RATA_EQ_C_DRAWN];
    float g = rata_eqt_has_gain(eq_band_type(fx, b)) ? fx->val[RATA_EQ_BAND(b, RATA_EQB_GAIN)] : 0.0f;
    *x = (float)pr.left + clampf_ui(fx_curve_x_norm(ec, RATA_FXC_EQ, fx->val[RATA_EQ_BAND(b, RATA_EQB_FREQ)]), 0.0f, 1.0f) * (float)(pr.right - pr.left - 1);
    *y = (float)eq_y_to_py(pr, ec, g);
}

/* Band handle under the point (the selected one first, then the nearest), -1 none */
static int eq_band_hit(const RataFxSettings* fx, RECT pr, POINT pt) {
    int best = -1;
    float bd = 121.0f;
    for (int b = 0; b < RATA_EQ_NB; ++b) {
        if (eq_band_type(fx, b) == RATA_EQT_OFF) continue;
        float x, y;
        eq_band_pos(fx, b, pr, &x, &y);
        float d2 = ((float)pt.x - x) * ((float)pt.x - x) + ((float)pt.y - y) * ((float)pt.y - y);
        if (b == (int)lroundf(fx->val[RATA_EQ_EDIT])) d2 *= 0.5f;
        if (d2 < bd) { bd = d2; best = b; }
    }
    return best;
}

static void eq_band_drag(RataWinState* ws, RataNode* nd, int b) {
    const RataFxDef* def = rata_node_fx_def(nd);
    RataFxSettings* fx = &nd->fx;
    const RataEqCurve* ec = &fx->curve[RATA_EQ_C_DRAWN];
    RECT pr = ws->ih.fx_cv[RATA_EQ_C_DRAWN].plot;
    float pw = (float)(pr.right - pr.left - 1), ph = (float)(pr.bottom - pr.top - 1);
    if (b < 0 || b >= RATA_EQ_NB || pw < 2.0f || ph < 2.0f) return;
    bool fine = key_down(VK_SHIFT);
    vdrag_keep_in(ws, pr);
    float x = ws->vd_x, y = ws->vd_y;
    if (key_down(VK_CONTROL)) {
        if (fabsf(x - ws->vd_x0) >= fabsf(y - ws->vd_y0)) y = ws->vd_y0; else x = ws->vd_x0;
    }
    float xn = clampf_ui((x - (float)pr.left) / pw, 0.0f, 1.0f), dx = (fine ? 0.1f : 1.0f) / pw;
    float f  = fx_curve_x_val(ec, RATA_FXC_EQ, xn), df = fx_curve_x_val(ec, RATA_FXC_EQ, xn + dx) - f;
    double q = pow(10.0, floor(log10((double)(df > 0.01f ? df : 0.01f))));
    if (x != ws->vd_x0) rata_fx_set_value(fx, def, RATA_EQ_BAND(b, RATA_EQB_FREQ), (float)(floor((double)f / q + 0.5) * q));
    if (rata_eqt_has_gain(eq_band_type(fx, b)) && y != ws->vd_y0) {
        float dy = (ec->y_max - ec->y_min) / ph, g = ec->y_min + ((float)(pr.bottom - 1) - y) / ph * (ec->y_max - ec->y_min);
        g = clampf_ui(g, ec->y_min, ec->y_max);
        if (!fine && fabsf(g) < 2.0f * dy) g = 0.0f;
        g = fine ? roundf(g * 100.0f) / 100.0f : roundf(g * 10.0f) / 10.0f;
        rata_fx_set_value(fx, def, RATA_EQ_BAND(b, RATA_EQB_GAIN), g);
    }
}

/* Double-click on the empty graph: the first band that is off goes there */
static bool eq_band_add(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt) {
    const RataFxDef* def = rata_node_fx_def(nd);
    RataFxSettings* fx = &nd->fx;
    const RataEqCurve* ec = &fx->curve[RATA_EQ_C_DRAWN];
    RECT pr = ws->ih.fx_cv[RATA_EQ_C_DRAWN].plot;
    int b = 0;
    while (b < RATA_EQ_NB && eq_band_type(fx, b) != RATA_EQT_OFF) ++b;
    if (b >= RATA_EQ_NB) { set_toast(ws, L"All 8 bands are in use: right-click one to free it", 2200); InvalidateRect(hwnd, NULL, FALSE); return true; }
    float xn = clampf_ui((float)(pt.x - pr.left) / (float)(pr.right - pr.left - 1), 0.0f, 1.0f);
    float f  = fx_curve_x_val(ec, RATA_FXC_EQ, xn);
    float g  = ec->y_min + (float)(pr.bottom - 1 - pt.y) / (float)(pr.bottom - pr.top - 1) * (ec->y_max - ec->y_min);
    int type = (f < 45.0f) ? RATA_EQT_LOW_CUT : (f > 14000.0f) ? RATA_EQT_HIGH_CUT : RATA_EQT_BELL;
    for (int p = 0; p < RATA_EQB_COUNT; ++p) rata_fx_reset_value(fx, def, RATA_EQ_BAND(b, p));
    rata_fx_set_value(fx, def, RATA_EQ_BAND(b, RATA_EQB_TYPE), (float)type);
    rata_fx_set_value(fx, def, RATA_EQ_BAND(b, RATA_EQB_FREQ), f < 100.0f ? roundf(f) : roundf(f / 10.0f) * 10.0f);
    if (type == RATA_EQT_BELL) rata_fx_set_value(fx, def, RATA_EQ_BAND(b, RATA_EQB_GAIN), roundf(g * 10.0f) / 10.0f);
    rata_fx_set_value(fx, def, RATA_EQ_EDIT, (float)b);
    if (!fx->on) fx->on = true;
    fx_after_edit(hwnd, ws, true);
    return true;
}

/* Plain wheel over a band handle */
bool eq_band_wheel(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt, float notches, bool fine) {
    RECT pr = ws->ih.fx_cv[RATA_EQ_C_DRAWN].plot;
    if (!eq_is_band_node(nd) || ws->eq_draw || !PtInRect(&pr, pt)) return false;
    int b = eq_band_hit(&nd->fx, pr, pt);
    if (b < 0) return false;
    const RataFxDef* def = rata_node_fx_def(nd);
    if (rata_eqt_has_slope(eq_band_type(&nd->fx, b))) {
        rata_fx_set_value(&nd->fx, def, RATA_EQ_BAND(b, RATA_EQB_SLOPE), *eq_band_val(&nd->fx, b, RATA_EQB_SLOPE) + (notches > 0.0f ? 1.0f : -1.0f));
    } else {
        float q = *eq_band_val(&nd->fx, b, RATA_EQB_Q), k = powf(fine ? 1.02f : 1.12f, notches);
        rata_fx_set_value(&nd->fx, def, RATA_EQ_BAND(b, RATA_EQB_Q), q * k);
        if (*eq_band_val(&nd->fx, b, RATA_EQB_Q) == q) rata_fx_set_value(&nd->fx, def, RATA_EQ_BAND(b, RATA_EQB_Q), q + (notches > 0.0f ? 0.01f : -0.01f));
    }
    rata_fx_set_value(&nd->fx, def, RATA_EQ_EDIT, (float)b);
    fx_after_edit(hwnd, ws, true);
    return true;
}

/* ---- Inspector input of a table-driven processor --------------------------------------------- */

void fx_open_value(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, int i, int which) {
    static const char* kWhat[3] = { "", " Min", " Max" };
    const RataFxDef* def = rata_node_fx_def(nd);
    char title[64];
    fx_modal_title(&def->params[i], kWhat[which], title, sizeof(title));
    open_dsp_modal(ws, sni, FX_MODAL_PARAM | (which << 8) | i, title, which == 0 ? nd->fx.val[i] : (which == 2 ? nd->fx.hi[i] : nd->fx.lo[i]),
                   def->params[i].dec > 2 ? def->params[i].dec : 2);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The nearest point of a curve within 10 pixels, -1 none */
static int fx_curve_hit(const RataEqCurve* ec, RECT pr, POINT pt) {
    int hit = -1, best = 100;
    for (int k = 0; k < ec->num_pts; ++k) {
        int dx = pt.x - eq_x_to_px(pr, ec->pts[k].x_norm), dy = pt.y - eq_y_to_py(pr, ec, ec->pts[k].y_db);
        if (dx * dx + dy * dy <= best) { best = dx * dx + dy * dy; hit = k; }
    }
    return hit;
}

/* Left button on an analyzer of the map; true when there was something to click there */
bool analyzer_lbutton(HWND hwnd, RataWinState* ws, RECT vp, int node, int x, int y) {
    if (!rata_canvas_an_visible(ws->app, vp, node) ||
        !rata_analyzer_click(ws->audio, node, rata_canvas_an_point(ws->app, vp, node, x, y))) return false;
    int at = -1;
    const RataRepairResult* fix = rata_diagnosis_accepted(&at);
    if (fix) apply_chain(hwnd, ws, at, fix->step, fix->n);
    const RataMatchResult* alike = rata_match_view_accepted(&at);
    if (alike) apply_chain(hwnd, ws, at, alike->step, alike->n);
    int wake = rata_diagnosis_woken();
    if (wake < 0) wake = rata_match_view_woken();
    if (wake >= 0 && wake < RATA_MAX_NODES) { ws->app->nodes[wake].bypass = false; fx_after_edit(hwnd, ws, true); }
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

/* Left button inside the inspector of a table-driven processor; true when handled */
bool fx_insp_lbutton(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, POINT pt) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return false;
    RataFxSettings* fx = &nd->fx;
    vdrag_begin(ws, (float)pt.x, (float)pt.y);
    if (PtInRect(&ws->ih.fx_on, pt)) {
        fx->on = !fx->on;
        fx_after_edit(hwnd, ws, true);
        return true;
    }
    if (dyn_is_graph_node(nd) && PtInRect(&ws->ih.fx_dyn, pt)) {
        dyn_graph_drag(ws, nd, true);
        ws->insp_drag_slider = 31;
        SetCapture(hwnd);
        fx_after_edit(hwnd, ws, false);
        return true;
    }
    if (rvb_is_room_node(nd) && PtInRect(&ws->ih.fx_room, pt)) {
        rvb_room_drag(ws, nd, true);
        ws->insp_drag_slider = 32;
        SetCapture(hwnd);
        fx_after_edit(hwnd, ws, false);
        return true;
    }
    for (int i = 0; i < def->n_params && i < RATA_FX_MAX_PARAMS; ++i) {
        const RataFxParamDesc* d = &def->params[i];
        if (fx_is_tempo(d) && PtInRect(&ws->ih.fx_tempo_all, pt)) { tempo_to_all(hwnd, ws, fx->val[i]); return true; }
        if (PtInRect(&ws->ih.fx_ctl[i], pt)) {
            if (fx_is_tempo(d)) {
                tempo_tap(hwnd, ws, sni, i, tap_now());
            } else if (d->kind == RATA_FXP_CHOICE && ws->fx_seg[i]) {
                RECT r = ws->ih.fx_ctl[i];
                rata_fx_set_value(fx, def, i, (float)((pt.x - r.left) * d->n_choices / (r.right - r.left)));
                fx_after_edit(hwnd, ws, true);
            } else if (d->kind == RATA_FXP_CHOICE) {
                rata_menu_open_fx_choice(&ws->menu, sni, i, ws->ih.fx_ctl[i], ws->w, ws->h, ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
            } else {
                rata_fx_set_value(fx, def, i, fx->val[i] >= 0.5f ? 0.0f : 1.0f);
                fx_after_edit(hwnd, ws, true);
            }
            return true;
        }
        if (PtInRect(&ws->ih.fx_val[i], pt)) {
            /* released where it was pressed: typed; moved: dragged */
            ws->fx_scrubbing     = false;
            ws->insp_drag_slider = FX_DRAG_VALUE + i;
            SetCapture(hwnd);
            return true;
        }
        if (PtInRect(&ws->ih.fx_min[i], pt) || PtInRect(&ws->ih.fx_max[i], pt)) {
            bool mx = PtInRect(&ws->ih.fx_max[i], pt);
            if (d->ui == RATA_FXW_STEPS && fx_is_stepper(d)) {
                rata_fx_set_value(fx, def, i, fx->val[i] + (mx ? 1.0f : -1.0f));
                fx_after_edit(hwnd, ws, true);
            } else {
                fx_open_value(hwnd, ws, sni, nd, i, mx ? 2 : 1);
            }
            return true;
        }
        if (fx_on_slider(ws, i, pt)) {
            fx_drag_param(ws, nd, i, true);
            ws->insp_drag_slider = 100 + i;
            SetCapture(hwnd);
            fx_after_edit(hwnd, ws, false);
            return true;
        }
    }
    if (ws->cv_sel_node != sni) { memset(ws->cv_sel, 0, sizeof(ws->cv_sel)); ws->cv_sel_node = sni; }
    for (int c = 0; c < def->n_curves && c < RATA_FX_MAX_CURVES; ++c) {
        RataEqUiBoxes* bx = &ws->ih.fx_cv[c];
        RataEqCurve* ec = &fx->curve[c];
        int kind = def->curves[c].kind;
        char title[64];
        if (PtInRect(&bx->btn, pt)) {
            ec->enabled = !ec->enabled;
            fx_after_edit(hwnd, ws, true);
            return true;
        }
        if (PtInRect(&bx->mode, pt)) {
            ws->eq_draw = pt.x >= (bx->mode.left + bx->mode.right) / 2;
            if (ws->eq_draw && !ec->enabled) { ec->enabled = true; fx_after_edit(hwnd, ws, true); }
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
        if (PtInRect(&bx->reset, pt)) {
            bool was_en = ec->enabled;
            rata_fx_curve_default(ec, kind);
            ec->enabled = was_en;
            ws->cv_sel[c] = 0;
            fx_after_edit(hwnd, ws, true);
            return true;
        }
        RECT* bb[6] = { &bx->ymax, &bx->ymin, &bx->xmin, &bx->xmax, &bx->pt_x, &bx->pt_y };
        static const char* kWhat[6] = { "Max", "Min", "Min", "Max", "Point", "Point" };
        for (int w = 0; w < 6; ++w) {
            if (!PtInRect(bb[w], pt)) continue;
            int k = ws->cv_sel[c] - 1;
            if (w >= 4 && (k < 0 || k >= ec->num_pts)) return true;
            bool is_y = w < 2 || w == 5;
            const char* ax = is_y ? ((kind == RATA_FXC_EQ) ? "Gain (dB)" : (kind == RATA_FXC_HUE || kind == RATA_FXC_LUMA) ? "Adjust (%)" : "Output")
                                  : ((kind == RATA_FXC_EQ) ? "Freq (Hz)" : "Input");
            snprintf(title, sizeof(title), "%s %s %s", def->curves[c].label, kWhat[w], ax);
            float cur = (w == 0) ? ec->y_max : (w == 1) ? ec->y_min : (w == 2) ? ec->x_min : (w == 3) ? ec->x_max
                      : (w == 4) ? fx_curve_x_val(ec, kind, ec->pts[k].x_norm) : ec->pts[k].y_db;
            open_dsp_modal(ws, sni, FX_MODAL_CURVE | (c << 8) | w, title, cur, 2);
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
        if (PtInRect(&bx->plot, pt)) {
            RECT pr = bx->plot;
            if (c == RATA_EQ_C_DRAWN && eq_is_band_node(nd) && !ws->eq_draw) {
                int b = eq_band_hit(fx, pr, pt);
                if (b >= 0) {
                    float hx, hy;
                    eq_band_pos(fx, b, pr, &hx, &hy);
                    vdrag_begin(ws, hx, hy);
                    rata_fx_set_value(fx, def, RATA_EQ_EDIT, (float)b);
                    ws->eq_drag_kind = FX_DRAG_BAND + b;
                    ws->eq_drag_pt   = 0;
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return true;
            }
            int hit_k = fx_curve_hit(ec, pr, pt);
            if (hit_k < 0 && ec->num_pts < RATA_EQ_MAX_PTS) {
                int pw = pr.right - pr.left - 1, ph = pr.bottom - pr.top - 1;
                float xn = (pw > 1) ? ((float)(pt.x - pr.left) / (float)pw) : 0.5f;
                float yn = (ph > 1) ? ((float)(pr.bottom - 1 - pt.y) / (float)ph) : 0.5f;
                xn = clampf_ui(xn, 0.01f, 0.99f);
                yn = clampf_ui(yn, 0.0f, 1.0f);
                int ins = 1;
                while (ins < ec->num_pts && ec->pts[ins].x_norm < xn) ins++;
                for (int m = ec->num_pts; m > ins; --m) ec->pts[m] = ec->pts[m - 1];
                ec->pts[ins] = (RataEqPoint){ xn, ec->y_min + yn * (ec->y_max - ec->y_min) };
                ec->num_pts++;
                hit_k = ins;
                fx_notify(ws, sni);
            } else if (hit_k < 0) {
                set_toast(ws, L"A curve has 16 points at most: right-click one to remove it", 2200);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            if (hit_k >= 0) {
                vdrag_begin(ws, (float)eq_x_to_px(pr, ec->pts[hit_k].x_norm), (float)eq_y_to_py(pr, ec, ec->pts[hit_k].y_db));
                ws->cv_sel[c]    = (uint8_t)(hit_k + 1);
                ws->eq_drag_kind = 10 + c;
                ws->eq_drag_pt   = hit_k;
                SetCapture(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return true;
        }
    }
    return false;
}

/* Slider drag (insp_drag_slider = 100 + parameter), number drag (FX_DRAG_VALUE + parameter) */
void fx_insp_drag_slider(RataWinState* ws, RataNode* nd) {
    if (ws->insp_drag_slider >= FX_DRAG_VALUE) fx_scrub_param(ws, nd, ws->insp_drag_slider - FX_DRAG_VALUE);
    else                                       fx_drag_param(ws, nd, ws->insp_drag_slider - 100, false);
}

/* Moves point k of a curve to (x, y) in plot pixels, between its neighbours */
static void fx_curve_move(RataEqCurve* ec, int kind, int k, RECT pr, float x, float y, bool fine) {
    float pw = (float)(pr.right - pr.left - 1), ph = (float)(pr.bottom - pr.top - 1);
    if (k < 0 || k >= ec->num_pts || pw < 2.0f || ph < 2.0f) return;
    if (k > 0 && k < ec->num_pts - 1) {
        float lo = ec->pts[k - 1].x_norm + 0.008f, hi = ec->pts[k + 1].x_norm - 0.008f;
        float xn = (x - (float)pr.left) / pw;
        ec->pts[k].x_norm = (lo > hi) ? 0.5f * (lo + hi) : clampf_ui(xn, lo, hi);
    }
    float span = ec->y_max - ec->y_min, yn = clampf_ui(((float)(pr.bottom - 1) - y) / ph, 0.0f, 1.0f);
    float v = ec->y_min + yn * span, dv = span / ph, neutral = rata_fx_curve_default_y(ec, kind, ec->pts[k].x_norm);
    if (!fine && fabsf(v - neutral) < 2.0f * dv) {
        v = neutral;
    } else if (kind == RATA_FXC_EQ || kind == RATA_FXC_HUE || kind == RATA_FXC_LUMA) {
        double q = pow(10.0, floor(log10((double)(fine ? 0.1f * dv : dv))));
        v = (float)(floor((double)v / q + 0.5) * q);
    }
    ec->pts[k].y_db = clampf_ui(v, ec->y_min, ec->y_max);
    /* One cycle of a wave: both ends are the same instant */
    if (rata_fx_curve_periodic(kind) && (k == 0 || k == ec->num_pts - 1)) ec->pts[0].y_db = ec->pts[ec->num_pts - 1].y_db = ec->pts[k].y_db;
}

/* Curve point drag (eq_drag_kind = 10 + curve), EQ band (FX_DRAG_BAND + band). Ctrl: only along the axis it moved most */
void fx_insp_drag_point(RataWinState* ws, RataNode* nd) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return;
    if (ws->eq_drag_kind >= FX_DRAG_BAND) { if (eq_is_band_node(nd)) eq_band_drag(ws, nd, ws->eq_drag_kind - FX_DRAG_BAND); return; }
    int c = ws->eq_drag_kind - 10;
    if (c < 0 || c >= def->n_curves || c >= RATA_FX_MAX_CURVES) return;
    RECT pr = ws->ih.fx_cv[c].plot;
    vdrag_keep_in(ws, pr);
    float x = ws->vd_x, y = ws->vd_y;
    if (key_down(VK_CONTROL)) {
        if (fabsf(x - ws->vd_x0) >= fabsf(y - ws->vd_y0)) y = ws->vd_y0; else x = ws->vd_x0;
    }
    if (x == ws->vd_x0 && y == ws->vd_y0) return;   /* not moved: the exact value stays */
    fx_curve_move(&nd->fx.curve[c], def->curves[c].kind, ws->eq_drag_pt, pr, x, y, key_down(VK_SHIFT));
}

/* Double click: slider back to its default, curve point back to neutral; true when handled */
bool fx_insp_dblclk(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return false;
    if (dyn_is_graph_node(nd) && PtInRect(&ws->ih.fx_dyn, pt)) {
        bool cmp = nd->proc_type == RATA_APROC_COMPRESSOR, gate = nd->proc_type == RATA_APROC_GATE;
        rata_fx_reset_value(&nd->fx, def, cmp ? RATA_CMP_THRESH : gate ? RATA_GTE_THRESH : RATA_LIM_INPUT);
        rata_fx_reset_value(&nd->fx, def, cmp ? RATA_CMP_RATIO : gate ? RATA_GTE_RATIO : RATA_LIM_CEILING);
        fx_after_edit(hwnd, ws, true);
        return true;
    }
    if (rvb_is_room_node(nd) && PtInRect(&ws->ih.fx_room, pt)) {
        rata_fx_reset_value(&nd->fx, def, RATA_RVB_SIZE);
        rata_fx_reset_value(&nd->fx, def, RATA_RVB_SPREAD);
        rata_fx_reset_value(&nd->fx, def, RATA_RVB_ER_SIZE);
        rata_fx_reset_value(&nd->fx, def, RATA_RVB_PREDELAY);
        fx_after_edit(hwnd, ws, true);
        return true;
    }
    for (int i = 0; i < def->n_params && i < RATA_FX_MAX_PARAMS; ++i) {
        if (fx_is_tempo(&def->params[i]) && PtInRect(&ws->ih.fx_ctl[i], pt)) {   /* fast taps come as double clicks */
            tempo_tap(hwnd, ws, (int)(nd - ws->app->nodes), i, tap_now());
            return true;
        }
        if (!fx_on_slider(ws, i, pt)) continue;
        int ui = def->params[i].ui;
        if (ui == RATA_FXW_RANGE && i + 1 < def->n_params) {   /* the handle that was pressed, or both */
            if (ws->fx_range_part != 1) rata_fx_set_value(&nd->fx, def, i, fminf(def->params[i].def, ws->fx_range_part == 2 ? def->params[i].def : nd->fx.val[i + 1]));
            if (ws->fx_range_part != 0) rata_fx_set_value(&nd->fx, def, i + 1, fmaxf(def->params[i + 1].def, nd->fx.val[i]));
            fx_after_edit(hwnd, ws, true);
            return true;
        }
        rata_fx_reset_value(&nd->fx, def, i);
        /* a pad resets its point, a wheel its three channels */
        if (ui == RATA_FXW_PAD && i + 1 < def->n_params) rata_fx_reset_value(&nd->fx, def, i + 1);
        if (ui == RATA_FXW_WHEEL_CH && i + 2 < def->n_params) {
            rata_fx_reset_value(&nd->fx, def, i + 1);
            rata_fx_reset_value(&nd->fx, def, i + 2);
        }
        fx_after_edit(hwnd, ws, true);
        return true;
    }
    for (int c = 0; c < def->n_curves && c < RATA_FX_MAX_CURVES; ++c) {
        RECT pr = ws->ih.fx_cv[c].plot;
        if (!PtInRect(&pr, pt)) continue;
        RataEqCurve* ec = &nd->fx.curve[c];
        int kind = def->curves[c].kind;
        if (c == RATA_EQ_C_DRAWN && eq_is_band_node(nd) && !ws->eq_draw) {
            int b = eq_band_hit(&nd->fx, pr, pt);
            if (b < 0) return eq_band_add(hwnd, ws, nd, pt);
            rata_fx_set_value(&nd->fx, def, RATA_EQ_BAND(b, rata_eqt_has_gain(eq_band_type(&nd->fx, b)) ? RATA_EQB_GAIN : RATA_EQB_Q),
                              rata_eqt_has_gain(eq_band_type(&nd->fx, b)) ? 0.0f : def->params[RATA_EQ_BAND(b, RATA_EQB_Q)].def);
            fx_after_edit(hwnd, ws, true);
            return true;
        }
        int k = fx_curve_hit(ec, pr, pt);
        if (k >= 0) {
            ec->pts[k].y_db = rata_fx_curve_default_y(ec, kind, ec->pts[k].x_norm);
            if (rata_fx_curve_periodic(kind) && (k == 0 || k == ec->num_pts - 1)) {
                ec->pts[0].y_db = ec->pts[ec->num_pts - 1].y_db = ec->pts[k].y_db;
            }
            fx_after_edit(hwnd, ws, true);
        }
        return true;
    }
    return false;
}

/* Right click on an inner curve point deletes it, on a band of the EQ turns it off; true when handled */
bool fx_insp_rbutton(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt) {
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return false;
    for (int c = 0; c < def->n_curves && c < RATA_FX_MAX_CURVES; ++c) {
        RECT pr = ws->ih.fx_cv[c].plot;
        if (!PtInRect(&pr, pt)) continue;
        RataEqCurve* ec = &nd->fx.curve[c];
        if (c == RATA_EQ_C_DRAWN && eq_is_band_node(nd) && !ws->eq_draw) {
            int b = eq_band_hit(&nd->fx, pr, pt);
            if (b >= 0) {
                rata_fx_set_value(&nd->fx, def, RATA_EQ_BAND(b, RATA_EQB_TYPE), (float)RATA_EQT_OFF);
                fx_after_edit(hwnd, ws, true);
            }
            return true;
        }
        int k = fx_curve_hit(ec, pr, pt);
        if (k > 0 && k < ec->num_pts - 1) {
            for (int m = k; m + 1 < ec->num_pts; ++m) ec->pts[m] = ec->pts[m + 1];
            ec->num_pts--;
            ws->cv_sel[c] = 0;
            fx_after_edit(hwnd, ws, true);
        }
        return true;
    }
    return false;
}

/* Tab / Shift+Tab: takes the number being typed and goes on to the next one of the inspector */
void modal_tab(HWND hwnd, RataWinState* ws, int dir) {
    int sni = get_active_insp_node(ws), cur = -1;
    if (ws->modal_mode == MODAL_DSP_VAL) {
        if (ws->modal_param_id >= FX_MODAL_PARAM && ws->modal_param_id < FX_MODAL_CURVE) cur = ws->modal_param_id & 0xFF;
        commit_modal(hwnd, ws);
        rata_undo_poll(&ws->undo, ws->app, false, GetTickCount(), true);   /* each number is a step of its own */
    }
    InvalidateRect(hwnd, NULL, FALSE);
    const RataFxDef* def = sni >= 0 ? rata_node_fx_def(&ws->app->nodes[sni]) : NULL;
    if (!def) return;
    int n = def->n_params < RATA_FX_MAX_PARAMS ? def->n_params : RATA_FX_MAX_PARAMS;
    int j = (cur < 0) ? (dir > 0 ? -1 : n) : cur;
    for (int k = 0; k < n; ++k) {
        j = (j + dir + n) % n;
        RECT r = ws->ih.fx_val[j];
        if (def->params[j].kind != RATA_FXP_NUM || IsRectEmpty(&r) || !rata_fx_param_visible(&ws->app->nodes[sni].fx, def, j)) continue;
        if (r.top < ws->r_insp_content.top + 30)          ws->insp_scroll -= ws->r_insp_content.top + 30 - r.top;
        else if (r.bottom > ws->r_insp_content.bottom - 50) ws->insp_scroll += r.bottom - (ws->r_insp_content.bottom - 50);
        ws->insp_scroll = ws->insp_scroll > ws->insp_max_scroll ? ws->insp_max_scroll : ws->insp_scroll;
        if (ws->insp_scroll < 0) ws->insp_scroll = 0;
        ws->press_insp = false;
        fx_open_value(hwnd, ws, sni, &ws->app->nodes[sni], j, 0);
        return;
    }
}

/* Up / Down in a number: one unit (Shift a tenth, Ctrl ten) */
void modal_nudge(RataWinState* ws, int dir) {
    char  unit[24], txt[48];
    float v = 0.0f, st = 1.0f;
    modal_unit(ws, unit, sizeof(unit));
    if (!rata_fx_parse_text(unit, ws->modal_buf, &v)) return;
    if (ws->modal_param_id >= FX_MODAL_PARAM && ws->modal_param_id < FX_MODAL_CURVE) {
        const RataFxDef* def = rata_node_fx_def(&ws->app->nodes[ws->modal_node_idx]);
        int i = ws->modal_param_id & 0xFF;
        if (def && i < def->n_params) {
            float span = def->params[i].hi - def->params[i].lo;
            st = span <= 4.0f ? 0.01f : (span <= 40.0f ? 0.1f : 1.0f);
            if (def->params[i].ui == RATA_FXW_STEPS) st = 1.0f;
        }
    }
    if (key_down(VK_SHIFT))   st *= 0.1f;
    if (key_down(VK_CONTROL)) st *= 10.0f;
    num_text((double)v + (double)dir * (double)st, 3, txt, sizeof(txt));
    MultiByteToWideChar(CP_UTF8, 0, txt, -1, ws->modal_w, 256);
    rata_te_reset(&ws->modal_te, true);
    modal_sync_buf(ws);
}

/* A number typed in place is taken when something else is used */
void modal_leave_inline(HWND hwnd, RataWinState* ws) {
    if (ws->modal_mode != MODAL_DSP_VAL || !ws->modal_inline) return;
    ws->modal_te.mouse_sel = false;
    commit_modal(hwnd, ws);
    ws->modal_mode = MODAL_NONE;
    rata_undo_poll(&ws->undo, ws->app, false, GetTickCount(), true);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Tuner: the A4 it measures from. Dragged sideways (4 pixels a Hz, Shift a tenth), wheel, typed. */
static float g_tuner_ref0;
void tuner_ref_set(RataWinState* ws, RataNode* nd, float hz) {
    nd->tuner_ref = clampf_ui(hz, 390.0f, 494.0f);
    rata_audio_sync(ws->audio);
    rata_config_save(ws->app);
}
void tuner_ref_drag(RataWinState* ws, RataNode* nd) {
    if (!ws->fx_scrubbing && abs(ws->mouse_x - (int)ws->vd_x0) < 4) return;   /* still a click */
    if (!ws->fx_scrubbing) {
        ws->fx_scrubbing = true;
        g_tuner_ref0     = nd->tuner_ref;
        vdrag_begin(ws, (float)ws->mouse_x, (float)ws->mouse_y);
        return;
    }
    float q = key_down(VK_SHIFT) ? 10.0f : 2.0f;
    tuner_ref_set(ws, nd, roundf((g_tuner_ref0 + 0.25f * (ws->vd_x - ws->vd_x0)) * q) / q);
}

bool fx_over_number(const RataWinState* ws, POINT pt) {
    int sni = get_active_insp_node(ws);
    if (sni < 0 || ws->menu.open || !PtInRect(&ws->r_insp_content, pt)) return false;
    if (PtInRect(&ws->ih.r_insp_tuner_ref, pt)) return true;
    if (!rata_node_fx_def(&ws->app->nodes[sni])) return false;
    for (int i = 0; i < RATA_FX_MAX_PARAMS; ++i) if (PtInRect(&ws->ih.fx_val[i], pt)) return true;
    return false;
}

int render_audio_proc_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
                                       int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    int pt = nd->proc_type;
    wchar_t vbuf[32], vmin[24], vmax[24];
    float comp_gr = 0.0f, lim_gr = 0.0f;
    rata_audio_get_node_dynamics(ws->audio, idx, &comp_gr, &lim_gr);

    ws->ih.r_insp_proc_type = (RECT){ px + 12, y, px + pw - 14, y + 22 };
    wchar_t ty_lbl[48];
    swprintf(ty_lbl, 48, L"Type: %ls \u25BE", wtxt(rata_audio_proc_name(pt)));
    draw_insp_box(ws, th, ws->ih.r_insp_proc_type, ty_lbl, false, mpt);
    y += 30;
    draw_insp_sep(s, th, px, pw, y);
    y += 16;

    if (rata_fx_def(pt)) return render_fx_inspector(ws, th, nd, px, pw, y, mpt);   /* table-driven, analyzers too */

    if (pt == RATA_APROC_TUNER) {
    /* Chromatic Tuner (first raw unprocessed input signal) */
    ws->ih.r_insp_tuner_btn = (RECT){ px + 12, y, px + 114, y + 24 };
    rata_fill_round_rect(s, ws->ih.r_insp_tuner_btn, 5.0f,
                         nd->tuner_on ? th->accent : (PtInRect(&ws->ih.r_insp_tuner_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->tuner_on ? th->accent_hi : th->border, nd->tuner_on ? 0.0f : 0.7f);

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 122, y, px + pw - 14, y + 24 }, nd->tuner_on ? L"Listening to the raw input" : L"Off",
                   th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_tuner_btn, L"Tuner",
                   nd->tuner_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);

    y += 36;
    wchar_t ref_lbl[24];
    char    ref_num[24];
    num_text((double)nd->tuner_ref, 2, ref_num, sizeof(ref_num));
    swprintf(ref_lbl, 24, L"%hs Hz", ref_num);
    ws->ih.r_insp_tuner_ref = (RECT){ px + 120, y, px + 206, y + 22 };
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + 116, y + 22 }, L"Reference A4", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    fx_draw_valbox(ws, th, ws->ih.r_insp_tuner_ref, ref_lbl, th->accent_hi, mpt);

    y += 36;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    }
    if (pt == RATA_APROC_VIBRATO) {
    /* 3) Vibrato (LFO pitch modulation right after Auto-Tune) */
    ws->ih.r_insp_vib_btn         = (RECT){ px + 12, y, px + 104, y + 22 };
    ws->ih.r_insp_vib_trig_btn    = (RECT){ px + 110, y, px + 216, y + 22 };
    ws->ih.r_insp_vib_unit        = (RECT){ px + pw - 104, y, px + pw - 14, y + 22 };
    ws->ih.r_insp_vib_min         = (RECT){ px + 46, y + 27, px + 132, y + 47 };
    ws->ih.r_insp_vib_max         = (RECT){ px + pw - 102, y + 27, px + pw - 14, y + 47 };
    ws->ih.r_insp_vib_rate_slider = (RECT){ px + 56, y + 57, px + pw - 86, y + 69 };
    ws->ih.r_insp_vib_rate_val    = (RECT){ px + pw - 80, y + 53, px + pw - 14, y + 73 };

    rata_fill_round_rect(s, ws->ih.r_insp_vib_btn, 5.0f,
                         nd->vib_on ? th->accent : (PtInRect(&ws->ih.r_insp_vib_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->vib_on ? th->accent_hi : th->border, nd->vib_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->ih.r_insp_vib_trig_btn, 4.0f,
                         nd->vib_trig_on ? th->accent_soft : (PtInRect(&ws->ih.r_insp_vib_trig_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->vib_trig_on ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_vib_unit, 4.0f,
                         PtInRect(&ws->ih.r_insp_vib_unit, mpt) ? th->bg_hover : th->bg_chrome,
                         PtInRect(&ws->ih.r_insp_vib_unit, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_vib_min, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_vib_min, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_vib_max, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_vib_max, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_vib_rate_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_vib_rate_val, mpt) ? th->accent : th->border, 0.8f);

    float vr_cur = (nd->vib_rate_unit == RATA_VIB_BPM) ? nd->vib_rate_bpm : nd->vib_rate_ms;
    float vr_min = 20.0f;
    float vr_max = (nd->vib_rate_unit == RATA_VIB_BPM) ? 300.0f : 5000.0f;
    draw_insp_slider(ws, th, ws->ih.r_insp_vib_rate_slider, logf(fmaxf(vr_cur, vr_min)), logf(vr_min), logf(vr_max),
                     nd->vib_on ? th->accent_hi : th->text_muted);

    wchar_t vib_unit_lbl[24], vib_min_lbl[24], vib_max_lbl[24], vib_rate_lbl[24];
    swprintf(vib_unit_lbl, 24, L"Unit: %ls", (nd->vib_rate_unit == RATA_VIB_BPM) ? L"BPM" : L"ms");
    swprintf(vib_min_lbl,  24, L"%+.2f st", round_half_up_val((double)nd->vib_min_st, 2));
    swprintf(vib_max_lbl,  24, L"%+.2f st", round_half_up_val((double)nd->vib_max_st, 2));
    if (nd->vib_rate_unit == RATA_VIB_BPM) {
        swprintf(vib_rate_lbl, 24, L"%.0f BPM", round_half_up_val((double)nd->vib_rate_bpm, 0));
    } else {
        swprintf(vib_rate_lbl, 24, L"%.0f ms",  round_half_up_val((double)nd->vib_rate_ms, 0));
    }

    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_vib_btn, L"Vibrato",
                   nd->vib_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_vib_trig_btn, nd->vib_trig_on ? L"Trig: Audio" : L"Trig: Always",
                   nd->vib_trig_on ? th->accent_hi : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_vib_unit, vib_unit_lbl,
                   nd->vib_on ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 27, px + 44, y + 47 }, L"Min", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_vib_min, vib_min_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 144, y + 27, px + pw - 106, y + 47 }, L"Max", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_vib_max, vib_max_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 53, px + 52, y + 73 }, L"Rate", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_vib_rate_val, vib_rate_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);

    int after_vib_y = y + 80;
    if (nd->vib_trig_on) {
        ws->ih.r_insp_vib_trig_slider = (RECT){ px + 56, y + 83, px + pw - 86, y + 95 };
        ws->ih.r_insp_vib_trig_val    = (RECT){ px + pw - 80, y + 79, px + pw - 14, y + 99 };
        ws->ih.r_insp_vib_wait_slider = (RECT){ px + 56, y + 109, px + pw - 86, y + 121 };
        ws->ih.r_insp_vib_wait_val    = (RECT){ px + pw - 80, y + 105, px + pw - 14, y + 125 };

        rata_fill_round_rect(s, ws->ih.r_insp_vib_trig_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_vib_trig_val, mpt) ? th->accent : th->border, 0.75f);
        rata_fill_round_rect(s, ws->ih.r_insp_vib_wait_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_vib_wait_val, mpt) ? th->accent : th->border, 0.75f);
        draw_insp_slider(ws, th, ws->ih.r_insp_vib_trig_slider, nd->vib_trig_db, -60.0f, 0.0f,
                         nd->vib_on ? th->accent_hi : th->text_muted);
        draw_insp_slider(ws, th, ws->ih.r_insp_vib_wait_slider, nd->vib_wait_s, 0.05f, 5.0f,
                         nd->vib_on ? th->accent_hi : th->text_muted);

        wchar_t vt_lbl[24], vw_lbl[24];
        swprintf(vt_lbl, 24, L"%.0f dB", nd->vib_trig_db);
        swprintf(vw_lbl, 24, L"%.2f s", nd->vib_wait_s);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 79, px + 52, y + 99 }, L"Thresh", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, ws->ih.r_insp_vib_trig_val, vt_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 12, y + 105, px + 52, y + 125 }, L"Reset", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, ws->ih.r_insp_vib_wait_val, vw_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
        after_vib_y = y + 131;
    } else {
        SetRectEmpty(&ws->ih.r_insp_vib_trig_slider);
        SetRectEmpty(&ws->ih.r_insp_vib_trig_val);
        SetRectEmpty(&ws->ih.r_insp_vib_wait_slider);
        SetRectEmpty(&ws->ih.r_insp_vib_wait_val);
    }

    ws->ih.r_insp_vib_delay_slider = (RECT){ px + 106, after_vib_y + 3, px + pw - 86, after_vib_y + 15 };
    ws->ih.r_insp_vib_delay_val    = (RECT){ px + pw - 80, after_vib_y - 1, px + pw - 14, after_vib_y + 19 };
    rata_fill_round_rect(s, ws->ih.r_insp_vib_delay_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_vib_delay_val, mpt) ? th->accent : th->border, 0.75f);
    draw_insp_slider(ws, th, ws->ih.r_insp_vib_delay_slider, logf(fminf(nd->vib_delay_ms, 20.0f)), logf(0.5f), logf(20.0f),
                     nd->vib_on ? th->accent_hi : th->text_muted);
    wchar_t vd_lbl[24];
    swprintf(vd_lbl, 24, L"%.2f ms", (double)nd->vib_delay_ms);
    rata_draw_text(s->hdc, (RECT){ px + 12, after_vib_y - 1, px + 100, after_vib_y + 19 }, L"Output Delay", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_vib_delay_val, vd_lbl, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    after_vib_y += 26;

    y = render_insp_mix_row(ws, th, px, pw, after_vib_y, nd->vib_on, nd->vib_mix, &ws->ih.r_insp_vib_mix_slider, &ws->ih.r_insp_vib_mix_val, mpt) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    }
    if (pt == RATA_APROC_EQ) {
    /* 4) Corrective EQ */
    y = render_eq_section(ws, th, px, pw, y, 0, L"EQ", &nd->eq) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    }
    if (pt == RATA_APROC_COMPRESSOR) {
    /* 5) Compressor */
    ws->ih.r_insp_comp_btn           = (RECT){ px + 12, y, px + 124, y + 22 };
    ws->ih.r_insp_comp_thresh_slider = (RECT){ px + 70, y + 31, px + pw - 74, y + 43 };
    ws->ih.r_insp_comp_thresh_val    = (RECT){ px + pw - 68, y + 27, px + pw - 14, y + 47 };
    ws->ih.r_insp_comp_ratio_slider  = (RECT){ px + 70, y + 55, px + pw - 74, y + 67 };
    ws->ih.r_insp_comp_ratio_val     = (RECT){ px + pw - 68, y + 51, px + pw - 14, y + 71 };
    ws->ih.r_insp_comp_att_val       = (RECT){ px + 58, y + 75, px + 148, y + 95 };
    ws->ih.r_insp_comp_rel_val       = (RECT){ px + pw - 104, y + 75, px + pw - 14, y + 95 };
    ws->ih.r_insp_comp_makeup_slider = (RECT){ px + 70, y + 103, px + pw - 74, y + 115 };
    ws->ih.r_insp_comp_makeup_val    = (RECT){ px + pw - 68, y + 99, px + pw - 14, y + 119 };

    rata_fill_round_rect(s, ws->ih.r_insp_comp_btn, 5.0f,
                         nd->comp_on ? th->accent : (PtInRect(&ws->ih.r_insp_comp_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->comp_on ? th->accent_hi : th->border, nd->comp_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->ih.r_insp_comp_thresh_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_comp_thresh_val, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_comp_ratio_val,  4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_comp_ratio_val,  mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_comp_att_val,    4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_comp_att_val,    mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_comp_rel_val,    4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_comp_rel_val,    mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_comp_makeup_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_comp_makeup_val, mpt) ? th->accent : th->border, 0.75f);

    COLORREF ccol = nd->comp_on ? th->accent_hi : th->text_muted;
    draw_insp_slider(ws, th, ws->ih.r_insp_comp_thresh_slider, nd->comp_thresh_db, -60.0f, 0.0f,  ccol);
    draw_insp_slider(ws, th, ws->ih.r_insp_comp_ratio_slider,  nd->comp_ratio,      1.0f, 20.0f, ccol);
    draw_insp_slider(ws, th, ws->ih.r_insp_comp_makeup_slider, nd->comp_makeup_db, -12.0f, 24.0f, ccol);

    wchar_t gr_buf[32], th_s[24], ra_s[24], at_s[24], rl_s[24], mk_s[24];
    swprintf(gr_buf, 32, L"GR: %.1f dB", comp_gr);
    swprintf(th_s, 24, L"%.1f dB", nd->comp_thresh_db);
    swprintf(ra_s, 24, L"%.1f:1",  nd->comp_ratio);
    swprintf(at_s, 24, L"%.1f ms", nd->comp_attack_ms);
    swprintf(rl_s, 24, L"%.0f ms", nd->comp_release_ms);
    swprintf(mk_s, 24, L"%+.1f dB", nd->comp_makeup_db);

    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_comp_btn, L"Compressor",
                   nd->comp_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 132, y, px + pw - 14, y + 22 }, gr_buf,
                   (nd->comp_on && comp_gr < -0.2f) ? th->accent_hi : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 27, px + 66, y + 47 },  L"Thresh", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 51, px + 66, y + 71 },  L"Ratio",  th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 75, px + 56, y + 95 },  L"Attack", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 156, y + 75, px + pw - 108, y + 95 }, L"Release", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 99, px + 66, y + 119 }, L"Makeup", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_comp_thresh_val, th_s, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_comp_ratio_val,  ra_s, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_comp_att_val,    at_s, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_comp_rel_val,    rl_s, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_comp_makeup_val, mk_s, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);

    y = render_insp_mix_row(ws, th, px, pw, y + 123, nd->comp_on, nd->comp_mix, &ws->ih.r_insp_comp_mix_slider, &ws->ih.r_insp_comp_mix_val, mpt) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    }
    if (pt == RATA_APROC_LIMITER) {
    /* 7) Limiter */
    ws->ih.r_insp_lim_btn         = (RECT){ px + 12, y, px + 114, y + 22 };
    ws->ih.r_insp_lim_ceil_slider = (RECT){ px + 70, y + 31, px + pw - 74, y + 43 };
    ws->ih.r_insp_lim_ceil_val    = (RECT){ px + pw - 68, y + 27, px + pw - 14, y + 47 };
    ws->ih.r_insp_lim_rel_val     = (RECT){ px + 88, y + 51, px + 180, y + 71 };

    rata_fill_round_rect(s, ws->ih.r_insp_lim_btn, 5.0f,
                         nd->lim_on ? th->accent : (PtInRect(&ws->ih.r_insp_lim_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->lim_on ? th->accent_hi : th->border, nd->lim_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->ih.r_insp_lim_ceil_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_lim_ceil_val, mpt) ? th->accent : th->border, 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_lim_rel_val,  4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_lim_rel_val,  mpt) ? th->accent : th->border, 0.75f);
    draw_insp_slider(ws, th, ws->ih.r_insp_lim_ceil_slider, nd->lim_ceiling_db, -24.0f, 0.0f,
                     nd->lim_on ? th->accent_hi : th->text_muted);

    wchar_t lim_gr_buf[32], lceil_s[24], lrel_s[24];
    swprintf(lim_gr_buf, 32, L"GR: %.1f dB", lim_gr);
    swprintf(lceil_s, 24, L"%.1f dB", nd->lim_ceiling_db);
    swprintf(lrel_s,  24, L"%.0f ms", nd->lim_release_ms);

    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_lim_btn, L"Limiter",
                   nd->lim_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 124, y, px + pw - 14, y + 22 }, lim_gr_buf,
                   (nd->lim_on && lim_gr < -0.2f) ? th->danger : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 27, px + 66, y + 47 }, L"Ceiling", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 51, px + 84, y + 71 }, L"Release", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_lim_ceil_val, lceil_s, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_lim_rel_val,  lrel_s,  th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);

    y = render_insp_mix_row(ws, th, px, pw, y + 75, nd->lim_on, nd->lim_mix, &ws->ih.r_insp_lim_mix_slider, &ws->ih.r_insp_lim_mix_val, mpt) + 21;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    }
    if (pt == RATA_APROC_NORMALIZE) {
    /* 8) Normalize */
    ws->ih.r_insp_norm_btn    = (RECT){ px + 12, y, px + 114, y + 22 };
    ws->ih.r_insp_norm_val    = (RECT){ px + pw - 88, y + 1, px + pw - 14, y + 21 };
    ws->ih.r_insp_norm_slider = (RECT){ px + 12, y + 26, px + pw - 14, y + 38 };
    ws->ih.r_insp_norm_min    = (RECT){ px + 12, y + 42, px + 68, y + 60 };
    ws->ih.r_insp_norm_max    = (RECT){ px + pw - 70, y + 42, px + pw - 14, y + 60 };

    rata_fill_round_rect(s, ws->ih.r_insp_norm_btn, 5.0f,
                         nd->norm_on ? th->accent : (PtInRect(&ws->ih.r_insp_norm_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->norm_on ? th->accent_hi : th->border, nd->norm_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->ih.r_insp_norm_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_norm_val, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, ws->ih.r_insp_norm_min, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_norm_min, mpt) ? th->accent : th->border, 0.7f);
    rata_fill_round_rect(s, ws->ih.r_insp_norm_max, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_norm_max, mpt) ? th->accent : th->border, 0.7f);
    draw_insp_slider(ws, th, ws->ih.r_insp_norm_slider, nd->norm_target_db, nd->norm_min_db, nd->norm_max_db,
                     nd->norm_on ? th->accent_hi : th->text_muted);

    swprintf(vbuf, 32, L"%+.1f dB", nd->norm_target_db);
    swprintf(vmin, 24, L"%.0f dB", nd->norm_min_db);
    swprintf(vmax, 24, L"%+.0f dB", nd->norm_max_db);
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_norm_btn, L"Normalize",
                   nd->norm_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_norm_val, vbuf, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_norm_min, vmin, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_norm_max, vmax, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);

    y += 82;
    draw_insp_sep(s, th, px, pw, y);
    y += 22;

    }
    if (pt == RATA_APROC_GAIN) {
    /* Gain */
    ws->ih.r_insp_gain_btn    = (RECT){ px + 12, y, px + 114, y + 22 };
    ws->ih.r_insp_gain_val    = (RECT){ px + pw - 88, y + 1, px + pw - 14, y + 21 };
    ws->ih.r_insp_gain_slider = (RECT){ px + 12, y + 26, px + pw - 14, y + 38 };
    ws->ih.r_insp_gain_min    = (RECT){ px + 12, y + 42, px + 68, y + 60 };
    ws->ih.r_insp_gain_max    = (RECT){ px + pw - 70, y + 42, px + pw - 14, y + 60 };

    rata_fill_round_rect(s, ws->ih.r_insp_gain_btn, 5.0f,
                         nd->gain_on ? th->accent : (PtInRect(&ws->ih.r_insp_gain_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->gain_on ? th->accent_hi : th->border, nd->gain_on ? 0.0f : 0.7f);
    rata_fill_round_rect(s, ws->ih.r_insp_gain_val, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_gain_val, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, ws->ih.r_insp_gain_min, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_gain_min, mpt) ? th->accent : th->border, 0.7f);
    rata_fill_round_rect(s, ws->ih.r_insp_gain_max, 4.0f, th->bg_chrome, PtInRect(&ws->ih.r_insp_gain_max, mpt) ? th->accent : th->border, 0.7f);
    draw_insp_slider(ws, th, ws->ih.r_insp_gain_slider, nd->gain_db, nd->gain_min_db, nd->gain_max_db,
                     nd->gain_on ? th->accent : th->text_muted);

    swprintf(vbuf, 32, L"%+.1f dB", nd->gain_db);
    swprintf(vmin, 24, L"%.0f dB", nd->gain_min_db);
    swprintf(vmax, 24, L"%+.0f dB", nd->gain_max_db);
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_gain_btn, L"Gain",
                   nd->gain_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_gain_val, vbuf, th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_gain_min, vmin, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_gain_max, vmax, th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);

    y += 76;
    }
    return y;
}

uint32_t s_clip_seen[RATA_MAX_NODES][2];
