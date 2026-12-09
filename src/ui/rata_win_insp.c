/* The inspector of a node: media, encoder, export, stream, levels, network, voice, buses, mute keys. */
#include "ui/rata_win.h"

/* Screen rotation dial: the absolute angle under the mouse, drawn to the 45 degree marks
   within 2 degrees; Shift steps by 15 degrees */
void scr_rot_drag(RataWinState* ws, int sni, POINT pt) {
    RataNode* nd = &ws->app->nodes[sni];
    RECT dr = ws->ih.r_insp_scr_rot_dial;
    float cx = (float)(dr.left + dr.right) * 0.5f, cy = (float)(dr.top + dr.bottom) * 0.5f;
    if (fabsf((float)pt.x - cx) < 2.0f && fabsf((float)pt.y - cy) < 2.0f) return;
    float a = atan2f((float)pt.x - cx, -((float)pt.y - cy)) * 180.0f / 3.14159265f;
    if (GetKeyState(VK_SHIFT) & 0x8000) {
        a = roundf(a / 15.0f) * 15.0f;
    } else {
        float m = roundf(a / 45.0f) * 45.0f;
        a = (fabsf(a - m) <= 2.0f) ? m : roundf(a * 10.0f) / 10.0f;
    }
    if (a <= -180.0f) a += 360.0f;
    if (a > 180.0f) a -= 360.0f;
    if (fabsf(a - nd->scr_rotate) < 0.01f) return;
    nd->scr_rotate = a;
    sync_screen_node_preview_and_layouts(ws->app, sni);
}
static void insp_hint(RataWinState* ws, const RataTheme* th, int px, int pw, int y, const wchar_t* txt, COLORREF col);

static int insp_media(RataWinState* ws, const RataTheme* th, const RataNode* nd, int px, int pw, int y, POINT mpt) {
    RataSurface*  s = &ws->surf;
    RataMediaInfo in;
    RataMediaNow  now;
    wchar_t t[200], a[24], b[24];
    const bool ok = media_state(nd, &in, &now);
    const wchar_t* bn = wcsrchr(nd->dev_id, L'\\');
    swprintf(t, 200, L"%.190ls", bn ? bn + 1 : nd->dev_id + 4);
    ws->ih.r_insp_med_file = (RECT){ px + 12, y, px + pw - 14, y + 24 };
    draw_insp_box(ws, th, ws->ih.r_insp_med_file, t, false, mpt);
    y += 30;
    if (!ok) {
        insp_hint(ws, th, px, pw, y, L"The file cannot be read now", th->danger);
        return y + 24;
    }
    if (nd->kind == RATA_NODE_SCREEN)
        swprintf(t, 200, L"%hs \u00B7 %u \u00D7 %u \u00B7 %.2f fps \u00B7 %u-bit%ls", in.vcodec, in.w, in.h, in.fps_den ? (double)in.fps_num / (double)in.fps_den : 0.0, (unsigned)in.vbits,
                 in.trans == 1u ? L" \u00B7 HDR (PQ)" : in.trans == 2u ? L" \u00B7 HDR (HLG)" : L"");
    else if (in.bits) swprintf(t, 200, L"%hs \u00B7 %.1f kHz \u00B7 %u-bit%ls \u00B7 %u channel%ls", in.acodec, (double)in.sr * 0.001, in.bits, in.is_float ? L" float" : L"", in.ch, in.ch == 1u ? L"" : L"s");
    else              swprintf(t, 200, L"%hs \u00B7 %.1f kHz \u00B7 %u channel%ls", in.acodec, (double)in.sr * 0.001, in.ch, in.ch == 1u ? L"" : L"s");
    insp_hint(ws, th, px, pw, y, t, th->text_muted);
    y += 24;

    /* Its time: the part that is played, where it is, and the two marks below */
    const RECT r = { px + 18, y, px + pw - 20, y + 34 };
    const double k = (double)(r.right - r.left) / (in.dur > 0.0 ? in.dur : 1.0);
    const int x0 = r.left + (int)(nd->med_in * k), x1 = nd->med_out > 0.0f ? r.left + (int)(nd->med_out * k) : r.right;
    const double pos = ws->insp_drag_slider == 35 ? (double)nd->med.seek : now.pos;
    const int xp = r.left + (int)(pos * k);
    ws->ih.r_insp_med_bar = r;
    ws->ih.med_dur = in.dur;
    rata_fill_round_rect(s, (RECT){ r.left, y, r.right, y + 22 }, 3.0f, th->bg_chrome, th->border, 0.7f);
    rata_fill_rect(s, (RECT){ x0, y + 1, x1, y + 21 }, th->accent_soft, 1.0f);
    if (xp > x0) rata_fill_rect(s, (RECT){ x0, y + 1, xp < x1 ? xp : x1, y + 21 }, th->accent, 0.45f);
    rata_fill_rect(s, (RECT){ xp - 1, y - 2, xp + 1, y + 24 }, th->text, 1.0f);
    for (int m = 0; m < 2; ++m) {
        const int  x = m ? x1 : x0;
        const bool hot = ws->insp_drag_slider == 36 + m || (ws->insp_drag_slider == 0 && abs(mpt.x - x) <= 7 && mpt.y > y + 22 && mpt.y < r.bottom);
        const RECT h = { m ? x - 2 : x - 5, y + 23, m ? x + 6 : x + 3, y + 34 };
        rata_fill_round_rect(s, h, 2.0f, hot ? th->accent_hi : th->accent, th->accent, 0.0f);
    }
    GdiFlush();
    if (PtInRect(&(RECT){ r.left, y, r.right, y + 22 }, mpt) && ws->insp_drag_slider == 0) {
        media_time((double)(mpt.x - r.left) / k, a);
        rata_draw_text(s->hdc, (RECT){ r.left + 6, y, r.right - 6, y + 22 }, a, th->text_soft, ws->f_sm, (mpt.x - r.left) * 2 < r.right - r.left ? DT_RIGHT | DT_VCENTER : DT_LEFT | DT_VCENTER);
    }
    y += 38;
    media_time(pos, a);
    media_time(in.dur, b);
    swprintf(t, 200, L"%ls / %ls", a, b);
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 18 }, t, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    if (nd->med_in > 0.0f || nd->med_out > 0.0f) {
        media_time(now.from, a);
        media_time(now.to, b);
        swprintf(t, 200, L"From %ls to %ls", a, b);
        rata_draw_text(s->hdc, (RECT){ px + 130, y, px + pw - 14, y + 18 }, t, th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    }
    y += 24;
    const wchar_t* const kB[6] = { L"To start", now.playing ? L"Pause" : L"Play", L"Loop", L"Start here", L"End here", L"Whole file" };
    for (int i = 0; i < 6; ++i) {
        const int w = pw - 26 + 4, c = i % 3, yy = y + i / 3 * 26;
        ws->ih.r_insp_med[i] = (RECT){ px + 12 + w * c / 3, yy, px + 12 + w * (c + 1) / 3 - 4, yy + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_med[i], kB[i], i == 1 ? now.playing : i == 2 ? !nd->med_once : false, mpt);
    }
    return y + 60;
}

static int render_screen_only_inspector(RataWinState* ws, const RataTheme* th, const RataNode* nd,
                                        int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    RataNode dim_nd = *nd;
    dim_nd.scr_aspect = RATA_ASP_SOURCE;
    uint32_t pvw = 1920u, pvh = 1080u;
    rata_screen_resolve_dims(&dim_nd, &pvw, &pvh);       /* as delivered (turned) */
    dim_nd.scr_rotate = 0.0f;
    uint32_t rw = 1920u, rh = 1080u;
    rata_screen_resolve_dims(&dim_nd, &rw, &rh);         /* the Focus Area is picked on the unturned source */

    draw_preview_widget(ws, th, px, pw, y, false, pvw, pvh);
    y += 184;

    bool is_cam = (wcsncmp(nd->dev_id, L"CAM:", 4) == 0);
    if (rata_screen_is_drawn(nd->dev_id)) {
        wchar_t  t[300];
        uint32_t iw = 0, ih = 0;
        bool     txt = wcsncmp(nd->dev_id, L"TXT:", 4) == 0, img = wcsncmp(nd->dev_id, L"IMG:", 4) == 0;
        bool     ok  = rata_screen_drawn_size(nd, &iw, &ih);
        if (img || txt) {
            const wchar_t* bn = wcsrchr(nd->dev_id, L'\\');
            swprintf(t, 300, L"%ls", txt ? src_text(nd) : bn ? bn + 1 : nd->dev_id + 4);
            ws->ih.r_insp_src = (RECT){ px + 12, y, px + pw - 14, y + 24 };
            draw_insp_box(ws, th, ws->ih.r_insp_src, t, false, mpt);
            y += 30;
        }
        if (txt) {
            wchar_t font[LF_FACESIZE];
            src_text_font(nd, font);
            swprintf(t, 300, L"Font: %ls", font);
            ws->ih.r_insp_src_font = (RECT){ px + 12, y, px + pw - 14, y + 22 };
            draw_insp_box(ws, th, ws->ih.r_insp_src_font, t, false, mpt);
            y += 28;
        }
        if (ok) swprintf(t, 300, L"%u \u00D7 %u pixels", iw, ih);
        else    swprintf(t, 300, L"The file cannot be read");
        insp_hint(ws, th, px, pw, y, t, ok ? th->text_muted : th->danger);
        y -= 4;
    } else if (rata_node_is_media(nd)) {
        y = insp_media(ws, th, nd, px, pw, y, mpt) - 28;
    } else if (!is_cam) {
        ws->ih.r_insp_scr_cursor = (RECT){ px + 12, y, px + 122, y + 22 };
        rata_fill_round_rect(s, ws->ih.r_insp_scr_cursor, 4.0f,
                             nd->scr_cursor ? th->accent_soft : (PtInRect(&ws->ih.r_insp_scr_cursor, mpt) ? th->bg_hover : th->bg_chrome),
                             nd->scr_cursor ? th->accent : th->border, 0.75f);
        GdiFlush();
        rata_draw_text(s->hdc, ws->ih.r_insp_scr_cursor, nd->scr_cursor ? L"Cursor: On" : L"Cursor: Off",
                       nd->scr_cursor ? th->accent_hi : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ px + 128, y, px + pw - 14, y + 22 }, L"Focus Area",
                       th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    } else {
        SetRectEmpty(&ws->ih.r_insp_scr_cursor);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 22 }, L"Camera Source \u00B7 Focus Area",
                       th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    }
    y += 28;

    /* What the source itself can be set to */
    if (is_cam) {
        wchar_t info[3][160];
        if (rata_screen_cam_info(nd->dev_id, info)) {
            for (int k = 0; k < 3; ++k) {
                if (!info[k][0]) continue;
                GdiFlush();
                int h = rata_measure_text_wrap(s->hdc, info[k], ws->f_sm, pw - 26);
                rata_draw_text_wrap(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + h }, info[k], k ? th->text_muted : th->text_soft, ws->f_sm);
                y += h + 3;
            }
        } else {
            insp_hint(ws, th, px, pw, y, L"The camera tells its modes once it is running", th->text_muted);
            y += 20;
        }
    }
    if (rata_node_fx_def(nd)) y = render_fx_inspector(ws, th, nd, px, pw, y, mpt);

    /* Orientation: free rotation on a dial (quarter turns are exact, other angles zoom in just
       enough to stay covered), quick angles and mirrors */
    {
        rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
        y += 10;
        bool turned = fabsf(nd->scr_rotate) > 0.005f || nd->scr_flip_h || nd->scr_flip_v;
        ws->ih.r_insp_scr_orient_reset = (RECT){ px + pw - 62, y, px + pw - 14, y + 20 };
        bool rh_ = PtInRect(&ws->ih.r_insp_scr_orient_reset, mpt);
        rata_fill_round_rect(s, ws->ih.r_insp_scr_orient_reset, 4.0f, rh_ ? th->bg_hover : th->bg_chrome,
                             rh_ ? th->accent : th->border, 0.7f);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 68, y + 20 }, L"Orientation", th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, ws->ih.r_insp_scr_orient_reset, L"Reset", turned ? th->text_soft : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        y += 26;

        const float R = 28.0f;
        float cx = (float)(px + pw - 14) - R - 8.0f, cy = (float)y + R + 6.0f;
        RECT dr = { (int)(cx - R - 5.0f), (int)(cy - R - 5.0f), (int)(cx + R + 6.0f), (int)(cy + R + 6.0f) };
        ws->ih.r_insp_scr_rot_dial = dr;
        bool hov = PtInRect(&dr, mpt) || ws->insp_drag_slider == 28;
        COLORREF col = th->accent;
        rata_draw_circle_aa(s, cx, cy, R, hov ? th->border_strong : th->border, 1.0f);
        rata_draw_circle_aa(s, cx, cy, R - 1.3f, th->bg_canvas, 1.0f);
        fx_arc(s, cx, cy, R - 5.0f, -180.0f, 180.0f, 2.0f, th->border, 0.9f);
        if (fabsf(nd->scr_rotate) > 0.05f) fx_arc(s, cx, cy, R - 5.0f, 0.0f, nd->scr_rotate, 3.0f, col, 0.95f);
        for (int t = 0; t < 360; t += 45) {
            float x0, y0, x1, y1;
            fx_dial_pt(cx, cy, R - 1.5f, (float)t, &x0, &y0);
            fx_dial_pt(cx, cy, R + 3.0f, (float)t, &x1, &y1);
            rata_draw_line_aa(s, x0, y0, x1, y1, 1.0f, th->text_muted, (t % 90) ? 0.5f : 0.9f);
        }
        float ex, ey;
        fx_dial_pt(cx, cy, R - 10.0f, nd->scr_rotate, &ex, &ey);
        rata_draw_line_aa(s, cx, cy, ex, ey, 2.5f, hov ? th->text : col, 1.0f);
        rata_draw_circle_aa(s, cx, cy, 3.5f, hov ? th->text : col, 1.0f);
        rata_draw_circle_aa(s, ex, ey, 3.5f, hov ? th->text : col, 1.0f);

        int lx = px + 12, rx = dr.left - 10;
        if (rx - lx < 150) rx = lx + 150;
        /* quick angles */
        static const float kPre[4] = { -90.0f, 0.0f, 90.0f, 180.0f };
        static const wchar_t* const kPreLbl[4] = { L"-90\u00B0", L"0\u00B0", L"90\u00B0", L"180\u00B0" };
        int bw = (rx - lx - 12) / 4;
        for (int b = 0; b < 4; ++b) {
            RECT br = { lx + b * (bw + 4), y + 24, (b == 3) ? rx : lx + b * (bw + 4) + bw, y + 44 };
            ws->ih.r_insp_scr_rot_pre[b] = br;
            bool on = fabsf(nd->scr_rotate - kPre[b]) < 0.05f || (b == 3 && fabsf(nd->scr_rotate + 180.0f) < 0.05f);
            rata_fill_round_rect(s, br, 4.0f, on ? th->accent_soft : (PtInRect(&br, mpt) ? th->bg_hover : th->bg_chrome),
                                 on ? th->accent : th->border, 0.75f);
        }
        /* mirrors */
        int hw = (rx - lx - 4) / 2;
        ws->ih.r_insp_scr_flip_h = (RECT){ lx, y + 48, lx + hw, y + 68 };
        ws->ih.r_insp_scr_flip_v = (RECT){ lx + hw + 4, y + 48, rx, y + 68 };
        rata_fill_round_rect(s, ws->ih.r_insp_scr_flip_h, 4.0f,
                             nd->scr_flip_h ? th->accent_soft : (PtInRect(&ws->ih.r_insp_scr_flip_h, mpt) ? th->bg_hover : th->bg_chrome),
                             nd->scr_flip_h ? th->accent : th->border, 0.75f);
        rata_fill_round_rect(s, ws->ih.r_insp_scr_flip_v, 4.0f,
                             nd->scr_flip_v ? th->accent_soft : (PtInRect(&ws->ih.r_insp_scr_flip_v, mpt) ? th->bg_hover : th->bg_chrome),
                             nd->scr_flip_v ? th->accent : th->border, 0.75f);
        GdiFlush();
        wchar_t rv[48];
        swprintf(rv, 48, L"Rotation  %.1f\u00B0", nd->scr_rotate);
        rata_draw_text(s->hdc, (RECT){ lx, y, rx, y + 20 }, rv, th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
        for (int b = 0; b < 4; ++b) {
            bool on = fabsf(nd->scr_rotate - kPre[b]) < 0.05f || (b == 3 && fabsf(nd->scr_rotate + 180.0f) < 0.05f);
            rata_draw_text(s->hdc, ws->ih.r_insp_scr_rot_pre[b], kPreLbl[b], on ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        }
        rata_draw_text(s->hdc, ws->ih.r_insp_scr_flip_h, L"\u21C4 Mirror", nd->scr_flip_h ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, ws->ih.r_insp_scr_flip_v, L"\u21C5 Flip", nd->scr_flip_v ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        y = ((dr.bottom > y + 68) ? dr.bottom : y + 68) + 4;
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 16 },
                       L"Drag the dial (Shift: 15\u00B0 steps), wheel: 1\u00B0 (Shift: 0.1\u00B0)",
                       th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 24;
    }

    /* 1) Focus Area Placement Editor (dot-matrix minimap within Screen bounds; never alters Layout size) */
    rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
    y += 10;
    ws->ih.r_insp_scr_crop_reset = (RECT){ px + pw - 62, y, px + pw - 14, y + 20 };
    rata_fill_round_rect(s, ws->ih.r_insp_scr_crop_reset, 4.0f,
                         PtInRect(&ws->ih.r_insp_scr_crop_reset, mpt) ? th->bg_hover : th->bg_chrome,
                         PtInRect(&ws->ih.r_insp_scr_crop_reset, mpt) ? th->accent : th->border, 0.7f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 68, y + 20 }, L"Focus Area", th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_scr_crop_reset, L"Reset", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    y += 24;

    /* Helper Ratio profile dropdown + Lock AR */
    ws->ih.r_insp_scr_crop_aspect  = (RECT){ px + 12, y, px + pw - 96, y + 20 };
    ws->ih.r_insp_scr_crop_lock_ar = (RECT){ px + pw - 92, y, px + pw - 14, y + 20 };
    rata_fill_round_rect(s, ws->ih.r_insp_scr_crop_aspect, 4.0f,
                         PtInRect(&ws->ih.r_insp_scr_crop_aspect, mpt) ? th->bg_hover : th->bg_chrome,
                         PtInRect(&ws->ih.r_insp_scr_crop_aspect, mpt) ? th->accent : th->border, 0.7f);
    rata_fill_round_rect(s, ws->ih.r_insp_scr_crop_lock_ar, 4.0f,
                         nd->scr_crop_lock_ar ? th->accent_soft : (PtInRect(&ws->ih.r_insp_scr_crop_lock_ar, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->scr_crop_lock_ar ? th->accent : th->border, 0.75f);

    static const wchar_t* const kCropAspLbl[RATA_ASP_COUNT] = {
        L"Src", L"16:9", L"16:10", L"4:3", L"21:9", L"9:16", L"1:1", L"Free"
    };
    int cai = (nd->scr_crop_aspect >= 0 && nd->scr_crop_aspect < RATA_ASP_COUNT) ? (int)nd->scr_crop_aspect : RATA_ASP_FREE;
    wchar_t ca_lbl[28];
    swprintf(ca_lbl, 28, L"Ratio:%ls \u25BE", kCropAspLbl[cai]);
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_scr_crop_aspect,  ca_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_scr_crop_lock_ar, L"Lock AR",
                   nd->scr_crop_lock_ar ? th->accent_hi : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    y += 24;

    /* Alignment shortcuts: Center, Left, Right, Top, Bottom */
    {
        int aw_tot = pw - 26;
        int ab_w   = (aw_tot - 16) / 5;
        int ax     = px + 12;
        RECT* ab_ptrs[5] = { &ws->ih.r_insp_scr_crop_center, &ws->ih.r_insp_scr_crop_left, &ws->ih.r_insp_scr_crop_right,
                             &ws->ih.r_insp_scr_crop_top,    &ws->ih.r_insp_scr_crop_bottom };
        const wchar_t* ab_lbls[5] = { L"Center", L"Left", L"Right", L"Top", L"Bottom" };
        for (int b = 0; b < 5; ++b) {
            int bx1 = (b == 4) ? (px + pw - 14) : (ax + ab_w);
            *ab_ptrs[b] = (RECT){ ax, y, bx1, y + 20 };
            rata_fill_round_rect(s, *ab_ptrs[b], 4.0f,
                                 PtInRect(ab_ptrs[b], mpt) ? th->bg_hover : th->bg_chrome,
                                 PtInRect(ab_ptrs[b], mpt) ? th->accent : th->border, 0.7f);
            ax = bx1 + 4;
        }
        GdiFlush();
        for (int b = 0; b < 5; ++b) {
            rata_draw_text(s->hdc, *ab_ptrs[b], ab_lbls[b], th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        }
    }
    y += 24;

    int mm_w = pw - 26;
    int mm_h = 136;
    double src_ar = (double)rw / (double)(rh ? rh : 1080u);
    int max_fw = mm_w - 28;
    int max_fh = mm_h - 18;
    int fw = max_fw, fh = (int)llround((double)max_fw / src_ar);
    if (fh > max_fh) { fh = max_fh; fw = (int)llround((double)max_fh * src_ar); }
    if (fw < 40) fw = 40;
    if (fh < 32) fh = 32;

    RECT mm = { px + 12, y, px + 12 + mm_w, y + mm_h };
    ws->ih.r_insp_scr_crop_mm = mm;
    rata_fill_round_rect(s, mm, 6.0f, th->bg_canvas, th->border_strong, 0.9f);

    int fx0 = mm.left + (mm_w - fw) / 2;
    int fy0 = mm.top  + (mm_h - fh) / 2;
    RECT fr = { fx0, fy0, fx0 + fw, fy0 + fh };
    ws->ih.r_insp_scr_crop_frame = fr;

    RECT mm_clip = mm;
    if (mm_clip.top    < ws->r_insp_content.top)    mm_clip.top    = ws->r_insp_content.top;
    if (mm_clip.bottom > ws->r_insp_content.bottom) mm_clip.bottom = ws->r_insp_content.bottom;
    if (mm_clip.left   < ws->r_insp_content.left)   mm_clip.left   = ws->r_insp_content.left;
    if (mm_clip.right  > ws->r_insp_content.right)  mm_clip.right  = ws->r_insp_content.right;
    if (mm_clip.bottom > mm_clip.top && mm_clip.right > mm_clip.left) {
        rata_surface_set_clip(s, mm_clip);
        draw_minimap_dot_grid(s, mm, th);
        rata_fill_round_rect(s, fr, 2.0f, th->bg_surface, th->border_strong, 0.55f);

        float cx_n = nd->scr_crop_x, cy_n = nd->scr_crop_y;
        float cw_n = (nd->scr_crop_w >= 0.04f) ? nd->scr_crop_w : 1.0f;
        float ch_n = (nd->scr_crop_h >= 0.04f) ? nd->scr_crop_h : 1.0f;
        if (cx_n < 0.0f) cx_n = 0.0f;
        if (cy_n < 0.0f) cy_n = 0.0f;
        if (cx_n + cw_n > 1.0f) cw_n = 1.0f - cx_n;
        if (cy_n + ch_n > 1.0f) ch_n = 1.0f - cy_n;

        int bx0 = fx0 + (int)llround((double)cx_n * (double)fw);
        int by0 = fy0 + (int)llround((double)cy_n * (double)fh);
        int bw  = (int)llround((double)cw_n * (double)fw);
        int bh  = (int)llround((double)ch_n * (double)fh);
        if (bw < 8) bw = 8;
        if (bh < 8) bh = 8;
        RECT br = { bx0, by0, bx0 + bw, by0 + bh };
        ws->ih.r_insp_scr_crop_box = br;

        COLORREF box_col = RGB(244, 63, 94);
        rata_fill_rect(s, br, box_col, 0.28f);
        rata_fill_rect(s, (RECT){ br.left, br.top, br.right, br.top + 2 }, box_col, 0.95f);
        rata_fill_rect(s, (RECT){ br.left, br.bottom - 2, br.right, br.bottom }, box_col, 0.95f);
        rata_fill_rect(s, (RECT){ br.left, br.top, br.left + 2, br.bottom }, box_col, 0.95f);
        rata_fill_rect(s, (RECT){ br.right - 2, br.top, br.right, br.bottom }, box_col, 0.95f);

        const int hr = 5;
        ws->ih.r_insp_scr_crop_tl = (RECT){ br.left - hr,  br.top - hr,    br.left + hr,  br.top + hr };
        ws->ih.r_insp_scr_crop_tr = (RECT){ br.right - hr, br.top - hr,    br.right + hr, br.top + hr };
        ws->ih.r_insp_scr_crop_bl = (RECT){ br.left - hr,  br.bottom - hr, br.left + hr,  br.bottom + hr };
        ws->ih.r_insp_scr_crop_br = (RECT){ br.right - hr, br.bottom - hr, br.right + hr, br.bottom + hr };
        rata_draw_circle_aa(s, (float)br.left,  (float)br.top,    3.8f, box_col, 1.0f);
        rata_draw_circle_aa(s, (float)br.right, (float)br.top,    3.8f, box_col, 1.0f);
        rata_draw_circle_aa(s, (float)br.left,  (float)br.bottom, 3.8f, box_col, 1.0f);
        rata_draw_circle_aa(s, (float)br.right, (float)br.bottom, 3.8f, box_col, 1.0f);
        rata_surface_set_clip(s, ws->r_insp_content);
    }
    y += mm_h + 4;

    wchar_t fc_lbl[64];
    swprintf(fc_lbl, 64, L"Focus: %.0f%%, %.0f%%  \u00B7  Area: %.0f%% \u00D7 %.0f%%",
             nd->scr_crop_x * 100.0f, nd->scr_crop_y * 100.0f,
             nd->scr_crop_w * 100.0f, nd->scr_crop_h * 100.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 16 }, fc_lbl, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    y += 24;

    return y;
}

static int render_video_proc_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
                                       int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    uint32_t rw = 1920u, rh = 1080u;
    rata_screen_resolve_dims(nd, &rw, &rh);
    draw_preview_widget(ws, th, px, pw, y, false, rw, rh);
    y += 184;

    ws->ih.r_insp_vp_type = (RECT){ px + 12, y, px + pw - 14, y + 22 };
    rata_fill_round_rect(s, ws->ih.r_insp_vp_type, 4.0f,
                         PtInRect(&ws->ih.r_insp_vp_type, mpt) ? th->bg_hover : th->bg_chrome,
                         PtInRect(&ws->ih.r_insp_vp_type, mpt) ? th->accent : th->border, 0.75f);
    wchar_t ty_lbl[48];
    swprintf(ty_lbl, 48, L"Type: %ls \u25BE", wtxt(rata_video_proc_name(nd->proc_type)));
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_vp_type, ty_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    y += 30;
    (void)idx;

    if (nd->proc_type == RATA_VPROC_COLOR) {
        const wchar_t* bn = wcsrchr(nd->vc_lut_path, L'\\');
        bool    has = nd->vc_lut_path[0] != 0;
        wchar_t ll[300];
        if (!has) swprintf(ll, 300, L"LUT: none \u00B7 click to load a .cube file");
        else      swprintf(ll, 300, rata_lut_load(nd->vc_lut_path) ? L"LUT: %ls" : L"LUT cannot be read: %ls", bn ? bn + 1 : nd->vc_lut_path);
        ws->ih.r_insp_vc_lut = (RECT){ px + 12, y, px + pw - (has ? 40 : 14), y + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_vc_lut, ll, has, mpt);
        if (has) {
            ws->ih.r_insp_vc_lut_clr = (RECT){ px + pw - 36, y, px + pw - 14, y + 22 };
            draw_insp_box(ws, th, ws->ih.r_insp_vc_lut_clr, L"\u00D7", false, mpt);
        }
        y += 30;
    }
    if (rata_node_fx_def(nd)) {
        rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
        return render_fx_inspector(ws, th, nd, px, pw, y + 10, mpt);
    }

    if (nd->proc_type == RATA_VPROC_HSL) {
    /* Hue / Saturation / Lightness (Photoshop style) */
    rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
    y += 10;
    ws->ih.r_insp_vp_hsl_btn   = (RECT){ px + 12, y, px + 148, y + 22 };
    ws->ih.r_insp_vp_hsl_reset = (RECT){ px + pw - 66, y, px + pw - 14, y + 22 };
    rata_fill_round_rect(s, ws->ih.r_insp_vp_hsl_btn, 5.0f,
                         nd->vp_hsl_on ? th->accent : (PtInRect(&ws->ih.r_insp_vp_hsl_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->vp_hsl_on ? th->accent_hi : th->border, nd->vp_hsl_on ? 0.0f : 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_vp_hsl_reset, 4.0f,
                         PtInRect(&ws->ih.r_insp_vp_hsl_reset, mpt) ? th->bg_hover : th->bg_chrome,
                         PtInRect(&ws->ih.r_insp_vp_hsl_reset, mpt) ? th->accent : th->border, 0.7f);
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_vp_hsl_btn, L"Hue / Saturation",
                   nd->vp_hsl_on ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_vp_hsl_reset, L"Reset", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    y += 26;

    wchar_t hue_lbl[20], sat_lbl[20], lt_lbl[20];
    swprintf(hue_lbl, 20, L"%+.0f\u00B0", nd->vp_hue);
    swprintf(sat_lbl, 20, L"%+.0f%%", nd->vp_sat);
    swprintf(lt_lbl,  20, L"%+.0f%%", nd->vp_light);
    y = draw_scr_slider_row(ws, th, px, pw, y, L"Hue",   nd->vp_hue,   -180.0f, 180.0f, hue_lbl, nd->vp_hsl_on,
                            &ws->ih.r_insp_vp_hue_slider, &ws->ih.r_insp_vp_hue_val, mpt);
    y = draw_scr_slider_row(ws, th, px, pw, y, L"Sat",   nd->vp_sat,   -100.0f, 100.0f, sat_lbl, nd->vp_hsl_on,
                            &ws->ih.r_insp_vp_sat_slider, &ws->ih.r_insp_vp_sat_val, mpt);
    y = draw_scr_slider_row(ws, th, px, pw, y, L"Light", nd->vp_light, -100.0f, 100.0f, lt_lbl,  nd->vp_hsl_on,
                            &ws->ih.r_insp_vp_light_slider, &ws->ih.r_insp_vp_light_val, mpt) + 4;

    return y + 4;
    }

    /* Light Curve: Input vs Output (Photoshop Curves style) */
    rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
    y += 10;
    ws->ih.r_insp_vp_cv_btn   = (RECT){ px + 12, y, px + 148, y + 22 };
    ws->ih.r_insp_vp_cv_reset = (RECT){ px + pw - 66, y, px + pw - 14, y + 22 };
    rata_fill_round_rect(s, ws->ih.r_insp_vp_cv_btn, 5.0f,
                         nd->vp_curve.enabled ? th->accent : (PtInRect(&ws->ih.r_insp_vp_cv_btn, mpt) ? th->bg_hover : th->bg_chrome),
                         nd->vp_curve.enabled ? th->accent_hi : th->border, nd->vp_curve.enabled ? 0.0f : 0.75f);
    rata_fill_round_rect(s, ws->ih.r_insp_vp_cv_reset, 4.0f,
                         PtInRect(&ws->ih.r_insp_vp_cv_reset, mpt) ? th->bg_hover : th->bg_chrome,
                         PtInRect(&ws->ih.r_insp_vp_cv_reset, mpt) ? th->accent : th->border, 0.7f);
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_vp_cv_btn, L"Light Curve",
                   nd->vp_curve.enabled ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_vp_cv_reset, L"Reset", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    y += 28;

    int gx = px + 42;
    int gw = pw - 56;
    int gh = 160;
    RECT pr = { gx, y, gx + gw, y + gh };
    ws->ih.r_insp_vp_cv_plot = pr;
    rata_fill_round_rect(s, pr, 6.0f, th->bg_canvas, th->border_strong, 0.85f);

    /* 4x4 grid + diagonal identity line */
    for (int g = 1; g < 4; ++g) {
        int vx = pr.left + (g * gw) / 4;
        int hy = pr.top  + (g * gh) / 4;
        rata_fill_rect(s, (RECT){ vx, pr.top + 1, vx + 1, pr.bottom - 1 }, th->border, 0.45f);
        rata_fill_rect(s, (RECT){ pr.left + 1, hy, pr.right - 1, hy + 1 }, th->border, 0.45f);
    }
    rata_draw_line_aa(s, (float)pr.left, (float)(pr.bottom - 1), (float)(pr.right - 1), (float)pr.top,
                      1.2f, th->border_strong, 0.65f);

    const RataEqCurve* cv = &nd->vp_curve;
    COLORREF cv_col = cv->enabled ? th->accent_hi : th->text_muted;
    rata_path_start();
    for (int dx = 0; dx < gw; ++dx) {
        float xn = (float)dx / (float)(gw > 1 ? gw - 1 : 1);
        rata_path_to((float)(pr.left + dx), eq_y_to_pyf(pr, cv, rata_eq_eval(cv, xn)));
    }
    rata_path_stroke(s, 2.2f, cv_col, 0.96f);

    for (int k = 0; k < cv->num_pts; ++k) {
        float px_k = (float)eq_x_to_px(pr, cv->pts[k].x_norm);
        float py_k = (float)eq_y_to_py(pr, cv, cv->pts[k].y_db);
        float dx = (float)mpt.x - px_k, dy = (float)mpt.y - py_k;
        bool hov = (dx * dx + dy * dy <= 64.0f) || (ws->eq_drag_kind == 2 && ws->eq_drag_pt == k);
        if (hov) rata_draw_circle_aa(s, px_k, py_k, 7.0f, cv_col, 0.35f);
        rata_draw_circle_aa(s, px_k, py_k, hov ? 5.0f : 4.0f, hov ? th->text : cv_col, 1.0f);
    }

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 8, pr.top - 2, gx - 4, pr.top + 14 }, L"255", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 8, pr.top + gh / 2 - 8, gx - 4, pr.top + gh / 2 + 8 }, L"Out", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 8, pr.bottom - 14, gx - 4, pr.bottom + 2 }, L"0", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ gx, pr.bottom + 3, gx + 40, pr.bottom + 18 }, L"0", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ gx + 40, pr.bottom + 3, gx + gw - 40, pr.bottom + 18 }, L"Input \x2192 Output", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ gx + gw - 40, pr.bottom + 3, gx + gw, pr.bottom + 18 }, L"255", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 12, pr.bottom + 20, px + pw - 14, pr.bottom + 36 },
                   L"Click: add/drag  \u00B7  Dbl-click: linear  \u00B7  R-click: del", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    return pr.bottom + 42;
}

/* Resolution preset + Width x Height + Aspect (Layout canvas, frame of a Video or Image Encoder) */
static int render_frame_size_rows(RataWinState* ws, const RataTheme* th, const RataNode* nd,
                                  int px, int pw, int y, POINT mpt, bool with_fit) {
    RataSurface* s = &ws->surf;
    uint32_t rw = 1920u, rh = 1080u;
    rata_venc_size(ws->app, (int)(nd - ws->app->nodes), &rw, &rh);

    ws->ih.r_insp_scr_res = (RECT){ px + 12,  y, px + 148, y + 22 };
    ws->ih.r_insp_scr_w   = (RECT){ px + 154, y, px + 228, y + 22 };
    ws->ih.r_insp_scr_h   = (RECT){ px + 244, y, px + pw - 14, y + 22 };
    RECT* boxes[3] = { &ws->ih.r_insp_scr_res, &ws->ih.r_insp_scr_w, &ws->ih.r_insp_scr_h };
    for (int b = 0; b < 3; ++b) {
        rata_fill_round_rect(s, *boxes[b], 4.0f, PtInRect(boxes[b], mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(boxes[b], mpt) ? th->accent : th->border, 0.75f);
    }
    static const wchar_t* const kResLbl[RATA_SCR_RES_COUNT] = {
        L"Auto", L"480p", L"720p", L"1080p", L"1440p", L"4K", L"Custom"
    };
    int ri = (nd->scr_res >= 0 && nd->scr_res < RATA_SCR_RES_COUNT) ? (int)nd->scr_res : 0;
    wchar_t r_lbl[32], w_lbl[16], h_lbl[16];
    swprintf(r_lbl, 32, L"Res: %ls \u25BE", kResLbl[ri]);
    swprintf(w_lbl, 16, L"%u", (unsigned)rw);
    swprintf(h_lbl, 16, L"%u", (unsigned)rh);
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_scr_res, r_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_scr_w,   w_lbl, th->text,      ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ px + 228, y, px + 244, y + 22 }, L"\x00D7", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->ih.r_insp_scr_h,   h_lbl, th->text,      ws->f_sm, DT_CENTER | DT_VCENTER);
    y += 28;

    static const wchar_t* const kAspLbl[RATA_ASP_COUNT] = {
        L"Source", L"16:9", L"16:10", L"4:3", L"21:9", L"9:16", L"1:1", L"Free"
    };
    static const wchar_t* const kFitLbl[RATA_SCR_FIT_CNT] = { L"Fit", L"Crop", L"Stretch" };
    int half = (pw - 30) / 2;
    ws->ih.r_insp_scr_aspect = (RECT){ px + 12, y, with_fit ? px + 12 + half : px + pw - 14, y + 22 };
    if (with_fit) ws->ih.r_insp_scr_fit = (RECT){ px + 16 + half, y, px + pw - 14, y + 22 };
    RECT* rows2[2] = { &ws->ih.r_insp_scr_aspect, &ws->ih.r_insp_scr_fit };
    for (int b = 0; b < (with_fit ? 2 : 1); ++b) {
        rata_fill_round_rect(s, *rows2[b], 4.0f, PtInRect(rows2[b], mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(rows2[b], mpt) ? th->accent : th->border, 0.75f);
    }
    int ai = (nd->scr_aspect >= 0 && nd->scr_aspect < RATA_ASP_COUNT) ? (int)nd->scr_aspect : 0;
    int fi = (nd->scr_fit >= 0 && nd->scr_fit < RATA_SCR_FIT_CNT) ? (int)nd->scr_fit : 0;
    wchar_t a_lbl[32], f_lbl[32];
    swprintf(a_lbl, 32, L"Aspect: %ls \u25BE", kAspLbl[ai]);
    swprintf(f_lbl, 32, L"Scale: %ls \u25BE", kFitLbl[fi]);
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_scr_aspect, a_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    if (with_fit) rata_draw_text(s->hdc, ws->ih.r_insp_scr_fit, f_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    return y + 28;
}

static int render_layout_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
                                   int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    uint32_t rw = 1920u, rh = 1080u;
    rata_screen_resolve_dims(nd, &rw, &rh);
    uint32_t vfps_cur[RATA_MAX_LAYOUT_LAYERS], vfps_peak[RATA_MAX_LAYOUT_LAYERS];
    int n_vfps = rata_screen_get_view_fps(idx, vfps_cur, vfps_peak, RATA_MAX_LAYOUT_LAYERS);
    static const wchar_t* const kAspLbl[RATA_ASP_COUNT] = {
        L"Source", L"16:9", L"16:10", L"4:3", L"21:9", L"9:16", L"1:1", L"Free"
    };

    draw_preview_widget(ws, th, px, pw, y, false, rw, rh);
    y += 184;
    y = render_frame_size_rows(ws, th, nd, px, pw, y, mpt, false) + 4;
    /* Connected Screen Placements (one dot-matrix minimap section per connected Screen) */
    rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
    y += 10;
    int wire_idxs[RATA_MAX_LAYOUT_LAYERS];
    int n_lay = rata_screen_collect_layout_layers(ws->app, idx, wire_idxs, NULL, RATA_MAX_LAYOUT_LAYERS);
    ws->lay_ui_cnt = 0;

    GdiFlush();
    wchar_t sec_hdr[48];
    swprintf(sec_hdr, 48, L"Screen Placements (%d)", n_lay);
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 18 }, sec_hdr, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    y += 22;

    /* How a view's fullscreen hotkey switches: cut, or a transition of up to a second */
    if (n_lay > 0) {
        ws->ih.r_insp_lay_fade = (RECT){ px + 112, y + 5, px + pw - 92, y + 15 };
        draw_insp_slider(ws, th, ws->ih.r_insp_lay_fade, (float)nd->lay_fade_ms, 0.0f, 1000.0f, th->accent);
        wchar_t fl[24];
        if (nd->lay_fade_ms) swprintf(fl, 24, L"%u ms", (unsigned)nd->lay_fade_ms);
        else                 swprintf(fl, 24, L"Cut");
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + 108, y + 20 }, L"Fullscreen switch", th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        rata_draw_text(s->hdc, (RECT){ px + pw - 86, y, px + pw - 14, y + 20 }, fl,
                       nd->lay_fade_ms ? th->accent_hi : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
        y += 24;
        if (nd->lay_fade_ms) {
            wchar_t tl[40];
            int     half = (pw - 30) / 2;
            ws->ih.r_insp_lay_trans     = (RECT){ px + 12, y, px + 12 + half, y + 20 };
            ws->ih.r_insp_lay_trans_var = (RECT){ px + 16 + half, y, px + pw - 14, y + 20 };
            swprintf(tl, 40, L"%ls \u25BE", rata_trans_label(nd->lay_trans));
            draw_insp_box(ws, th, ws->ih.r_insp_lay_trans, tl, false, mpt);
            draw_insp_box(ws, th, ws->ih.r_insp_lay_trans_var, L"Also for Variants", nd->lay_trans_variant, mpt);
            y += 24;
        }
        y += 2;
    }

    if (n_lay == 0) {
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 26 },
                       L"Wire Screen nodes to top-left video pin", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        return y + 34;
    }

    int mm_w = pw - 26;
    int mm_h = 152;
    double lay_ar = (double)rw / (double)(rh ? rh : 1080u);
    int max_fw = mm_w / 2;
    int max_fh = (mm_h * 58) / 100;
    int fw = max_fw, fh = (int)llround((double)max_fw / lay_ar);
    if (fh > max_fh) { fh = max_fh; fw = (int)llround((double)max_fh * lay_ar); }
    if (fw < 40) fw = 40;
    if (fh < 32) fh = 32;

    for (int li = 0; li < n_lay && ws->lay_ui_cnt < RATA_MAX_LAYOUT_LAYERS; ++li) {
        int wi = wire_idxs[li];
        const RataWire* wr  = &ws->app->wires[wi];
        const RataNode* src = &ws->app->nodes[wr->src_node];
        RataLayUiSlot* sl = &ws->lay_ui[ws->lay_ui_cnt++];
        memset(sl, 0, sizeof(*sl));
        sl->wire_idx = wi;

        /* Layer header + Black / Hide / Up / Dn / Reset buttons */
        sl->btn_reset = (RECT){ px + pw - 52,  y, px + pw - 14,  y + 20 };
        sl->btn_dn    = (RECT){ px + pw - 74,  y, px + pw - 56,  y + 20 };
        sl->btn_up    = (RECT){ px + pw - 96,  y, px + pw - 78,  y + 20 };
        sl->btn_hide  = (RECT){ px + pw - 140, y, px + pw - 100, y + 20 };
        sl->btn_black = (RECT){ px + pw - 186, y, px + pw - 144, y + 20 };

        rata_fill_round_rect(s, sl->btn_black, 4.0f,
                             wr->vid_black ? RGB(30, 30, 36) : (PtInRect(&sl->btn_black, mpt) ? th->bg_hover : th->bg_chrome),
                             wr->vid_black ? th->accent_hi : th->border, 0.8f);
        rata_fill_round_rect(s, sl->btn_hide, 4.0f,
                             wr->vid_hidden ? th->danger : (PtInRect(&sl->btn_hide, mpt) ? th->bg_hover : th->bg_chrome),
                             wr->vid_hidden ? th->danger : th->border, 0.8f);
        rata_fill_round_rect(s, sl->btn_up,    4.0f, PtInRect(&sl->btn_up, mpt) ? th->bg_hover : th->bg_chrome, th->border, 0.7f);
        rata_fill_round_rect(s, sl->btn_dn,    4.0f, PtInRect(&sl->btn_dn, mpt) ? th->bg_hover : th->bg_chrome, th->border, 0.7f);
        rata_fill_round_rect(s, sl->btn_reset, 4.0f, PtInRect(&sl->btn_reset, mpt) ? th->bg_hover : th->bg_chrome, th->border, 0.7f);

        GdiFlush();
        /* Live source FPS of this view (and the highest seen) */
        int name_right = sl->btn_black.left - 4;
        if (li < n_vfps) {
            wchar_t vf_lbl[32];
            bool hidden_view = wr->vid_hidden || wr->vid_black;
            if (hidden_view)                       swprintf(vf_lbl, 32, L"– fps");
            else if (vfps_peak[li] > vfps_cur[li]) swprintf(vf_lbl, 32, L"%u fps · max %u", (unsigned)vfps_cur[li], (unsigned)vfps_peak[li]);
            else                                   swprintf(vf_lbl, 32, L"%u fps", (unsigned)vfps_cur[li]);
            RECT vf_rc = (RECT){ name_right - 92, y, name_right, y + 20 };
            if (vf_rc.left < px + 60) vf_rc.left = px + 60;
            rata_draw_text(s->hdc, vf_rc, vf_lbl, hidden_view ? th->text_muted : th->accent_hi, ws->f_sm,
                           DT_RIGHT | DT_VCENTER | DT_END_ELLIPSIS);
            name_right = vf_rc.left - 4;
        }
        rata_draw_text_utf8(s->hdc, (RECT){ px + 12, y, name_right, y + 20 },
                            src->name, th->text_soft, ws->f_bold, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        rata_draw_text(s->hdc, sl->btn_black, L"Black", wr->vid_black ? th->accent_hi : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, sl->btn_hide,  L"Hide",  wr->vid_hidden ? RGB(255, 255, 255) : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, sl->btn_up,    L"\x25B2", th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, sl->btn_dn,    L"\x25BC", th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, sl->btn_reset, L"Reset", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        y += 24;

        /* Per-Screen Ratio, Scale, Lock Pos, Lock AR */
        sl->btn_aspect   = (RECT){ px + 12,  y, px + 106, y + 20 };
        sl->btn_fit      = (RECT){ px + 110, y, px + 190, y + 20 };
        sl->btn_lock_pos = (RECT){ px + 194, y, px + 258, y + 20 };
        sl->btn_lock_ar  = (RECT){ px + 262, y, px + pw - 14, y + 20 };
        rata_fill_round_rect(s, sl->btn_aspect, 4.0f,
                             PtInRect(&sl->btn_aspect, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&sl->btn_aspect, mpt) ? th->accent : th->border, 0.7f);
        rata_fill_round_rect(s, sl->btn_fit, 4.0f,
                             PtInRect(&sl->btn_fit, mpt) ? th->bg_hover : th->bg_chrome,
                             PtInRect(&sl->btn_fit, mpt) ? th->accent : th->border, 0.7f);
        rata_fill_round_rect(s, sl->btn_lock_pos, 4.0f,
                             wr->vid_lock_pos ? th->accent_soft : (PtInRect(&sl->btn_lock_pos, mpt) ? th->bg_hover : th->bg_chrome),
                             wr->vid_lock_pos ? th->accent : th->border, 0.75f);
        rata_fill_round_rect(s, sl->btn_lock_ar, 4.0f,
                             wr->vid_lock_ar ? th->accent_soft : (PtInRect(&sl->btn_lock_ar, mpt) ? th->bg_hover : th->bg_chrome),
                             wr->vid_lock_ar ? th->accent : th->border, 0.75f);

        static const wchar_t* const kLayFitLbl[RATA_SCR_FIT_CNT] = { L"Fit", L"Crop", L"Stretch" };
        int l_ai = (wr->vid_aspect >= 0 && wr->vid_aspect < RATA_ASP_COUNT) ? (int)wr->vid_aspect : 0;
        int l_fi = (wr->vid_fit >= 0 && wr->vid_fit < RATA_SCR_FIT_CNT) ? (int)wr->vid_fit : 0;
        wchar_t la_lbl[24], lf_lbl[24];
        swprintf(la_lbl, 24, L"Ratio:%ls \u25BE", (l_ai == 0) ? L"Src" : kAspLbl[l_ai]);
        swprintf(lf_lbl, 24, L"%ls \u25BE", kLayFitLbl[l_fi]);
        GdiFlush();
        rata_draw_text(s->hdc, sl->btn_aspect,   la_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, sl->btn_fit,      lf_lbl, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, sl->btn_lock_pos, L"Lock Pos", wr->vid_lock_pos ? th->accent_hi : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        rata_draw_text(s->hdc, sl->btn_lock_ar,  L"Lock AR",  wr->vid_lock_ar  ? th->accent_hi : th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
        y += 24;

        /* Alignment shortcuts: Center, Left, Right, Top, Bottom */
        int aw_tot = pw - 26;
        int ab_w   = (aw_tot - 16) / 5;
        int ax     = px + 12;
        RECT* ab_ptrs[5] = { &sl->btn_center, &sl->btn_left, &sl->btn_right, &sl->btn_top, &sl->btn_bottom };
        const wchar_t* ab_lbls[5] = { L"Center", L"Left", L"Right", L"Top", L"Bottom" };
        for (int b = 0; b < 5; ++b) {
            int bx1 = (b == 4) ? (px + pw - 14) : (ax + ab_w);
            *ab_ptrs[b] = (RECT){ ax, y, bx1, y + 20 };
            rata_fill_round_rect(s, *ab_ptrs[b], 4.0f,
                                 PtInRect(ab_ptrs[b], mpt) ? th->bg_hover : th->bg_chrome,
                                 PtInRect(ab_ptrs[b], mpt) ? th->accent : th->border, 0.7f);
            ax = bx1 + 4;
        }
        GdiFlush();
        for (int b = 0; b < 5; ++b) {
            rata_draw_text(s->hdc, *ab_ptrs[b], ab_lbls[b],
                           wr->vid_lock_pos ? th->text_muted : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
        }
        y += 24;

        /* To the front: whole canvas now, and the global hotkey that toggles it */
        {
            bool solo = nd->lay_solo_wire == wi;
            bool cap  = ws->hk_cap_wire == wi;
            sl->btn_solo = (RECT){ px + 12, y, px + 118, y + 20 };
            sl->btn_key  = (RECT){ px + 122, y, px + pw - (wr->vid_hotkey ? 40 : 14), y + 20 };
            if (wr->vid_hotkey) sl->btn_key_clr = (RECT){ px + pw - 36, y, px + pw - 14, y + 20 };
            rata_fill_round_rect(s, sl->btn_solo, 4.0f, solo ? th->accent_soft : (PtInRect(&sl->btn_solo, mpt) ? th->bg_hover : th->bg_chrome),
                                 solo ? th->accent : th->border, 0.75f);
            rata_fill_round_rect(s, sl->btn_key, 4.0f, cap ? th->accent_soft : (PtInRect(&sl->btn_key, mpt) ? th->bg_hover : th->bg_chrome),
                                 cap ? th->accent : th->border, 0.75f);
            if (wr->vid_hotkey) {
                rata_fill_round_rect(s, sl->btn_key_clr, 4.0f, PtInRect(&sl->btn_key_clr, mpt) ? th->bg_hover : th->bg_chrome, th->border, 0.7f);
            }
            wchar_t kl[64], kn[48];
            if (cap) {
                swprintf(kl, 64, L"Press keys\u2026  Esc cancels");
            } else if (wr->vid_hotkey) {
                rata_hotkey_name(wr->vid_hotkey, kn, 48);
                swprintf(kl, 64, L"Key: %ls", kn);
            } else {
                swprintf(kl, 64, L"Key: none \u00B7 click to set");
            }
            GdiFlush();
            rata_draw_text(s->hdc, sl->btn_solo, solo ? L"\u25A0 Fullscreen" : L"\u25A1 Fullscreen",
                           solo ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
            rata_draw_text(s->hdc, sl->btn_key, kl, cap ? th->accent_hi : (wr->vid_hotkey ? th->text_soft : th->text_muted),
                           ws->f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
            if (wr->vid_hotkey) rata_draw_text(s->hdc, sl->btn_key_clr, L"\u00D7", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
            y += 24;

            /* Opacity of the view over what is below it */
            float op = 1.0f - wr->vid_transp;
            sl->sld_opacity = (RECT){ px + 76, y + 5, px + pw - 58, y + 15 };
            draw_insp_slider(ws, th, sl->sld_opacity, op * 100.0f, 0.0f, 100.0f, th->accent);
            wchar_t ol[16];
            swprintf(ol, 16, L"%.0f%%", op * 100.0f);
            GdiFlush();
            rata_draw_text(s->hdc, (RECT){ px + 12, y, px + 72, y + 20 }, L"Opacity", th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
            rata_draw_text(s->hdc, (RECT){ px + pw - 54, y, px + pw - 14, y + 20 }, ol,
                           op < 0.999f ? th->accent_hi : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
            y += 24;

            /* How it mixes with what is below it, and how it is resampled */
            wchar_t bl[40], sf[40];
            int     half = (pw - 30) / 2;
            sl->btn_blend  = (RECT){ px + 12, y, px + 12 + half, y + 20 };
            sl->btn_filter = (RECT){ px + 16 + half, y, px + pw - 14, y + 20 };
            swprintf(bl, 40, L"Blend: %ls \u25BE", rata_blend_label(wr->vid_blend));
            swprintf(sf, 40, L"Filter: %ls \u25BE", rata_scaler_label(wr->vid_filter));
            draw_insp_box(ws, th, sl->btn_blend, bl, false, mpt);
            draw_insp_box(ws, th, sl->btn_filter, sf, false, mpt);
            y += 24;
        }

        /* Dot-matrix Minimap (no video preview inside; shows Layout boundary + draggable Screen box) */
        RECT mm = { px + 12, y, px + 12 + mm_w, y + mm_h };
        sl->minimap = mm;
        rata_fill_round_rect(s, mm, 6.0f, th->bg_canvas, th->border_strong, 0.9f);

        RECT mm_clip = mm;
        if (mm_clip.top < ws->r_insp_content.top) mm_clip.top = ws->r_insp_content.top;
        if (mm_clip.bottom > ws->r_insp_content.bottom) mm_clip.bottom = ws->r_insp_content.bottom;
        if (mm_clip.left < ws->r_insp_content.left) mm_clip.left = ws->r_insp_content.left;
        if (mm_clip.right > ws->r_insp_content.right) mm_clip.right = ws->r_insp_content.right;
        if (mm_clip.bottom > mm_clip.top && mm_clip.right > mm_clip.left) {
            rata_surface_set_clip(s, mm_clip);
            draw_minimap_dot_grid(s, mm, th);

            int fx0 = mm.left + (mm_w - fw) / 2;
            int fy0 = mm.top  + (mm_h - fh) / 2;
            RECT fr = { fx0, fy0, fx0 + fw, fy0 + fh };
            sl->frame_rc = fr;
            rata_fill_round_rect(s, fr, 2.0f, th->bg_surface, th->border_strong, 0.55f);

            int bx0 = fx0 + (int)llround((double)wr->vid_x * (double)fw);
            int by0 = fy0 + (int)llround((double)wr->vid_y * (double)fh);
            int bw  = (int)llround((double)wr->vid_w * (double)fw);
            int bh  = (int)llround((double)wr->vid_h * (double)fh);
            if (bw < 10) bw = 10;
            if (bh < 10) bh = 10;
            RECT br = { bx0, by0, bx0 + bw, by0 + bh };
            sl->box_rc = br;

            COLORREF box_fill = wr->vid_black ? RGB(14, 14, 18) : RGB(244, 63, 94);
            COLORREF box_bdr  = wr->vid_hidden ? th->text_muted : RGB(244, 63, 94);
            float box_a = wr->vid_hidden ? 0.14f : (wr->vid_black ? 0.85f : 0.32f);
            rata_fill_rect(s, br, box_fill, box_a);
            rata_fill_rect(s, (RECT){ br.left, br.top, br.right, br.top + 2 }, box_bdr, 0.95f);
            rata_fill_rect(s, (RECT){ br.left, br.bottom - 2, br.right, br.bottom }, box_bdr, 0.95f);
            rata_fill_rect(s, (RECT){ br.left, br.top, br.left + 2, br.bottom }, box_bdr, 0.95f);
            rata_fill_rect(s, (RECT){ br.right - 2, br.top, br.right, br.bottom }, box_bdr, 0.95f);

            const int hr = 5;
            sl->corner_tl = (RECT){ br.left - hr,  br.top - hr,    br.left + hr,  br.top + hr };
            sl->corner_tr = (RECT){ br.right - hr, br.top - hr,    br.right + hr, br.top + hr };
            sl->corner_bl = (RECT){ br.left - hr,  br.bottom - hr, br.left + hr,  br.bottom + hr };
            sl->corner_br = (RECT){ br.right - hr, br.bottom - hr, br.right + hr, br.bottom + hr };
            rata_draw_circle_aa(s, (float)br.left,  (float)br.top,    3.8f, box_bdr, 1.0f);
            rata_draw_circle_aa(s, (float)br.right, (float)br.top,    3.8f, box_bdr, 1.0f);
            rata_draw_circle_aa(s, (float)br.left,  (float)br.bottom, 3.8f, box_bdr, 1.0f);
            rata_draw_circle_aa(s, (float)br.right, (float)br.bottom, 3.8f, box_bdr, 1.0f);

            if (wr->vid_black || wr->vid_hidden) {
                GdiFlush();
                rata_draw_text(s->hdc, br, wr->vid_hidden ? L"HIDDEN" : L"BLACK",
                               th->text, ws->f_sm, DT_CENTER | DT_VCENTER);
            }
            rata_surface_set_clip(s, ws->r_insp_content);
        } else {
            int fx0 = mm.left + (mm_w - fw) / 2;
            int fy0 = mm.top  + (mm_h - fh) / 2;
            sl->frame_rc = (RECT){ fx0, fy0, fx0 + fw, fy0 + fh };
        }
        y += mm_h + 4;

        wchar_t pos_lbl[64];
        swprintf(pos_lbl, 64, L"Pos: %.0f%%, %.0f%%  \u00B7  Size: %.0f%% \u00D7 %.0f%%",
                 wr->vid_x * 100.0f, wr->vid_y * 100.0f, wr->vid_w * 100.0f, wr->vid_h * 100.0f);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 16 }, pos_lbl, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
        y += 24;
    }
    return y + 4;
}

void draw_insp_sep(RataSurface* s, const RataTheme* th, int px, int pw, int y) {
    rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
}

/* Dropdown-style box: fills, hover border and centered label */
void draw_insp_box(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* lbl, bool on, POINT mpt) {
    RataSurface* s = &ws->surf;
    bool hov = PtInRect(&r, mpt);
    rata_fill_round_rect(s, r, 4.0f, on ? th->accent_soft : (hov ? th->bg_hover : th->bg_chrome),
                         on ? th->accent : (hov ? th->accent : th->border), 0.75f);
    GdiFlush();
    rata_draw_text(s->hdc, r, lbl, on ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
}

static void insp_hint(RataWinState* ws, const RataTheme* th, int px, int pw, int y, const wchar_t* txt, COLORREF col) {
    (void)th;
    GdiFlush();
    rata_draw_text(ws->surf.hdc, (RECT){ px + 12, y, px + pw - 14, y + 18 }, txt, col, ws->f_sm,
                   DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
}

/* Folder label: last component of the path, or the default Videos\RATA folder */
static void folder_label(const wchar_t* dir, wchar_t* out, size_t cap) {
    wchar_t full[260];
    if (dir && dir[0]) { wcsncpy(full, dir, 259); full[259] = L'\0'; }
    else rata_screen_default_save_dir(full, 260);
    const wchar_t* base = wcsrchr(full, L'\\');
    _snwprintf(out, cap - 1, L"Folder: %ls \u25BE", (base && base[1]) ? base + 1 : full);
    out[cap - 1] = L'\0';
}

/* "Label 75" (click to type it) and a slider next to it */
static void insp_value_slider(RataWinState* ws, const RataTheme* th, int x0, int x1, int y, const wchar_t* lbl, int lbl_w,
                              float v, float vmin, float vmax, RECT* r_val, RECT* r_slider, POINT mpt) {
    *r_val    = (RECT){ x0, y, x0 + lbl_w, y + 22 };
    *r_slider = (RECT){ x0 + lbl_w + 6, y + 5, x1, y + 17 };
    GdiFlush();
    rata_draw_text(ws->surf.hdc, *r_val, lbl, PtInRect(r_val, mpt) ? th->accent_hi : th->text_soft, ws->f_sm, DT_LEFT | DT_VCENTER);
    draw_insp_slider(ws, th, *r_slider, v, vmin, vmax, th->accent);
}

/* "Adapter: settings applied" in two lines, so that neither is cut off; returns the next y */
static int insp_applied(RataWinState* ws, const RataTheme* th, int px, int pw, int y, const wchar_t* txt) {
    const wchar_t* c = wcsstr(txt, L": ");
    wchar_t name[128];
    size_t  n = c ? (size_t)(c - txt) : 0;
    if (n && n < 128) {
        wmemcpy(name, txt, n);
        name[n] = L'\0';
        insp_hint(ws, th, px, pw, y, name, th->text_muted);
        y += 18;
        txt = c + 2;
    }
    insp_hint(ws, th, px, pw, y, txt, th->text_soft);
    return y + 20;
}

/* What the encoder in use really applied, from the recording or stream it feeds; "" when that
   is not known, or could be another encoder's */
static void venc_applied_text(const RataWinState* ws, int idx, wchar_t* out, int cap) {
    const RataAppState* st = ws->app;
    out[0] = L'\0';
    for (int w = 0; w < rata_top.wires; ++w) {
        if (!st->wires[w].used || st->wires[w].src_node != idx) continue;
        int d = st->wires[w].dst_node, n = 0;
        if (d < 0 || d >= RATA_MAX_NODES) continue;
        for (int k = 0; k < rata_top.wires; ++k) {
            if (st->wires[k].used && st->wires[k].dst_node == d && st->wires[k].src_node >= 0 &&
                st->nodes[st->wires[k].src_node].kind == RATA_NODE_VIDEO_ENC) n++;
        }
        if (n != 1) continue;
        if (st->nodes[d].kind == RATA_NODE_EXPORT) {
            RataExportStatus es;
            rata_export_get_status(d, &es);
            if (es.recording && es.enc_text[0]) { MultiByteToWideChar(CP_UTF8, 0, es.enc_text, -1, out, cap); return; }
        } else if (st->nodes[d].kind == RATA_NODE_STREAM) {
            RataStreamStatus ss;
            rata_stream_get_status(d, &ss);
            if (ss.live && ss.enc_text[0]) { MultiByteToWideChar(CP_UTF8, 0, ss.enc_text, -1, out, cap); return; }
        }
    }
}

static int render_video_enc_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
                                      int px, int pw, int y, POINT mpt) {
    uint32_t rw = 1920u, rh = 1080u;
    rata_screen_resolve_dims(nd, &rw, &rh);
    bool rec = node_is_recording(ws->app, idx);
    draw_preview_widget(ws, th, px, pw, y, rec, rw, rh);
    y += 184;

    ws->ih.r_insp_venc_codec = (RECT){ px + 12, y, px + pw - 14, y + 22 };
    wchar_t c_lbl[40];
    swprintf(c_lbl, 40, L"Codec: %ls \u25BE", wtxt(rata_video_codec_name(nd->venc_codec)));
    draw_insp_box(ws, th, ws->ih.r_insp_venc_codec, c_lbl, false, mpt);
    y += 28;
    y = render_frame_size_rows(ws, th, nd, px, pw, y, mpt, true);
    wchar_t sf_lbl[48];
    ws->ih.r_insp_scr_filter = (RECT){ px + 12, y, px + pw - 14, y + 22 };
    swprintf(sf_lbl, 48, L"Scaling Filter: %ls \u25BE", rata_scaler_label(nd->scr_filter));
    draw_insp_box(ws, th, ws->ih.r_insp_scr_filter, sf_lbl, false, mpt);
    y += 28;

    const bool gif = nd->venc_codec == RATA_VCODEC_GIF;
    bool mp4 = !gif && !rata_video_codec_is_avi(nd->venc_codec);
    ws->ih.r_insp_scr_fps      = (RECT){ px + 12,  y, px + 112, y + 22 };
    ws->ih.r_insp_scr_fps_lock = (RECT){ px + 116, y, px + 176, y + 22 };
    /* also with constant quality: servers get a bitrate whatever the files do */
    ws->ih.r_insp_scr_bitrate  = mp4 ? (RECT){ px + 180, y, px + pw - 14, y + 22 } : (RECT){ 0, 0, 0, 0 };
    wchar_t fps_lbl[24], br_lbl[32];
    const wchar_t* cap_lbl = nd->scr_fps_lock ? L"" : L"\u2264";
    if (nd->scr_fps_den == 1001) swprintf(fps_lbl, 24, nd->scr_fps == 24u ? L"%ls%.3f fps \u25BE" : L"%ls%.2f fps \u25BE", cap_lbl, (double)nd->scr_fps / 1.001);
    else                         swprintf(fps_lbl, 24, L"%ls%u fps \u25BE", cap_lbl, (unsigned)nd->scr_fps);
    if (nd->scr_bitrate_kbps == 0u) swprintf(br_lbl, 32, L"Bitrate: Auto \u25BE");
    else                            swprintf(br_lbl, 32, L"%.1f Mbps \u25BE", (double)nd->scr_bitrate_kbps * 0.001);
    draw_insp_box(ws, th, ws->ih.r_insp_scr_fps, fps_lbl, false, mpt);
    draw_insp_box(ws, th, ws->ih.r_insp_scr_fps_lock, L"Lock", nd->scr_fps_lock, mpt);
    if (mp4) draw_insp_box(ws, th, ws->ih.r_insp_scr_bitrate, br_lbl, false, mpt);
    y += 30;
    ws->ih.r_insp_venc_q = ws->ih.r_insp_venc_sub = (RECT){ 0, 0, 0, 0 };
    if (mp4) {
        wchar_t lbl[128];
        char    names[1][RATA_VIDEO_ENGINE_NAME];
        rata_video_engine_list(RATA_VIDEO_LIST_H264, 0, names, 1);   /* looked up meanwhile, for the Encoder menu */

        /* Rate control: three ways, one click */
        int third = (pw - 26 - 8) / 3;
        for (int k = 0; k < RATA_VENC_RC_COUNT; ++k) {
            int x = px + 12 + k * (third + 4);
            ws->ih.r_insp_venc_rc[k] = (RECT){ x, y, k == 2 ? px + pw - 14 : x + third, y + 22 };
            draw_insp_box(ws, th, ws->ih.r_insp_venc_rc[k], wtxt(rata_venc_rc_name(k)), nd->venc_rc == k, mpt);
        }
        y += 28;
        if (nd->venc_rc == RATA_VENC_RC_QUALITY) {
            swprintf(lbl, 128, L"Quality %u", (unsigned)nd->venc_quality);
            insp_value_slider(ws, th, px + 12, px + pw - 14, y, lbl, 76, (float)nd->venc_quality, 1.0f, 100.0f,
                              &ws->ih.r_insp_venc_q_val, &ws->ih.r_insp_venc_q, mpt);
            y += 28;
        } else if (nd->venc_rc == RATA_VENC_RC_VBR) {
            ws->ih.r_insp_venc_max = (RECT){ px + 12, y, px + pw - 14, y + 22 };
            if (nd->venc_max_kbps) swprintf(lbl, 128, L"Peak: %.1f Mbps", (double)nd->venc_max_kbps * 0.001);
            else                   swprintf(lbl, 128, L"Peak: Auto");
            draw_insp_box(ws, th, ws->ih.r_insp_venc_max, lbl, false, mpt);
            y += 28;
        }
        swprintf(lbl, 128, L"Effort %u", (unsigned)nd->venc_speed);
        insp_value_slider(ws, th, px + 12, px + pw - 14, y, lbl, 76, (float)nd->venc_speed, 0.0f, 100.0f,
                          &ws->ih.r_insp_venc_speed_val, &ws->ih.r_insp_venc_speed, mpt);
        y += 28;

        const bool avc = nd->venc_codec == RATA_VCODEC_H264, av1 = nd->venc_codec == RATA_VCODEC_AV1 || nd->venc_codec == RATA_VCODEC_AV2;
        int  cw  = avc ? third : av1 ? pw - 26 : (pw - 30) / 2;
        ws->ih.r_insp_venc_key  = (RECT){ px + 12, y, px + 12 + cw, y + 22 };
        ws->ih.r_insp_venc_bf   = av1 ? (RECT){ 0, 0, 0, 0 } : (RECT){ px + 16 + cw, y, avc ? px + 16 + 2 * cw : px + pw - 14, y + 22 };
        if (nd->venc_keyint_ds) swprintf(lbl, 128, L"Key: %.1f s", (double)nd->venc_keyint_ds * 0.1);
        else                    swprintf(lbl, 128, L"Key: Auto");
        draw_insp_box(ws, th, ws->ih.r_insp_venc_key, lbl, false, mpt);
        swprintf(lbl, 128, L"B-frames: %u \u25BE", (unsigned)nd->venc_bframes);
        if (!av1) draw_insp_box(ws, th, ws->ih.r_insp_venc_bf, lbl, false, mpt);
        if (avc) {
            ws->ih.r_insp_venc_prof = (RECT){ px + 20 + 2 * cw, y, px + pw - 14, y + 22 };
            swprintf(lbl, 128, L"%ls \u25BE", wtxt(rata_venc_profile_name(nd->venc_profile)));
            draw_insp_box(ws, th, ws->ih.r_insp_venc_prof, lbl, false, mpt);
        }
        y += 28;

        if (!avc) {                        /* what the file holds: one click */
            const int cw4 = (pw - 26 - 12) / 4;
            for (int k = 0; k < 4; ++k) {
                const int x = px + 12 + k * (cw4 + 4);
                ws->ih.r_insp_venc_color[k] = (RECT){ x, y, k == 3 ? px + pw - 14 : x + cw4, y + 22 };
                draw_insp_box(ws, th, ws->ih.r_insp_venc_color[k], wtxt(rata_venc_color_name(k)), nd->venc_color == k, mpt);
            }
            y += 28;
        }

        wchar_t en[RATA_VIDEO_ENGINE_NAME] = L"Auto";
        if (nd->venc_codec != RATA_VCODEC_AV2) {              /* there only ours exists */
            if (strcmp(nd->venc_engine, "software") == 0) wcscpy(en, L"Software");
            else if (nd->venc_engine[0]) MultiByteToWideChar(CP_UTF8, 0, nd->venc_engine, -1, en, RATA_VIDEO_ENGINE_NAME);
            ws->ih.r_insp_venc_engine = (RECT){ px + 12, y, px + pw - 14, y + 22 };
            swprintf(lbl, 128, L"Encoder: %ls \u25BE", en);
            draw_insp_box(ws, th, ws->ih.r_insp_venc_engine, lbl, false, mpt);
            y += 30;
        }
    }
    if (nd->venc_codec == RATA_VCODEC_MJPEG) {
        /* quality: a slider (1..100, granular), chroma: three named choices */
        wchar_t q_lbl[32], s_lbl[40];
        swprintf(q_lbl, 32, L"Quality %u", (unsigned)nd->venc_jpeg_q);
        insp_value_slider(ws, th, px + 12, px + pw - 120, y, q_lbl, 76, (float)nd->venc_jpeg_q, 1.0f, 100.0f,
                          &ws->ih.r_insp_venc_q_val, &ws->ih.r_insp_venc_q, mpt);
        ws->ih.r_insp_venc_sub = (RECT){ px + pw - 112, y, px + pw - 14, y + 22 };
        swprintf(s_lbl, 40, L"%hs \u25BE", rata_jpeg_sub_name(nd->venc_jpeg_sub));
        draw_insp_box(ws, th, ws->ih.r_insp_venc_sub, s_lbl, false, mpt);
        y += 30;
    }
    if (gif) {
        wchar_t lbl[40];
        swprintf(lbl, 40, L"Quality %u", (unsigned)nd->venc_gif_q);
        insp_value_slider(ws, th, px + 12, px + pw - 14, y, lbl, 76, (float)nd->venc_gif_q, 1.0f, 100.0f, &ws->ih.r_insp_venc_q_val, &ws->ih.r_insp_venc_q, mpt);
        y += 28;
        swprintf(lbl, 40, L"Colors %u", (unsigned)nd->venc_gif_colors);
        insp_value_slider(ws, th, px + 12, px + pw - 14, y, lbl, 76, log2f((float)nd->venc_gif_colors), 1.0f, 8.0f,
                          &ws->ih.r_insp_venc_speed_val, &ws->ih.r_insp_venc_speed, mpt);
        y += 28;
        const int third = (pw - 26 - 8) / 3;
        for (int k = 0; k < 3; ++k) {
            const int x = px + 12 + k * (third + 4);
            ws->ih.r_insp_venc_rc[k] = (RECT){ x, y, k == 2 ? px + pw - 14 : x + third, y + 22 };
            draw_insp_box(ws, th, ws->ih.r_insp_venc_rc[k], wtxt(rata_gif_dither_name(k)), nd->venc_gif_dither == k, mpt);
        }
        y += 28;
        ws->ih.r_insp_venc_sub = (RECT){ px + 12, y, px + pw - 14, y + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_venc_sub, nd->venc_gif_once ? L"Plays once" : L"Plays in a loop", !nd->venc_gif_once, mpt);
        y += 30;
    }
    const wchar_t* hint = L"Wire the output into an Export node to record";
    if (rec) hint = L"Recording \u00B7 format settings are locked";
    else if (nd->venc_codec == RATA_VCODEC_AV1) hint = L"MP4 \u00B7 the smallest files \u00B7 older players may not open it";
    else if (nd->venc_codec == RATA_VCODEC_AV2) hint = L"MP4 \u00B7 experimental \u00B7 hardly any player opens it yet";
    else if (nd->venc_codec == RATA_VCODEC_MJPEG) hint = L"AVI \u00B7 every frame a key frame, ideal for editing";
    else if (nd->venc_codec == RATA_VCODEC_RAW) hint = L"AVI \u00B7 lossless RGB, about 6 MB per 1080p frame";
    else if (gif) hint = nd->scr_fps > 50u ? L"GIF \u00B7 no sound \u00B7 viewers play at most 50 fps, the rest is left out" : L"GIF \u00B7 no sound \u00B7 small sizes and 10 to 25 fps keep it light";
    insp_hint(ws, th, px, pw, y, hint, rec ? RGB(244, 63, 94) : th->text_muted);
    wchar_t applied[160];
    venc_applied_text(ws, idx, applied, 160);
    if (applied[0]) {          /* encoders round, cap or ignore settings */
        y = insp_applied(ws, th, px, pw, y + 20, applied) - 20;
    }
    return y + 26;
}

static int render_image_enc_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
                                      int px, int pw, int y, POINT mpt) {
    uint32_t rw = 1920u, rh = 1080u;
    rata_venc_size(ws->app, idx, &rw, &rh);
    const bool rec = node_is_recording(ws->app, idx);
    draw_preview_widget(ws, th, px, pw, y, rec, rw, rh);
    y += 184;

    const int third = (pw - 26 - 8) / 3;
    for (int k = 0; k < RATA_IMAGE_FORMAT_COUNT; ++k) {
        const int c = k % 3, x = px + 12 + c * (third + 4), ry = y + k / 3 * 26;
        ws->ih.r_insp_img_fmt[k] = (RECT){ x, ry, c == 2 ? px + pw - 14 : x + third, ry + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_img_fmt[k], wtxt(rata_image_format_name(k)), nd->img_fmt == k, mpt);
    }
    y += (RATA_IMAGE_FORMAT_COUNT + 2) / 3 * 26 + 2;

    const RataImageFormat fmt = (RataImageFormat)nd->img_fmt;
    const RataImageDepth  now = rata_image_depth(nd);
    const unsigned        has = rata_image_depths(fmt);
    int n = 0, i = 0;
    for (int d = 0; d < RATA_IMAGE_DEPTH_COUNT; ++d) n += has >> d & 1u;
    if (n > 1) {
        const int cw = (pw - 26 - 4 * (n - 1)) / n;
        for (int d = 0; d < RATA_IMAGE_DEPTH_COUNT; ++d) {
            if (!(has >> d & 1u)) continue;
            const int x = px + 12 + i * (cw + 4);
            ws->ih.r_insp_img_depth[d] = (RECT){ x, y, ++i == n ? px + pw - 14 : x + cw, y + 22 };
            draw_insp_box(ws, th, ws->ih.r_insp_img_depth[d], wtxt(rata_image_depth_name(fmt, d)), (int)now == d, mpt);
        }
        y += 28;
    }
    if (rata_image_has_quality(fmt) && fmt != RATA_IMAGE_JPEG) {
        wchar_t q_lbl[32];
        if (rata_image_lossless(fmt, nd->venc_jpeg_q)) swprintf(q_lbl, 32, L"Lossless");
        else       swprintf(q_lbl, 32, L"Quality %u", (unsigned)nd->venc_jpeg_q);
        insp_value_slider(ws, th, px + 12, px + pw - 14, y, q_lbl, 76, (float)nd->venc_jpeg_q, 1.0f, 100.0f,
                          &ws->ih.r_insp_venc_q_val, &ws->ih.r_insp_venc_q, mpt);
        y += 28;
    }
    if (fmt == RATA_IMAGE_JPEG) {
        wchar_t q_lbl[32], s_lbl[40];
        swprintf(q_lbl, 32, L"Quality %u", (unsigned)nd->venc_jpeg_q);
        insp_value_slider(ws, th, px + 12, px + pw - 120, y, q_lbl, 76, (float)nd->venc_jpeg_q, 1.0f, 100.0f,
                          &ws->ih.r_insp_venc_q_val, &ws->ih.r_insp_venc_q, mpt);
        ws->ih.r_insp_venc_sub = (RECT){ px + pw - 112, y, px + pw - 14, y + 22 };
        swprintf(s_lbl, 40, L"%hs \u25BE", rata_jpeg_sub_name(nd->venc_jpeg_sub));
        draw_insp_box(ws, th, ws->ih.r_insp_venc_sub, s_lbl, false, mpt);
        y += 28;
    }
    y = render_frame_size_rows(ws, th, nd, px, pw, y, mpt, true);
    wchar_t sf_lbl[48];
    ws->ih.r_insp_scr_filter = (RECT){ px + 12, y, px + pw - 14, y + 22 };
    swprintf(sf_lbl, 48, L"Scaling Filter: %ls \u25BE", rata_scaler_label(nd->scr_filter));
    draw_insp_box(ws, th, ws->ih.r_insp_scr_filter, sf_lbl, false, mpt);
    y += 30;

    static const wchar_t* const kHint[RATA_IMAGE_FORMAT_COUNT] = {
        L"PNG \u00B7 lossless", L"JPEG \u00B7 small files, for sharing", L"WebP \u00B7 lossless, smaller than PNG, slower to write",
        L"TIFF \u00B7 lossless, for print and editing", L"BMP \u00B7 uncompressed", L"EXR \u00B7 linear light in half floats, for compositing",
        L"JPEG XL \u00B7 small files, at 100 lossless", L"AVIF \u00B7 the smallest photos, for the web",
        L"AV2 in an AVIF file \u00B7 experimental, hardly any viewer opens it yet"
    };
    const wchar_t* hint = rec ? L"Recording \u00B7 format settings are locked" : fmt == RATA_IMAGE_PNG && now == RATA_IMAGE_HDR ? L"PNG \u00B7 BT.2100 PQ, for HDR viewers" : kHint[fmt];
    insp_hint(ws, th, px, pw, y, hint, rec ? RGB(244, 63, 94) : th->text_muted);
    y += 20;
    if (!rec) insp_hint(ws, th, px, pw, y, L"Wired into an Export node: the picture of the moment it starts", th->text_muted);
    return y + 26;
}

static int render_audio_enc_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
                                      int px, int pw, int y, POINT mpt) {
    bool rec = node_is_recording(ws->app, idx);
    int half = (pw - 30) / 2;
    ws->ih.r_insp_aenc_codec = (RECT){ px + 12, y, px + 12 + half, y + 22 };
    ws->ih.r_insp_aenc_sr    = (RECT){ px + 16 + half, y, px + pw - 14, y + 22 };
    wchar_t c_lbl[40], sr_lbl[40], b_lbl[40];
    swprintf(c_lbl, 40, L"Format: %ls \u25BE", wtxt(rata_audio_codec_name(nd->aenc_codec)));
    swprintf(sr_lbl, 40, L"%.1f kHz \u25BE", (double)(nd->aenc_sample_rate ? nd->aenc_sample_rate : 48000u) * 0.001);
    draw_insp_box(ws, th, ws->ih.r_insp_aenc_codec, c_lbl, false, mpt);
    draw_insp_box(ws, th, ws->ih.r_insp_aenc_sr, sr_lbl, false, mpt);
    y += 28;

    bool lossless = (nd->aenc_codec == RATA_ACODEC_FLAC || nd->aenc_codec == RATA_ACODEC_WAV);
    ws->ih.r_insp_aenc_bits = ws->ih.r_insp_aenc_br = ws->ih.r_insp_aenc_dither = ws->ih.r_insp_aenc_flac = (RECT){ 0, 0, 0, 0 };
    if (lossless) {
        /* sample format (WAV: int or float; FLAC: 16 / 24-bit) and dither for integer output */
        int fmt = nd->aenc_fmt;
        if (nd->aenc_codec == RATA_ACODEC_FLAC && fmt > 1) fmt = 1;
        bool can_dither = fmt < 2;
        ws->ih.r_insp_aenc_bits = (RECT){ px + 12, y, can_dither ? px + 12 + half : px + pw - 14, y + 22 };
        swprintf(b_lbl, 40, L"%hs \u25BE", rata_pcm_fmt_name(fmt));
        draw_insp_box(ws, th, ws->ih.r_insp_aenc_bits, b_lbl, false, mpt);
        if (can_dither) {
            wchar_t d_lbl[40];
            ws->ih.r_insp_aenc_dither = (RECT){ px + 16 + half, y, px + pw - 14, y + 22 };
            swprintf(d_lbl, 40, L"Dither: %hs \u25BE", rata_dither_name(nd->aenc_dither));
            draw_insp_box(ws, th, ws->ih.r_insp_aenc_dither, d_lbl, false, mpt);
        }
        if (nd->aenc_codec == RATA_ACODEC_FLAC) {
            y += 28;
            wchar_t f_lbl[48];
            ws->ih.r_insp_aenc_flac = (RECT){ px + 12, y, px + pw - 14, y + 22 };
            swprintf(f_lbl, 48, L"Compression: %u%ls \u25BE", (unsigned)nd->aenc_flac_level,
                     nd->aenc_flac_level == 0 ? L" (fastest)" : nd->aenc_flac_level == 8 ? L" (smallest)" : L"");
            draw_insp_box(ws, th, ws->ih.r_insp_aenc_flac, f_lbl, false, mpt);
        }
    } else {
        /* these encoders take 16-bit samples: dither counts here too */
        wchar_t d_lbl[40];
        ws->ih.r_insp_aenc_br     = (RECT){ px + 12, y, px + 12 + half, y + 22 };
        ws->ih.r_insp_aenc_dither = (RECT){ px + 16 + half, y, px + pw - 14, y + 22 };
        swprintf(b_lbl, 40, L"%u kbps \u25BE", (unsigned)nd->aenc_bitrate_kbps);
        swprintf(d_lbl, 40, L"Dither: %hs \u25BE", rata_dither_name(nd->aenc_dither));
        draw_insp_box(ws, th, ws->ih.r_insp_aenc_br, b_lbl, false, mpt);
        draw_insp_box(ws, th, ws->ih.r_insp_aenc_dither, d_lbl, false, mpt);
    }
    y += 28;
    wchar_t o_lbl[40];
    if (nd->aenc_offset_ms) swprintf(o_lbl, 40, L"Sync %+d ms", (int)nd->aenc_offset_ms);
    else                    swprintf(o_lbl, 40, L"Sync 0 ms");
    insp_value_slider(ws, th, px + 12, px + pw - 14, y, o_lbl, 92, (float)nd->aenc_offset_ms, -1000.0f, 1000.0f,
                      &ws->ih.r_insp_aenc_off_val, &ws->ih.r_insp_aenc_off, mpt);
    y += 28;
    if (nd->aenc_offset_ms) {
        insp_hint(ws, th, px, pw, y, nd->aenc_offset_ms > 0 ? L"The sound comes later than the picture" : L"The sound comes earlier than the picture", th->text_muted);
        y += 20;
    }
    const wchar_t* note = L"Wire L/R outputs into the right pins of an Export node";
    if (rec) note = L"Recording \u00B7 format settings are locked";
    else if (nd->aenc_codec == RATA_ACODEC_AAC) note = L"AAC uses 44.1 or 48 kHz and 96-192 kbps";
    else if (nd->aenc_codec == RATA_ACODEC_MP3) note = L"MP3 uses 44.1 or 48 kHz and 128-320 kbps";
    else if (nd->aenc_codec == RATA_ACODEC_FLAC) note = L"Lossless \u00B7 bit-exact, verified with an MD5";
    else if (nd->aenc_fmt >= 3) note = L"Float keeps overs above 0 dBFS (no clipping)";
    insp_hint(ws, th, px, pw, y, note, rec ? RGB(244, 63, 94) : th->text_muted);
    return y + 26;
}

static int render_export_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
                                   int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    RataExportStatus es;
    rata_export_get_status(idx, &es);
    bool rec = es.recording;
    const bool imgs = rata_export_only_images(ws->app, idx);      /* nothing that takes time */

    /* Record/Stop + status */
    ws->ih.r_insp_exp_rec = (RECT){ px + 12, y, rec ? px + 80 : px + 114, y + 26 };
    if (rec) {
        ws->ih.r_insp_exp_pause = (RECT){ px + 84, y, px + 114, y + 26 };
        draw_insp_box(ws, th, ws->ih.r_insp_exp_pause, es.paused ? L"\x25B6" : L"\x2759\x2759", es.paused, mpt);
    }
    RECT st_box = { px + 120, y, px + pw - 14, y + 26 };
    bool hov = PtInRect(&ws->ih.r_insp_exp_rec, mpt);
    COLORREF rec_bg = rec ? (hov ? RGB(220, 38, 38) : RGB(185, 28, 28)) : (hov ? RGB(244, 63, 94) : RGB(225, 29, 72));
    if (es.finishing) rec_bg = th->bg_chrome;
    rata_fill_round_rect(s, ws->ih.r_insp_exp_rec, 5.0f, rec_bg, es.finishing ? th->border : rec_bg, es.finishing ? 0.7f : 0.0f);
    rata_fill_round_rect(s, st_box, 5.0f, th->bg_chrome,
                         es.has_error ? th->danger : (rec ? RGB(244, 63, 94) : th->border), 0.8f);
    char check_msg[160] = "";
    bool ready = rata_export_check(ws->app, idx, check_msg, sizeof(check_msg));
    wchar_t st_w[200] = L"";
    if (rec) {
        uint32_t sec = (uint32_t)(es.elapsed_ms / 1000ULL);
        const wchar_t* rend = (es.gpu_encoders && es.cpu_encoders) ? L" \u00B7 GPU+CPU" :
                              es.gpu_encoders ? L" \u00B7 GPU" : (es.cpu_encoders ? L" \u00B7 CPU" : L"");
        wchar_t av[32] = L"";
        if (es.av_valid) swprintf(av, 32, L" \u00B7 A/V %+.1f ms", (double)es.av_offset_us / 1000.0);
        swprintf(st_w, 200, es.paused ? L"Paused %02u:%02u:%02u \u00B7 %d file%ls%ls%ls" : L"\x25CF %02u:%02u:%02u \u00B7 %d file%ls%ls%ls",
                 (unsigned)(sec / 3600u), (unsigned)((sec / 60u) % 60u),
                 (unsigned)(sec % 60u), es.num_files, es.num_files == 1 ? L"" : L"s", rend, av);
    } else if (es.status_text[0]) {
        MultiByteToWideChar(CP_UTF8, 0, es.status_text, -1, st_w, 200);
    } else {
        swprintf(st_w, 200, ready ? L"Ready" : L"Not ready");
    }
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_exp_rec, es.finishing ? L"Saving..." : (rec ? L"\x25A0 Stop" : imgs ? L"Save image" : L"\x25CF Record"),
                   es.finishing ? th->text_muted : RGB(255, 255, 255), ws->f_bold, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, st_box, st_w, es.has_error ? th->danger : (rec ? RGB(244, 63, 94) : th->text_soft),
                   ws->f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    y += 32;
    if (!rec && !es.finishing && !ready && check_msg[0]) {
        wchar_t wm[160];
        MultiByteToWideChar(CP_UTF8, 0, check_msg, -1, wm, 160);
        insp_hint(ws, th, px, pw, y, wm, RGB(251, 191, 36));
        y += 22;
    }
    if (rec) {
        wchar_t wm[200];
        if (es.has_error && es.status_text[0]) {
            MultiByteToWideChar(CP_UTF8, 0, es.status_text, -1, wm, 200);
            insp_hint(ws, th, px, pw, y, wm, th->danger);
            y += 20;
        }
        bool low = es.remain_s < 300u;      /* the disk is full in less than 5 minutes */
        int  n   = swprintf(wm, 200, L"%.2f GB", (double)es.bytes_written * 1e-9);
        if (n > 0 && es.remain_s != UINT32_MAX) {
            if (es.remain_s >= 360000u)     n += swprintf(wm + n, 200 - n, L" · room for 100 h or more");
            else if (es.remain_s >= 3600u)  n += swprintf(wm + n, 200 - n, L" · room for %u h %02u min", (unsigned)(es.remain_s / 3600u), (unsigned)(es.remain_s / 60u % 60u));
            else                            n += swprintf(wm + n, 200 - n, low ? L" · disk full in %u:%02u" : L" · room for %u:%02u min", (unsigned)(es.remain_s / 60u), (unsigned)(es.remain_s % 60u));
        }
        insp_hint(ws, th, px, pw, y, wm, low ? th->danger : th->text_soft);
        y += 20;
        if (es.dropped_frames || es.lost_audio_ms) {
            swprintf(wm, 200, L"Too slow: %llu frames dropped, %u ms of sound lost", (unsigned long long)es.dropped_frames, (unsigned)es.lost_audio_ms);
            insp_hint(ws, th, px, pw, y, wm, RGB(251, 191, 36));
            y += 20;
        }
        if (es.enc_text[0]) {
            MultiByteToWideChar(CP_UTF8, 0, es.enc_text, -1, wm, 200);
            y = insp_applied(ws, th, px, pw, y, wm);
        }
        y += 4;
    }

    /* Mode + same folder */
    int half = (pw - 30) / 2;
    if (!imgs) {
        wchar_t m_lbl[40];
        ws->ih.r_insp_exp_mode = (RECT){ px + 12, y, px + 12 + half, y + 22 };
        swprintf(m_lbl, 40, L"Mode: %ls \u25BE", wtxt(rata_export_mode_name(nd->exp_mode)));
        draw_insp_box(ws, th, ws->ih.r_insp_exp_mode, m_lbl, false, mpt);
    }
    ws->ih.r_insp_exp_same = (RECT){ imgs ? px + 12 : px + 16 + half, y, px + pw - 14, y + 22 };
    draw_insp_box(ws, th, ws->ih.r_insp_exp_same, L"Same folder", nd->exp_same_dir, mpt);
    y += 28;

    /* A long recording cut into several files: whichever comes first */
    wchar_t s_lbl[64];
    if (!imgs) {
        ws->ih.r_insp_exp_split_min = (RECT){ px + 12, y, px + 12 + half, y + 22 };
        ws->ih.r_insp_exp_split_mb  = (RECT){ px + 16 + half, y, px + pw - 14, y + 22 };
        if (nd->exp_split_min) swprintf(s_lbl, 64, L"New file: %u min", (unsigned)nd->exp_split_min);
        else                   swprintf(s_lbl, 64, L"Cut by time: Off");
        draw_insp_box(ws, th, ws->ih.r_insp_exp_split_min, s_lbl, nd->exp_split_min != 0, mpt);
        if (nd->exp_split_mb)  swprintf(s_lbl, 64, L"New file: %.2f GB", (double)nd->exp_split_mb * 0.001);
        else                   swprintf(s_lbl, 64, L"Cut by size: Off");
        draw_insp_box(ws, th, ws->ih.r_insp_exp_split_mb, s_lbl, nd->exp_split_mb != 0, mpt);
        y += 28;
    }

    wchar_t f_lbl[96];
    if (nd->exp_same_dir || (!imgs && nd->exp_mode != RATA_EXPORT_SPLIT)) {
        /* exp_dir: the shared folder, or the single file's folder */
        const bool here = rata_share_mine(nd->owner);
        ws->ih.r_insp_exp_dir  = (RECT){ px + 12, y, here ? px + pw - 74 : px + pw - 14, y + 22 };
        if (here) ws->ih.r_insp_exp_open = (RECT){ px + pw - 68, y, px + pw - 14, y + 22 };
        folder_label(nd->exp_dir, f_lbl, 96);
        draw_insp_box(ws, th, ws->ih.r_insp_exp_dir, f_lbl, false, mpt);
        if (here) draw_insp_box(ws, th, ws->ih.r_insp_exp_open, L"Open", false, mpt);
        y += 28;
        if (!nd->exp_same_dir) {
            insp_hint(ws, th, px, pw, y, L"Folder of the single file", th->text_muted);
            y += 20;
        }
    }

    bool split  = (nd->exp_mode != RATA_EXPORT_SINGLE);
    bool single = (nd->exp_mode != RATA_EXPORT_SPLIT) && !imgs;
    if (single) {
        draw_insp_sep(s, th, px, pw, y + 4);
        y += 12;
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 18 }, L"Single file (all encoders)",
                       th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
        y += 22;
        ws->ih.r_insp_exp_mix_name = (RECT){ px + 12, y, px + pw - 14, y + 22 };
        wchar_t n_lbl[96], wn[64] = L"";
        MultiByteToWideChar(CP_UTF8, 0, nd->exp_mix_name, -1, wn, 64);
        swprintf(n_lbl, 96, wn[0] ? L"Name: %ls" : L"Name: (click to set)", wn);
        draw_insp_box(ws, th, ws->ih.r_insp_exp_mix_name, n_lbl, false, mpt);
        y += 28;
        ws->ih.r_insp_exp_tracks = (RECT){ px + 12, y, px + pw - 14, y + 22 };
        swprintf(n_lbl, 96, L"Audio tracks: %ls ▾", wtxt(rata_export_tracks_name(nd->exp_tracks)));
        draw_insp_box(ws, th, ws->ih.r_insp_exp_tracks, n_lbl, false, mpt);
        y += 28;
    }

    bool one_gif = false;
    for (int i = 0; i < RATA_EXPORT_MAX_FILES; ++i) {
        const int e = nd->exp_files[i].enc_node;
        if (e >= 0 && e < RATA_MAX_NODES && ws->app->nodes[e].used && ws->app->nodes[e].kind == RATA_NODE_VIDEO_ENC) one_gif |= ws->app->nodes[e].venc_codec == RATA_VCODEC_GIF;
    }
    int nsec = 0;
    for (int i = 0; i < RATA_EXPORT_MAX_FILES; ++i) {
        const RataExportFile* ef = &nd->exp_files[i];
        if (ef->enc_node < 0 || ef->enc_node >= RATA_MAX_NODES || !ws->app->nodes[ef->enc_node].used) continue;
        const RataNode* en = &ws->app->nodes[ef->enc_node];
        nsec++;
        draw_insp_sep(s, th, px, pw, y + 4);
        y += 12;
        bool is_v = (en->kind == RATA_NODE_VIDEO_ENC);
        wchar_t hdr[64], wname[64] = L"";
        MultiByteToWideChar(CP_UTF8, 0, en->name, -1, wname, 64);
        const bool is_i = en->kind == RATA_NODE_IMAGE_ENC;
        if (is_i) swprintf(hdr, 64, L"%ls \u00B7 %ls", wname, wtxt(rata_image_format_name(en->img_fmt)));
        else if (is_v) swprintf(hdr, 64, L"%ls \u00B7 %ls", wname, wtxt(rata_video_codec_name(en->venc_codec)));
        else      swprintf(hdr, 64, L"%ls \u00B7 %ls", wname, wtxt(rata_audio_codec_name(en->aenc_codec)));
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 14, y + 18 }, hdr, th->text, ws->f_bold,
                       DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
        y += 22;
        if (!split && !is_i) {              /* an image is always a file of its own */
            insp_hint(ws, th, px, pw, y, is_v ? L"Picture of the single file" :
                      one_gif ? L"Left out: a GIF has no sound" :
                      nd->exp_tracks == RATA_TRACKS_MIXED ? L"Mixed into the single file" :
                      nd->exp_tracks == RATA_TRACKS_SEPARATE ? L"A track of the single file" : L"In the mix, and a track of its own", th->text_muted);
            y += 22;
            continue;
        }
        if (!nd->exp_same_dir) {
            ws->ih.r_insp_exp_sec_dir[i] = (RECT){ px + 12, y, px + pw - 14, y + 22 };
            folder_label(rata_text_w_get(ef->dir), f_lbl, 96);
            draw_insp_box(ws, th, ws->ih.r_insp_exp_sec_dir[i], f_lbl, false, mpt);
            y += 28;
        }
        ws->ih.r_insp_exp_sec_name[i] = (RECT){ px + 12, y, px + pw - 14, y + 22 };
        wchar_t n_lbl[96], wn[64] = L"";
        MultiByteToWideChar(CP_UTF8, 0, rata_text_get(ef->name), -1, wn, 64);
        const wchar_t* ext = is_i ? rata_image_ext((RataImageFormat)en->img_fmt) : is_v ? rata_video_codec_ext(en->venc_codec) : rata_audio_codec_ext(en->aenc_codec);
        if (wn[0]) swprintf(n_lbl, 96, is_i ? L"Name: %ls.%ls" : L"Name: %ls%ls", wn, ext);
        else       swprintf(n_lbl, 96, L"Name: (click to set)");
        draw_insp_box(ws, th, ws->ih.r_insp_exp_sec_name[i], n_lbl, false, mpt);
        y += 28;
    }
    if (nsec == 0) {
        insp_hint(ws, th, px, pw, y + 6, L"Wire a Video or Image Encoder (left pin) or Audio Encoder (right pins)", th->text_muted);
        y += 30;
    }
    return y + 8;
}
static const wchar_t* link_state_text(RataStreamLinkState s) {
    switch (s) {
    case RATA_LINK_STARTING: return L"starting";
    case RATA_LINK_ON:       return L"on";
    case RATA_LINK_RETRYING: return L"reconnecting";
    case RATA_LINK_ERROR:    return L"error";
    default:                 return L"off";
    }
}

/* Stream node: Go Live / End, virtual camera, server (service, URL, key) */
static int render_stream_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
                                   int px, int pw, int y, POINT mpt) {
    RataSurface* s = &ws->surf;
    RataStreamStatus ss;
    rata_stream_get_status(idx, &ss);
    bool live = ss.live;

    /* Go Live / End + status */
    ws->ih.r_insp_str_go = (RECT){ px + 12, y, px + 114, y + 26 };
    RECT st_box = { px + 120, y, px + pw - 14, y + 26 };
    bool hov = PtInRect(&ws->ih.r_insp_str_go, mpt);
    COLORREF go_bg = live ? (hov ? RGB(220, 38, 38) : RGB(185, 28, 28)) : (hov ? RGB(132, 204, 22) : RGB(101, 163, 13));
    rata_fill_round_rect(s, ws->ih.r_insp_str_go, 5.0f, go_bg, go_bg, 0.0f);
    rata_fill_round_rect(s, st_box, 5.0f, th->bg_chrome, ss.has_error ? th->danger : (live ? RGB(132, 204, 22) : th->border), 0.8f);
    char check_msg[160] = "";
    bool ready = rata_stream_check(ws->app, idx, check_msg, sizeof(check_msg));
    wchar_t st_w[200] = L"";
    if (live) {
        uint32_t sec = (uint32_t)(ss.elapsed_ms / 1000ULL);
        wchar_t parts[120] = L"";
        if (nd->str_vcam) {
            wchar_t p[48];
            swprintf(p, 48, L" \u00B7 Camera %ls (%u)", link_state_text(ss.vcam), (unsigned)ss.vcam_clients);
            wcscat(parts, p);
        }
        if (nd->str_rtmp) {
            wchar_t p[64];
            if (ss.rtmp == RATA_LINK_ON && ss.rtmp_dropped)
                swprintf(p, 64, L" \u00B7 Server %u kbps \u00B7 %u dropped", (unsigned)ss.rtmp_kbps, (unsigned)ss.rtmp_dropped);
            else if (ss.rtmp == RATA_LINK_ON) swprintf(p, 64, L" \u00B7 Server %u kbps", (unsigned)ss.rtmp_kbps);
            else                         swprintf(p, 64, L" \u00B7 Server %ls", link_state_text(ss.rtmp));
            wcscat(parts, p);
        }
        swprintf(st_w, 200, L"\x25CF %02u:%02u:%02u%ls", (unsigned)(sec / 3600u), (unsigned)((sec / 60u) % 60u),
                 (unsigned)(sec % 60u), parts);
    } else if (ss.status_text[0]) {
        MultiByteToWideChar(CP_UTF8, 0, ss.status_text, -1, st_w, 200);
    } else {
        swprintf(st_w, 200, ready ? L"Ready" : L"Not ready");
    }
    GdiFlush();
    rata_draw_text(s->hdc, ws->ih.r_insp_str_go, live ? L"\x25A0 End" : L"\x25CF Go Live",
                   RGB(255, 255, 255), ws->f_bold, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, st_box, st_w, ss.has_error ? th->danger : (live ? RGB(163, 230, 53) : th->text_soft),
                   ws->f_sm, DT_CENTER | DT_VCENTER | DT_END_ELLIPSIS);
    y += 32;
    if (!live && !ready && check_msg[0]) {
        wchar_t wm[160];
        MultiByteToWideChar(CP_UTF8, 0, check_msg, -1, wm, 160);
        insp_hint(ws, th, px, pw, y, wm, RGB(251, 191, 36));
        y += 22;
    }
    if (live && nd->str_rtmp && ss.rtmp != RATA_LINK_ON && ss.status_text[0]) {
        /* Connecting, reconnecting or the server's refusal */
        wchar_t wm[160];
        MultiByteToWideChar(CP_UTF8, 0, ss.status_text, -1, wm, 160);
        insp_hint(ws, th, px, pw, y, wm, ss.rtmp == RATA_LINK_STARTING ? th->text_soft : RGB(251, 191, 36));
        y += 22;
    }

    /* Virtual camera */
    draw_insp_sep(s, th, px, pw, y + 4);
    y += 12;
    wchar_t cam_nm[80], cam_lbl[120];
    rata_stream_cam_name(nd, cam_nm, 80);
    swprintf(cam_lbl, 120, nd->str_vcam ? L"\x2713 Virtual Camera \u00B7 %ls" : L"Virtual Camera \u00B7 %ls", cam_nm);
    ws->ih.r_insp_str_vcam = (RECT){ px + 12, y, px + pw - 14, y + 22 };
    draw_insp_box(ws, th, ws->ih.r_insp_str_vcam, cam_lbl, nd->str_vcam, mpt);
    y += 26;
    ws->ih.r_insp_str_install = (RECT){ 0, 0, 0, 0 };
    {
        char why[96] = "";
        wchar_t hint[160];
        if (!rata_share_mine(nd->owner)) {
            insp_hint(ws, th, px, pw, y, nd->str_cam_reg == RATA_VCAM_REGISTERED ? L"For the programs of its computer" : L"Not registered: that is done from its computer", nd->str_cam_reg == RATA_VCAM_REGISTERED ? th->text_muted : RGB(251, 191, 36));
            y += 22;
        } else if (!rata_stream_vcam_supported(why, sizeof(why))) {
            MultiByteToWideChar(CP_UTF8, 0, why, -1, hint, 120);
            insp_hint(ws, th, px, pw, y, hint, RGB(251, 191, 36));
            y += 22;
        } else if (nd->str_cam_reg != RATA_VCAM_REGISTERED) {
            ws->ih.r_insp_str_install = (RECT){ px + 12, y, px + pw - 14, y + 22 };
            draw_insp_box(ws, th, ws->ih.r_insp_str_install,
                          nd->str_cam_reg == RATA_VCAM_REG_ELSEWHERE ? L"\u26A0 Register Camera again (RATA moved)" : L"Register Camera (Windows asks once)",
                          false, mpt);
            y += 26;
        } else {
            swprintf(hint, 160, L"Pick \u201C%ls\u201D in Meet, Teams, Zoom, Discord...", cam_nm);
            insp_hint(ws, th, px, pw, y, hint, th->text_muted);
            y += 20;
            ws->ih.r_insp_str_install = (RECT){ px + pw - 90, y, px + pw - 14, y + 18 };
            GdiFlush();
            rata_draw_text(s->hdc, ws->ih.r_insp_str_install, L"Unregister",
                           PtInRect(&ws->ih.r_insp_str_install, mpt) ? th->danger : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
            if (live && nd->str_vcam) {
                wchar_t cs[96];
                swprintf(cs, 96, ss.vcam_clients ? L"In use \u00B7 %llu frames sent" : L"Waiting for an app \u00B7 %llu frames ready",
                         (unsigned long long)(ss.vcam_clients ? ss.vcam_sent : ss.vcam_frames));
                insp_hint(ws, th, px, pw - 80, y, cs, ss.vcam_clients ? RGB(163, 230, 53) : th->text_soft);
            }
            y += 22;
        }
    }

    /* Server */
    draw_insp_sep(s, th, px, pw, y + 4);
    y += 12;
    int half = (pw - 30) / 2;
    ws->ih.r_insp_str_rtmp    = (RECT){ px + 12, y, px + 12 + half, y + 22 };
    ws->ih.r_insp_str_service = (RECT){ px + 16 + half, y, px + pw - 14, y + 22 };
    draw_insp_box(ws, th, ws->ih.r_insp_str_rtmp, nd->str_rtmp ? L"\x2713 Server" : L"Server", nd->str_rtmp, mpt);
    wchar_t sv_lbl[48];
    swprintf(sv_lbl, 48, L"%ls \u25BE", wtxt(rata_stream_service_name(nd->str_service)));
    draw_insp_box(ws, th, ws->ih.r_insp_str_service, sv_lbl, false, mpt);
    y += 28;

    wchar_t u_lbl[300];
    if (nd->str_service == RATA_STREAM_CUSTOM) {
        ws->ih.r_insp_str_server = (RECT){ px + 12, y, px + pw - 14, y + 22 };
        wchar_t wu[260] = L"";
        MultiByteToWideChar(CP_UTF8, 0, nd->str_server, -1, wu, 260);
        swprintf(u_lbl, 300, wu[0] ? L"URL: %ls" : L"URL: (click to set)", wu);
        draw_insp_box(ws, th, ws->ih.r_insp_str_server, u_lbl, false, mpt);
        y += 28;
    } else {
        ws->ih.r_insp_str_server = (RECT){ 0, 0, 0, 0 };
        wchar_t wu[260] = L"";
        MultiByteToWideChar(CP_UTF8, 0, rata_stream_service_url(nd->str_service), -1, wu, 260);
        insp_hint(ws, th, px, pw, y, wu, th->text_muted);
        y += 22;
    }
    ws->ih.r_insp_str_key = (RECT){ px + 12, y, px + pw - 14, y + 22 };
    size_t kl = strlen(nd->str_key);
    if (kl) swprintf(u_lbl, 300, L"Key: \x2022\x2022\x2022\x2022\x2022\x2022\x2022\x2022 (%u chars)", (unsigned)kl);
    else    swprintf(u_lbl, 300, nd->str_service == RATA_STREAM_CUSTOM ? L"Key: (optional, click to set)" : L"Key: (click to set)");
    draw_insp_box(ws, th, ws->ih.r_insp_str_key, u_lbl, false, mpt);
    y += 28;
    insp_hint(ws, th, px, pw, y, L"The key is stored encrypted for your Windows user", th->text_muted);
    y += 22;

    /* What happens when the connection cannot keep up */
    ws->ih.r_insp_str_dyn = (RECT){ px + 12, y, nd->str_dyn ? px + 12 + half : px + pw - 14, y + 22 };
    draw_insp_box(ws, th, ws->ih.r_insp_str_dyn, nd->str_dyn ? L"\x2713 Adapt bitrate" : L"Adapt bitrate to the connection", nd->str_dyn, mpt);
    if (nd->str_dyn) {
        ws->ih.r_insp_str_min = (RECT){ px + 16 + half, y, px + pw - 14, y + 22 };
        if (nd->str_min_kbps) swprintf(u_lbl, 300, L"Lowest: %.1f Mbps", (double)nd->str_min_kbps * 0.001);
        else                  swprintf(u_lbl, 300, L"Lowest: Auto");
        draw_insp_box(ws, th, ws->ih.r_insp_str_min, u_lbl, false, mpt);
    }
    y += 28;
    if (live && nd->str_rtmp) {
        if (ss.rtmp_set_kbps && ss.rtmp_video_kbps < ss.rtmp_set_kbps) {
            swprintf(u_lbl, 300, L"Slow connection: video at %u of %u kbps", (unsigned)ss.rtmp_video_kbps, (unsigned)ss.rtmp_set_kbps);
            insp_hint(ws, th, px, pw, y, u_lbl, RGB(251, 191, 36));
            y += 20;
        }
        if (ss.rtmp_dropped || ss.enc_dropped) {
            swprintf(u_lbl, 300, L"Frames dropped: %u connection, %u encoder", (unsigned)ss.rtmp_dropped, (unsigned)ss.enc_dropped);
            insp_hint(ws, th, px, pw, y, u_lbl, RGB(251, 191, 36));
            y += 20;
        }
        if (ss.enc_text[0]) {
            MultiByteToWideChar(CP_UTF8, 0, ss.enc_text, -1, u_lbl, 300);
            y = insp_applied(ws, th, px, pw, y, u_lbl);
        }
    } else if (nd->str_rtmp) {
        insp_hint(ws, th, px, pw, y, L"Servers always get H.264 at a constant bitrate", th->text_muted);
        y += 20;
    }
    return y + 8;
}

/* Level of an audio node, L over R, -60 .. 0 dBFS, with the peak in dB (red: it clipped) */
static int insp_level(RataWinState* ws, const RataTheme* th, int idx, bool to_app, const wchar_t* lbl, int px, int pw, int y) {
    RataSurface* s = &ws->surf;
    float    pk[2];
    uint32_t clips = 0u;
    rata_audio_node_level(ws->audio, idx, to_app, pk, &clips);
    const int x0 = px + 74, x1 = px + pw - 70;
    float mx = pk[0] > pk[1] ? pk[0] : pk[1];
    ws->ih.r_insp_level[to_app ? 1 : 0] = (RECT){ x0, y, px + pw - 14, y + 18 };
    for (int c = 0; c < 2; ++c) {
        int   yy = y + 3 + c * 7;
        float db = pk[c] > 0.001f ? 20.0f * log10f(pk[c]) : -60.0f;
        float t  = (db + 60.0f) / 60.0f;
        t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
        rata_fill_rect(s, (RECT){ x0, yy, x1, yy + 5 }, th->bg_chrome, 1.0f);
        rata_fill_rect(s, (RECT){ x0, yy, x0 + (int)(t * (float)(x1 - x0)), yy + 5 }, pk[c] >= 0.9999f ? th->danger : th->accent, 1.0f);
    }
    wchar_t v[24];
    if (mx > 0.001f) swprintf(v, 24, L"%.1f dB", 20.0f * log10f(mx));
    else             swprintf(v, 24, L"\u2013");
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, x0 - 4, y + 18 }, lbl, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ x1 + 4, y, px + pw - 14, y + 18 }, v, clips > s_clip_seen[idx][to_app ? 1 : 0] ? th->danger : th->text_soft, ws->f_sm, DT_RIGHT | DT_VCENTER);
    return y + 22;
}

/* A node of another computer of the shared workspace */
static int insp_net(RataWinState* ws, const RataTheme* th, const RataNode* nd, int who, const RataAudioStreamInfo* in, int px, int pw, int y) {
    const COLORREF amber = RGB(217, 119, 6);
    char    s[160];
    wchar_t l[160];
    const RataPerson* p = rata_share_person(ws->share, who);
    if (!p) {
        insp_hint(ws, th, px, pw, y, L"Its computer is not here now", amber);
        return y + 20;
    }
    snprintf(s, sizeof(s), nd->kind == RATA_NODE_OUTPUT ? "Plays on %s's computer" : nd->kind == RATA_NODE_EXPORT ? "Recorded and saved on %s's computer" :
             nd->kind == RATA_NODE_STREAM ? "Sent from %s's computer" : "On %s's computer", p->name);
    if (MultiByteToWideChar(CP_UTF8, 0, s, -1, l, 160) > 0) insp_hint(ws, th, px, pw, y, l, th->text_soft);
    y += 18;
    if (!in || in->state == RATA_STREAM_NONE) return y + 4;
    if (in->state != RATA_STREAM_RUNNING) {
        insp_hint(ws, th, px, pw, y, L"Nothing comes from it over the network yet", amber);
        return y + 22;
    }
    swprintf(l, 160, L"Network \u00B7 %.1f kHz \u00B7 32-bit float \u00B7 latency %.1f ms", (double)in->sample_rate * 0.001, (double)in->latency_ms);
    insp_hint(ws, th, px, pw, y, l, th->text_muted);
    y += 18;
    if (in->underruns + in->overruns > 0u) {
        swprintf(l, 160, L"Dropouts: %u", in->underruns + in->overruns);
        insp_hint(ws, th, px, pw, y, l, amber);
        y += 18;
    }
    return y + 4;
}

/* Group Voice: what one says, and everyone else. A click on them is not to hear them */
static int insp_voice(RataWinState* ws, const RataTheme* th, int idx, int px, int pw, int y, POINT mpt) {
    const COLORREF amber = RGB(217, 119, 6);
    const RataAppState* st = ws->app;
    RataSurface* s = &ws->surf;
    bool in = false, out = false;
    for (int w = 0; w < rata_top.wires; ++w) {
        if (!st->wires[w].used) continue;
        if (st->wires[w].dst_node == idx) in = true;
        if (st->wires[w].src_node == idx) out = true;
    }
    y = insp_level(ws, th, idx, false, L"You", px, pw, y);
    if (!in)  { insp_hint(ws, th, px, pw, y, L"Wire your microphone to its top to be heard", amber); y += 18; }
    if (!out) { insp_hint(ws, th, px, pw, y, L"Wire its bottom to your headphones to hear the others", amber); y += 18; }
    y += 4;
    draw_insp_sep(s, th, px, pw, y);
    y += 8;
    int n = 0;
    for (int i = 0; i < rata_top.nodes && ws->ih.bus_ui_cnt < 48; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (i == idx || !nd->used || nd->kind != RATA_NODE_VOICE) continue;
        const int who = rata_share_owner(ws->share, nd->owner);
        const RataPerson* p = rata_share_person(ws->share, who);
        if (!p) continue;
        const bool off = rata_audio_voice_is_off(ws->audio, i);
        RataAudioStreamInfo si;
        float   pk[2];
        wchar_t v[48] = L"";
        rata_audio_node_stream(ws->audio, i, &si);
        rata_audio_node_level(ws->audio, i, false, pk, NULL);
        const RECT r = { px + 12, y, px + pw - 14, y + 30 };
        const bool hov = PtInRect(&r, mpt);
        rata_fill_round_rect(s, r, 5.0f, hov ? th->bg_hover : th->bg_chrome, th->border, 0.7f);
        rata_draw_circle_aa(s, (float)r.left + 12.0f, (float)y + 11.0f, 4.0f, rata_share_color(who), off ? 0.35f : 1.0f);
        const float mx = pk[0] > pk[1] ? pk[0] : pk[1];
        float t = mx > 0.001f ? (20.0f * log10f(mx) + 60.0f) / 60.0f : 0.0f;
        t = t > 1.0f ? 1.0f : t;
        rata_fill_rect(s, (RECT){ r.left + 8, r.bottom - 7, r.right - 8, r.bottom - 4 }, th->bg_surface, 1.0f);
        if (!off) rata_fill_rect(s, (RECT){ r.left + 8, r.bottom - 7, r.left + 8 + (int)(t * (float)(r.right - r.left - 16)), r.bottom - 4 }, th->accent, 1.0f);
        if (off)                                   swprintf(v, 48, L"Not heard here");
        else if (nd->muted)                        swprintf(v, 48, L"Muted");
        else if (si.state == RATA_STREAM_RUNNING)  swprintf(v, 48, L"%.1f ms", (double)si.latency_ms);
        GdiFlush();
        rata_draw_text_utf8(s->hdc, (RECT){ r.left + 22, y + 1, r.right - 100, y + 21 }, p->name, off ? th->text_muted : th->text, ws->f_sm, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS);
        rata_draw_text(s->hdc, (RECT){ r.right - 110, y + 1, r.right - 8, y + 21 }, v, off ? amber : th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
        const int k = ws->ih.bus_ui_cnt++;
        ws->ih.bus_ui[k].r = r; ws->ih.bus_ui[k].what = 0; ws->ih.bus_ui[k].val = i;
        y += 34;
        n++;
    }
    insp_hint(ws, th, px, pw, y, n ? L"Click on someone not to hear them \u00B7 only here" : L"Nobody else is here yet", th->text_muted);
    return y + 26;
}

/* Input / Loopback / App / Output: what the stream is doing, and which channels of the device */
static int insp_stream(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd, int px, int pw, int y, POINT mpt) {
    static const wchar_t* const kState[7] = {
        L"", L"Opening\u2026", L"", L"Device not available \u00B7 trying again",
        L"In use by another program in exclusive mode", L"Blocked by the Windows privacy settings", L"The app is not running"
    };
    const COLORREF amber = RGB(217, 119, 6);
    RataAudioStreamInfo in;
    int who = -1;
    rata_audio_node_stream(ws->audio, idx, &in);
    if (rata_canvas_node_elsewhere(ws->app, nd, &who)) return insp_net(ws, th, nd, who, &in, px, pw, y);
    const bool file = rata_node_is_media(nd);
    if (in.state != RATA_STREAM_RUNNING) {
        if (file && in.state == RATA_STREAM_NO_DEVICE) insp_hint(ws, th, px, pw, y, L"Its sound cannot be read \u00B7 trying again", amber);
        else if (in.state > 0 && in.state < 7) insp_hint(ws, th, px, pw, y, kState[in.state], in.state == RATA_STREAM_OPENING ? th->text_muted : amber);
        return in.state == RATA_STREAM_NONE ? y : y + 20;
    }

    uint32_t pairs = nd->kind == RATA_NODE_APP ? 0u : in.channels / 2u;
    if (pairs > 16u) pairs = 16u;
    if (pairs > 1u || nd->ch_pair) {
        const int bw = (pw - 26 - 4 * 4) / 5;
        for (uint32_t i = 0; i <= (pairs > nd->ch_pair ? pairs : nd->ch_pair) && i < 17u; ++i) {
            wchar_t l[16];
            if (i == 0u) swprintf(l, 16, L"Auto");
            else         swprintf(l, 16, L"%u\u2013%u", 2u * i - 1u, 2u * i);
            int bx = px + 12 + (int)(i % 5u) * (bw + 4), by = y + (int)(i / 5u) * 24;
            ws->ih.r_insp_ch_pair[i] = (RECT){ bx, by, bx + bw, by + 20 };
            draw_insp_box(ws, th, ws->ih.r_insp_ch_pair[i], l, nd->ch_pair == i, mpt);
        }
        y += ((int)(pairs > nd->ch_pair ? pairs : nd->ch_pair) / 5 + 1) * 24 + 4;
    }

    wchar_t l[128], ch[48] = L"";
    if (file) {
        if (in.downmix) swprintf(l, 128, L"%u channels to stereo", in.channels);
        else if (in.channels > 2) swprintf(l, 128, L"Channels %u\u2013%u of %u", in.ch_left, in.ch_right, in.channels);
        if (in.channels > 2) { insp_hint(ws, th, px, pw, y, l, th->text_muted); y += 18; }
        return y + 4;
    }
    if (in.downmix)           swprintf(ch, 48, L" \u00B7 %u channels to stereo", in.channels);
    else if (in.channels > 2) swprintf(ch, 48, L" \u00B7 channels %u\u2013%u of %u", in.ch_left, in.ch_right, in.channels);
    swprintf(l, 128, L"%ls \u00B7 %.1f kHz \u00B7 %u-bit%ls%ls", in.exclusive ? L"Exclusive" : L"Shared", (double)in.sample_rate * 0.001,
             in.bits, in.is_float ? L" float" : L"", ch);
    insp_hint(ws, th, px, pw, y, l, th->text_soft);
    y += 18;
    swprintf(l, 128, L"Latency %.1f ms \u00B7 clock %+.0f ppm", (double)in.latency_ms, (double)in.drift_ppm);
    insp_hint(ws, th, px, pw, y, l, th->text_muted);
    y += 18;
    if (in.excl_refused) {
        insp_hint(ws, th, px, pw, y, L"The device refused exclusive mode", amber);
        y += 18;
    }
    if (!in.exclusive && (nd->kind == RATA_NODE_INPUT || nd->kind == RATA_NODE_OUTPUT)) {
        insp_hint(ws, th, px, pw, y, in.raw ? L"Without effects of Windows or the driver" : L"The device does not let its effects be skipped", th->text_muted);
        y += 18;
    }
    /* A stream of RATA that skips them already has nothing to win here */
    if (nd->enh_off || nd->kind == RATA_NODE_LOOPBACK || nd->kind == RATA_NODE_APP || (!in.raw && !in.exclusive)) {
        ws->ih.r_insp_enh = (RECT){ px + 12, y + 2, px + pw - 14, y + 24 };
        draw_insp_box(ws, th, ws->ih.r_insp_enh, nd->enh_off ? L"\u2713 Windows enhancements off while RATA is open" : L"Turn off Windows enhancements while RATA is open", nd->enh_off, mpt);
        y += 30;
        if (nd->enh_off && rata_enhance_refused()) {
            insp_hint(ws, th, px, pw, y, L"Windows did not let them be turned off", amber);
            y += 18;
        }
    }
    if (in.underruns + in.overruns > 0u) {
        swprintf(l, 128, L"Dropouts: %u \u00B7 a larger Buf helps", in.underruns + in.overruns);
        insp_hint(ws, th, px, pw, y, l, amber);
        y += 18;
    }
    return y + 4;
}

/* A row of boxes of which one is on */
static int bus_boxes(RataWinState* ws, const RataTheme* th, const wchar_t* lbl, int what, const wchar_t* const* names, const int* vals, int n, int now,
                     int px, int pw, int y, POINT mpt) {
    const int x0 = px + 92, x1 = px + pw - 14, gap = 4;
    GdiFlush();
    rata_draw_text(ws->surf.hdc, (RECT){ px + 12, y, x0 - 4, y + 22 }, lbl, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER | DT_END_ELLIPSIS);
    for (int i = 0; i < n && ws->ih.bus_ui_cnt < 48; ++i) {
        RECT r = { x0 + (x1 - x0 + gap) * i / n, y, x0 + (x1 - x0 + gap) * (i + 1) / n - gap, y + 22 };
        draw_insp_box(ws, th, r, names[i], vals[i] == now, mpt);
        int k = ws->ih.bus_ui_cnt++;
        ws->ih.bus_ui[k].r = r; ws->ih.bus_ui[k].what = what; ws->ih.bus_ui[k].val = vals[i];
    }
    return y + 27;
}

/* Channels one way: one less, how many, one more, and the usual counts. Below, the level of each. */
static int bus_channels(RataWinState* ws, const RataTheme* th, int idx, const RataBus* b, bool to_app, int px, int pw, int y, POINT mpt) {
    static const int kCh[7] = { 2, 4, 8, 16, 32, 64, 128 };
    static const wchar_t* const kChName[7] = { L"2", L"4", L"8", L"16", L"32", L"64", L"128" };
    RataSurface* s = &ws->surf;
    const int what = to_app ? BUS_SET_TO : BUS_SET_FROM, ch = to_app ? b->ch_to : b->ch_from;
    wchar_t l[24];
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y, px + pw - 120, y + 22 }, to_app ? L"Channels to the program" : L"Channels from the program", th->text, ws->f_sm, DT_LEFT | DT_VCENTER);
    for (int i = 0; i < 2; ++i) {
        RECT r = { px + pw - (i ? 36 : 112), y, px + pw - (i ? 14 : 90), y + 22 };
        draw_insp_box(ws, th, r, i ? L"+" : L"\u2212", false, mpt);
        int k = ws->ih.bus_ui_cnt++;
        ws->ih.bus_ui[k].r = r; ws->ih.bus_ui[k].what = what; ws->ih.bus_ui[k].val = ch + (i ? 1 : -1);
    }
    swprintf(l, 24, L"%d", ch);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + pw - 88, y, px + pw - 38, y + 22 }, l, th->accent_hi, ws->f_bold, DT_CENTER | DT_VCENTER);
    y += 27;
    const int x0 = px + 12, x1 = px + pw - 14;
    for (int i = 0; i < 7; ++i) {
        RECT r = { x0 + (x1 - x0 + 4) * i / 7, y, x0 + (x1 - x0 + 4) * (i + 1) / 7 - 4, y + 20 };
        draw_insp_box(ws, th, r, kChName[i], kCh[i] == ch, mpt);
        int k = ws->ih.bus_ui_cnt++;
        ws->ih.bus_ui[k].r = r; ws->ih.bus_ui[k].what = what; ws->ih.bus_ui[k].val = kCh[i];
    }
    y += 26;
    if (ch <= 2) return insp_level(ws, th, idx, to_app, L"Level", px, pw, y) + 6;

    float    pk[RATA_BUS_CH];
    uint32_t clips = 0u;
    rata_audio_bus_levels(ws->audio, idx, to_app, pk, ch);
    rata_audio_node_level(ws->audio, idx, to_app, NULL, &clips);
    const RECT box = { x0, y, x1, y + 46 };
    ws->ih.r_insp_level[to_app ? 1 : 0] = box;
    rata_fill_rect(s, box, th->bg_chrome, 1.0f);
    for (int db = 12; db < 60; db += 12) rata_fill_rect(s, (RECT){ x0, y + 46 * db / 60, x1, y + 46 * db / 60 + 1 }, th->border, 0.5f);
    for (int c = 0; c < ch; ++c) {
        int   a = x0 + (x1 - x0) * c / ch, e = x0 + (x1 - x0) * (c + 1) / ch - (ch <= 64 ? 1 : 0);
        float t = pk[c] > 0.001f ? (20.0f * log10f(pk[c]) + 60.0f) / 60.0f : 0.0f;
        t = t > 1.0f ? 1.0f : t;
        if (t > 0.0f) rata_fill_rect(s, (RECT){ a, y + 46 - (int)(t * 46.0f), e > a ? e : a + 1, y + 46 }, pk[c] >= 0.9999f ? th->danger : c & 1 ? th->accent_hi : th->accent, 1.0f);
    }
    int hov = PtInRect(&box, mpt) ? (mpt.x - x0) * ch / (x1 - x0) : -1;
    wchar_t info[96];
    if (hov >= 0 && hov < ch) {
        if (pk[hov] > 0.001f) swprintf(info, 96, L"Channel %d \u00B7 %.1f dB", hov + 1, 20.0f * log10f(pk[hov]));
        else                  swprintf(info, 96, L"Channel %d", hov + 1);
    } else if (clips > s_clip_seen[idx][to_app ? 1 : 0]) swprintf(info, 96, L"A channel reached 0 dB \u00B7 click the levels to clear it");
    else swprintf(info, 96, L"1 to %d, \u221260 to 0 dB", ch);
    insp_hint(ws, th, px, pw, y + 47, info, hov < 0 && clips > s_clip_seen[idx][to_app ? 1 : 0] ? th->danger : th->text_muted);
    return y + 72;
}

/* Bus: its channels, how programs may use it, which ones do, and the engine */
static int insp_bus(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd, int px, int pw, int y, POINT mpt) {
    static const wchar_t* const kUse[2]  = { L"Several programs", L"One at a time" };
    static const wchar_t* const kFmt[3]  = { L"32-bit", L"32 float", L"24-bit" };
    static const wchar_t* const kRate[2] = { L"Any, converted", L"Only RATA's" };
    static const wchar_t* const kName[2] = { L"Numbers", L"From the map" };
    static const wchar_t* const kBuf[8]  = { L"Any", L"32", L"64", L"128", L"256", L"512", L"1k", L"2k" };
    static const int kN[3] = { 0, 1, 2 }, kBufN[8] = { 0, 32, 64, 128, 256, 512, 1024, 2048 };
    RataAudioBusInfo    b;
    RataAudioEngineInfo e;
    wchar_t l[160];
    const RataBus* bus = rata_graph_bus(ws->app, nd->bus_id);
    if (!bus) return y;
    y = bus_channels(ws, th, idx, bus, true,  px, pw, y, mpt);
    y = bus_channels(ws, th, idx, bus, false, px, pw, y, mpt);
    draw_insp_sep(&ws->surf, th, px, pw, y - 2);
    y += 8;
    y = bus_boxes(ws, th, L"Use",         BUS_SET_EXCLUSIVE, kUse,  kN, 2, bus->exclusive ? 1 : 0, px, pw, y, mpt);
    y = bus_boxes(ws, th, L"Samples",     BUS_SET_FORMAT,    kFmt,  kN, 3, bus->format,            px, pw, y, mpt);
    y = bus_boxes(ws, th, L"Buffer",      BUS_SET_BUFFER,    kBuf,  kBufN, 8, bus->buffer,         px, pw, y, mpt);
    y = bus_boxes(ws, th, L"Sample rate", BUS_SET_RATE,      kRate, kN, 2, bus->rate_lock ? 1 : 0, px, pw, y, mpt);
    y = bus_boxes(ws, th, L"Names",       BUS_SET_NAMES,     kName, kN, 2, bus->names ? 1 : 0,     px, pw, y, mpt);
    int who;
    if (rata_canvas_node_elsewhere(ws->app, nd, &who)) {         /* Windows and the programs of its computer */
        RataAudioStreamInfo si;
        rata_audio_node_stream(ws->audio, idx, &si);
        return insp_net(ws, th, nd, who, &si, px, pw, y);
    }
    RECT rr = { px + 12, y, px + pw - 14, y + 22 };
    draw_insp_box(ws, th, rr, bus->registered ? L"ASIO driver in Windows \u00B7 Unregister" : L"Register as an ASIO driver", false, mpt);
    int k = ws->ih.bus_ui_cnt++;
    ws->ih.bus_ui[k].r = rr; ws->ih.bus_ui[k].what = BUS_SET_REGISTER; ws->ih.bus_ui[k].val = bus->registered ? 0 : 1;
    y += 30;

    rata_audio_bus_info(ws->audio, nd->bus_id, &b);
    rata_audio_engine_info(ws->audio, &e);
    if (b.n_apps == 0) { insp_hint(ws, th, px, pw, y, L"No ASIO program is using this bus", th->text_muted); y += 18; }
    for (int i = 0; i < b.n_apps; ++i) {
        const RataAudioBusApp* a = &b.app[i];
        wchar_t name[72], bad[64] = L"";
        if (MultiByteToWideChar(CP_UTF8, 0, a->prog, -1, name, 72) <= 0) name[0] = L'\0';
        if (a->dropouts || a->late) swprintf(bad, 64, L" \u00B7 %u dropouts, %u late", a->dropouts, a->late);
        swprintf(l, 160, L"%ls \u00B7 %.1f kHz \u00B7 %u samples%ls", name[0] ? name : L"ASIO program", (double)a->sr * 0.001, a->block, bad);
        insp_hint(ws, th, px, pw, y, l, bad[0] ? RGB(217, 119, 6) : th->text_soft);
        y += 18;
    }
    swprintf(l, 128, L"Engine load %.0f%% \u00B7 peak %.0f%%", (double)e.load * 100.0, (double)e.load_peak * 100.0);
    insp_hint(ws, th, px, pw, y, l, e.load_peak > 0.8f ? RGB(217, 119, 6) : th->text_muted);
    return y + 22;
}

/* Sources: the key, button, pedal or pad that flips their mute */
static int insp_mute_key(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd, int px, int pw, int y, POINT mpt) {
    wchar_t t[160], n[120];
    const bool cap = ws->mk_cap == idx, has = nd->mute_by.kind != RATA_TRIG_NONE;
    const int  who = has && !rata_share_mine(nd->mute_own) ? rata_share_owner(rata_share_now(), nd->mute_own) : 0;
    const RataPerson* p = who > 0 || (has && !rata_share_mine(nd->mute_own)) ? rata_share_person(rata_share_now(), who) : NULL;
    if (has) rata_trigger_name(&nd->mute_by, n, 120);
    if (cap)                                          swprintf(t, 160, L"Press a key, button, pedal or pad\u2026");
    else if (!has)                                    swprintf(t, 160, L"Mute key: none");
    else if (rata_share_mine(nd->mute_own))           swprintf(t, 160, L"Mute key: %ls", n);
    else if (p)                                       swprintf(t, 160, L"Mute key: %ls's %ls", wtxt(p->name), nd->mute_by.kind == RATA_TRIG_KEY || nd->mute_by.kind == RATA_TRIG_MOUSE ? n : L"device");
    else                                              swprintf(t, 160, L"Mute key: of a computer that is not here");
    const int r = px + pw - 14, w2 = has ? 88 + 4 + 22 : 0;
    ws->ih.r_insp_mk = (RECT){ px + 12, y, r - w2 - (has ? 4 : 0), y + 22 };
    draw_insp_box(ws, th, ws->ih.r_insp_mk, t, cap, mpt);
    if (has) {
        ws->ih.r_insp_mk_while = (RECT){ r - w2, y, r - 26, y + 22 };
        ws->ih.r_insp_mk_off   = (RECT){ r - 22, y, r, y + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_mk_while, L"While held", nd->mute_while != 0u, mpt);
        draw_insp_box(ws, th, ws->ih.r_insp_mk_off, L"\u00D7", false, mpt);
    }
    y += 26;
    if (cap) { insp_hint(ws, th, px, pw, y, L"Esc: leave it as it was \u00B7 Backspace: none", th->text_muted); y += 20; }
    else if (has) {
        insp_hint(ws, th, px, pw, y, !nd->mute_while ? L"Each press mutes or unmutes it, also from other programs"
                                   : nd->muted != (nd->mute_held != 0u) ? L"Muted, and on only while it is held down" : L"On, and muted only while it is held down", th->text_muted);
        y += 20;
    }
    return y + 4;
}

void render_node_inspector(RataWinState* ws, const RataTheme* th) {
    int idx = get_active_insp_node(ws);
    if (idx < 0 || ws->w < 500) {
        rata_screen_preview_sync(-1, NULL);
        SetRectEmpty(&ws->r_insp_panel);
        SetRectEmpty(&ws->r_insp_content);
        return;
    }

    const RataNode* nd = &ws->app->nodes[idx];
    rata_screen_preview_sync(idx, ws->app);
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    const int pw = insp_width(ws);
    const int px = ws->w - pw;
    const int py = RATA_TB_H;
    const int bottom = ws->h - RATA_SB_H;

    ws->r_insp_panel = (RECT){ px, py, ws->w, bottom };
    rata_fill_rect(s, ws->r_insp_panel, th->bg_surface, 0.96f);
    rata_fill_rect(s, (RECT){ px, py, px + 1, bottom }, th->border, 0.90f);

    /* Sticky Header */
    int hy = py + 8;
    ws->r_insp_close = (RECT){ px + pw - 30, hy, px + pw - 8, hy + 22 };
    /* Mute exists on nodes that carry audio, and on every source */
    bool has_mute = rata_node_is_wasapi(nd->kind) || rata_node_is_source(nd->kind) ||
                    nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_AUDIO_ENC || nd->kind == RATA_NODE_VOICE;
    if (has_mute) ws->r_insp_mute = (RECT){ px + pw - 88, hy, px + pw - 34, hy + 22 };
    else          SetRectEmpty(&ws->r_insp_mute);
    bool h_cls = PtInRect(&ws->r_insp_close, mpt);
    bool h_mut = PtInRect(&ws->r_insp_mute, mpt);
    if (h_cls) rata_fill_round_rect(s, ws->r_insp_close, 4.0f, th->bg_hover, th->border, 0.4f);
    rata_draw_svg_icon(s, RATA_ICON_CLOSE, ws->r_insp_close, 12.0f, h_cls ? th->text : th->text_muted, 1.0f);
    if (has_mute) {
        rata_fill_round_rect(s, ws->r_insp_mute, 5.0f,
                             nd->muted ? th->danger : (h_mut ? th->bg_hover : th->bg_chrome),
                             nd->muted ? th->danger : th->border, nd->muted ? 0.0f : 0.7f);
    }

    const wchar_t* klbl = rata_node_is_media(nd) ? L"AUDIO FILE" : L"INPUT";
    if (nd->kind == RATA_NODE_VOICE) klbl = L"GROUP VOICE";
    else if (nd->kind == RATA_NODE_LOOPBACK) klbl = L"LOOPBACK";
    else if (nd->kind == RATA_NODE_APP) klbl = L"APP";
    else if (nd->kind == RATA_NODE_BUS) klbl = L"APP BUS";
    else if (nd->kind == RATA_NODE_OUTPUT) klbl = L"OUTPUT";
    else if (nd->kind == RATA_NODE_SCREEN) {
        if (wcsncmp(nd->dev_id, L"WIN:", 4) == 0)      klbl = L"SCREEN \u00B7 APP";
        else if (wcsncmp(nd->dev_id, L"CAM:", 4) == 0) klbl = L"CAMERA";
        else if (rata_node_is_media(nd))               klbl = L"VIDEO FILE";
        else if (wcsncmp(nd->dev_id, L"IMG:", 4) == 0) klbl = L"IMAGE";
        else if (wcsncmp(nd->dev_id, L"COL:", 4) == 0) klbl = L"COLOR";
        else if (wcsncmp(nd->dev_id, L"TXT:", 4) == 0) klbl = L"TEXT";
        else                                           klbl = L"SCREEN";
    }
    else if (nd->kind == RATA_NODE_LAYOUT)     klbl = L"LAYOUT";
    else if (nd->kind == RATA_NODE_AUDIO_PROC) klbl = rata_node_is_analyzer(nd) ? L"AUDIO ANALYZER" : L"AUDIO PROCESSOR";
    else if (nd->kind == RATA_NODE_VIDEO_PROC) klbl = rata_node_is_analyzer(nd) ? L"VIDEO ANALYZER" : L"VIDEO PROCESSOR";
    else if (nd->kind == RATA_NODE_AUDIO_ENC)  klbl = L"AUDIO ENCODER";
    else if (nd->kind == RATA_NODE_VIDEO_ENC)  klbl = L"VIDEO ENCODER";
    else if (nd->kind == RATA_NODE_IMAGE_ENC)  klbl = L"IMAGE ENCODER";
    else if (nd->kind == RATA_NODE_EXPORT)     klbl = L"FILE EXPORT";
    else if (nd->kind == RATA_NODE_STREAM)     klbl = L"STREAM EXPORT";
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, hy, px + pw - 94, hy + 14 }, klbl, th->accent_hi, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text_utf8(s->hdc, (RECT){ px + 12, hy + 14, px + pw - 12, hy + 34 }, nd->name, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    if (has_mute) {
        rata_draw_text(s->hdc, ws->r_insp_mute, nd->muted ? L"Muted" : L"Mute",
                       nd->muted ? RGB(255, 255, 255) : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    }

    int content_top = py + 44;
    rata_fill_rect(s, (RECT){ px + 10, content_top - 2, px + pw - 10, content_top - 1 }, th->border, 0.75f);

    ws->r_insp_content = (RECT){ px + 1, content_top, ws->w, bottom };
    if (ws->insp_scroll < 0) ws->insp_scroll = 0;
    if (ws->insp_max_scroll > 0 && ws->insp_scroll > ws->insp_max_scroll) ws->insp_scroll = ws->insp_max_scroll;

    rata_surface_set_clip(s, ws->r_insp_content);

    int y0 = content_top + 6 - ws->insp_scroll;
    int y  = y0;
    memset(&ws->ih, 0, sizeof(ws->ih));
    ws->lay_ui_cnt = 0;

    if (nd->bypass && rata_node_can_bypass(nd)) {
        insp_hint(ws, th, px, pw, y, L"Bypassed \u00B7 the signal passes through unchanged", RGB(217, 119, 6));
        y += 22;
    }

    if (rata_node_is_source(nd->kind)) y = insp_mute_key(ws, th, idx, nd, px, pw, y, mpt);

    int far_who;
    if ((nd->kind == RATA_NODE_SCREEN || nd->kind == RATA_NODE_EXPORT || nd->kind == RATA_NODE_STREAM) && rata_canvas_node_elsewhere(ws->app, nd, &far_who)) y = insp_net(ws, th, nd, far_who, NULL, px, pw, y);

    switch (nd->kind) {
    case RATA_NODE_SCREEN:     y = render_screen_only_inspector(ws, th, nd, px, pw, y, mpt);     break;
    case RATA_NODE_LAYOUT:     y = render_layout_inspector(ws, th, idx, nd, px, pw, y, mpt);     break;
    case RATA_NODE_VIDEO_PROC: y = render_video_proc_inspector(ws, th, idx, nd, px, pw, y, mpt); break;
    case RATA_NODE_VIDEO_ENC:  y = render_video_enc_inspector(ws, th, idx, nd, px, pw, y, mpt);  break;
    case RATA_NODE_IMAGE_ENC:  y = render_image_enc_inspector(ws, th, idx, nd, px, pw, y, mpt);  break;
    case RATA_NODE_AUDIO_ENC:  y = render_audio_enc_inspector(ws, th, idx, nd, px, pw, y, mpt);  break;
    case RATA_NODE_AUDIO_PROC: y = render_audio_proc_inspector(ws, th, idx, nd, px, pw, y, mpt); break;
    case RATA_NODE_EXPORT:
        if (rata_export_sync_sections(ws->app, idx)) rata_config_save(ws->app);
        y = render_export_inspector(ws, th, idx, nd, px, pw, y, mpt);
        break;
    case RATA_NODE_STREAM:
        y = render_stream_inspector(ws, th, idx, nd, px, pw, y, mpt);
        break;
    case RATA_NODE_VOICE: y = insp_voice(ws, th, idx, px, pw, y, mpt); break;
    case RATA_NODE_BUS: {
        /* Buses run at the engine rate */
        uint32_t live_sr = rata_audio_get_sr(ws->audio);
        wchar_t sr_lbl[40];
        if (ws->app->cfg.sample_rate == 0u) swprintf(sr_lbl, 40, L"Engine SR: Auto (%.1fk) \u25BE", (double)live_sr * 0.001);
        else                                swprintf(sr_lbl, 40, L"Engine SR: %.1fk \u25BE", (double)ws->app->cfg.sample_rate * 0.001);
        ws->ih.r_insp_sr = (RECT){ px + 12, y, px + pw - 14, y + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_sr, sr_lbl, false, mpt);
        y += 30;
        y = insp_bus(ws, th, idx, nd, px, pw, y, mpt);
        break;
    }
    default: {
        /* Input / Loopback / App / Output: WASAPI stream settings only */
        if (rata_node_is_media(nd)) {
            y = insp_media(ws, th, nd, px, pw, y, mpt);
            y = insp_level(ws, th, idx, false, L"Level", px, pw, y);
            y = insp_stream(ws, th, idx, nd, px, pw, y + 2, mpt);
            insp_hint(ws, th, px, pw, y, L"Effects: add Audio Processor nodes after this one", th->text_muted);
            y += 26;
            break;
        }
        wchar_t nm_lbl[32], nb_lbl[32], sr_lbl[32];
        swprintf(nm_lbl, 32, L"Mode: %ls \u25BE", (nd->audio_mode == RATA_MODE_EXCLUSIVE) ? L"Excl" : L"Shared");
        swprintf(nb_lbl, 32, L"Buf: %u \u25BE", (unsigned)(nd->buf_samples ? nd->buf_samples : 64u));
        if (nd->sample_rate == 0u) swprintf(sr_lbl, 32, L"SR: Engine \u25BE");
        else                       swprintf(sr_lbl, 32, L"SR: %.1fk \u25BE", (double)nd->sample_rate * 0.001);
        ws->ih.r_insp_nd_mode = (RECT){ px + 12,  y, px + 120, y + 22 };
        ws->ih.r_insp_nd_buf  = (RECT){ px + 124, y, px + 206, y + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_nd_mode, nm_lbl, false, mpt);
        draw_insp_box(ws, th, ws->ih.r_insp_nd_buf,  nb_lbl, false, mpt);
        ws->ih.r_insp_sr = (RECT){ px + 210, y, px + pw - 14, y + 22 };
        draw_insp_box(ws, th, ws->ih.r_insp_sr, sr_lbl, false, mpt);
        y += 30;
        if (rata_node_is_wasapi(nd->kind)) {
            y = insp_level(ws, th, idx, false, L"Level", px, pw, y);
            y = insp_stream(ws, th, idx, nd, px, pw, y + 2, mpt);
        }
        insp_hint(ws, th, px, pw, y, L"Effects: add Audio Processor nodes after this one", th->text_muted);
        y += 26;
        break;
    }
    }
    rata_surface_clear_clip(s);

    int total_h = y - y0;
    int vis_h   = bottom - content_top;
    ws->insp_max_scroll = (total_h > vis_h) ? (total_h - vis_h) : 0;
    if (ws->insp_scroll > ws->insp_max_scroll) ws->insp_scroll = ws->insp_max_scroll;

    if (ws->insp_max_scroll > 0) {
        int track_h = vis_h - 8;
        int thumb_h = (track_h * vis_h) / total_h;
        if (thumb_h < 24) thumb_h = 24;
        int thumb_y = content_top + 4 + ((track_h - thumb_h) * ws->insp_scroll) / ws->insp_max_scroll;
        RECT sb = { px + pw - 7, thumb_y, px + pw - 3, thumb_y + thumb_h };
        rata_fill_round_rect(s, sb, 2.0f, th->border_strong, th->border_strong, 0.0f);
    }
}
