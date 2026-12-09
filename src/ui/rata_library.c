#include "net/rata_share.h"
#include "ui/rata_library.h"
#include "common/rata_node.h"
#include "common/rata_preset.h"
#include "ui/rata_catalog.h"

#include <stdio.h>
#include <string.h>
#include <wctype.h>

enum {
    G_INPUTS = 0, G_APPS, G_LOOPS, G_MONITORS, G_CAMERAS, G_WINDOWS, G_DRAWN,
    G_APROC, G_AANA, G_VPROC, G_VANA,
    G_BUSES, G_LAYOUTS,
    G_ENCODERS, G_EXPORTS, G_OUTPUTS,
    G_PRESETS,
    G_PRESET_CAT,                           /* + RataPresetCat */
    G_COUNT = G_PRESET_CAT + RATA_PCAT_COUNT
};
typedef char kChkGroups[(G_COUNT <= 32) ? 1 : -1];   /* one bit each in collapsed */

static const int kGroupSection[G_PRESET_CAT] = {
    RATA_LIB_SOURCES, RATA_LIB_SOURCES, RATA_LIB_SOURCES, RATA_LIB_SOURCES, RATA_LIB_SOURCES, RATA_LIB_SOURCES, RATA_LIB_SOURCES,
    RATA_LIB_PROCESS, RATA_LIB_PROCESS, RATA_LIB_PROCESS, RATA_LIB_PROCESS,
    RATA_LIB_MIX, RATA_LIB_MIX,
    RATA_LIB_OUTPUT, RATA_LIB_OUTPUT, RATA_LIB_OUTPUT,
    RATA_LIB_PRESETS
};

static const wchar_t* const kGroupTitle[G_PRESET_CAT] = {
    L"Audio inputs", L"Apps", L"Loopbacks", L"Monitors", L"Cameras", L"App windows", L"Files, color, text",
    L"Audio processors", L"Audio analyzers", L"Video processors", L"Video analyzers",
    L"App buses", L"Layouts",
    L"Encoders", L"Exports", L"Speakers & outputs",
    L"Your presets"
};

static const wchar_t* const kGroupEmpty[G_PRESET_CAT] = {
    L"No input devices found", L"No app is playing audio", L"", L"No monitors found", L"No cameras found",
    L"No open windows", L"", L"", L"", L"", L"", L"", L"", L"", L"", L"No output devices found",
    L"Nothing saved yet. Select nodes on the map, right-click › Preset › New…"
};

static int group_section(int g) { return (g >= G_PRESET_CAT) ? RATA_LIB_PRESETS : kGroupSection[g]; }

static void group_title(int g, wchar_t* out, int cap) {
    if (g >= G_PRESET_CAT) MultiByteToWideChar(CP_UTF8, 0, rata_preset_cat_name(g - G_PRESET_CAT), -1, out, cap);
    else                swprintf(out, (size_t)cap, L"%ls", kGroupTitle[g]);
}

static const wchar_t* const kSecName[RATA_LIB_SECTION_COUNT] = { L"Sources", L"Process", L"Mix", L"Output", L"Presets" };
static const RataIconId kSecIcon[RATA_LIB_SECTION_COUNT] = {
    RATA_ICON_SOURCES, RATA_ICON_SLIDERS, RATA_ICON_MIX, RATA_ICON_EXPORT, RATA_ICON_PRESET
};

static COLORREF kind_col(RataNodeKind k, bool dark, const RataTheme* th) {
    switch (k) {
    case RATA_NODE_INPUT:      return dark ? RGB(74, 222, 128)  : RGB(22, 163, 74);
    case RATA_NODE_LOOPBACK:   return dark ? RGB(56, 189, 248)  : RGB(2, 132, 199);
    case RATA_NODE_APP:        return dark ? RGB(45, 212, 191)  : RGB(13, 148, 136);
    case RATA_NODE_BUS:        return th->accent_hi;
    case RATA_NODE_OUTPUT:     return dark ? RGB(251, 146, 60)  : RGB(234, 88, 12);
    case RATA_NODE_SCREEN:     return dark ? RGB(244, 63, 94)   : RGB(225, 29, 72);
    case RATA_NODE_LAYOUT:     return dark ? RGB(192, 132, 252) : RGB(147, 51, 234);
    case RATA_NODE_AUDIO_PROC: return dark ? RGB(250, 204, 21)  : RGB(202, 138, 4);
    case RATA_NODE_VIDEO_PROC: return dark ? RGB(244, 114, 182) : RGB(219, 39, 119);
    case RATA_NODE_AUDIO_ENC:  return dark ? RGB(129, 140, 248) : RGB(79, 70, 229);
    case RATA_NODE_VIDEO_ENC:  return dark ? RGB(251, 113, 133) : RGB(190, 18, 60);
    case RATA_NODE_IMAGE_ENC:  return dark ? RGB(253, 186, 116) : RGB(194, 65, 12);
    case RATA_NODE_EXPORT:     return dark ? RGB(226, 232, 240) : RGB(51, 65, 85);
    case RATA_NODE_STREAM:     return dark ? RGB(163, 230, 53)  : RGB(77, 124, 15);
    default:                   return th->accent_hi;
    }
}

void rata_library_init(RataLibrary* lib) {
    memset(lib, 0, sizeof(*lib));
    lib->open     = true;
    lib->section  = RATA_LIB_SOURCES;
    lib->ctx_item = -1;
    for (int g = G_PRESET_CAT; g < G_COUNT; ++g) lib->collapsed |= 1u << g;   /* the categories read as an index */
    rata_te_bind(&lib->search_te, lib->search, 64, false);
}

bool rata_library_searching(const RataLibrary* lib) {
    const wchar_t* s = lib->search;
    while (*s == L' ') ++s;
    return *s != L'\0';
}

bool rata_library_shows_sources(const RataLibrary* lib) {
    return lib->open && (lib->section == RATA_LIB_SOURCES || rata_library_searching(lib));
}

/* ---- Entries ------------------------------------------------------------------------------ */

static RataLibItem* new_item(RataLibrary* lib, int group, RataMenuAction act, int32_t param, RataNodeKind kind,
                             RataIconId icon, COLORREF col, const char* name) {
    if (lib->n_items >= RATA_LIB_MAX_ITEMS) return NULL;
    RataLibItem* it = &lib->items[lib->n_items++];
    memset(it, 0, sizeof(*it));
    it->act.action = act;
    it->act.param  = param;
    it->kind       = kind;
    it->icon       = icon;
    it->col        = col;
    it->group      = (int16_t)group;
    it->ctx_idx    = -1;
    snprintf(it->name, sizeof(it->name), "%s", name ? name : "");
    return it;
}

static int count_nodes(const RataAppState* st, RataNodeKind k, const wchar_t* dev_id, bool icase, int proc_type,
                       uint32_t obj_id) {
    int c = 0;
    for (int n = 0; n < rata_top.nodes; ++n) {
        const RataNode* nd = &st->nodes[n];
        if (!nd->used || nd->kind != k) continue;
        if (dev_id && (icase ? _wcsicmp(nd->dev_id, dev_id) : wcscmp(nd->dev_id, dev_id)) != 0) continue;
        if (proc_type >= 0 && nd->proc_type != proc_type) continue;
        if (k == RATA_NODE_BUS && nd->bus_id != obj_id) continue;
        if (k == RATA_NODE_LAYOUT && nd->layout_id != obj_id) continue;
        c++;
    }
    return c;
}

static void build_items(RataLibrary* lib, const RataAppState* st, const RataTheme* th, bool dark) {
    lib->n_items = 0;
    const RataDeviceList* d = &st->devs;
    RataLibItem* it;

    for (uint32_t i = 0; i < d->num_inputs; ++i) {
        it = new_item(lib, G_INPUTS, RATA_ACT_ADD_INPUT, (int32_t)i, RATA_NODE_INPUT, RATA_ICON_MIC, kind_col(RATA_NODE_INPUT, dark, th), d->inputs[i].name);
        if (!it) break;
        wcsncpy(it->dev_id, d->inputs[i].id, 255);
        swprintf(it->meta, 40, L"%uch", d->inputs[i].channels ? d->inputs[i].channels : 2u);
        it->on_map = count_nodes(st, RATA_NODE_INPUT, d->inputs[i].id, false, -1, 0);
    }
    for (uint32_t i = 0; i < d->num_apps; ++i) {
        it = new_item(lib, G_APPS, RATA_ACT_ADD_APP, (int32_t)i, RATA_NODE_APP, RATA_ICON_LAYERS, kind_col(RATA_NODE_APP, dark, th), d->apps[i].name);
        if (!it) break;
        swprintf(it->dev_id, 256, L"APP:%ls", d->apps[i].exe);
        wcscpy(it->meta, L"App");
        it->on_map = count_nodes(st, RATA_NODE_APP, it->dev_id, true, -1, 0);
    }
    it = new_item(lib, G_LOOPS, RATA_ACT_ADD_LOOPBACK_SYS, 0, RATA_NODE_LOOPBACK, RATA_ICON_LOOPBACK, kind_col(RATA_NODE_LOOPBACK, dark, th), "System Loopback");
    if (it) {
        wcscpy(it->meta, L"All");
        it->on_map = count_nodes(st, RATA_NODE_LOOPBACK, L"SYSTEM_LOOPBACK", false, -1, 0) + count_nodes(st, RATA_NODE_LOOPBACK, L"", false, -1, 0);
    }
    for (uint32_t i = 0; i < d->num_outputs; ++i) {
        it = new_item(lib, G_LOOPS, RATA_ACT_ADD_LOOPBACK_DEV, (int32_t)i, RATA_NODE_LOOPBACK, RATA_ICON_LOOPBACK, kind_col(RATA_NODE_LOOPBACK, dark, th), d->outputs[i].name);
        if (!it) break;
        wcsncpy(it->dev_id, d->outputs[i].id, 255);
        wcscpy(it->meta, L"Loop");
        it->on_map = count_nodes(st, RATA_NODE_LOOPBACK, d->outputs[i].id, false, -1, 0);
    }
    for (uint32_t i = 0; i < d->num_screens; ++i) {
        const RataScreenTarget* sc = &d->screens[i];
        int g = (sc->kind == RATA_SCR_MONITOR) ? G_MONITORS : (sc->kind == RATA_SCR_CAMERA) ? G_CAMERAS : G_WINDOWS;
        RataIconId ic = (g == G_MONITORS) ? RATA_ICON_SCREEN : (g == G_CAMERAS) ? RATA_ICON_CAMERA : RATA_ICON_WINDOW;
        it = new_item(lib, g, RATA_ACT_ADD_SCREEN, (int32_t)i, RATA_NODE_SCREEN, ic, kind_col(RATA_NODE_SCREEN, dark, th), sc->name);
        if (!it) break;
        wcsncpy(it->dev_id, sc->id, 255);
        if (g == G_MONITORS && sc->w > 0 && sc->h > 0) swprintf(it->meta, 40, L"%d×%d", sc->w, sc->h);
        else wcscpy(it->meta, g == G_MONITORS ? L"Display" : g == G_CAMERAS ? L"Camera" : L"Window");
        it->on_map = count_nodes(st, RATA_NODE_SCREEN, sc->id, true, -1, 0);
    }
    static const struct { const char* name; const wchar_t *meta, *id; RataIconId ic; } kDrawn[5] = {
        { "Image\xE2\x80\xA6", L"File", L"IMG:", RATA_ICON_LAYERS }, { "Color", L"Fill", L"COL:", RATA_ICON_AN_PALETTE }, { "Text", L"Title", L"TXT:", RATA_ICON_EDIT },
        { "Audio file\xE2\x80\xA6", L"File", L"MED:", RATA_ICON_AN_WAVE }, { "Video file\xE2\x80\xA6", L"File", L"MED:", RATA_ICON_SCREEN }
    };
    static const int kOrder[5] = { 3, 4, 0, 1, 2 };
    for (int o = 0; o < 5; ++o) {
        const int i = kOrder[o];
        const RataNodeKind k = i == 3 ? RATA_NODE_INPUT : RATA_NODE_SCREEN;
        it = new_item(lib, G_DRAWN, RATA_ACT_ADD_DRAWN, i, k, kDrawn[i].ic, kind_col(k, dark, th), kDrawn[i].name);
        if (!it) break;
        wcscpy(it->meta, kDrawn[i].meta);
        for (int n = 0; n < rata_top.nodes; ++n)
            it->on_map += st->nodes[n].used && st->nodes[n].kind == k && wcsncmp(st->nodes[n].dev_id, kDrawn[i].id, 4) == 0;
    }
    /* Processors change the signal; analyzers only look at it (it passes unchanged) */
    for (int m = 0; m < 2; ++m) {
        RataNodeKind k = m ? RATA_NODE_VIDEO_PROC : RATA_NODE_AUDIO_PROC;
        for (int ana = 0; ana < 2; ++ana) {
            int types[RATA_APROC_COUNT];
            int n = rata_catalog_list(k, ana != 0, types, RATA_APROC_COUNT);
            int g = m ? (ana ? G_VANA : G_VPROC) : (ana ? G_AANA : G_APROC);
            for (int i = 0; i < n; ++i) {
                int t = types[i];
                it = new_item(lib, g, m ? RATA_ACT_ADD_VIDEO_PROC : RATA_ACT_ADD_AUDIO_PROC, t, k, rata_catalog_icon(k, t),
                              kind_col(k, dark, th), m ? rata_video_proc_name(t) : rata_audio_proc_name(t));
                if (!it) break;
                wcscpy(it->meta, rata_catalog_family(k, t));
                it->on_map = count_nodes(st, k, NULL, false, t, 0);
            }
        }
    }
    for (int b = 0; b < rata_top.buses; ++b) {
        const RataBus* bs = &st->buses[b];
        if (!bs->used || !rata_share_mine(bs->owner)) continue;
        it = new_item(lib, G_BUSES, RATA_ACT_ADD_BUS, b, RATA_NODE_BUS, RATA_ICON_BUS, kind_col(RATA_NODE_BUS, dark, th), bs->name);
        if (!it) break;
        wchar_t ch[24];
        if (bs->ch_to != bs->ch_from) swprintf(ch, 24, L"%u in, %u out", (unsigned)bs->ch_to, (unsigned)bs->ch_from);
        else if (bs->ch_to > 2)       swprintf(ch, 24, L"%u channels", (unsigned)bs->ch_to);
        else                          swprintf(ch, 24, L"%ls", bs->ch_to == 1 ? L"Mono" : L"Stereo");
        swprintf(it->meta, 40, L"%ls%ls", bs->registered ? L"ASIO · " : L"", ch);
        it->on_map  = count_nodes(st, RATA_NODE_BUS, NULL, false, -1, bs->id);
        it->ctx     = RATA_LIB_CTX_BUS;
        it->ctx_idx = (int16_t)b;
    }
    if (it || true) {
        it = new_item(lib, G_BUSES, RATA_ACT_ADD_BUS_NEW, 0, RATA_NODE_BUS, RATA_ICON_PLUS, th->accent_hi, "New bus\xE2\x80\xA6");
        if (it) it->action_row = true;
    }
    for (int l = 0; l < rata_top.layouts; ++l) {
        const RataLayout* ly = &st->layouts[l];
        if (!ly->used) continue;
        it = new_item(lib, G_LAYOUTS, RATA_ACT_ADD_LAYOUT, l, RATA_NODE_LAYOUT, RATA_ICON_LAYOUT, kind_col(RATA_NODE_LAYOUT, dark, th), ly->name);
        if (!it) break;
        wcscpy(it->meta, L"Layout");
        it->on_map  = count_nodes(st, RATA_NODE_LAYOUT, NULL, false, -1, ly->id);
        it->ctx     = RATA_LIB_CTX_LAYOUT;
        it->ctx_idx = (int16_t)l;
    }
    it = new_item(lib, G_LAYOUTS, RATA_ACT_ADD_LAYOUT_NEW, 0, RATA_NODE_LAYOUT, RATA_ICON_PLUS, th->accent_hi, "New layout\xE2\x80\xA6");
    if (it) it->action_row = true;

    it = new_item(lib, G_ENCODERS, RATA_ACT_ADD_AUDIO_ENC, 0, RATA_NODE_AUDIO_ENC, RATA_ICON_ENCODER, kind_col(RATA_NODE_AUDIO_ENC, dark, th), "Audio Encoder");
    if (it) { wcscpy(it->meta, L"Audio"); it->on_map = count_nodes(st, RATA_NODE_AUDIO_ENC, NULL, false, -1, 0); }
    it = new_item(lib, G_ENCODERS, RATA_ACT_ADD_VIDEO_ENC, 0, RATA_NODE_VIDEO_ENC, RATA_ICON_ENCODER, kind_col(RATA_NODE_VIDEO_ENC, dark, th), "Video Encoder");
    if (it) { wcscpy(it->meta, L"Video"); it->on_map = count_nodes(st, RATA_NODE_VIDEO_ENC, NULL, false, -1, 0); }
    it = new_item(lib, G_ENCODERS, RATA_ACT_ADD_IMAGE_ENC, 0, RATA_NODE_IMAGE_ENC, RATA_ICON_LAYERS, kind_col(RATA_NODE_IMAGE_ENC, dark, th), "Image Encoder");
    if (it) { wcscpy(it->meta, L"Image"); it->on_map = count_nodes(st, RATA_NODE_IMAGE_ENC, NULL, false, -1, 0); }
    it = new_item(lib, G_EXPORTS, RATA_ACT_ADD_EXPORT, 0, RATA_NODE_EXPORT, RATA_ICON_EXPORT, kind_col(RATA_NODE_EXPORT, dark, th), "File");
    if (it) { wcscpy(it->meta, L"Record"); it->on_map = count_nodes(st, RATA_NODE_EXPORT, NULL, false, -1, 0); }
    it = new_item(lib, G_EXPORTS, RATA_ACT_ADD_STREAM, 0, RATA_NODE_STREAM, RATA_ICON_STREAM, kind_col(RATA_NODE_STREAM, dark, th), "Stream");
    if (it) { wcscpy(it->meta, L"Live"); it->on_map = count_nodes(st, RATA_NODE_STREAM, NULL, false, -1, 0); }
    for (uint32_t i = 0; i < d->num_outputs; ++i) {
        it = new_item(lib, G_OUTPUTS, RATA_ACT_ADD_OUTPUT, (int32_t)i, RATA_NODE_OUTPUT, RATA_ICON_SPEAKER, kind_col(RATA_NODE_OUTPUT, dark, th), d->outputs[i].name);
        if (!it) break;
        wcsncpy(it->dev_id, d->outputs[i].id, 255);
        swprintf(it->meta, 40, L"%uch", d->outputs[i].channels ? d->outputs[i].channels : 2u);
        it->on_map = count_nodes(st, RATA_NODE_OUTPUT, d->outputs[i].id, false, -1, 0);
    }
    int np = 0;
    const RataPresetInfo* pl = rata_preset_list(&np);
    static const RataIconId kCatIcon[RATA_PCAT_COUNT] = {
        RATA_ICON_MIC, RATA_ICON_AUDIO, RATA_ICON_AUDIO, RATA_ICON_AUDIO, RATA_ICON_SLIDERS,
        RATA_ICON_SCREEN, RATA_ICON_CAMERA, RATA_ICON_STREAM, RATA_ICON_LAYOUT
    };
    for (int i = 0; i < np; ++i) {
        int cat = pl[i].cat;
        it = new_item(lib, cat >= 0 ? G_PRESET_CAT + cat : G_PRESETS, RATA_ACT_PRESET_APPLY, i, RATA_NODE_KIND_COUNT,
                      cat >= 0 ? kCatIcon[cat] : RATA_ICON_PRESET, th->accent_hi, pl[i].name);
        if (!it) break;
        if (cat >= 0)                swprintf(it->meta, 40, L"%d", pl[i].n_nodes);   /* long names: the count alone */
        else if (pl[i].n_notes > 0)  swprintf(it->meta, 40, L"%d node%ls · %d note%ls", pl[i].n_nodes, pl[i].n_nodes == 1 ? L"" : L"s",
                                              pl[i].n_notes, pl[i].n_notes == 1 ? L"" : L"s");
        else                         swprintf(it->meta, 40, L"%d node%ls", pl[i].n_nodes, pl[i].n_nodes == 1 ? L"" : L"s");
        if (pl[i].tags[0]) it->tags = pl[i].tags;
        it->ctx     = RATA_LIB_CTX_PRESET;
        it->ctx_idx = (int16_t)i;
    }
}

static void lower_into(const wchar_t* s, wchar_t* out, int cap) {
    int n = 0;
    for (; *s && n < cap - 1; ++s) out[n++] = (wchar_t)towlower(*s);
    out[n] = L'\0';
}

static bool item_matches(const RataLibItem* it, const wchar_t* needle) {
    if (!needle[0]) return true;
    wchar_t w[128], lw[128], lt[64];
    MultiByteToWideChar(CP_UTF8, 0, it->name, -1, w, 128);
    lower_into(w, lw, 128);
    if (wcsstr(lw, needle)) return true;
    if (it->tags) {
        wchar_t wt[160];
        wt[0] = L'\0';
        MultiByteToWideChar(CP_UTF8, 0, it->tags, -1, wt, 160);
        if (wcsstr(wt, needle)) return true;
    } else {
        lower_into(it->meta, lw, 128);
        if (wcsstr(lw, needle)) return true;
    }
    group_title(it->group, w, 64);
    lower_into(w, lt, 64);
    return wcsstr(lt, needle) != NULL;
}

/* ---- Drawing ------------------------------------------------------------------------------ */

static void add_row(RataLibrary* lib, RECT r, int type, int group, int item) {
    if (lib->n_rows >= RATA_LIB_MAX_ROWS) return;
    RataLibRow* rw = &lib->rows[lib->n_rows++];
    rw->r = r;
    rw->type = (uint8_t)type;
    rw->group = (int16_t)group;
    rw->item = (int16_t)item;
}

static int text_w(HDC hdc, HFONT f, const wchar_t* s) {
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, s, (int)wcslen(s), &sz);
    SelectObject(hdc, of);
    return (int)sz.cx;
}

void rata_library_render(RataLibrary* lib, RataSurface* s, RECT rect, const RataAppState* st,
                         const RataTheme* th, const RataLibFonts* f, POINT mouse) {
    lib->n_rows = 0;
    if (!lib->open) {
        SetRectEmpty(&lib->r_panel);
        SetRectEmpty(&lib->r_list);
        return;
    }
    bool dark = (st->cfg.theme == RATA_THEME_DARK);
    build_items(lib, st, th, dark);
    bool searching = rata_library_searching(lib);
    wchar_t needle[64];
    {
        const wchar_t* sp = lib->search;
        while (*sp == L' ') ++sp;
        lower_into(sp, needle, 64);
    }

    int px = rect.left, pw = rect.right - rect.left, top = rect.top, bottom = rect.bottom;
    lib->r_panel = rect;
    rata_fill_rect(s, rect, th->bg_surface, 1.0f);
    rata_fill_rect(s, (RECT){ rect.right - 1, top, rect.right, bottom }, th->border, 0.9f);

    /* Header */
    lib->r_close = (RECT){ px + pw - 32, top + 9, px + pw - 10, top + 31 };
    bool h_cls = PtInRect(&lib->r_close, mouse);
    if (h_cls) rata_fill_round_rect(s, lib->r_close, 4.0f, th->bg_hover, th->border, 0.4f);
    rata_draw_svg_icon(s, RATA_ICON_CLOSE, lib->r_close, 12.0f, h_cls ? th->text : th->text_muted, 1.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 14, top, px + pw - 40, top + 40 }, L"Library", th->text, f->title, DT_LEFT | DT_VCENTER);

    /* Search */
    lib->r_search = (RECT){ px + 10, top + 40, px + pw - 10, top + 70 };
    bool h_srch = PtInRect(&lib->r_search, mouse);
    rata_fill_round_rect(s, lib->r_search, 7.0f, th->bg_input,
                         lib->search_focus ? th->accent : (h_srch ? th->border_strong : th->border), lib->search_focus ? 0.95f : 0.8f);
    rata_draw_svg_icon(s, RATA_ICON_SEARCH, (RECT){ lib->r_search.left + 8, lib->r_search.top, lib->r_search.left + 26, lib->r_search.bottom },
                       14.0f, lib->search_focus ? th->accent_hi : th->text_muted, 1.0f);
    RECT st_r = { lib->r_search.left + 32, lib->r_search.top, lib->r_search.right - 30, lib->r_search.bottom };
    if (lib->search[0]) {
        lib->r_search_clear = (RECT){ lib->r_search.right - 26, lib->r_search.top + 5, lib->r_search.right - 6, lib->r_search.bottom - 5 };
        bool hc = PtInRect(&lib->r_search_clear, mouse);
        if (hc) rata_fill_round_rect(s, lib->r_search_clear, 4.0f, th->bg_hover, th->border, 0.3f);
        rata_draw_svg_icon(s, RATA_ICON_CLOSE, lib->r_search_clear, 10.0f, hc ? th->text : th->text_muted, 1.0f);
    } else {
        SetRectEmpty(&lib->r_search_clear);
    }
    GdiFlush();
    if (!lib->search[0]) {
        rata_draw_text(s->hdc, (RECT){ st_r.left + (lib->search_focus ? 3 : 0), st_r.top, st_r.right, st_r.bottom },
                       L"Search devices, processors, presets…", th->text_muted, f->reg, DT_LEFT | DT_VCENTER);
    }
    {
        /* The field itself: caret and selection; st_r's left edge is where the text starts */
        RataTeStyle ts = { 0 };
        ts.font      = f->reg;
        ts.text      = th->text;
        ts.sel_bg    = th->accent;
        ts.sel_alpha = 0.38f;
        ts.caret     = th->accent_hi;
        ts.focused   = lib->search_focus;
        rata_te_draw_line(&lib->search_te, s, (RECT){ st_r.left - 8, st_r.top, st_r.right + 8, st_r.bottom }, &ts);
    }

    /* Section tabs */
    int ty = top + 78, tab_h = 50;
    int tx0 = px + 8, tw = (pw - 16) / RATA_LIB_SECTION_COUNT;
    for (int t = 0; t < RATA_LIB_SECTION_COUNT; ++t) {
        RECT tr = { tx0 + t * tw, ty, (t == RATA_LIB_SECTION_COUNT - 1) ? (px + pw - 8) : (tx0 + (t + 1) * tw - 2), ty + tab_h };
        lib->r_tabs[t] = tr;
        bool act = !searching && lib->section == t;
        bool hov = PtInRect(&tr, mouse);
        if (act)      rata_fill_round_rect(s, tr, 7.0f, th->accent_soft, th->accent, 0.55f);
        else if (hov) rata_fill_round_rect(s, tr, 7.0f, th->bg_hover, th->border, 0.3f);
        COLORREF c = act ? th->accent_hi : (hov ? th->text : th->text_muted);
        rata_draw_svg_icon(s, kSecIcon[t], (RECT){ tr.left, tr.top + 6, tr.right, tr.top + 28 }, 18.0f, c, 1.0f);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ tr.left, tr.top + 29, tr.right, tr.bottom - 4 }, kSecName[t], c, f->xs, DT_CENTER | DT_VCENTER);
    }
    rata_fill_rect(s, (RECT){ px + 10, ty + tab_h + 7, px + pw - 10, ty + tab_h + 8 }, th->border, 0.8f);

    /* Footer hint */
    int foot = bottom - 26;
    rata_fill_rect(s, (RECT){ px + 10, foot, px + pw - 10, foot + 1 }, th->border, 0.8f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, foot + 1, px + pw - 12, bottom }, L"Drag onto the map · double-click to add",
                   th->text_muted, f->xs, DT_CENTER | DT_VCENTER);

    /* List */
    lib->r_list = (RECT){ px, ty + tab_h + 9, px + pw - 1, foot };
    int si = searching ? RATA_LIB_SECTION_COUNT : lib->section;
    int scroll = lib->scroll[si];
    rata_surface_set_clip(s, lib->r_list);
    int y = lib->r_list.top + 6 - scroll;
    int y_start = y;
    int right = px + pw - 12;

    for (int g = 0; g < G_COUNT; ++g) {
        if (!searching && group_section(g) != lib->section) continue;
        int n_in = 0;
        for (int i = 0; i < lib->n_items; ++i) {
            if (lib->items[i].group == g && item_matches(&lib->items[i], needle)) n_in++;
        }
        if (searching && n_in == 0) continue;
        bool collapsed = !searching && (lib->collapsed & (1u << g));

        /* Preset categories: audio and video apart */
        if (!searching && g >= G_PRESET_CAT && (g == G_PRESET_CAT || rata_preset_cat_is_video(g - G_PRESET_CAT) != rata_preset_cat_is_video(g - G_PRESET_CAT - 1))) {
            const wchar_t* sect = rata_preset_cat_is_video(g - G_PRESET_CAT) ? L"Video" : L"Audio";
            RECT dr = { px + 12, y + 4, right, y + 26 };
            int dw = text_w(s->hdc, f->bold, sect);
            GdiFlush();
            rata_draw_text(s->hdc, dr, sect, th->text, f->bold, DT_LEFT | DT_VCENTER);
            rata_fill_rect(s, (RECT){ dr.left + dw + 10, (dr.top + dr.bottom) / 2, dr.right - 4, (dr.top + dr.bottom) / 2 + 1 }, th->border, 0.9f);
            y += 30;
        }

        /* Group header */
        RECT hr = { px + 6, y, right, y + 26 };
        bool hh = PtInRect(&hr, mouse) && PtInRect(&lib->r_list, mouse);
        rata_draw_svg_icon(s, collapsed ? RATA_ICON_CHEVRON_RIGHT : RATA_ICON_CHEVRON_DOWN,
                           (RECT){ hr.left + 2, hr.top, hr.left + 18, hr.bottom }, 12.0f, hh ? th->text : th->text_muted, 1.0f);
        wchar_t up[64], gt[64];
        int k = 0;
        group_title(g, gt, 64);
        for (const wchar_t* c = gt; *c && k < 63; ++c) up[k++] = (wchar_t)towupper(*c);
        up[k] = L'\0';
        int real = 0;
        for (int i = 0; i < lib->n_items; ++i) {
            if (lib->items[i].group == g && !lib->items[i].action_row && item_matches(&lib->items[i], needle)) real++;
        }
        wchar_t cnt[16];
        swprintf(cnt, 16, L"%d", real);
        GdiFlush();
        rata_draw_text(s->hdc, (RECT){ hr.left + 22, hr.top, hr.right - 30, hr.bottom }, up, hh ? th->text : th->text_soft, f->xs, DT_LEFT | DT_VCENTER);
        rata_draw_text(s->hdc, (RECT){ hr.right - 40, hr.top, hr.right - 4, hr.bottom }, cnt, th->text_muted, f->xs, DT_RIGHT | DT_VCENTER);
        add_row(lib, hr, 0, g, -1);
        y += 28;
        if (collapsed) { y += 2; continue; }

        if (n_in == 0) {
            const wchar_t* em = kGroupEmpty[g];
            if (em[0]) {
                int eh = rata_measure_text_wrap(s->hdc, em, f->sm, right - px - 36) + 10;
                if (eh < 26) eh = 26;
                RECT er = { px + 28, y + 3, right - 8, y + eh };
                GdiFlush();
                rata_draw_text_wrap(s->hdc, er, em, th->text_muted, f->sm);
                add_row(lib, er, 2, g, -1);
                y += eh;
            }
        }
        for (int i = 0; i < lib->n_items; ++i) {
            const RataLibItem* it = &lib->items[i];
            if (it->group != g || !item_matches(it, needle)) continue;
            RECT rr = { px + 8, y, right, y + 30 };
            bool hov = PtInRect(&rr, mouse) && PtInRect(&lib->r_list, mouse);
            bool ctx = (lib->ctx_item == i);
            if (ctx)      rata_fill_round_rect(s, rr, 6.0f, th->accent_soft, th->accent, 0.45f);
            else if (hov) rata_fill_round_rect(s, rr, 6.0f, th->bg_hover, th->border, 0.25f);

            float dcy = 0.5f * (float)(rr.top + rr.bottom);
            if (!it->action_row) {
                if (it->on_map > 0) rata_draw_circle_aa(s, (float)rr.left + 9.0f, dcy, 3.2f, it->col, 1.0f);
                else {
                    rata_draw_circle_aa(s, (float)rr.left + 9.0f, dcy, 3.0f, th->text_muted, 0.40f);
                    rata_draw_circle_aa(s, (float)rr.left + 9.0f, dcy, 1.6f, hov ? th->bg_hover : th->bg_surface, 1.0f);
                }
            }
            rata_draw_svg_icon(s, it->icon, (RECT){ rr.left + 18, rr.top, rr.left + 38, rr.bottom }, 16.0f, it->col,
                               (it->on_map > 0 || it->action_row || hov) ? 1.0f : 0.80f);

            int meta_l = rr.right - 6;
            if (it->meta[0]) {
                int mw = text_w(s->hdc, f->xs, it->meta) + 14;
                if (mw > 150) mw = 150;
                RECT mr = { rr.right - 6 - mw, rr.top + 7, rr.right - 6, rr.bottom - 7 };
                rata_fill_round_rect(s, mr, 4.0f, th->bg_chrome, th->border, 0.6f);
                GdiFlush();
                rata_draw_text(s->hdc, mr, it->meta, th->text_muted, f->xs, DT_CENTER | DT_VCENTER);
                meta_l = mr.left - 6;
            }
            wchar_t wn[128];
            MultiByteToWideChar(CP_UTF8, 0, it->name, -1, wn, 128);
            if (it->on_map > 1) {
                size_t l = wcslen(wn);
                if (l < 110) swprintf(wn + l, 128 - l, L"  ×%d", it->on_map);
            }
            GdiFlush();
            rata_draw_text(s->hdc, (RECT){ rr.left + 44, rr.top, meta_l, rr.bottom }, wn,
                           it->action_row ? th->accent_hi : (hov ? th->text : (it->on_map > 0 ? th->text : th->text_soft)),
                           f->reg, DT_LEFT | DT_VCENTER);
            add_row(lib, rr, 1, g, i);
            y += 32;
        }
        y += 8;
    }
    rata_surface_clear_clip(s);

    int content_h = (y - y_start) + 6;
    int vis_h = lib->r_list.bottom - lib->r_list.top;
    lib->max_scroll = (content_h > vis_h) ? (content_h - vis_h) : 0;
    if (lib->scroll[si] > lib->max_scroll) lib->scroll[si] = lib->max_scroll;
    if (lib->max_scroll > 0) {
        int track = vis_h - 8;
        int thumb = track * vis_h / content_h;
        if (thumb < 24) thumb = 24;
        int thy = lib->r_list.top + 4 + (track - thumb) * lib->scroll[si] / lib->max_scroll;
        rata_fill_round_rect(s, (RECT){ px + pw - 7, thy, px + pw - 3, thy + thumb }, 2.0f, th->border_strong, th->border_strong, 0.0f);
    }
}

/* ---- Hit testing -------------------------------------------------------------------------- */

const RataLibItem* rata_library_item_at(const RataLibrary* lib, POINT pt) {
    if (!lib->open || !PtInRect(&lib->r_list, pt)) return NULL;
    for (int r = 0; r < lib->n_rows; ++r) {
        const RataLibRow* rw = &lib->rows[r];
        if (rw->type == 1 && PtInRect(&rw->r, pt) && rw->item >= 0 && rw->item < lib->n_items) return &lib->items[rw->item];
    }
    return NULL;
}

int rata_library_header_at(const RataLibrary* lib, POINT pt) {
    if (!lib->open || !PtInRect(&lib->r_list, pt)) return -1;
    for (int r = 0; r < lib->n_rows; ++r) {
        if (lib->rows[r].type == 0 && PtInRect(&lib->rows[r].r, pt)) return lib->rows[r].group;
    }
    return -1;
}

void rata_library_toggle_group(RataLibrary* lib, int group) {
    if (group >= 0 && group < 32) lib->collapsed ^= (1u << group);
}

void rata_library_scroll(RataLibrary* lib, int dy) {
    int si = rata_library_searching(lib) ? RATA_LIB_SECTION_COUNT : lib->section;
    lib->scroll[si] += dy;
    if (lib->scroll[si] < 0) lib->scroll[si] = 0;
    if (lib->scroll[si] > lib->max_scroll) lib->scroll[si] = lib->max_scroll;
}
