/* The modal field (names, values, server addresses...) and what it commits, text sources, and sound and video
   files as sources. */
#include "ui/rata_win.h"

void modal_sync_buf(RataWinState* ws) {
    int b = WideCharToMultiByte(CP_UTF8, 0, ws->modal_w, -1, ws->modal_buf, (int)sizeof(ws->modal_buf), NULL, NULL);
    if (b <= 0) ws->modal_buf[0] = '\0';
}

void open_modal(RataWinState* ws, RataModalMode mode, int bus_idx, const char* init_txt) {
    if (ws->audio) rata_audio_clear_kbd_notes(ws->audio);   /* a held key's release goes to the field */
    ws->modal_mode    = mode;
    ws->modal_bus_idx = bus_idx;
    ws->modal_w[0]    = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, init_txt ? init_txt : "", -1, ws->modal_w, 256);
    ws->modal_w[255]  = L'\0';
    rata_te_bind(&ws->modal_te, ws->modal_w, 256, false);
    ws->modal_te.secret = mode == MODAL_STREAM_KEY || (mode == MODAL_SHARE_PASS && bus_idx == 1);      /* who shares has to tell it: they see it */
    rata_te_reset(&ws->modal_te, true);   /* typing replaces the old text */
    modal_sync_buf(ws);
}

/* Truncating copy (the modal buffer is larger than most fields it fills) */
void copy_trunc(char* dst, size_t cap, const char* src) {
    size_t n = strlen(src);
    if (n >= cap) {
        n = cap - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0u) == 0x80u) --n;   /* not inside a UTF-8 letter */
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

/* The name of a bus as typed; it also names a registry key and goes in a command line, where \ and " cannot be */
static void copy_bus_name(char* dst, size_t cap, const char* src) {
    copy_trunc(dst, cap, src);
    size_t n = strlen(dst);
    while (n > 0 && dst[n - 1] == ' ') dst[--n] = '\0';
    for (char* p = dst; *p; ++p) *p = *p == '\\' ? '-' : *p == '"' ? '\'' : *p;
}

bool modal_is_wide(const RataWinState* ws) {
    return ws->modal_mode == MODAL_STREAM_SERVER || ws->modal_mode == MODAL_STREAM_KEY || ws->modal_mode == MODAL_SRC_TEXT || ws->modal_mode == MODAL_EXPORT_DIR;
}

static size_t modal_max_len(const RataWinState* ws) {
    if (ws->modal_mode == MODAL_ZOOM || ws->modal_mode == MODAL_BG_OPACITY) return 3u;
    if (ws->modal_mode == MODAL_SRC_TEXT) return 215u;   /* with the font name it fills dev_id */
    if (modal_is_wide(ws)) return sizeof(ws->modal_buf) - 1u;
    if (ws->modal_mode == MODAL_PRESET_NAME || ws->modal_mode == MODAL_PRESET_RENAME) return 90u;   /* UTF-8 bytes */
    if (ws->modal_mode == MODAL_SHARE_NAME || ws->modal_mode == MODAL_SHARE_USER) return RATA_LAN_NAME - 1u;
    if (ws->modal_mode == MODAL_SHARE_PASS) return RATA_LAN_PASS - 1u;
    if (ws->modal_mode == MODAL_RENAME_POSITION) return RATA_VARIANT_POS_NAME - 4u;   /* short: it is a tab */
    return 44u;
}

static bool modal_char_allowed(const RataWinState* ws, wchar_t ch) {
    if (ws->modal_mode == MODAL_PRESET_NAME || ws->modal_mode == MODAL_PRESET_RENAME) {
        /* Any letter (the name is the file name): only what Windows forbids, and lone surrogates */
        return ch >= 32 && !(ch >= 0xD800 && ch <= 0xDFFF) && wcschr(L"<>:\"/\\|?*", ch) == NULL;
    }
    if (ch < 32 || ch == 127 || (ch >= 0xD800 && ch <= 0xDFFF)) return false;
    if (ws->modal_mode == MODAL_SRC_TEXT || ws->modal_mode == MODAL_SHARE_PASS || ws->modal_mode == MODAL_SHARE_NAME || ws->modal_mode == MODAL_SHARE_USER) return true;
    if (ch > 127) {
        /* Names in any language; a bus name is also its ASIO driver name, which hosts read as ASCII */
        switch (ws->modal_mode) {
        case MODAL_NEW_LAYOUT:
        case MODAL_RENAME_LAYOUT:
        case MODAL_RENAME_VARIANT:
        case MODAL_RENAME_POSITION:
        case MODAL_RENAME_NODE:
        case MODAL_EXPORT_DIR:
        case MODAL_EXPORT_NAME:   return true;
        default:                  return false;
        }
    }
    switch (ws->modal_mode) {
    case MODAL_ZOOM:
    case MODAL_BG_OPACITY:    return ch >= L'0' && ch <= L'9';
    case MODAL_DSP_VAL:       return iswalnum(ch) || wcschr(L"-+.,/:#% ", ch) != NULL;   /* 2.5k, -6 dB, 3/4, F#2 */
    case MODAL_EXPORT_DIR:    return wcschr(L"<>\"/|?*", ch) == NULL;
    case MODAL_EXPORT_NAME:   return wcschr(L"<>:\"/\\|?*", ch) == NULL; /* characters Windows forbids in file names */
    case MODAL_STREAM_SERVER: return ch != L' ';
    case MODAL_STREAM_KEY:    return ch != L' ';
    default:                  return ch != L'=' && ch != L'[' && ch != L']';
    }
}

/* What the modal field takes: its characters, and its length in UTF-8 bytes */
static bool modal_te_accept(void* ctx, wchar_t ch) {
    return modal_char_allowed((const RataWinState*)ctx, ch);
}
static bool modal_te_room(void* ctx, const wchar_t* text) {
    const RataWinState* ws = (const RataWinState*)ctx;
    int b = WideCharToMultiByte(CP_UTF8, 0, text, -1, NULL, 0, NULL, NULL) - 1;
    return b >= 0 && (size_t)b <= modal_max_len(ws);
}
static RataTeRules modal_rules(RataWinState* ws) {
    RataTeRules r = { modal_te_accept, modal_te_room, ws };
    return r;
}

/* Keys / characters of the one-line modal field; true when used */
bool modal_field_key(HWND hwnd, RataWinState* ws, UINT vk) {
    RataTeRules r = modal_rules(ws);
    bool changed = false;
    if (!rata_te_key(&ws->modal_te, hwnd, vk, &r, &changed)) return false;
    if (changed) modal_sync_buf(ws);
    return true;
}
void modal_field_char(RataWinState* ws, wchar_t ch) {
    RataTeRules r = modal_rules(ws);
    if (rata_te_char(&ws->modal_te, ch, &r)) modal_sync_buf(ws);
}

double round_half_up_val(double v, int decimals) {
    double sc = 1.0;
    for (int i = 0; i < decimals; ++i) sc *= 10.0;
    double r = (v >= 0.0) ? floor(v * sc + 0.5) : ceil(v * sc - 0.5);
    if (r == 0.0) return 0.0;
    return r / sc;
}

void num_text(double v, int decimals, char* out, size_t cap) {
    snprintf(out, cap, "%.*f", decimals > 0 ? decimals : 0, round_half_up_val(v, decimals));
    if (strchr(out, '.')) {   /* 250 and not 250.00 */
        size_t n = strlen(out);
        while (n > 1 && out[n - 1] == '0') out[--n] = '\0';
        if (n > 1 && out[n - 1] == '.') out[--n] = '\0';
    }
}

void open_dsp_modal(RataWinState* ws, int node_idx, int param_id, const char* title, float init_val, int decimals) {
    char buf[48];
    num_text((double)init_val, decimals, buf, sizeof(buf));
    snprintf(ws->modal_init, sizeof(ws->modal_init), "%s", buf);
    /* The number is edited in its own box: for the older inspectors, the smallest one under the mouse */
    ws->modal_ih     = -1;
    ws->modal_inline = false;
    if (ws->press_insp) {
        const RECT* r = (const RECT*)&ws->ih;
        LONG best = 0x7FFFFFFF;
        for (int k = 0; k < (int)(sizeof(ws->ih) / sizeof(RECT)); ++k) {
            LONG area = (r[k].right - r[k].left) * (r[k].bottom - r[k].top);
            if (PtInRect(&r[k], (POINT){ ws->mouse_x, ws->mouse_y }) && area < best) { best = area; ws->modal_ih = k; }
        }
    }
    ws->modal_node_idx = node_idx;
    ws->modal_param_id = param_id;
    snprintf(ws->modal_title, sizeof(ws->modal_title), "%s", title ? title : "Set value");
    open_modal(ws, MODAL_DSP_VAL, -1, buf);
}

/* Text source: dev_id = "TXT:font|text" */
const wchar_t* src_text(const RataNode* nd) {
    const wchar_t* bar = wcschr(nd->dev_id + 4, L'|');
    return bar ? bar + 1 : nd->dev_id + 4;
}
void src_text_font(const RataNode* nd, wchar_t out[LF_FACESIZE]) {
    const wchar_t* bar = wcschr(nd->dev_id + 4, L'|');
    size_t n = bar ? (size_t)(bar - nd->dev_id - 4) : 0u;
    if (n == 0u || n >= LF_FACESIZE) { wcscpy(out, L"Segoe UI"); return; }
    memcpy(out, nd->dev_id + 4, n * sizeof(wchar_t));
    out[n] = L'\0';
}
static void src_text_set(RataNode* nd, const wchar_t* font, const wchar_t* text) {
    wchar_t t[256];
    swprintf(t, 256, L"TXT:%.31ls|%.219ls", font, text);
    wcscpy(nd->dev_id, t);
}
void src_text_edit(RataWinState* ws, int ni) {
    char u8[256];
    if (WideCharToMultiByte(CP_UTF8, 0, src_text(&ws->app->nodes[ni]), -1, u8, sizeof(u8), NULL, NULL) <= 0) u8[0] = '\0';
    ws->modal_node_idx = ni;
    snprintf(ws->modal_title, sizeof(ws->modal_title), "Text (\\n starts a new line)");
    open_modal(ws, MODAL_SRC_TEXT, -1, u8);
}
void src_font_pick(HWND hwnd, RataWinState* ws, int ni) {
    RataNode* nd = &ws->app->nodes[ni];
    const RataFxDef* def = rata_node_fx_def(nd);
    LOGFONTW lf;
    memset(&lf, 0, sizeof(lf));
    src_text_font(nd, lf.lfFaceName);
    lf.lfHeight  = -24;
    lf.lfWeight  = nd->fx.val[RATA_TXT_BOLD] >= 0.5f ? FW_BOLD : FW_NORMAL;
    lf.lfItalic  = nd->fx.val[RATA_TXT_ITALIC] >= 0.5f;
    lf.lfCharSet = DEFAULT_CHARSET;
    CHOOSEFONTW cf;
    memset(&cf, 0, sizeof(cf));
    cf.lStructSize = sizeof(cf);
    cf.hwndOwner   = hwnd;
    cf.lpLogFont   = &lf;
    cf.Flags       = CF_SCREENFONTS | CF_INITTOLOGFONTSTRUCT | CF_TTONLY | CF_NOVERTFONTS | CF_FORCEFONTEXIST | CF_NOSCRIPTSEL | CF_NOSIZESEL;
    if (!ChooseFontW(&cf) || !lf.lfFaceName[0]) return;
    wchar_t text[256];
    wcscpy(text, src_text(nd));
    src_text_set(nd, lf.lfFaceName, text);
    rata_fx_set_value(&nd->fx, def, RATA_TXT_BOLD, lf.lfWeight >= FW_SEMIBOLD ? 1.0f : 0.0f);
    rata_fx_set_value(&nd->fx, def, RATA_TXT_ITALIC, lf.lfItalic ? 1.0f : 0.0f);
    sync_screen_node_preview_and_layouts(ws->app, ni);
    rata_config_save(ws->app);
}
/* Asks for an image file; id: "IMG:path", in: the one it has now */
bool src_image_pick(HWND hwnd, RataWinState* ws, wchar_t id[256]) {
    wchar_t fbuf[260] = L"";
    if (wcsncmp(id, L"IMG:", 4) == 0) wcscpy(fbuf, id + 4);
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = L"Images\0*.png;*.jpg;*.jpeg;*.jfif;*.bmp;*.gif;*.tif;*.tiff;*.webp;*.heic;*.heif;*.avif;*.ico;*.jxr;*.dds\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile   = fbuf;
    ofn.nMaxFile    = 260;
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return false;
    if (wcslen(fbuf) > 250u) { set_toast(ws, L"The path of that file is too long", 2200); return false; }
    RataNode t;
    memset(&t, 0, sizeof(t));
    t.kind = RATA_NODE_SCREEN;
    swprintf(t.dev_id, 256, L"IMG:%.250ls", fbuf);
    uint32_t w = 0, h = 0;
    if (!rata_screen_drawn_size(&t, &w, &h)) { set_toast(ws, L"Windows cannot read that image", 2200); return false; }
    wcscpy(id, t.dev_id);
    return true;
}

/* ---- sound and video files as sources ---- */

/* Nodes of the same file do the same */
static void media_changed(RataWinState* ws, int ni) {
    const RataNode* a = &ws->app->nodes[ni];
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* b = &ws->app->nodes[i];
        if (i == ni || !(b->used || b->parked) || !rata_node_is_media(b) || !rata_owner_same(a->owner, b->owner) || _wcsicmp(a->dev_id, b->dev_id) != 0) continue;
        b->med_once = a->med_once; b->med_in = a->med_in; b->med_out = a->med_out; b->med = a->med;
    }
    rata_media_sync(ws->app);
}

void media_name(const wchar_t* path, char out[44]) {
    const wchar_t* bn = wcsrchr(path, L'\\');
    char u8[780];
    if (WideCharToMultiByte(CP_UTF8, 0, bn ? bn + 1 : path, -1, u8, sizeof(u8), NULL, NULL) <= 0) strcpy(u8, "File");
    copy_trunc(out, 44, u8);
}

/* What is in the file, when it can be played; says it when not */
static bool media_look(RataWinState* ws, const wchar_t* path, bool video, RataMediaInfo* in) {
    if (wcslen(path) > 250u) { set_toast(ws, L"The path of that file is too long", 2200); return false; }
    HCURSOR c = SetCursor(LoadCursor(NULL, IDC_WAIT));
    const bool ok = rata_media_info(path, in);
    SetCursor(c);
    if (!ok) { set_toast(ws, L"Windows has no decoder for that file", 2600); return false; }
    if (video && !in->video)  { set_toast(ws, L"There is no video in that file", 2400); return false; }
    if (!video && !in->audio) { set_toast(ws, L"There is no sound in that file", 2400); return false; }
    return true;
}

/* path: the one it has now, in; the chosen one, out */
bool media_pick(HWND hwnd, RataWinState* ws, bool video, wchar_t path[260], RataMediaInfo* in) {
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = video ? L"Video\0*.mp4;*.mov;*.m4v;*.mkv;*.webm;*.avi;*.wmv;*.asf;*.mpg;*.mpeg;*.ts;*.mts;*.m2ts;*.3gp;*.3g2\0All Files (*.*)\0*.*\0"
                            : L"Audio\0*.wav;*.mp3;*.flac;*.m4a;*.aac;*.aif;*.aiff;*.aifc;*.ogg;*.opus;*.wma;*.bwf;*.rf64;*.w64;*.ac3;*.amr;*.mp2;*.mka\0Video (its sound)\0*.mp4;*.mov;*.m4v;*.mkv;*.webm;*.avi;*.wmv\0All Files (*.*)\0*.*\0";
    ofn.lpstrFile   = path;
    ofn.nMaxFile    = 260;
    ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&ofn) && media_look(ws, path, video, in);
}

int media_add(RataWinState* ws, const wchar_t* path, const RataMediaInfo* in, bool video, int sx, int sy) {
    wchar_t id[256];
    char base[44], nm[64];
    swprintf(id, 256, L"MED:%.250ls", path);
    media_name(path, base);
    unique_node_name(ws->app, base, nm, 48);
    const int ni = add_node_at_screen_ex(ws, video ? RATA_NODE_SCREEN : RATA_NODE_INPUT, 0, nm, id, 0, sx, sy);
    if (ni < 0) return ni;
    RataNode* nd = &ws->app->nodes[ni];
    if (video && in->turn) nd->scr_rotate = in->turn > 180 ? (float)(in->turn - 360) : (float)in->turn;
    for (int i = 0; i < rata_top.nodes; ++i) {                 /* it may be there already: both do the same */
        const RataNode* b = &ws->app->nodes[i];
        if (i == ni || !b->used || !rata_node_is_media(b) || !rata_owner_same(nd->owner, b->owner) || _wcsicmp(nd->dev_id, b->dev_id) != 0) continue;
        nd->med_once = b->med_once; nd->med_in = b->med_in; nd->med_out = b->med_out; nd->med = b->med;
        break;
    }
    rata_media_sync(ws->app);
    return ni;
}

/* The picture and, when it has any, the sound next to it */
void media_add_both(RataWinState* ws, const wchar_t* path, const RataMediaInfo* in, int sx, int sy) {
    const bool alone = ws->replace_node >= 0 || ws->loose;
    const int  v = media_add(ws, path, in, true, sx, sy);
    if (v < 0 || alone || !in->audio) return;
    const int a = media_add(ws, path, in, false, sx + (int)(190.0f * ws->app->cfg.zoom), sy);
    if (a >= 0) ws->sel_nodes[v] = true;
}
MediaFar* s_med_far;                  /* one per node, when first needed */

bool media_state(const RataNode* nd, RataMediaInfo* in, RataMediaNow* now) {
    if (rata_share_mine(nd->owner)) return rata_media_peek(nd->dev_id + 4, in) && rata_media_now(nd->dev_id + 4, now);
    const int i = rata_share_node_at(rata_share_now(), nd);
    if (!s_med_far || i < 0 || !s_med_far[i].known) return false;
    *in  = s_med_far[i].info;
    *now = s_med_far[i].now;
    now->pos = rata_media_later(now, (double)(GetTickCount() - s_med_far[i].at) * 0.001);
    return true;
}

void media_time(double s, wchar_t out[24]) {
    const int t = (int)s, d = (int)((s - (double)t) * 10.0);
    if (t >= 3600) swprintf(out, 24, L"%d:%02d:%02d.%d", t / 3600, t / 60 % 60, t % 60, d);
    else           swprintf(out, 24, L"%d:%02d.%d", t / 60, t % 60, d);
}

/* insp_drag_slider 35 moves it, 36 and 37 where it starts and ends */
void media_drag(RataWinState* ws, int ni, int x, bool done) {
    RataNode* nd = &ws->app->nodes[ni];
    const RECT b = ws->ih.r_insp_med_bar;
    const double dur = ws->ih.med_dur;
    if (dur <= 0.0 || b.right <= b.left) return;
    double t = (double)(x - b.left) / (double)(b.right - b.left) * dur;
    t = t < 0.0 ? 0.0 : t > dur ? dur : t;
    const double out = nd->med_out > 0.0f ? nd->med_out : dur;
    if (ws->insp_drag_slider == 36)      nd->med_in  = (float)(t < out - 0.05 ? t : out > 0.05 ? out - 0.05 : 0.0);
    else if (ws->insp_drag_slider == 37) nd->med_out = t > dur - 0.01 ? 0.0f : (float)(t > (double)nd->med_in + 0.05 ? t : (double)nd->med_in + 0.05);
    else {
        if (!done && fabs((double)nd->med.seek - t) < 1e-3) return;
        nd->med.seek = (float)t;
        nd->med.seek_n++;
    }
    media_changed(ws, ni);
}

/* A click in the inspector of a file */
bool media_click(HWND hwnd, RataWinState* ws, int ni, POINT pt) {
    RataNode* nd = &ws->app->nodes[ni];
    if (!rata_node_is_media(nd)) return false;
    if (PtInRect(&ws->ih.r_insp_med_file, pt)) {
        wchar_t path[260];
        RataMediaInfo in;
        wcscpy(path, nd->dev_id + 4);
        if (!rata_share_mine(nd->owner)) { set_toast(ws, L"It is on another computer: only there another file can be chosen", 2600); return true; }
        if (media_pick(hwnd, ws, nd->kind == RATA_NODE_SCREEN, path, &in)) {
            swprintf(nd->dev_id, 256, L"MED:%.250ls", path);
            nd->med_in = nd->med_out = 0.0f;
            nd->med.seek = 0.0f;
            nd->med.seek_n++;
            if (nd->kind == RATA_NODE_SCREEN) { nd->scr_rotate = in.turn > 180 ? (float)(in.turn - 360) : (float)in.turn; sync_screen_node_preview_and_layouts(ws->app, ni); }
            else rata_audio_sync(ws->audio);
            rata_media_sync(ws->app);
            rata_config_save(ws->app);
        }
        return true;
    }
    if (PtInRect(&(RECT){ ws->ih.r_insp_med_bar.left - 5, ws->ih.r_insp_med_bar.top, ws->ih.r_insp_med_bar.right + 5, ws->ih.r_insp_med_bar.bottom }, pt)) {
        const RECT   b = ws->ih.r_insp_med_bar;
        const double k = (double)(b.right - b.left) / (ws->ih.med_dur > 0.0 ? ws->ih.med_dur : 1.0);
        const int    xi = b.left + (int)(nd->med_in * k), xo = nd->med_out > 0.0f ? b.left + (int)(nd->med_out * k) : b.right;
        const bool   low = pt.y > b.bottom - 12;               /* the marks are below, the time above */
        ws->insp_drag_slider = low && abs(pt.x - xi) <= 7 && abs(pt.x - xi) <= abs(pt.x - xo) ? 36 : low && abs(pt.x - xo) <= 7 ? 37 : 35;
        SetCapture(hwnd);
        media_drag(ws, ni, pt.x, true);
        return true;
    }
    for (int k = 0; k < 6; ++k) {
        if (!PtInRect(&ws->ih.r_insp_med[k], pt)) continue;
        RataMediaInfo in;
        RataMediaNow  now;
        const bool ok = media_state(nd, &in, &now);
        if (k == 0) { nd->med.seek = nd->med_in; nd->med.seek_n++; }
        if (k == 1) {
            if (ok && now.ended && !nd->med.stop) { nd->med.seek = nd->med_in; nd->med.seek_n++; }     /* it came to its end: again */
            else nd->med.stop = !nd->med.stop;
        }
        if (k == 2) nd->med_once = !nd->med_once;
        if (k == 3 && ok) nd->med_in  = (float)(now.pos < now.to - 0.05 ? now.pos : now.from);
        if (k == 4 && ok && now.pos > (double)nd->med_in + 0.05) nd->med_out = now.pos > in.dur - 0.01 ? 0.0f : (float)now.pos;
        if (k == 5) nd->med_in = nd->med_out = 0.0f;
        media_changed(ws, ni);
        rata_config_save(ws->app);
        return true;
    }
    return false;
}

/* Unit of the number being typed ("" none) */
void modal_unit(const RataWinState* ws, char* out, size_t cap) {
    out[0] = '\0';
    int id = ws->modal_param_id, ni = ws->modal_node_idx;
    if (id >= FX_MODAL_PARAM) {
        const RataFxDef* def = (ni >= 0 && ni < RATA_MAX_NODES) ? rata_node_fx_def(&ws->app->nodes[ni]) : NULL;
        if (!def) return;
        if (id < FX_MODAL_CURVE) {
            int i = id & 0xFF;
            if (i < def->n_params && def->params[i].unit) snprintf(out, cap, "%s", def->params[i].unit);
        } else {
            int c = (id >> 8) & 0xFF, w = id & 0xFF;
            if (c >= def->n_curves) return;
            int kind = def->curves[c].kind;
            bool is_y = w < 2 || w == 5;
            const char* u = (kind == RATA_FXC_EQ) ? (is_y ? "dB" : "Hz")
                          : is_y ? ((kind == RATA_FXC_HUE || kind == RATA_FXC_LUMA) ? "%" : "")
                                 : ((kind == RATA_FXC_HUE || kind == RATA_FXC_WAVE) ? "\xC2\xB0" : "");
            snprintf(out, cap, "%s", u);
        }
        return;
    }
    /* The older inspectors name it at the end of the title: "Saturation (-100..+100 %)" */
    const char* a = strrchr(ws->modal_title, '(');
    const char* b = strrchr(ws->modal_title, ')');
    if (!a || !b || b <= a) return;
    const char* sp = a + 1;
    for (const char* p = a + 1; p < b; ++p) if (*p == ' ') sp = p + 1;
    size_t n = (size_t)(b - sp);
    if (n == 0 || n >= cap || strpbrk(sp, "0123456789") != NULL) return;
    memcpy(out, sp, n);
    out[n] = '\0';
}

static void fx_commit_modal(RataWinState* ws) {
    RataAppState* st = ws->app;
    int ni = ws->modal_node_idx;
    if (ni < 0 || ni >= RATA_MAX_NODES || !st->nodes[ni].used || !ws->modal_buf[0]) return;
    RataNode* nd = &st->nodes[ni];
    const RataFxDef* def = rata_node_fx_def(nd);
    if (!def) return;
    char  unit[24];
    float dv = 0.0f;
    modal_unit(ws, unit, sizeof(unit));
    if (!rata_fx_parse_text(unit, ws->modal_buf, &dv)) {
        set_toast(ws, L"Not a value for this setting: nothing changed", 2200);
        return;
    }
    int id = ws->modal_param_id;
    if (id >= FX_MODAL_CURVE) {
        int c = (id >> 8) & 0xFF;
        if (c >= def->n_curves || c >= RATA_FX_MAX_CURVES) return;
        int which = id & 0xFF;
        if (which < 4) fx_set_curve_bound(&nd->fx.curve[c], def->curves[c].kind, which, dv);
        else           fx_set_curve_point(&nd->fx.curve[c], def->curves[c].kind, (int)ws->cv_sel[c] - 1, which == 5, dv);
    } else {
        int i = id & 0xFF, which = (id >> 8) & 0xFF;
        if (i >= def->n_params) return;
        if (which == 0) {
            fx_set_checked(&nd->fx, def, i, dv);
        } else {
            rata_fx_set_bound(&nd->fx, def, i, which - 1, dv);
            /* both ends of a range lie on the same track */
            if (def->params[i].ui == RATA_FXW_RANGE && i + 1 < def->n_params) rata_fx_set_bound(&nd->fx, def, i + 1, which - 1, dv);
            if (def->params[i].ui == RATA_FXW_RANGE_HI && i > 0)              rata_fx_set_bound(&nd->fx, def, i - 1, which - 1, dv);
        }
    }
    if (nd->kind == RATA_NODE_VIDEO_PROC)  refresh_video_node(st, ni);
    else if (nd->kind == RATA_NODE_SCREEN) sync_screen_node_preview_and_layouts(st, ni);
    else rata_audio_sync(ws->audio);
    rata_config_save(st);
}

void commit_modal(HWND hwnd, RataWinState* ws) {
    if (ws->modal_mode == MODAL_NONE || ws->modal_mode == MODAL_NOTE) return;
    if (ws->modal_mode == MODAL_SHARE_PASS || ws->modal_mode == MODAL_SHARE_NAME || ws->modal_mode == MODAL_SHARE_USER) { share_commit_modal(hwnd, ws); return; }
    if (ws->modal_mode == MODAL_CONFIRM_CLOSE) {
        ws->modal_mode = MODAL_NONE;
        ws->close_ok   = true;
        PostMessageW(hwnd, WM_CLOSE, 0, 0);
        return;
    }
    if (ws->modal_mode == MODAL_PRESET_NAME || ws->modal_mode == MODAL_PRESET_RENAME) {
        if (!preset_commit_modal(ws)) return;   /* name not usable: stays open */
        ws->modal_mode = MODAL_NONE;
        ws->replace_node = -1;
        return;
    }
    RataAppState* st = ws->app;
    if (ws->modal_mode == MODAL_DSP_VAL && ws->modal_inline && strcmp(ws->modal_buf, ws->modal_init) == 0) {
        ws->modal_mode = MODAL_NONE;   /* looked at, not changed (the number shown may be rounded) */
        return;
    }
    if (ws->modal_mode == MODAL_DSP_VAL) {
        /* Decimal comma accepted as well */
        for (char* p = ws->modal_buf; *p; ++p) if (*p == ',') *p = '.';
    }

    if (ws->modal_mode == MODAL_ZOOM) {
        float pct = (float)atof(ws->modal_buf);
        if (pct >= 1.0f) {
            if (pct < RATA_ZOOM_MIN * 100.0f) pct = RATA_ZOOM_MIN * 100.0f;
            if (pct > RATA_ZOOM_MAX * 100.0f) pct = RATA_ZOOM_MAX * 100.0f;
            rata_canvas_animate_to(&st->cfg, &ws->anim, pct / 100.0f, st->cfg.pan_x, st->cfg.pan_y);
            wchar_t msg[64];
            swprintf(msg, 64, L"Zoom: %d%%", (int)roundf(pct));
            set_toast(ws, msg, 1400);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_BG_OPACITY) {
        if (ws->modal_buf[0]) {
            float pct = (float)atof(ws->modal_buf);
            if (pct < 0.0f)   pct = 0.0f;
            if (pct > 100.0f) pct = 100.0f;
            st->cfg.bg_opacity = pct / 100.0f;
            wchar_t msg[64];
            swprintf(msg, 64, L"Background opacity: %d%%", (int)roundf(pct));
            set_toast(ws, msg, 1500);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_NEW_BUS) {
        char name[48];
        copy_bus_name(name, sizeof(name), ws->modal_buf);
        if (name[0]) {
            int slot = rata_take_bus_slot(st);
            if (slot < 0) {
                set_toast(ws, L"Maximum number of buses reached", 2200);
            } else {
                RataBus* b = &st->buses[slot];
                rata_bus_init(b);
                b->id = st->next_bus_id++;
                snprintf(b->name, sizeof(b->name), "%s", name);
                add_node_at_screen(ws, RATA_NODE_BUS, b->name, NULL, b->id, ws->ctx_menu_x, ws->ctx_menu_y);
                set_toast(ws, L"Bus created \u2014 right-click in Buses panel to register", 2400);
                rata_config_save(st);
            }
        }
    } else if (ws->modal_mode == MODAL_RENAME_VARIANT) {
        int idx = ws->modal_bus_idx;
        if (idx >= 0 && idx < RATA_MAX_VARIANTS && st->variants[idx].used) {
            char name[48];
            copy_trunc(name, sizeof(name), ws->modal_buf);
            size_t l = strlen(name);
            while (l > 0 && name[l - 1] == ' ') name[--l] = '\0';
            if (name[0]) {
                snprintf(st->variants[idx].name, sizeof(st->variants[idx].name), "%s", name);
                rata_variant_rebuild(st);   /* its nodes take the name */
                rata_config_save(st);
            }
        }
    } else if (ws->modal_mode == MODAL_RENAME_NODE) {
        int ni = ws->modal_bus_idx;
        if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
            char name[48];
            copy_trunc(name, sizeof(name), ws->modal_buf);
            size_t l = strlen(name);
            while (l > 0 && name[l - 1] == ' ') name[--l] = '\0';
            if (name[0] && strcmp(name, st->nodes[ni].name) != 0) {
                unique_node_name(st, name, st->nodes[ni].name, sizeof(st->nodes[ni].name));
                rata_config_save(st);
            }
        }
    } else if (ws->modal_mode == MODAL_RENAME_POSITION) {
        int v = ws->modal_bus_idx / RATA_VARIANT_MAX_POS, p = ws->modal_bus_idx % RATA_VARIANT_MAX_POS;
        if (ws->modal_bus_idx >= 0 && v < RATA_MAX_VARIANTS && st->variants[v].used && p < st->variants[v].n_pos) {
            /* Empty: the tab shows the position's number again */
            char name[RATA_VARIANT_POS_NAME];
            copy_trunc(name, sizeof(name), ws->modal_buf);
            size_t l = strlen(name);
            while (l > 0 && name[l - 1] == ' ') name[--l] = '\0';
            snprintf(st->variants[v].pos_name[p], sizeof(st->variants[v].pos_name[p]), "%s", name);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_RENAME_BUS) {
        int idx = ws->modal_bus_idx;
        if (idx >= 0 && idx < RATA_MAX_BUSES && st->buses[idx].used) {
            RataBus* b = &st->buses[idx];
            char new_name[48];
            copy_bus_name(new_name, sizeof(new_name), ws->modal_buf);
            if (new_name[0] && strcmp(new_name, b->name) != 0) {
                bool ok = true;
                if (b->registered) {
                    ok = rata_asio_rename_bus(hwnd, b->id, b->name, new_name);
                }
                if (ok) {
                    snprintf(b->name, sizeof(b->name), "%s", new_name);
                    for (int n = 0; n < rata_top.nodes; ++n) {
                        if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_BUS && st->nodes[n].bus_id == b->id) {
                            snprintf(st->nodes[n].name, sizeof(st->nodes[n].name), "%s", new_name);
                        }
                    }
                    rata_asio_sync_registry(st, rata_share_mine);
                    rata_config_save(st);
                    set_toast(ws, L"Bus renamed", 1600);
                } else {
                    set_toast(ws, L"Rename cancelled or missing permissions", 2400);
                }
            }
        }
    } else if (ws->modal_mode == MODAL_NEW_LAYOUT) {
        char name[48];
        copy_trunc(name, sizeof(name), ws->modal_buf);
        size_t l = strlen(name);
        while (l > 0 && name[l - 1] == ' ') name[--l] = '\0';
        if (name[0]) {
            int slot = rata_take_layout_slot(st);
            if (slot < 0) {
                set_toast(ws, L"Maximum number of layouts reached", 2200);
            } else {
                RataLayout* lay = &st->layouts[slot];
                memset(lay, 0, sizeof(*lay));
                lay->used = true;
                lay->id   = st->next_layout_id++;
                snprintf(lay->name, sizeof(lay->name), "%s", name);
                add_node_at_screen(ws, RATA_NODE_LAYOUT, lay->name, NULL, lay->id, ws->ctx_menu_x, ws->ctx_menu_y);
                set_toast(ws, L"Layout created", 1600);
                rata_config_save(st);
            }
        }
    } else if (ws->modal_mode == MODAL_RENAME_LAYOUT) {
        int idx = ws->modal_bus_idx;
        if (idx >= 0 && idx < RATA_MAX_LAYOUTS && st->layouts[idx].used) {
            RataLayout* lay = &st->layouts[idx];
            char new_name[48];
            copy_trunc(new_name, sizeof(new_name), ws->modal_buf);
            size_t l = strlen(new_name);
            while (l > 0 && new_name[l - 1] == ' ') new_name[--l] = '\0';
            if (new_name[0] && strcmp(new_name, lay->name) != 0) {
                snprintf(lay->name, sizeof(lay->name), "%s", new_name);
                for (int n = 0; n < rata_top.nodes; ++n) {
                    if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_LAYOUT && st->nodes[n].layout_id == lay->id) {
                        snprintf(st->nodes[n].name, sizeof(st->nodes[n].name), "%s", new_name);
                    }
                }
                set_toast(ws, L"Layout renamed", 1500);
                rata_config_save(st);
            }
        }
    } else if (ws->modal_mode == MODAL_DSP_VAL && ws->modal_param_id >= FX_MODAL_PARAM) {
        fx_commit_modal(ws);
    } else if (ws->modal_mode == MODAL_DSP_VAL) {
        int ni = ws->modal_node_idx;
        if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used && ws->modal_buf[0]) {
            RataNode* nd = &st->nodes[ni];
            char  unit[24];
            float val = 0.0f;
            modal_unit(ws, unit, sizeof(unit));
            if (!rata_fx_parse_text(unit, ws->modal_buf, &val)) {
                set_toast(ws, L"Not a value for this setting: nothing changed", 2200);
                ws->modal_mode = MODAL_NONE;
                return;
            }
            switch (ws->modal_param_id) {
                case DSP_PARAM_GAIN_VAL:
                    nd->gain_on = true;
                    if (val < nd->gain_min_db) nd->gain_min_db = val;
                    if (val > nd->gain_max_db) nd->gain_max_db = val;
                    nd->gain_db = val;
                    break;
                case DSP_PARAM_GAIN_MIN:
                    if (val >= nd->gain_max_db - 1.0f) val = nd->gain_max_db - 1.0f;
                    nd->gain_min_db = val;
                    if (nd->gain_db < val) nd->gain_db = val;
                    break;
                case DSP_PARAM_GAIN_MAX:
                    if (val <= nd->gain_min_db + 1.0f) val = nd->gain_min_db + 1.0f;
                    nd->gain_max_db = val;
                    if (nd->gain_db > val) nd->gain_db = val;
                    break;
                case DSP_PARAM_NORM_VAL:
                    if (val > 0.0f) val = 0.0f;
                    if (val < nd->norm_min_db) nd->norm_min_db = val;
                    if (val > nd->norm_max_db) nd->norm_max_db = val;
                    nd->norm_target_db = val;
                    break;
                case DSP_PARAM_NORM_MIN:
                    if (val >= nd->norm_max_db - 1.0f) val = nd->norm_max_db - 1.0f;
                    nd->norm_min_db = val;
                    if (nd->norm_target_db < val) nd->norm_target_db = val;
                    break;
                case DSP_PARAM_NORM_MAX:
                    if (val > 0.0f) val = 0.0f;
                    if (val <= nd->norm_min_db + 1.0f) val = nd->norm_min_db + 1.0f;
                    nd->norm_max_db = val;
                    if (nd->norm_target_db > val) nd->norm_target_db = val;
                    break;
                case DSP_PARAM_AT_TRIG:
                    if (val < -60.0f) val = -60.0f;
                    if (val >   0.0f) val =   0.0f;
                    nd->at_midi_trig_db = val;
                    break;
                case DSP_PARAM_AT_WAIT:
                    if (val < 0.05f) val = 0.05f;
                    if (val > 5.00f) val = 5.00f;
                    nd->at_midi_wait_s = val;
                    break;
                case DSP_PARAM_COMP_THRESH:
                    if (val < -60.0f) val = -60.0f;
                    if (val > 0.0f) val = 0.0f;
                    nd->comp_thresh_db = val;
                    break;
                case DSP_PARAM_COMP_RATIO:
                    if (val < 1.0f) val = 1.0f;
                    if (val > 20.0f) val = 20.0f;
                    nd->comp_ratio = val;
                    break;
                case DSP_PARAM_COMP_ATT:
                    if (val < 0.2f) val = 0.2f;
                    if (val > 200.0f) val = 200.0f;
                    nd->comp_attack_ms = val;
                    break;
                case DSP_PARAM_COMP_REL:
                    if (val < 5.0f) val = 5.0f;
                    if (val > 2000.0f) val = 2000.0f;
                    nd->comp_release_ms = val;
                    break;
                case DSP_PARAM_COMP_MAKEUP:
                    if (val < -24.0f) val = -24.0f;
                    if (val > 24.0f) val = 24.0f;
                    nd->comp_makeup_db = val;
                    break;
                case DSP_PARAM_LIM_CEIL:
                    if (val < -24.0f) val = -24.0f;
                    if (val > 0.0f) val = 0.0f;
                    nd->lim_ceiling_db = val;
                    break;
                case DSP_PARAM_LIM_REL:
                    if (val < 2.0f) val = 2.0f;
                    if (val > 1000.0f) val = 1000.0f;
                    nd->lim_release_ms = val;
                    break;
                case DSP_PARAM_EQ_YMAX: {
                    RataEqCurve* ec = &nd->eq;
                    if (val < ec->y_min + 2.0f) val = ec->y_min + 2.0f;
                    ec->y_max = val;
                    break;
                }
                case DSP_PARAM_EQ_YMIN: {
                    RataEqCurve* ec = &nd->eq;
                    if (val > ec->y_max - 2.0f) val = ec->y_max - 2.0f;
                    ec->y_min = val;
                    break;
                }
                case DSP_PARAM_EQ_XMIN: {
                    RataEqCurve* ec = &nd->eq;
                    if (val < 5.0f) val = 5.0f;
                    if (val > ec->x_max - 20.0f) val = ec->x_max - 20.0f;
                    ec->x_min = val;
                    break;
                }
                case DSP_PARAM_EQ_XMAX: {
                    RataEqCurve* ec = &nd->eq;
                    if (val > 23000.0f) val = 23000.0f;
                    if (val < ec->x_min + 20.0f) val = ec->x_min + 20.0f;
                    ec->x_max = val;
                    break;
                }
                case DSP_PARAM_EQ_MIX:
                case DSP_PARAM_COMP_MIX: case DSP_PARAM_LIM_MIX:   case DSP_PARAM_VIB_MIX: {
                    int midx = ws->modal_param_id - DSP_PARAM_EQ_MIX;
                    float* mp = insp_mix_ptr(nd, midx);
                    if (mp) {
                        if (val < 0.0f) val = 0.0f;
                        if (val > 100.0f) val = 100.0f;
                        *mp = val / 100.0f;
                    }
                    break;
                }
                case DSP_PARAM_VIB_MIN:
                    if (val < -24.0f) val = -24.0f;
                    if (val >  24.0f) val =  24.0f;
                    val = (float)round_half_up_val((double)val, 2);
                    nd->vib_min_st = val;
                    if (nd->vib_max_st < val) nd->vib_max_st = val;
                    break;
                case DSP_PARAM_VIB_MAX:
                    if (val < -24.0f) val = -24.0f;
                    if (val >  24.0f) val =  24.0f;
                    val = (float)round_half_up_val((double)val, 2);
                    nd->vib_max_st = val;
                    if (nd->vib_min_st > val) nd->vib_min_st = val;
                    break;
                case DSP_PARAM_VIB_RATE:
                    if (nd->vib_rate_unit == RATA_VIB_BPM) {
                        if (val < 20.0f)  val = 20.0f;
                        if (val > 300.0f) val = 300.0f;
                        nd->vib_rate_bpm = val;
                    } else {
                        if (val < 20.0f)   val = 20.0f;
                        if (val > 5000.0f) val = 5000.0f;
                        nd->vib_rate_ms = val;
                    }
                    break;
                case DSP_PARAM_VIB_TRIG:
                    if (val < -60.0f) val = -60.0f;
                    if (val >   0.0f) val =   0.0f;
                    nd->vib_trig_db = val;
                    break;
                case DSP_PARAM_VIB_WAIT:
                    if (val < 0.05f) val = 0.05f;
                    if (val > 5.00f) val = 5.00f;
                    nd->vib_wait_s = val;
                    break;
                case DSP_PARAM_VIB_DELAY:
                    nd->vib_delay_ms = clampf_ui(val, 0.5f, 40.0f);
                    break;
                case DSP_PARAM_SCR_W: {
                    uint32_t w = (uint32_t)roundf(val);
                    if (w < (nd->kind == RATA_NODE_IMAGE_ENC ? 16u : 160u)) w = nd->kind == RATA_NODE_IMAGE_ENC ? 16u : 160u;
                    if (w > 3840u) w = 3840u;
                    w &= ~1u;
                    nd->scr_res = RATA_SCR_RES_CUSTOM;
                    nd->scr_w   = w;
                    if (nd->scr_h < (nd->kind == RATA_NODE_IMAGE_ENC ? 16u : 120u)) nd->scr_h = 1080u;
                    break;
                }
                case DSP_PARAM_SCR_H: {
                    uint32_t h = (uint32_t)roundf(val);
                    if (h < (nd->kind == RATA_NODE_IMAGE_ENC ? 16u : 120u)) h = nd->kind == RATA_NODE_IMAGE_ENC ? 16u : 120u;
                    if (h > 3840u) h = 3840u;
                    h &= ~1u;
                    nd->scr_res = RATA_SCR_RES_CUSTOM;
                    nd->scr_h   = h;
                    if (nd->scr_w < (nd->kind == RATA_NODE_IMAGE_ENC ? 16u : 160u)) nd->scr_w = 1920u;
                    break;
                }
                case DSP_PARAM_SCR_FPS: {
                    /* 23.98, 29.97, 59.94 ... mean the exact rate n * 1000 / 1001 */
                    uint32_t fp = (uint32_t)roundf(val);
                    if (fp < 5u) fp = 5u;
                    if (fp > 120u) fp = 120u;
                    nd->scr_fps     = fp;
                    nd->scr_fps_den = (fp >= 24u && fabsf(val - (float)fp / 1.001f) < 0.011f && fabsf(val - (float)fp) > 0.011f) ? 1001 : 1;
                    break;
                }
                case DSP_PARAM_SCR_BITRATE: {
                    float mbps = val;
                    if (mbps <= 0.0f) {
                        nd->scr_bitrate_kbps = 0u;
                    } else {
                        if (mbps < 0.5f) mbps = 0.5f;
                        if (mbps > 100.0f) mbps = 100.0f;
                        nd->scr_bitrate_kbps = (uint32_t)roundf(mbps * 1000.0f);
                    }
                    break;
                }
                case DSP_PARAM_VP_HUE:
                    if (val < -180.0f) val = -180.0f;
                    if (val >  180.0f) val =  180.0f;
                    nd->vp_hue    = val;
                    nd->vp_hsl_on = true;
                    break;
                case DSP_PARAM_VP_SAT:
                    if (val < -100.0f) val = -100.0f;
                    if (val >  100.0f) val =  100.0f;
                    nd->vp_sat    = val;
                    nd->vp_hsl_on = true;
                    break;
                case DSP_PARAM_VP_LIGHT:
                    if (val < -100.0f) val = -100.0f;
                    if (val >  100.0f) val =  100.0f;
                    nd->vp_light  = val;
                    nd->vp_hsl_on = true;
                    break;
                case DSP_PARAM_TUNER_REF:
                    nd->tuner_ref = clampf_ui(val, 390.0f, 494.0f);
                    break;
                case DSP_PARAM_VENC_QUALITY: {
                    uint8_t q = (uint8_t)lroundf(clampf_ui(val, 1.0f, 100.0f));
                    *rata_venc_quality(nd) = q;
                    break;
                }
                case DSP_PARAM_VENC_MAX:      nd->venc_max_kbps  = val <= 0.0f ? 0u : (uint32_t)lroundf(clampf_ui(val, 0.5f, 300.0f) * 1000.0f); break;
                case DSP_PARAM_VENC_KEYINT:   nd->venc_keyint_ds = val <= 0.0f ? 0u : (uint16_t)lroundf(clampf_ui(val, 0.1f, 20.0f) * 10.0f); break;
                case DSP_PARAM_VENC_SPEED:    nd->venc_speed     = (uint8_t)lroundf(clampf_ui(val, 0.0f, 100.0f)); break;
                case DSP_PARAM_GIF_COLORS:    nd->venc_gif_colors = (uint16_t)lroundf(clampf_ui(val, 2.0f, 256.0f)); break;
                case DSP_PARAM_AENC_OFFSET:   nd->aenc_offset_ms = (int16_t)lroundf(clampf_ui(val, -1000.0f, 1000.0f)); break;
                case DSP_PARAM_EXP_SPLIT_MIN: nd->exp_split_min  = (uint16_t)lroundf(clampf_ui(val, 0.0f, 1440.0f)); break;
                case DSP_PARAM_EXP_SPLIT_MB:  nd->exp_split_mb   = val <= 0.0f ? 0u : (uint32_t)lroundf(clampf_ui(val, 0.05f, 4000.0f) * 1000.0f); break;
                case DSP_PARAM_STR_MIN:       nd->str_min_kbps   = val <= 0.0f ? 0u : (uint32_t)lroundf(clampf_ui(val, 0.2f, 100.0f) * 1000.0f); break;
                default: break;
            }
            if (nd->kind == RATA_NODE_SCREEN) {
                sync_screen_node_preview_and_layouts(st, ni);
            } else if (nd->kind == RATA_NODE_LAYOUT || nd->kind == RATA_NODE_VIDEO_PROC || rata_node_is_venc(nd->kind)) {
                refresh_video_node(st, ni);
            }
            rata_audio_sync(ws->audio);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_STREAM_SERVER || ws->modal_mode == MODAL_STREAM_KEY) {
        int ni = ws->modal_node_idx;
        if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used && st->nodes[ni].kind == RATA_NODE_STREAM) {
            RataNode* nd = &st->nodes[ni];
            if (ws->modal_mode == MODAL_STREAM_SERVER) {
                snprintf(nd->str_server, sizeof(nd->str_server), "%s", ws->modal_buf);
                if (rata_stream_split_url_key(nd->str_server, nd->str_key, sizeof(nd->str_key)))
                    set_toast(ws, L"The key in the URL was moved to the encrypted Key field", 2600);
            } else {
                snprintf(nd->str_key, sizeof(nd->str_key), "%s", ws->modal_buf);
            }
            rata_config_save(st);
        }
        SecureZeroMemory(ws->modal_buf, sizeof(ws->modal_buf));
        SecureZeroMemory(ws->modal_w, sizeof(ws->modal_w));
    } else if (ws->modal_mode == MODAL_SRC_TEXT) {
        int ni = ws->modal_node_idx;
        if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used && wcsncmp(st->nodes[ni].dev_id, L"TXT:", 4) == 0 && ws->modal_w[0]) {
            wchar_t font[LF_FACESIZE];
            src_text_font(&st->nodes[ni], font);
            src_text_set(&st->nodes[ni], font, ws->modal_w);
            sync_screen_node_preview_and_layouts(st, ni);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_EXPORT_DIR) {
        int ni = ws->modal_node_idx, sec = ws->modal_param_id;
        wchar_t d[260];
        wcsncpy(d, ws->modal_w, 259);
        d[259] = L'\0';
        for (size_t l = wcslen(d); l > 3 && (d[l - 1] == L' ' || d[l - 1] == L'\\'); ) d[--l] = L'\0';
        if (d[0] && !(iswalpha(d[0]) && d[1] == L':' && d[2] == L'\\') && !(d[0] == L'\\' && d[1] == L'\\')) {
            set_toast(ws, L"Write the whole path, like D:\\Recordings. Empty: its Videos folder", 3200);
        } else if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used && st->nodes[ni].kind == RATA_NODE_EXPORT) {
            if (sec < 0) wcscpy(st->nodes[ni].exp_dir, d);
            else if (sec < RATA_EXPORT_MAX_FILES) st->nodes[ni].exp_files[sec].dir = rata_text_w(d);
            rata_config_save(st);
        }
    } else if (ws->modal_mode == MODAL_EXPORT_NAME) {
        int ni = ws->modal_node_idx;
        int sec = ws->modal_param_id;
        if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used && st->nodes[ni].kind == RATA_NODE_EXPORT) {
            RataNode* nd = &st->nodes[ni];
            char name[64];
            copy_trunc(name, sizeof(name), ws->modal_buf);
            size_t l = strlen(name);
            while (l > 0 && (name[l - 1] == ' ' || name[l - 1] == '.')) name[--l] = '\0';
            if (sec < 0) {
                snprintf(nd->exp_mix_name, sizeof(nd->exp_mix_name), "%s", name);
            } else if (sec < RATA_EXPORT_MAX_FILES) {
                nd->exp_files[sec].name = rata_text(name);
            }
            rata_config_save(st);
        }
    }

    ws->modal_mode = MODAL_NONE; ws->replace_node = -1;
}
