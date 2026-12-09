#include "ui/rata_catalog.h"
#include "ui/rata_menu.h"
#include "ui/rata_svg_icons.h"
#include "audio/rata_notesrc.h"
#include "audio/rata_midi.h"
#include "common/rata_node.h"
#include "common/rata_config.h"
#include "common/rata_graph.h"
#include "common/rata_preset.h"
#include "ui/rata_notes.h"
#include "ui/rata_shot.h"
#include "ui/rata_team.h"
#include "video/rata_netvid.h"
#include "stream/rata_videnc.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define MAX_DYN_ITEMS 1024
#define MENU_PAD_Y    6
#define MENU_ROW_H    28
#define MENU_SEP_H    9

typedef struct MenuItem {
    wchar_t        label[128];
    RataIconId     icon;
    bool           has_icon;
    bool           is_sep;
    bool           disabled;
    int            sub_group; /* -1 if leaf */
    RataMenuAction action;
    int32_t        param;
    int            zoom_pct;
    uint32_t       buf_val;
    int            mode_val;
    int            routing_val; /* -1 none; channels of a bus, both ways */
    int            op_pct;
} MenuItem;

static MenuItem g_items[4][MAX_DYN_ITEMS];       /* one list per level; the menu belongs to the UI thread */

static void utf8_to_wide(const char* src, wchar_t* dst, int cap) {
    if (!dst || cap <= 0) return;
    dst[0] = L'\0';
    if (!src || !src[0]) return;
    MultiByteToWideChar(CP_UTF8, 0, src, -1, dst, cap);
}

const wchar_t* rata_scaler_label(int f) {
    static const wchar_t* const n[RATA_SCALER_COUNT] = { L"Auto", L"Nearest (Pixels)", L"Bilinear", L"Bicubic", L"Lanczos", L"Area (Average)" };
    return n[(f >= 0 && f < RATA_SCALER_COUNT) ? f : 0];
}

const wchar_t* rata_blend_label(int m) {
    static const wchar_t* const n[RATA_BLEND_COUNT] = { L"Normal", L"Add", L"Screen", L"Multiply", L"Overlay", L"Soft Light", L"Lighten", L"Darken", L"Difference" };
    return n[(m >= 0 && m < RATA_BLEND_COUNT) ? m : 0];
}

const wchar_t* rata_trans_label(int t) {
    static const wchar_t* const n[RATA_TRANS_COUNT] = { L"Crossfade", L"Through Black", L"Wipe Right", L"Wipe Down" };
    return n[(t >= 0 && t < RATA_TRANS_COUNT) ? t : 0];
}

static void add_item(MenuItem* arr, int* cnt, const wchar_t* lbl, RataIconId ic, bool has_ic,
                     int sub_grp, RataMenuAction act, int32_t param) {
    if (*cnt >= MAX_DYN_ITEMS) return;
    MenuItem* it = &arr[(*cnt)++];
    memset(it, 0, sizeof(*it));
    wcsncpy(it->label, lbl ? lbl : L"", 127);
    it->icon        = ic;
    it->has_icon    = has_ic;
    it->sub_group   = sub_grp;
    it->action      = act;
    it->param       = param;
    it->mode_val    = -1;
    it->routing_val = -1;
}

static void add_sep(MenuItem* arr, int* cnt) {
    if (*cnt >= MAX_DYN_ITEMS || *cnt == 0) return;
    if (arr[*cnt - 1].is_sep) return;
    MenuItem* it = &arr[(*cnt)++];
    memset(it, 0, sizeof(*it));
    it->is_sep      = true;
    it->sub_group   = -1;
    it->mode_val    = -1;
    it->routing_val = -1;
}

/* Submenu offered by Replace for a node: the nodes of the same category */
static int replace_group_for(const RataAppState* st, int node) {
    if (!st || node < 0 || node >= RATA_MAX_NODES || !st->nodes[node].used) return -1;
    switch (st->nodes[node].kind) {
        case RATA_NODE_INPUT:
        case RATA_NODE_APP:
        case RATA_NODE_LOOPBACK:
        case RATA_NODE_SCREEN:     return RATA_GRP_REPLACE_SRC;
        case RATA_NODE_BUS:        return RATA_GRP_ADD_BUSES;
        case RATA_NODE_OUTPUT:     return RATA_GRP_ADD_OUTPUT;
        case RATA_NODE_LAYOUT:     return RATA_GRP_ADD_LAYOUTS;
        case RATA_NODE_AUDIO_PROC: return rata_node_is_analyzer(&st->nodes[node]) ? RATA_GRP_ADD_AUDIO_ANA : RATA_GRP_ADD_AUDIO_PROC;
        case RATA_NODE_VIDEO_PROC: return rata_node_is_analyzer(&st->nodes[node]) ? RATA_GRP_ADD_VIDEO_ANA : RATA_GRP_ADD_VIDEO_PROC;
        default:                   return -1; /* Encoders and Export have nothing to swap with */
    }
}

int rata_menu_replace_group(const RataAppState* st, int node) {
    return replace_group_for(st, node);
}

/* Insert item: enabled only when every selected wire takes a processor of one media */
static void add_insert_item(MenuItem* out, int* cnt, const RataMenuState* m) {
    int media = m ? m->ins_media : 0;
    int sub   = (media == RATA_MEDIA_AUDIO) ? RATA_GRP_INSERT_AUDIO : (media == RATA_MEDIA_VIDEO) ? RATA_GRP_INSERT_VIDEO : -1;
    if (sub >= 0 && m->ins_several) {
        add_item(out, cnt, L"Insert One for All", RATA_ICON_SLIDERS, true, m->ins_loops ? -1 : RATA_GRP_INSERT_ONE, RATA_ACT_NONE, 0);
        out[*cnt - 1].disabled = m->ins_loops;
    }
    add_item(out, cnt, sub >= 0 && m->ins_several ? L"Insert One per Source" : L"Insert", RATA_ICON_SLIDERS, true, sub, RATA_ACT_NONE, 0);
    if (sub < 0) out[*cnt - 1].disabled = true;
}

/* The presets of a category (-1: the user's own) */
static void add_presets(MenuItem* out, int* cnt, int cat, RataMenuAction act) {
    int np = 0;
    const RataPresetInfo* pl = rata_preset_list(&np);
    for (int i = 0; i < np && *cnt < MAX_DYN_ITEMS; ++i) {
        if (pl[i].cat != cat) continue;
        wchar_t wname[96];
        utf8_to_wide(pl[i].name, wname, 96);
        add_item(out, cnt, wname, RATA_ICON_PRESET, true, -1, act, i);
    }
}

static void build_group(int grp, const RataMenuState* m, const RataAppState* st, MenuItem* out, int* out_cnt, int* out_w) {
    *out_cnt = 0;
    *out_w   = 160;
    /* The open variant's inside holds sources, processors and layouts only */
    bool in_variant = st && st->map_scope;

    if (grp >= RATA_GRP_PRESET_CAT && grp < RATA_GRP_PRESET_CAT_UPD + RATA_PCAT_COUNT) {
        bool upd = grp >= RATA_GRP_PRESET_CAT_UPD;
        *out_w = 250;
        add_presets(out, out_cnt, grp - (upd ? RATA_GRP_PRESET_CAT_UPD : RATA_GRP_PRESET_CAT), upd ? RATA_ACT_PRESET_UPDATE : RATA_ACT_PRESET_APPLY);
        return;
    }
    switch (grp) {
        case RATA_GRP_ROOT:
            *out_w = 172;
            add_item(out, out_cnt, L"Add",          RATA_ICON_PLUS,   true, RATA_GRP_ADD,       RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Organization", RATA_ICON_LAYERS, true, RATA_GRP_ORG,       RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Customize",    RATA_ICON_EDIT,   true, RATA_GRP_CUSTOMIZE, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Screenshot",   RATA_ICON_SCREEN, true, RATA_GRP_SCREENSHOT, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Shared Workspace", RATA_ICON_SOURCES, true, RATA_GRP_SHARE, RATA_ACT_NONE, 0);
            if (m && m->can_paste) {
                add_sep(out, out_cnt);
                add_item(out, out_cnt, L"Paste", RATA_ICON_LAYERS, true, -1, RATA_ACT_PASTE, 0);
            }
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Open Project...", RATA_ICON_PRESET, true, -1, RATA_ACT_PROJECT_OPEN, 0);
            add_item(out, out_cnt, L"Save Project...", RATA_ICON_EXPORT, true, -1, RATA_ACT_PROJECT_SAVE, 0);
            break;

        case RATA_GRP_SHARE: {
            const RataShare* sh = rata_share_now();
            *out_w = 250;
            if (sh) {
                bool hidden = false, any = false;
                for (int i = 0; i < rata_top.nodes; ++i)
                    if (st->nodes[i].used && st->nodes[i].kind == RATA_NODE_VOICE && rata_share_mine(st->nodes[i].owner)) { any = true; hidden = st->nodes[i].hidden; }
                add_item(out, out_cnt, hidden ? L"Show Group Voice" : L"Hide Group Voice", RATA_ICON_MIC, true, -1, RATA_ACT_SHARE_VOICE, 0);
                if (!any) out[*out_cnt - 1].disabled = true;
            } else {
                add_item(out, out_cnt, L"Share This One...", RATA_ICON_STREAM, true, -1, RATA_ACT_SHARE_START, 0);
            }
            add_item(out, out_cnt, L"Pictures I Send", RATA_ICON_SCREEN, true, RATA_GRP_SHARE_PICS, RATA_ACT_NONE, 0);
            if (rata_team_prefs()->n_ban && (!sh || rata_share_is_host(sh)))
                add_item(out, out_cnt, L"Banned Computers", RATA_ICON_CLOSE, true, RATA_GRP_SHARE_BANS, RATA_ACT_NONE, 0);
            add_sep(out, out_cnt);
            if (sh) {
                add_item(out, out_cnt, rata_share_is_host(sh) ? L"Stop Sharing" : L"Leave", RATA_ICON_CLOSE, true, -1, RATA_ACT_SHARE_STOP, 0);
                break;
            }
            RataLanSpace sp[32];
            const int n = rata_lan_spaces(sp, 32);
            for (int i = 0; i < n; ++i) {
                wchar_t nm[RATA_LAN_NAME], ho[RATA_LAN_NAME], lbl[128];
                utf8_to_wide(sp[i].name, nm, RATA_LAN_NAME);
                utf8_to_wide(sp[i].host, ho, RATA_LAN_NAME);
                swprintf(lbl, 128, L"Join %ls \u00B7 %ls (%d)%ls", nm, ho, sp[i].people, sp[i].locked ? L" \u00B7 password" : L"");
                add_item(out, out_cnt, lbl, RATA_ICON_SOURCES, true, -1, RATA_ACT_SHARE_JOIN, (int32_t)(uint32_t)sp[i].id);
            }
            if (!n) {
                add_item(out, out_cnt, L"No one is sharing in this network yet", RATA_ICON_SEARCH, true, -1, RATA_ACT_NONE, 0);
                out[*out_cnt - 1].disabled = true;
                *out_w = 290;
            }
            break;
        }

        case RATA_GRP_SHARE_PICS: {
            static const wchar_t* const k[RATA_NETVID_GRADES] = { L"Light \u00B7 4 Mbit/s", L"Normal \u00B7 9 Mbit/s", L"High \u00B7 19 Mbit/s", L"Best, by cable \u00B7 50 Mbit/s" };
            *out_w = 220;
            for (int i = 0; i < RATA_NETVID_GRADES; ++i) add_item(out, out_cnt, k[i], RATA_ICON_CHECK, rata_team_prefs()->pics == i, -1, RATA_ACT_SHARE_PICS, i);
            break;
        }

        case RATA_GRP_SHARE_BANS: {
            const RataTeamPrefs* p = rata_team_prefs();
            *out_w = 270;
            for (int i = 0; i < p->n_ban; ++i) {
                const uint8_t* a = (const uint8_t*)&p->ban[i];
                wchar_t nm[RATA_LAN_NAME], lbl[128];
                utf8_to_wide(p->ban_name[i], nm, RATA_LAN_NAME);
                swprintf(lbl, 128, L"Let In %ls \u00B7 %d.%d.%d.%d", nm, a[0], a[1], a[2], a[3]);
                add_item(out, out_cnt, lbl, RATA_ICON_CHECK, true, -1, RATA_ACT_SHARE_UNBAN, i);
            }
            break;
        }

        case RATA_GRP_PERSON: {
            const RataShare*  sh = rata_share_now();
            const RataPerson* p  = m ? rata_share_person(sh, m->target_idx) : NULL;
            const bool me = m && m->target_idx == rata_share_me(sh);
            *out_w = 210;
            add_item(out, out_cnt, L"Go to Their Mouse", RATA_ICON_LOCATE, true, -1, RATA_ACT_SHARE_GO, 0);
            if (!p || me || !p->on_map) out[*out_cnt - 1].disabled = true;
            if (rata_share_is_host(sh) && p && !me) {
                add_sep(out, out_cnt);
                add_item(out, out_cnt, L"Take Out", RATA_ICON_CLOSE, true, -1, RATA_ACT_SHARE_OUT, 0);
                add_item(out, out_cnt, L"Ban This Computer", RATA_ICON_TRASH, true, -1, RATA_ACT_SHARE_BAN, 0);
            }
            break;
        }

        case RATA_GRP_ADD:
            *out_w = 140;
            add_item(out, out_cnt, L"Audio",  RATA_ICON_AUDIO,  true, RATA_GRP_ADD_AUDIO, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Video",  RATA_ICON_VIDEO,  true, RATA_GRP_ADD_VIDEO, RATA_ACT_NONE, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Export", RATA_ICON_EXPORT, true, RATA_GRP_ADD_EXPORT, RATA_ACT_NONE, 0);
            if (in_variant) out[*out_cnt - 1].disabled = true;
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Preset", RATA_ICON_PRESET, true, RATA_GRP_ADD_PRESET, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Note",   RATA_ICON_NOTE,   true, -1, RATA_ACT_NOTE_ADD_MAP, 0);
            break;

        case RATA_GRP_ADD_PRESET:
        case RATA_GRP_PRESET_UPDATE: {
            *out_w = 220;
            bool upd = (grp == RATA_GRP_PRESET_UPDATE);
            add_presets(out, out_cnt, -1, upd ? RATA_ACT_PRESET_UPDATE : RATA_ACT_PRESET_APPLY);
            /* Then the categories that hold any (audio, then video) */
            while (*out_cnt > MAX_DYN_ITEMS - RATA_PCAT_COUNT - 2) (*out_cnt)--;
            int np = 0, last = -1;
            const RataPresetInfo* pl = rata_preset_list(&np);
            for (int c = 0; c < RATA_PCAT_COUNT; ++c) {
                bool any = false;
                for (int i = 0; i < np && !any; ++i) any = (pl[i].cat == c);
                if (!any) continue;
                bool vid = rata_preset_cat_is_video(c);
                if (last < 0 || rata_preset_cat_is_video(last) != vid) add_sep(out, out_cnt);
                last = c;
                wchar_t wcat[64];
                utf8_to_wide(rata_preset_cat_name(c), wcat, 64);
                add_item(out, out_cnt, wcat, vid ? RATA_ICON_VIDEO : RATA_ICON_AUDIO, true,
                         (upd ? RATA_GRP_PRESET_CAT_UPD : RATA_GRP_PRESET_CAT) + c, RATA_ACT_NONE, 0);
            }
            if (*out_cnt == 0) {
                add_item(out, out_cnt, L"(No presets yet)", 0, false, -1, RATA_ACT_NONE, 0);
                out[0].disabled = true;
            }
            break;
        }

        case RATA_GRP_PRESET:
            *out_w = 140;
            add_item(out, out_cnt, L"New...", RATA_ICON_PLUS,    true, -1, RATA_ACT_PRESET_NEW, 0);
            add_item(out, out_cnt, L"Update", RATA_ICON_PRESET,  true, RATA_GRP_PRESET_UPDATE, RATA_ACT_NONE, 0);
            break;

        case RATA_GRP_PRESET_CTX:
            *out_w = 150;
            add_item(out, out_cnt, L"Rename...", RATA_ICON_EDIT,  true, -1, RATA_ACT_PRESET_RENAME, 0);
            add_item(out, out_cnt, L"Category",  RATA_ICON_LAYERS, true, RATA_GRP_PRESET_MOVE, RATA_ACT_NONE, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Delete",    RATA_ICON_TRASH, true, -1, RATA_ACT_PRESET_DELETE, 0);
            break;

        case RATA_GRP_PRESET_MOVE: {
            *out_w = 220;
            int np = 0;
            const RataPresetInfo* pl = rata_preset_list(&np);
            int cur = (m && m->target_idx >= 0 && m->target_idx < np) ? pl[m->target_idx].cat : -2;
            add_item(out, out_cnt, L"Your presets", RATA_ICON_CHECK, cur == -1, -1, RATA_ACT_PRESET_CATEGORY, -1);
            for (int c = 0; c < RATA_PCAT_COUNT; ++c) {
                if (c == 0 || rata_preset_cat_is_video(c) != rata_preset_cat_is_video(c - 1)) add_sep(out, out_cnt);
                wchar_t wcat[64];
                utf8_to_wide(rata_preset_cat_name(c), wcat, 64);
                add_item(out, out_cnt, wcat, RATA_ICON_CHECK, c == cur, -1, RATA_ACT_PRESET_CATEGORY, c);
            }
            break;
        }

        case RATA_GRP_NOTE_CTX:
            *out_w = 140;
            add_item(out, out_cnt, L"Edit",   RATA_ICON_EDIT,  true, -1, RATA_ACT_NOTE_EDIT, 0);
            add_item(out, out_cnt, L"Color",  RATA_ICON_NOTE,  true, RATA_GRP_NOTE_COLOR, RATA_ACT_NONE, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Delete", RATA_ICON_TRASH, true, -1, RATA_ACT_NOTE_DELETE, 0);
            break;

        case RATA_GRP_NOTE_COLOR: {
            *out_w = 132;
            int cur = (st && m && m->target_idx >= 0 && m->target_idx < RATA_MAX_NOTES) ? st->notes[m->target_idx].color : -1;
            for (int c = 0; c < RATA_NOTE_COLORS; ++c) {
                add_item(out, out_cnt, rata_note_color_name(c), RATA_ICON_CHECK, c == cur, -1, RATA_ACT_NOTE_COLOR, c);
            }
            break;
        }

        case RATA_GRP_PARAM_CTX:
            *out_w = 140;
            add_item(out, out_cnt, L"Add Note", RATA_ICON_NOTE, true, -1, RATA_ACT_NOTE_ADD_PARAM, 0);
            break;

        case RATA_GRP_ADD_EXPORT:
            *out_w = 140;
            add_item(out, out_cnt, L"File",   RATA_ICON_EXPORT, true, -1, RATA_ACT_ADD_EXPORT, 0);
            add_item(out, out_cnt, L"Stream", RATA_ICON_STREAM, true, -1, RATA_ACT_ADD_STREAM, 0);
            break;

        /* Same categories, order and names as the left panel's Audio / Video tabs. */
        case RATA_GRP_ADD_AUDIO:
            *out_w = 160;
            if (m && m->wire_from == 1) {          /* what a signal can go on to */
                add_item(out, out_cnt, L"Processor", RATA_ICON_SLIDERS, true, RATA_GRP_ADD_AUDIO_PROC, RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Analyzer",  RATA_ICON_AN_SPECTRUM, true, RATA_GRP_ADD_AUDIO_ANA, RATA_ACT_NONE, 0);
                if (in_variant) break;
                add_sep(out, out_cnt);
                add_item(out, out_cnt, L"Outputs",   RATA_ICON_SPEAKER, true, RATA_GRP_ADD_OUTPUT, RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Buses",     RATA_ICON_BUS,     true, RATA_GRP_ADD_BUSES,  RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Encoder",   RATA_ICON_ENCODER, true, -1, RATA_ACT_ADD_AUDIO_ENC, 0);
                break;
            }
            if (m && m->wire_from == 2) {          /* where one can come from */
                add_item(out, out_cnt, L"Processor", RATA_ICON_SLIDERS,  true, RATA_GRP_ADD_AUDIO_PROC, RATA_ACT_NONE, 0);
                add_sep(out, out_cnt);
                add_item(out, out_cnt, L"Inputs",    RATA_ICON_MIC,      true, RATA_GRP_ADD_INPUT,    RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Apps",      RATA_ICON_WINDOW,   true, RATA_GRP_ADD_APPS,     RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Loopbacks", RATA_ICON_LOOPBACK, true, RATA_GRP_ADD_LOOPBACK, RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Audio file...", RATA_ICON_AN_WAVE, true, -1, RATA_ACT_ADD_DRAWN, 3);
                if (!in_variant) add_item(out, out_cnt, L"Buses", RATA_ICON_BUS, true, RATA_GRP_ADD_BUSES, RATA_ACT_NONE, 0);
                break;
            }
            add_item(out, out_cnt, L"Inputs",    RATA_ICON_MIC,      true, RATA_GRP_ADD_INPUT,    RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Apps",      RATA_ICON_WINDOW,   true, RATA_GRP_ADD_APPS,     RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Loopbacks", RATA_ICON_LOOPBACK, true, RATA_GRP_ADD_LOOPBACK, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Audio file...", RATA_ICON_AN_WAVE, true, -1, RATA_ACT_ADD_DRAWN, 3);
            add_item(out, out_cnt, L"Buses",     RATA_ICON_BUS,      true, RATA_GRP_ADD_BUSES,    RATA_ACT_NONE, 0);
            if (in_variant) out[*out_cnt - 1].disabled = true;
            add_item(out, out_cnt, L"Outputs",   RATA_ICON_SPEAKER,  true, RATA_GRP_ADD_OUTPUT,   RATA_ACT_NONE, 0);
            if (in_variant) out[*out_cnt - 1].disabled = true;
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Processor", RATA_ICON_SLIDERS,  true, RATA_GRP_ADD_AUDIO_PROC, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Analyzer",  RATA_ICON_AN_SPECTRUM, true, RATA_GRP_ADD_AUDIO_ANA, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Encoder",   RATA_ICON_ENCODER,  true, -1, RATA_ACT_ADD_AUDIO_ENC, 0);
            if (in_variant) out[*out_cnt - 1].disabled = true;
            break;

        case RATA_GRP_ADD_VIDEO:
            *out_w = 168;
            if (m && m->wire_from == 1) {
                add_item(out, out_cnt, L"Processor", RATA_ICON_SLIDERS,  true, RATA_GRP_ADD_VIDEO_PROC, RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Analyzer",  RATA_ICON_AN_SCOPE, true, RATA_GRP_ADD_VIDEO_ANA, RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Layouts",   RATA_ICON_LAYOUT,   true, RATA_GRP_ADD_LAYOUTS,  RATA_ACT_NONE, 0);
                if (!in_variant) {
                    add_item(out, out_cnt, L"Video encoder", RATA_ICON_ENCODER, true, -1, RATA_ACT_ADD_VIDEO_ENC, 0);
                    add_item(out, out_cnt, L"Image encoder", RATA_ICON_LAYERS,  true, -1, RATA_ACT_ADD_IMAGE_ENC, 0);
                }
                break;
            }
            add_item(out, out_cnt, L"Monitors",    RATA_ICON_SCREEN, true, RATA_GRP_ADD_MONITORS, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Cameras",     RATA_ICON_CAMERA, true, RATA_GRP_ADD_CAMERAS,  RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"App windows", RATA_ICON_WINDOW, true, RATA_GRP_ADD_WINDOWS,  RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Video file...", RATA_ICON_SCREEN, true, -1, RATA_ACT_ADD_DRAWN, 4);
            add_item(out, out_cnt, L"Image...",    RATA_ICON_LAYERS, true, -1, RATA_ACT_ADD_DRAWN, 0);
            add_item(out, out_cnt, L"Color",       RATA_ICON_AN_PALETTE, true, -1, RATA_ACT_ADD_DRAWN, 1);
            add_item(out, out_cnt, L"Text",        RATA_ICON_EDIT,   true, -1, RATA_ACT_ADD_DRAWN, 2);
            add_item(out, out_cnt, L"Layouts",     RATA_ICON_LAYOUT, true, RATA_GRP_ADD_LAYOUTS,  RATA_ACT_NONE, 0);
            add_sep(out, out_cnt);
            if (m && m->wire_from == 2) {
                add_item(out, out_cnt, L"Processor", RATA_ICON_SLIDERS, true, RATA_GRP_ADD_VIDEO_PROC, RATA_ACT_NONE, 0);
                break;
            }
            add_item(out, out_cnt, L"Processor",   RATA_ICON_SLIDERS, true, RATA_GRP_ADD_VIDEO_PROC, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Analyzer",    RATA_ICON_AN_SCOPE, true, RATA_GRP_ADD_VIDEO_ANA, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Video encoder", RATA_ICON_ENCODER, true, -1, RATA_ACT_ADD_VIDEO_ENC, 0);
            if (in_variant) out[*out_cnt - 1].disabled = true;
            add_item(out, out_cnt, L"Image encoder", RATA_ICON_LAYERS, true, -1, RATA_ACT_ADD_IMAGE_ENC, 0);
            if (in_variant) out[*out_cnt - 1].disabled = true;
            break;

        case RATA_GRP_ADD_INPUT: {
            *out_w = 240;
            if (!st || st->devs.num_inputs == 0) {
                add_item(out, out_cnt, L"(No input devices)", 0, false, -1, RATA_ACT_NONE, 0);
                out[0].disabled = true;
            } else {
                for (uint32_t i = 0; i < st->devs.num_inputs && *out_cnt < MAX_DYN_ITEMS; ++i) {
                    wchar_t wname[128];
                    utf8_to_wide(st->devs.inputs[i].name, wname, 128);
                    add_item(out, out_cnt, wname, RATA_ICON_MIC, true, -1, RATA_ACT_ADD_INPUT, (int32_t)i);
                }
            }
            break;
        }

        case RATA_GRP_ADD_APPS: {
            *out_w = 240;
            if (!st || st->devs.num_apps == 0) {
                add_item(out, out_cnt, L"(No open apps)", 0, false, -1, RATA_ACT_NONE, 0);
                out[0].disabled = true;
            } else {
                for (uint32_t i = 0; i < st->devs.num_apps && *out_cnt < MAX_DYN_ITEMS; ++i) {
                    wchar_t wname[128];
                    utf8_to_wide(st->devs.apps[i].name, wname, 128);
                    add_item(out, out_cnt, wname, RATA_ICON_LAYERS, true, -1, RATA_ACT_ADD_APP, (int32_t)i);
                }
            }
            break;
        }

        case RATA_GRP_ADD_LOOPBACK: {
            *out_w = 240;
            add_item(out, out_cnt, L"System Loopback", RATA_ICON_LOOPBACK, true, -1, RATA_ACT_ADD_LOOPBACK_SYS, 0);
            if (st && st->devs.num_outputs > 0) {
                add_sep(out, out_cnt);
                for (uint32_t i = 0; i < st->devs.num_outputs && *out_cnt < MAX_DYN_ITEMS; ++i) {
                    wchar_t wname[128];
                    utf8_to_wide(st->devs.outputs[i].name, wname, 128);
                    add_item(out, out_cnt, wname, RATA_ICON_LOOPBACK, true, -1, RATA_ACT_ADD_LOOPBACK_DEV, (int32_t)i);
                }
            }
            break;
        }

        case RATA_GRP_ADD_BUSES: {
            *out_w = 196;
            /* The buses that exist (none by default), in creation order, then New... */
            bool any = false;
            for (int i = 0; st && i < rata_top.buses && *out_cnt < MAX_DYN_ITEMS - 2; ++i) {
                if (!st->buses[i].used || !rata_share_mine(st->buses[i].owner)) continue;
                wchar_t wname[96];
                utf8_to_wide(st->buses[i].name, wname, 96);
                add_item(out, out_cnt, wname, RATA_ICON_BUS, true, -1, RATA_ACT_ADD_BUS, i);
                any = true;
            }
            if (any) add_sep(out, out_cnt);
            add_item(out, out_cnt, L"New...", RATA_ICON_PLUS, true, -1, RATA_ACT_ADD_BUS_NEW, 0);
            break;
        }

        case RATA_GRP_ADD_OUTPUT: {
            *out_w = 240;
            if (!st || st->devs.num_outputs == 0) {
                add_item(out, out_cnt, L"(No output devices)", 0, false, -1, RATA_ACT_NONE, 0);
                out[0].disabled = true;
            } else {
                for (uint32_t i = 0; i < st->devs.num_outputs && *out_cnt < MAX_DYN_ITEMS; ++i) {
                    wchar_t wname[128];
                    utf8_to_wide(st->devs.outputs[i].name, wname, 128);
                    add_item(out, out_cnt, wname, RATA_ICON_SPEAKER, true, -1, RATA_ACT_ADD_OUTPUT, (int32_t)i);
                }
            }
            break;
        }

        case RATA_GRP_ADD_MONITORS:
        case RATA_GRP_ADD_CAMERAS:
        case RATA_GRP_ADD_WINDOWS: {
            RataScreenSourceKind want = RATA_SCR_MONITOR;
            RataIconId     ic   = RATA_ICON_SCREEN;
            const wchar_t* none = L"(No monitors)";
            if (grp == RATA_GRP_ADD_CAMERAS) { want = RATA_SCR_CAMERA; ic = RATA_ICON_CAMERA; none = L"(No cameras)"; }
            if (grp == RATA_GRP_ADD_WINDOWS) { want = RATA_SCR_WINDOW; ic = RATA_ICON_WINDOW; none = L"(No open windows)"; }
            *out_w = 264;
            /* The param stays the index into st->devs.screens, as RATA_ACT_ADD_SCREEN expects. */
            for (uint32_t i = 0; st && i < st->devs.num_screens && *out_cnt < MAX_DYN_ITEMS; ++i) {
                const RataScreenTarget* sc = &st->devs.screens[i];
                if (sc->kind != want) continue;
                wchar_t wname[128];
                utf8_to_wide(sc->name, wname, 128);
                add_item(out, out_cnt, wname, ic, true, -1, RATA_ACT_ADD_SCREEN, (int32_t)i);
            }
            if (*out_cnt == 0) {
                add_item(out, out_cnt, none, 0, false, -1, RATA_ACT_NONE, 0);
                out[0].disabled = true;
            }
            break;
        }

        case RATA_GRP_ADD_LAYOUTS: {
            *out_w = 196;
            if (st) {
                for (int i = 0; i < rata_top.layouts && *out_cnt < MAX_DYN_ITEMS - 2; ++i) {
                    if (!st->layouts[i].used) continue;
                    wchar_t wname[96];
                    utf8_to_wide(st->layouts[i].name, wname, 96);
                    add_item(out, out_cnt, wname, RATA_ICON_LAYOUT, true, -1, RATA_ACT_ADD_LAYOUT, i);
                }
            }
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"New...", RATA_ICON_PLUS, true, -1, RATA_ACT_ADD_LAYOUT_NEW, 0);
            break;
        }

        case RATA_GRP_LAYOUT_CTX: {
            *out_w = 160;
            bool is_custom = (st && m && m->target_idx >= 0 && m->target_idx < RATA_MAX_LAYOUTS &&
                              st->layouts[m->target_idx].used);
            add_item(out, out_cnt, L"Rename...", RATA_ICON_EDIT,  true, -1, RATA_ACT_LAYOUT_RENAME, 0);
            if (!is_custom) out[*out_cnt - 1].disabled = true;
            add_item(out, out_cnt, L"Delete",    RATA_ICON_TRASH, true, -1, RATA_ACT_LAYOUT_DELETE, 0);
            if (!is_custom) out[*out_cnt - 1].disabled = true;
            break;
        }

        case RATA_GRP_SCREENSHOT:
            *out_w = 140;
            add_item(out, out_cnt, L"Map Only", RATA_ICON_MIX,    true, RATA_GRP_SHOT_MAP, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Full App", RATA_ICON_WINDOW, true, RATA_GRP_SHOT_APP, RATA_ACT_NONE, 0);
            break;

        case RATA_GRP_SHOT_MAP:
        case RATA_GRP_SHOT_APP: {
            int app = grp == RATA_GRP_SHOT_APP ? RATA_IMAGE_FORMAT_COUNT : 0;
            *out_w = 210;
            add_item(out, out_cnt, L"PNG \u00B7 Lossless",      0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_PNG);
            add_item(out, out_cnt, L"JPEG \u00B7 Best Quality", 0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_JPEG);
            add_item(out, out_cnt, L"WebP \u00B7 Lossless",     0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_WEBP);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"JPEG XL \u00B7 Lossless",  0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_JXL);
            add_item(out, out_cnt, L"AVIF \u00B7 Best Quality", 0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_AVIF);
            add_item(out, out_cnt, L"AV2 \u00B7 Experimental",  0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_AV2);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"TIFF \u00B7 Lossless",     0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_TIFF);
            add_item(out, out_cnt, L"BMP \u00B7 Uncompressed",  0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_BMP);
            add_item(out, out_cnt, L"EXR \u00B7 Linear Light",  0, false, -1, RATA_ACT_SCREENSHOT, app + RATA_IMAGE_EXR);
            break;
        }

        case RATA_GRP_ORG:
            *out_w = 232;
            add_item(out, out_cnt, L"Arrange All (Ctrl+Shift+L)", RATA_ICON_LAYOUT, true, -1, RATA_ACT_ARRANGE_ALL, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Scale",  RATA_ICON_ZOOM,   true, RATA_GRP_ZOOM,   RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Locate", RATA_ICON_LOCATE, true, RATA_GRP_LOCATE, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"View",   RATA_ICON_DOTS,   true, RATA_GRP_VIEW,   RATA_ACT_NONE, 0);
            break;

        case RATA_GRP_ZOOM: {
            *out_w = 148;
            static const int kPct[] = { 1, 5, 10, 20, 40, 60, 80, 100, 120, 140, 160, 180, 200, 250, 300 };
            for (size_t i = 0; i < sizeof(kPct) / sizeof(kPct[0]); ++i) {
                const int p = kPct[i];
                wchar_t lbl[16];
                swprintf(lbl, 16, L"%d%%", p);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_ZOOM_PCT, p);
                out[*out_cnt - 1].zoom_pct = p;
            }
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Set value...", 0, false, -1, RATA_ACT_ZOOM_SET_VALUE, 0);
            break;
        }

        case RATA_GRP_LOCATE:
            *out_w = 136;
            add_item(out, out_cnt, L"Fit All (Home)", 0, false, -1, RATA_ACT_LOCATE_FIT, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Center", 0, false, -1, RATA_ACT_LOCATE_CENTER, 0);
            add_item(out, out_cnt, L"Left",   0, false, -1, RATA_ACT_LOCATE_LEFT,   0);
            add_item(out, out_cnt, L"Right",  0, false, -1, RATA_ACT_LOCATE_RIGHT,  0);
            add_item(out, out_cnt, L"Top",    0, false, -1, RATA_ACT_LOCATE_TOP,    0);
            add_item(out, out_cnt, L"Bottom", 0, false, -1, RATA_ACT_LOCATE_BOTTOM, 0);
            break;

        case RATA_GRP_VIEW:
            *out_w = 142;
            add_item(out, out_cnt, L"Dots", RATA_ICON_DOTS, true, -1, RATA_ACT_VIEW_DOTS, 0);
            add_item(out, out_cnt, L"Grid", RATA_ICON_GRID, true, -1, RATA_ACT_VIEW_GRID, 0);
            break;

        case RATA_GRP_BUS_CTX:
            *out_w = 148;
            add_item(out, out_cnt, L"Manage", RATA_ICON_LAYERS, true, RATA_GRP_BUS_MANAGE, RATA_ACT_NONE, 0);
            break;

        case RATA_GRP_BUS_MANAGE: {
            *out_w = 156;
            int bi = (m && st && m->target_idx >= 0 && m->target_idx < RATA_MAX_BUSES && st->buses[m->target_idx].used)
                   ? m->target_idx : -1;
            bool is_reg = (bi >= 0 && st->buses[bi].registered);

            add_item(out, out_cnt, L"Channels", RATA_ICON_LOOPBACK, true, RATA_GRP_BUS_CHANNELS, RATA_ACT_NONE, 0);
            if (is_reg) {
                add_item(out, out_cnt, L"Unregister", RATA_ICON_CLOSE, true, -1, RATA_ACT_BUS_UNREGISTER, 0);
            } else {
                add_item(out, out_cnt, L"Register",   RATA_ICON_BUS,   true, -1, RATA_ACT_BUS_REGISTER,   0);
            }
            add_item(out, out_cnt, L"Rename", RATA_ICON_EDIT, true, -1, RATA_ACT_BUS_RENAME, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Delete", RATA_ICON_TRASH, true, -1, RATA_ACT_BUS_DELETE, 0);
            break;
        }

        case RATA_GRP_BUS_CHANNELS: {
            static const int kCh[9] = { 1, 2, 4, 8, 16, 24, 32, 64, 128 };
            *out_w = 132;
            for (int k = 0; k < 9; ++k) {
                wchar_t l[24];
                if (kCh[k] <= 2) swprintf(l, 24, L"%ls", kCh[k] == 1 ? L"Mono" : L"Stereo");
                else             swprintf(l, 24, L"%d channels", kCh[k]);
                add_item(out, out_cnt, l, 0, false, -1, RATA_ACT_BUS_CHANNELS, kCh[k]);
                out[*out_cnt - 1].routing_val = kCh[k];
            }
            break;
        }

        case RATA_GRP_NODE_CTX:
            *out_w = 146;
            add_item(out, out_cnt, L"Delete Node", RATA_ICON_TRASH, true, -1, RATA_ACT_NODE_DELETE, 0);
            break;

        case RATA_GRP_WIRE_CTX: {
            *out_w = 148;
            add_insert_item(out, out_cnt, m);
            add_sep(out, out_cnt);
            bool muted = (m && st && m->target_idx >= 0 && m->target_idx < RATA_MAX_WIRES && st->wires[m->target_idx].used)
                       ? st->wires[m->target_idx].muted : false;
            add_item(out, out_cnt, muted ? L"Unmute Wire" : L"Mute Wire", RATA_ICON_CLOSE, true, -1, RATA_ACT_WIRE_MUTE, 0);
            add_item(out, out_cnt, L"Delete Wire", RATA_ICON_TRASH, true, -1, RATA_ACT_WIRE_DELETE, 0);
            break;
        }

        case RATA_GRP_SEL_CTX: {
            *out_w = 152;
            bool has_nodes   = m ? m->sel_has_nodes : false;
            if (m && m->sel_variant >= 0) {
                /* One Variant node: its own actions first, then what every node offers */
                *out_w = 168;
                add_item(out, out_cnt, L"Open",         RATA_ICON_VARIANT, true, -1, RATA_ACT_VAR_OPEN, 0);
                add_item(out, out_cnt, L"Rename...",    RATA_ICON_EDIT,    true, -1, RATA_ACT_VAR_RENAME, 0);
                add_item(out, out_cnt, L"Add Position", RATA_ICON_PLUS,    true, -1, RATA_ACT_VAR_ADD_POS, 0);
                if (st && m->sel_variant < RATA_MAX_VARIANTS && st->variants[m->sel_variant].n_pos >= RATA_VARIANT_MAX_POS) {
                    out[*out_cnt - 1].disabled = true;
                }
                add_sep(out, out_cnt);
            }
            if (m && m->ins_media != 0 && m->sel_node_cnt == 0) {
                if (m->ins_several) *out_w = 196;
                add_insert_item(out, out_cnt, m);   /* only wires selected */
            }
            if (m && m->replace_node >= 0) {
                int rg = m->replace_mixed ? -1 : replace_group_for(st, m->replace_node);
                add_item(out, out_cnt, L"Replace", RATA_ICON_LOOPBACK, true, rg, RATA_ACT_NONE, 0);
                if (rg < 0) out[*out_cnt - 1].disabled = true;
            }
            if (m && m->sel_swap) {
                add_item(out, out_cnt, L"Swap", RATA_ICON_SWAP, true, -1, RATA_ACT_SEL_SWAP, 0);
            }
            if (m && m->sel_chain) {
                *out_w = 212;
                add_item(out, out_cnt, L"Simplify Chain (Ctrl+M)", RATA_ICON_SLIDERS, true, -1, RATA_ACT_SEL_SIMPLIFY, 0);
            }
            if (*out_cnt > 0) add_sep(out, out_cnt);
            if (has_nodes || (m && m->sel_note_cnt > 0)) {
                add_item(out, out_cnt, L"Edit", RATA_ICON_EDIT, true, RATA_GRP_SEL_EDIT, RATA_ACT_NONE, 0);
                if (m && m->sel_fixed_only) out[*out_cnt - 1].disabled = true;
            }
            add_item(out, out_cnt, L"Organize", RATA_ICON_LAYERS, true, RATA_GRP_SEL_ORG, RATA_ACT_NONE, 0);
            if (!has_nodes) out[*out_cnt - 1].disabled = true;
            if (has_nodes || (m && m->sel_note_cnt > 0)) {
                add_item(out, out_cnt, L"Preset", RATA_ICON_PRESET, true, RATA_GRP_PRESET, RATA_ACT_NONE, 0);
                if (m && m->sel_fixed_only) out[*out_cnt - 1].disabled = true;
            }
            if (has_nodes) {
                add_item(out, out_cnt, L"Add", RATA_ICON_PLUS, true, RATA_GRP_SEL_ADD, RATA_ACT_NONE, 0);
            }
            add_item(out, out_cnt, L"Signal", RATA_ICON_AUDIO, true, RATA_GRP_SEL_SIGNAL, RATA_ACT_NONE, 0);
            if (m && m->sel_cam >= 0) {
                *out_w = 182;
                add_item(out, out_cnt, m->sel_cam ? L"Unregister Camera" : L"Register Camera",
                         m->sel_cam ? RATA_ICON_CLOSE : RATA_ICON_STREAM, true, -1, RATA_ACT_SEL_CAM_REG, 0);
            }
            add_sep(out, out_cnt);
            add_item(out, out_cnt, (m && m->sel_variant >= 0) ? L"Delete Variant" : (m && m->sel_joins) ? L"Delete, Keep Wiring (Del)" : L"Delete (Del)",
                     RATA_ICON_TRASH, true, -1, RATA_ACT_SEL_DELETE, 0);
            if (m && m->sel_fixed_only) out[*out_cnt - 1].disabled = true;   /* they come and go with the variant */
            if (m && m->sel_joins) {
                *out_w = 236;
                add_item(out, out_cnt, L"Delete with Wires (Shift+Del)", RATA_ICON_TRASH, true, -1, RATA_ACT_SEL_DELETE_WIRES, 0);
            }
            break;
        }

        case RATA_GRP_SEL_EDIT:
            *out_w = 220;
            add_item(out, out_cnt, L"Copy (Ctrl+C)",      0, false, -1, RATA_ACT_SEL_COPY, 0);
            add_item(out, out_cnt, L"Cut (Ctrl+X)",       0, false, -1, RATA_ACT_SEL_CUT, 0);
            add_item(out, out_cnt, L"Duplicate (Ctrl+D)", 0, false, -1, RATA_ACT_SEL_DUPLICATE, 0);
            if (m && m->sel_parallel) {   /* the copy joined to the same nodes */
                *out_w = 258;
                add_item(out, out_cnt, L"Duplicate in Parallel (Ctrl+Shift+D)", 0, false, -1, RATA_ACT_SEL_PARALLEL, 0);
            }
            add_item(out, out_cnt, L"Rename... (F2)",     0, false, -1, RATA_ACT_SEL_RENAME, 0);
            if (!m || m->sel_node_cnt != 1) out[*out_cnt - 1].disabled = true;
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Copy Settings (Ctrl+Shift+C)",  0, false, -1, RATA_ACT_SEL_COPY_SET, 0);
            if (!m || !m->can_copy_set) out[*out_cnt - 1].disabled = true;
            add_item(out, out_cnt, L"Paste Settings (Ctrl+Shift+V)", 0, false, -1, RATA_ACT_SEL_PASTE_SET, 0);
            if (!m || !m->can_paste_set) out[*out_cnt - 1].disabled = true;
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Show (Shift+Home)",  0, false, -1, RATA_ACT_LOCATE_FIT_SEL, 0);
            break;

        case RATA_GRP_SEL_ADD:
            *out_w = 136;
            add_item(out, out_cnt, L"Note", RATA_ICON_NOTE, true, -1, RATA_ACT_NOTE_ADD_NODE, m ? m->replace_node : -1);
            if (!m || m->sel_node_cnt != 1 || m->replace_node < 0) out[*out_cnt - 1].disabled = true;
            add_item(out, out_cnt, L"Variant", RATA_ICON_VARIANT, true, -1, RATA_ACT_VAR_CREATE, 0);
            if (!m || m->sel_special) out[*out_cnt - 1].disabled = true;   /* variants don't nest */
            break;

        case RATA_GRP_VAR_CTX: {
            *out_w = 168;
            add_item(out, out_cnt, L"Open",         RATA_ICON_VARIANT, true, -1, RATA_ACT_VAR_OPEN, 0);
            if (st && st->map_scope) out[*out_cnt - 1].disabled = true;   /* the panel is open already */
            add_item(out, out_cnt, L"Rename...",    RATA_ICON_EDIT, true, -1, RATA_ACT_VAR_RENAME, 0);
            add_item(out, out_cnt, L"Add Position", RATA_ICON_PLUS, true, -1, RATA_ACT_VAR_ADD_POS, 0);
            bool full = m && st && m->target_idx >= 0 && m->target_idx < RATA_MAX_VARIANTS &&
                        st->variants[m->target_idx].n_pos >= RATA_VARIANT_MAX_POS;
            if (full) out[*out_cnt - 1].disabled = true;
            bool var_byp = false;
            if (st && m && m->target_idx >= 0) {
                for (int bi = 0; bi < rata_top.nodes; ++bi) {
                    const RataNode* bn = &st->nodes[bi];
                    if (bn->used && bn->kind == RATA_NODE_VARIANT && bn->var_ref == (uint8_t)(m->target_idx + 1)) { var_byp = bn->bypass; break; }
                }
            }
            add_item(out, out_cnt, var_byp ? L"Remove Bypass" : L"Bypass", RATA_ICON_LOOPBACK, true, -1, RATA_ACT_VAR_BYPASS, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Delete Variant", RATA_ICON_TRASH, true, -1, RATA_ACT_VAR_DELETE, 0);
            break;
        }

        case RATA_GRP_VTAB_CTX: {
            *out_w = 168;
            int v = m ? m->target_idx / RATA_VARIANT_MAX_POS : -1, p = m ? m->target_idx % RATA_VARIANT_MAX_POS : -1;
            bool ok = st && v >= 0 && v < RATA_MAX_VARIANTS && st->variants[v].used && p < st->variants[v].n_pos;
            add_item(out, out_cnt, L"Rename...", RATA_ICON_EDIT, true, -1, RATA_ACT_VAR_POS_RENAME, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Assign Key...", RATA_ICON_EDIT, true, -1, RATA_ACT_VAR_KEY, 0);
            add_item(out, out_cnt, L"Clear Key", RATA_ICON_CLOSE, true, -1, RATA_ACT_VAR_KEY_CLEAR, 0);
            if (!ok || !st->variants[v].hotkey[p]) out[*out_cnt - 1].disabled = true;
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Delete Position", RATA_ICON_TRASH, true, -1, RATA_ACT_VAR_DEL_POS, 0);
            if (!ok || st->variants[v].n_pos <= 1) out[*out_cnt - 1].disabled = true;
            break;
        }

        case RATA_GRP_PWIRE_CTX: {
            *out_w = 148;
            add_insert_item(out, out_cnt, m);
            add_sep(out, out_cnt);
            bool muted = (m && st && m->target_idx >= 0 && m->target_idx < RATA_MAX_PORT_WIRES && st->pwires[m->target_idx].used)
                       ? st->pwires[m->target_idx].props.muted : false;
            add_item(out, out_cnt, muted ? L"Unmute Wire" : L"Mute Wire", RATA_ICON_CLOSE, true, -1, RATA_ACT_PWIRE_MUTE, 0);
            add_item(out, out_cnt, L"Delete Wire", RATA_ICON_TRASH, true, -1, RATA_ACT_PWIRE_DELETE, 0);
            break;
        }

        case RATA_GRP_SEL_SIGNAL: {
            /* What reaches the next node: passed through unprocessed, or silenced */
            *out_w = 160;
            bool any_unmuted = m ? m->sel_any_unmuted : true;
            if (m && m->sel_bypass >= 0) {
                add_item(out, out_cnt, m->sel_bypass ? L"Remove Bypass" : L"Bypass", RATA_ICON_LOOPBACK, true, -1, RATA_ACT_SEL_BYPASS, 0);
            }
            add_item(out, out_cnt, any_unmuted ? L"Mute" : L"Unmute", RATA_ICON_CLOSE, true, -1, RATA_ACT_SEL_MUTE, 0);
            break;
        }

        case RATA_GRP_SEL_ORG:
            *out_w = 176;
            add_item(out, out_cnt, L"Arrange (Ctrl+L)", RATA_ICON_LAYOUT, true, -1, RATA_ACT_SEL_ARRANGE, 0);
            if (!m || m->sel_node_cnt < 2) out[*out_cnt - 1].disabled = true;
            add_item(out, out_cnt, L"Move",   RATA_ICON_LOCATE, true, RATA_GRP_SEL_MOVE,  RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Align",  RATA_ICON_GRID,   true, RATA_GRP_SEL_ALIGN, RATA_ACT_NONE, 0);
            if (!m || m->sel_node_cnt < 2) out[*out_cnt - 1].disabled = true;
            break;

        case RATA_GRP_SEL_MOVE:
            *out_w = 136;
            add_item(out, out_cnt, L"Center", RATA_ICON_LOCATE, true, -1, RATA_ACT_SEL_ORG_CENTER, 0);
            add_item(out, out_cnt, L"Left",   0,                false, -1, RATA_ACT_SEL_ORG_LEFT,   0);
            add_item(out, out_cnt, L"Right",  0,                false, -1, RATA_ACT_SEL_ORG_RIGHT,  0);
            add_item(out, out_cnt, L"Top",    0,                false, -1, RATA_ACT_SEL_ORG_TOP,    0);
            add_item(out, out_cnt, L"Bottom", 0,                false, -1, RATA_ACT_SEL_ORG_BOTTOM, 0);
            break;

        case RATA_GRP_SEL_ALIGN:
            *out_w = 196;
            add_item(out, out_cnt, L"Horizontally (one row)",  0, false, -1, RATA_ACT_SEL_ALIGN_H, 0);
            add_item(out, out_cnt, L"Vertically (one column)", 0, false, -1, RATA_ACT_SEL_ALIGN_V, 0);
            break;

        case RATA_GRP_REPLACE_SRC: {
            *out_w = 168;
            int rn = m ? m->replace_node : -1;
            bool video = (st && rn >= 0 && rn < RATA_MAX_NODES && st->nodes[rn].kind == RATA_NODE_SCREEN);
            if (video) {
                add_item(out, out_cnt, L"Monitors",    RATA_ICON_SCREEN, true, RATA_GRP_ADD_MONITORS, RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Cameras",     RATA_ICON_CAMERA, true, RATA_GRP_ADD_CAMERAS,  RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"App windows", RATA_ICON_WINDOW, true, RATA_GRP_ADD_WINDOWS,  RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Video file...", RATA_ICON_SCREEN, true, -1, RATA_ACT_ADD_DRAWN, 4);
                add_item(out, out_cnt, L"Image...",    RATA_ICON_LAYERS, true, -1, RATA_ACT_ADD_DRAWN, 0);
                add_item(out, out_cnt, L"Color",       RATA_ICON_AN_PALETTE, true, -1, RATA_ACT_ADD_DRAWN, 1);
                add_item(out, out_cnt, L"Text",        RATA_ICON_EDIT,   true, -1, RATA_ACT_ADD_DRAWN, 2);
            } else {
                add_item(out, out_cnt, L"Inputs",    RATA_ICON_MIC,      true, RATA_GRP_ADD_INPUT,    RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Apps",      RATA_ICON_WINDOW,   true, RATA_GRP_ADD_APPS,     RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Loopbacks", RATA_ICON_LOOPBACK, true, RATA_GRP_ADD_LOOPBACK, RATA_ACT_NONE, 0);
                add_item(out, out_cnt, L"Audio file...", RATA_ICON_AN_WAVE, true, -1, RATA_ACT_ADD_DRAWN, 3);
            }
            break;
        }

        case RATA_GRP_AT_MIDI_IN: {
            *out_w = 240;
            add_item(out, out_cnt, L"Auto (First Available)", 0, false, -1, RATA_ACT_AT_MIDI_IN_DEV, -1);
            add_sep(out, out_cnt);
            RataMidiInputInfo devs[RATA_MAX_MIDI_IN];
            int n = rata_midi_enum_inputs(devs, RATA_MAX_MIDI_IN);
            if (n == 0) {
                add_item(out, out_cnt, L"(No MIDI inputs found)", 0, false, -1, RATA_ACT_NONE, 0);
                out[*out_cnt - 1].disabled = true;
            } else {
                for (int i = 0; i < n; ++i) {
                    wchar_t wlbl[80];
                    MultiByteToWideChar(CP_UTF8, 0, devs[i].name, -1, wlbl, 80);
                    add_item(out, out_cnt, wlbl, 0, false, -1, RATA_ACT_AT_MIDI_IN_DEV, devs[i].id);
                }
            }
            break;
        }

        case RATA_GRP_AT_MIDI_CH:
            *out_w = 130;
            add_item(out, out_cnt, L"All channels", 0, false, -1, RATA_ACT_AT_MIDI_CH, 0);
            add_sep(out, out_cnt);
            for (int i = 1; i <= 16; ++i) {
                wchar_t wlbl[24];
                swprintf(wlbl, 24, L"Channel %d", i);
                add_item(out, out_cnt, wlbl, 0, false, -1, RATA_ACT_AT_MIDI_CH, i);
            }
            break;

        case RATA_GRP_AT_KEY:
            *out_w = 96;
            for (int k = 0; k < 12; ++k) {
                add_item(out, out_cnt, rata_notesrc_key_name(k), 0, false, -1, RATA_ACT_AT_KEY, k);
            }
            break;

        case RATA_GRP_AT_SCALE:
            *out_w = 176;
            for (int sc = 0; sc < RATA_SCALE_COUNT; ++sc) {
                add_item(out, out_cnt, rata_notesrc_scale_name((RataAtScale)sc), 0, false, -1, RATA_ACT_AT_SCALE, sc);
            }
            break;

        case RATA_GRP_CUSTOMIZE:
            *out_w = 200;
            add_item(out, out_cnt, L"Background", RATA_ICON_LAYERS, true, RATA_GRP_BG, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Performance", RATA_ICON_SLIDERS, true, RATA_GRP_PERF, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"HDR", RATA_ICON_SUN, true, RATA_GRP_HDR, RATA_ACT_NONE, 0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Allow Several RATA Open", RATA_ICON_CHECK, rata_config_several(), -1, RATA_ACT_SEVERAL, 0);
            break;

        case RATA_GRP_PERF:
            *out_w = 226;
            add_item(out, out_cnt, L"O0 \u00B7 Everything as Drawn",     0, false, -1, RATA_ACT_PERF_LEVEL, 0);
            add_item(out, out_cnt, L"O1 \u00B7 Nothing Needless",        0, false, -1, RATA_ACT_PERF_LEVEL, RATA_PERF_O1);
            add_item(out, out_cnt, L"O2 \u00B7 Same Result (Default)",   0, false, -1, RATA_ACT_PERF_LEVEL, RATA_PERF_O2);
            add_item(out, out_cnt, L"O3 \u00B7 Nearly the Same, Least",  0, false, -1, RATA_ACT_PERF_LEVEL, RATA_PERF_ALL);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Techniques",      0, false, RATA_GRP_PERF_BITS,   RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Cores for Sound", 0, false, RATA_GRP_PERF_CORES,  RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Map Detail",      0, false, RATA_GRP_PERF_DETAIL, RATA_ACT_NONE, 0);
            add_item(out, out_cnt, L"Map Frame Rate",  0, false, RATA_GRP_PERF_FPS,    RATA_ACT_NONE, 0);
            break;

        case RATA_GRP_PERF_BITS:
            *out_w = 262;
            add_item(out, out_cnt, L"Share Devices",                     0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_SHARE);
            add_item(out, out_cnt, L"Sleep in Silence",                  0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_SLEEP);
            add_item(out, out_cnt, L"Rest What Leads Nowhere",           0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_UNHEARD);
            add_item(out, out_cnt, L"Merge Equal Processors",            0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_MERGE);
            add_item(out, out_cnt, L"Work on 8 Signals at Once",         0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_LANES);
            add_item(out, out_cnt, L"Filter the Mix, Not Each Part",     0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_FOLD);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Compose Equal Pictures Once",       0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_VSHARE);
            add_item(out, out_cnt, L"Skip Covered Views",                0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_COVERED);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Treat Settings 1% Apart as Equal",  0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_NEAR);
            add_item(out, out_cnt, L"Search Deeper for the Best Plan",   0, false, -1, RATA_ACT_PERF_BIT, RATA_PERF_DEEP);
            break;

        case RATA_GRP_PERF_CORES: {
            *out_w = 176;
            SYSTEM_INFO si;
            GetSystemInfo(&si);
            const int cpus = (int)si.dwNumberOfProcessors;
            wchar_t lbl[48];
            swprintf(lbl, 48, L"Auto (up to %d)", (cpus + 1) / 2);
            add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_PERF_CORES, 0);
            add_sep(out, out_cnt);
            static const int kN[10] = { 1, 2, 3, 4, 6, 8, 12, 16, 24, 32 };
            for (int i = 0; i < 10 && (i == 0 || kN[i] < cpus); ++i) {
                swprintf(lbl, 48, kN[i] == 1 ? L"%d core" : L"%d cores", kN[i]);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_PERF_CORES, kN[i]);
            }
            break;
        }

        case RATA_GRP_PERF_DETAIL:
            *out_w = 190;
            add_item(out, out_cnt, L"Auto (What Can Be Seen)", 0, false, -1, RATA_ACT_PERF_DETAIL, RATA_DETAIL_AUTO);
            add_item(out, out_cnt, L"Low",                     0, false, -1, RATA_ACT_PERF_DETAIL, RATA_DETAIL_LOW);
            add_item(out, out_cnt, L"Full at Any Distance",    0, false, -1, RATA_ACT_PERF_DETAIL, RATA_DETAIL_FULL);
            break;

        case RATA_GRP_PERF_FPS: {
            *out_w = 176;
            add_item(out, out_cnt, L"Auto (up to 33 fps)", 0, false, -1, RATA_ACT_PERF_FPS, 0);
            add_sep(out, out_cnt);
            static const int kF[5] = { 5, 10, 15, 30, 60 };
            for (int i = 0; i < 5; ++i) {
                wchar_t lbl[16];
                swprintf(lbl, 16, L"%d fps", kF[i]);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_PERF_FPS, kF[i]);
            }
            break;
        }

        case RATA_GRP_HDR: {
            *out_w = 236;
            wchar_t lbl[64];
            swprintf(lbl, 64, L"Reference White \u00B7 %u nits", st ? (unsigned)st->cfg.hdr_white : 203u);
            add_item(out, out_cnt, lbl, 0, false, RATA_GRP_HDR_WHITE, RATA_ACT_NONE, 0);
            swprintf(lbl, 64, L"Peak \u00B7 %u nits", st ? (unsigned)st->cfg.hdr_peak : 1000u);
            add_item(out, out_cnt, lbl, 0, false, RATA_GRP_HDR_PEAK, RATA_ACT_NONE, 0);
            break;
        }

        case RATA_GRP_HDR_WHITE: {      /* where ordinary pictures and graphics sit in HDR */
            *out_w = 236;
            static const int kW[7] = { 80, 100, 140, 160, 203, 250, 300 };
            for (int i = 0; i < 7; ++i) {
                wchar_t lbl[48];
                swprintf(lbl, 48, kW[i] == 203 ? L"%d nits (BT.2408)" : L"%d nits", kW[i]);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_HDR_WHITE, kW[i]);
            }
            break;
        }

        case RATA_GRP_HDR_PEAK: {       /* of an HLG screen, and what is brought down to white for ordinary screens */
            *out_w = 236;
            static const int kP[8] = { 400, 600, 1000, 1500, 2000, 4000, 5000, 10000 };
            for (int i = 0; i < 8; ++i) {
                wchar_t lbl[48];
                swprintf(lbl, 48, kP[i] == 1000 ? L"%d nits (BT.2100 HLG)" : L"%d nits", kP[i]);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_HDR_PEAK, kP[i]);
            }
            break;
        }

        case RATA_GRP_BG: {
            *out_w = 154;
            bool has_bg = (st && st->cfg.bg_image_path[0] != L'\0');
            add_item(out, out_cnt, L"Change...", RATA_ICON_EDIT,   true, -1,                  RATA_ACT_BG_CHANGE, 0);
            add_item(out, out_cnt, L"Remove",    RATA_ICON_TRASH,  true, -1,                  RATA_ACT_BG_REMOVE, 0);
            if (!has_bg) out[*out_cnt - 1].disabled = true;
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Opacity",   RATA_ICON_LAYERS, true, RATA_GRP_BG_OPACITY, RATA_ACT_NONE,      0);
            break;
        }

        case RATA_GRP_BG_OPACITY: {
            *out_w = 132;
            static const int kOps[10] = { 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
            static const RataMenuAction kActs[10] = {
                RATA_ACT_BG_OP_10, RATA_ACT_BG_OP_20, RATA_ACT_BG_OP_30, RATA_ACT_BG_OP_40, RATA_ACT_BG_OP_50,
                RATA_ACT_BG_OP_60, RATA_ACT_BG_OP_70, RATA_ACT_BG_OP_80, RATA_ACT_BG_OP_90, RATA_ACT_BG_OP_100
            };
            for (int i = 0; i < 10; ++i) {
                wchar_t lbl[16];
                swprintf(lbl, 16, L"%d%%", kOps[i]);
                add_item(out, out_cnt, lbl, 0, false, -1, kActs[i], kOps[i]);
                out[*out_cnt - 1].op_pct = kOps[i];
            }
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Set...", RATA_ICON_EDIT, true, -1, RATA_ACT_BG_OP_SET, 0);
            break;
        }

        case RATA_GRP_SR: {
            *out_w = 178;
            add_item(out, out_cnt, L"Auto (Follow Host)", 0, false, -1, RATA_ACT_SR_AUTO,  0);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"44.1 kHz (44100)",   0, false, -1, RATA_ACT_SR_44100, 44100);
            add_item(out, out_cnt, L"48 kHz (48000)",     0, false, -1, RATA_ACT_SR_48000, 48000);
            add_item(out, out_cnt, L"88.2 kHz (88200)",   0, false, -1, RATA_ACT_SR_88200, 88200);
            add_item(out, out_cnt, L"96 kHz (96000)",     0, false, -1, RATA_ACT_SR_96000, 96000);
            break;
        }

        case RATA_GRP_NODE_MODE:
            *out_w = 136;
            add_item(out, out_cnt, L"Shared",    0, false, -1, RATA_ACT_NODE_MODE_SHARED,    0);
            add_item(out, out_cnt, L"Exclusive", 0, false, -1, RATA_ACT_NODE_MODE_EXCLUSIVE, 1);
            break;

        case RATA_GRP_NODE_BUF: {
            *out_w = 148;
            static const uint32_t kBufs[6] = { 32u, 64u, 128u, 256u, 512u, 1024u };
            for (int i = 0; i < 6; ++i) {
                wchar_t lbl[32];
                swprintf(lbl, 32, L"%u samples", (unsigned)kBufs[i]);
                add_item(out, out_cnt, lbl, 0, false, -1,
                         (RataMenuAction)(RATA_ACT_NODE_BUF_32 + i), (int32_t)kBufs[i]);
            }
            break;
        }

        case RATA_GRP_SCR_RES: {
            *out_w = 158;
            static const wchar_t* const kRes[RATA_SCR_RES_COUNT] = {
                L"Auto (Native)", L"480p", L"720p (HD)", L"1080p (FHD)", L"1440p (QHD)", L"2160p (4K)", L"Custom..."
            };
            for (int i = 0; i < RATA_SCR_RES_COUNT; ++i) {
                add_item(out, out_cnt, kRes[i], 0, false, -1, RATA_ACT_SCR_RES, i);
            }
            break;
        }

        case RATA_GRP_SCR_ASPECT:
        case RATA_GRP_LAYER_ASPECT:
        case RATA_GRP_CROP_ASPECT: {
            *out_w = 152;
            RataMenuAction act = RATA_ACT_SCR_ASPECT;
            if (grp == RATA_GRP_LAYER_ASPECT)     act = RATA_ACT_LAYER_ASPECT;
            else if (grp == RATA_GRP_CROP_ASPECT) act = RATA_ACT_SCR_CROP_ASPECT;
            static const wchar_t* const kAsp[7] = {
                L"Source (Auto)", L"16:9 (Wide)", L"16:10", L"4:3 (Classic)", L"21:9 (Ultrawide)", L"9:16 (Vertical)", L"1:1 (Square)"
            };
            if (grp == RATA_GRP_LAYER_ASPECT || grp == RATA_GRP_CROP_ASPECT) {
                add_item(out, out_cnt, L"Free (Custom)", 0, false, -1, act, RATA_ASP_FREE);
            }
            for (int i = 0; i < 7; ++i) {
                add_item(out, out_cnt, kAsp[i], 0, false, -1, act, i);
            }
            break;
        }

        case RATA_GRP_SCR_FIT:
        case RATA_GRP_LAYER_FIT: {
            *out_w = 148;
            RataMenuAction act = (grp == RATA_GRP_LAYER_FIT) ? RATA_ACT_LAYER_FIT : RATA_ACT_SCR_FIT;
            add_item(out, out_cnt, L"Fit (Letterbox)", 0, false, -1, act, RATA_SCR_FIT);
            add_item(out, out_cnt, L"Fill (Crop)",     0, false, -1, act, RATA_SCR_CROP);
            add_item(out, out_cnt, L"Stretch",         0, false, -1, act, RATA_SCR_STRETCH);
            break;
        }

        case RATA_GRP_SCR_FILTER:
        case RATA_GRP_LAYER_FILTER:
            *out_w = 148;
            for (int i = 0; i < RATA_SCALER_COUNT; ++i) {
                add_item(out, out_cnt, rata_scaler_label(i), 0, false, -1, grp == RATA_GRP_SCR_FILTER ? RATA_ACT_SCR_FILTER : RATA_ACT_LAYER_FILTER, i);
            }
            break;

        case RATA_GRP_LAYER_BLEND:
            *out_w = 134;
            for (int i = 0; i < RATA_BLEND_COUNT; ++i) add_item(out, out_cnt, rata_blend_label(i), 0, false, -1, RATA_ACT_LAYER_BLEND, i);
            break;

        case RATA_GRP_LAY_TRANS:
            *out_w = 148;
            for (int i = 0; i < RATA_TRANS_COUNT; ++i) add_item(out, out_cnt, rata_trans_label(i), 0, false, -1, RATA_ACT_LAY_TRANS, i);
            break;

        case RATA_GRP_SCR_FPS: {
            *out_w = 134;
            /* from 1000 on: thousandths of the whole rate, over 1001 (59.94) */
            static const int kFps[12] = { 10, 15, 24000, 24, 25, 30000, 30, 48, 50, 60000, 60, 120 };
            for (int i = 0; i < 12; ++i) {
                wchar_t lbl[24];
                if (kFps[i] >= 1000) swprintf(lbl, 24, kFps[i] == 24000 ? L"%.3f fps" : L"%.2f fps", kFps[i] / 1001.0);
                else                 swprintf(lbl, 24, L"%d fps", kFps[i]);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_SCR_FPS, kFps[i]);
            }
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Custom...", RATA_ICON_EDIT, true, -1, RATA_ACT_SCR_FPS, -1);
            break;
        }

        case RATA_GRP_SCR_BITRATE: {
            *out_w = 148;
            static const int kBr[6] = { 0, 4000, 8000, 12000, 20000, 35000 };
            add_item(out, out_cnt, L"Auto (Adaptive)", 0, false, -1, RATA_ACT_SCR_BITRATE, 0);
            for (int i = 1; i < 6; ++i) {
                wchar_t lbl[24];
                swprintf(lbl, 24, L"%d Mbps", kBr[i] / 1000);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_SCR_BITRATE, kBr[i]);
            }
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Custom...", RATA_ICON_EDIT, true, -1, RATA_ACT_SCR_BITRATE, -1);
            break;
        }

        /* Processors (they change the signal), grouped by family, and analyzers (they only look).
           Insert lists the processors with the analyzers in their own submenu; a Type dropdown
           offers only the side its node is on. */
        case RATA_GRP_ADD_AUDIO_PROC:
        case RATA_GRP_APROC_TYPE:
        case RATA_GRP_INSERT_AUDIO:
        case RATA_GRP_ADD_AUDIO_ANA:
        case RATA_GRP_INSERT_AUDIO_ANA:
        case RATA_GRP_INSERT_ONE:
        case RATA_GRP_INSERT_ONE_ANA:
        case RATA_GRP_ADD_VIDEO_PROC:
        case RATA_GRP_VPROC_TYPE:
        case RATA_GRP_INSERT_VIDEO:
        case RATA_GRP_ADD_VIDEO_ANA:
        case RATA_GRP_INSERT_VIDEO_ANA: {
            bool video = grp == RATA_GRP_ADD_VIDEO_PROC || grp == RATA_GRP_VPROC_TYPE || grp == RATA_GRP_INSERT_VIDEO ||
                         grp == RATA_GRP_ADD_VIDEO_ANA || grp == RATA_GRP_INSERT_VIDEO_ANA;
            bool one = grp == RATA_GRP_INSERT_ONE || grp == RATA_GRP_INSERT_ONE_ANA;
            bool insert = one || grp == RATA_GRP_INSERT_AUDIO || grp == RATA_GRP_INSERT_VIDEO ||
                          grp == RATA_GRP_INSERT_AUDIO_ANA || grp == RATA_GRP_INSERT_VIDEO_ANA;
            bool type_dd = grp == RATA_GRP_APROC_TYPE || grp == RATA_GRP_VPROC_TYPE;
            bool ana = grp == RATA_GRP_INSERT_ONE_ANA || grp == RATA_GRP_ADD_AUDIO_ANA || grp == RATA_GRP_INSERT_AUDIO_ANA ||
                       grp == RATA_GRP_ADD_VIDEO_ANA || grp == RATA_GRP_INSERT_VIDEO_ANA;
            if (type_dd && m && st && m->target_idx >= 0 && m->target_idx < RATA_MAX_NODES)
                ana = rata_node_is_analyzer(&st->nodes[m->target_idx]);
            RataNodeKind k = video ? RATA_NODE_VIDEO_PROC : RATA_NODE_AUDIO_PROC;
            RataMenuAction act = one ? RATA_ACT_INSERT_AUDIO_ONE : insert ? (video ? RATA_ACT_INSERT_VIDEO_PROC : RATA_ACT_INSERT_AUDIO_PROC)
                               : type_dd ? (video ? RATA_ACT_VPROC_TYPE : RATA_ACT_APROC_TYPE)
                                         : (video ? RATA_ACT_ADD_VIDEO_PROC : RATA_ACT_ADD_AUDIO_PROC);
            *out_w = video ? 176 : 166;
            int types[RATA_APROC_COUNT];
            int n = rata_catalog_list(k, ana, types, RATA_APROC_COUNT);
            int fam = -1;
            for (int i = 0; i < n; ++i) {
                int f = rata_catalog_family_id(k, types[i]);
                if (fam >= 0 && f != fam) add_sep(out, out_cnt);
                fam = f;
                wchar_t lbl[48];
                utf8_to_wide(video ? rata_video_proc_name(types[i]) : rata_audio_proc_name(types[i]), lbl, 48);
                add_item(out, out_cnt, lbl, rata_catalog_icon(k, types[i]), ana, -1, act, types[i]);
            }
            if (insert && !ana) {
                add_sep(out, out_cnt);
                add_item(out, out_cnt, L"Analyzer", video ? RATA_ICON_AN_SCOPE : RATA_ICON_AN_SPECTRUM, true,
                         one ? RATA_GRP_INSERT_ONE_ANA : video ? RATA_GRP_INSERT_VIDEO_ANA : RATA_GRP_INSERT_AUDIO_ANA, RATA_ACT_NONE, 0);
            }
            break;
        }
        case RATA_GRP_NODE_SR: {
            *out_w = 178;
            add_item(out, out_cnt, L"Engine rate", 0, false, -1, RATA_ACT_NODE_SR, 0);
            add_sep(out, out_cnt);
            static const int kSr[4] = { 44100, 48000, 88200, 96000 };
            for (int i = 0; i < 4; ++i) {
                wchar_t lbl[32];
                swprintf(lbl, 32, L"%.1f kHz (%d)", kSr[i] * 0.001, kSr[i]);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_NODE_SR, kSr[i]);
            }
            break;
        }

        case RATA_GRP_VENC_CODEC:
            *out_w = 168;
            add_item(out, out_cnt, L"H.264 (AVC)",  0, false, -1, RATA_ACT_VENC_CODEC, RATA_VCODEC_H264);
            add_item(out, out_cnt, L"HEVC (H.265)", 0, false, -1, RATA_ACT_VENC_CODEC, RATA_VCODEC_HEVC);
            add_item(out, out_cnt, L"AV1",          0, false, -1, RATA_ACT_VENC_CODEC, RATA_VCODEC_AV1);
            add_item(out, out_cnt, L"AV2 (experimental)", 0, false, -1, RATA_ACT_VENC_CODEC, RATA_VCODEC_AV2);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Motion JPEG (.avi)",  0, false, -1, RATA_ACT_VENC_CODEC, RATA_VCODEC_MJPEG);
            add_item(out, out_cnt, L"Uncompressed (.avi)", 0, false, -1, RATA_ACT_VENC_CODEC, RATA_VCODEC_RAW);
            add_sep(out, out_cnt);
            add_item(out, out_cnt, L"Animated GIF (.gif)", 0, false, -1, RATA_ACT_VENC_CODEC, RATA_VCODEC_GIF);
            break;

        case RATA_GRP_VENC_JPEG_SUB:
            *out_w = 230;
            add_item(out, out_cnt, L"4:2:0 (smallest)",           0, false, -1, RATA_ACT_VENC_JPEG_SUB, 0);
            add_item(out, out_cnt, L"4:2:2 (broadcast, editing)", 0, false, -1, RATA_ACT_VENC_JPEG_SUB, 1);
            add_item(out, out_cnt, L"4:4:4 (full color)",         0, false, -1, RATA_ACT_VENC_JPEG_SUB, 2);
            break;

        case RATA_GRP_VENC_PROFILE:
            *out_w = 220;
            add_item(out, out_cnt, L"High (best picture)",          0, false, -1, RATA_ACT_VENC_PROFILE, 0);
            add_item(out, out_cnt, L"Main (older players)",         0, false, -1, RATA_ACT_VENC_PROFILE, 1);
            add_item(out, out_cnt, L"Baseline (very old devices)",  0, false, -1, RATA_ACT_VENC_PROFILE, 2);
            break;

        case RATA_GRP_VENC_BFRAMES:
            *out_w = 200;
            for (int i = 0; i <= 3; ++i) {
                wchar_t lbl[32];
                swprintf(lbl, 32, i == 0 ? L"None (least delay)" : L"%d", i);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_VENC_BFRAMES, i);
            }
            break;

        case RATA_GRP_VENC_ENGINE: {
            *out_w = 290;
            int list = st && m && m->target_idx >= 0 && m->target_idx < RATA_MAX_NODES ? rata_venc_list(&st->nodes[m->target_idx]) : RATA_VIDEO_LIST_H264;
            char names[8][RATA_VIDEO_ENGINE_NAME];
            int n = rata_video_engine_list(list, 0, names, 8);
            add_item(out, out_cnt, L"Auto (hardware when there is one)", 0, false, -1, RATA_ACT_VENC_ENGINE, -1);
            for (int i = 0; i < n; ++i) {
                wchar_t lbl[64];
                utf8_to_wide(names[i], lbl, 64);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_VENC_ENGINE, i);
            }
            if (list != RATA_VIDEO_LIST_HEVC10) add_item(out, out_cnt, L"Software (processor)", 0, false, -1, RATA_ACT_VENC_ENGINE, -2);
            break;
        }

        case RATA_GRP_EXP_TRACKS:
            *out_w = 270;
            add_item(out, out_cnt, L"Mixed (one track)",                     0, false, -1, RATA_ACT_EXP_TRACKS, RATA_TRACKS_MIXED);
            add_item(out, out_cnt, L"Separate (one per encoder)",            0, false, -1, RATA_ACT_EXP_TRACKS, RATA_TRACKS_SEPARATE);
            add_item(out, out_cnt, L"The mix first, then one per encoder",   0, false, -1, RATA_ACT_EXP_TRACKS, RATA_TRACKS_BOTH);
            break;

        case RATA_GRP_AENC_CODEC:
            *out_w = 168;
            add_item(out, out_cnt, L"AAC (.m4a)",  0, false, -1, RATA_ACT_AENC_CODEC, RATA_ACODEC_AAC);
            add_item(out, out_cnt, L"MP3 (.mp3)",  0, false, -1, RATA_ACT_AENC_CODEC, RATA_ACODEC_MP3);
            add_item(out, out_cnt, L"FLAC (.flac)", 0, false, -1, RATA_ACT_AENC_CODEC, RATA_ACODEC_FLAC);
            add_item(out, out_cnt, L"WAV (.wav)",  0, false, -1, RATA_ACT_AENC_CODEC, RATA_ACODEC_WAV);
            break;

        case RATA_GRP_AENC_SR: {
            *out_w = 160;
            int codec = (st && m && m->target_idx >= 0 && m->target_idx < RATA_MAX_NODES) ? st->nodes[m->target_idx].aenc_codec : 0;
            bool lossy = (codec == RATA_ACODEC_AAC || codec == RATA_ACODEC_MP3);
            static const int kSr[6] = { 44100, 48000, 88200, 96000, 176400, 192000 };
            for (int i = 0; i < (lossy ? 2 : 6); ++i) {
                wchar_t lbl[32];
                swprintf(lbl, 32, L"%.1f kHz", kSr[i] * 0.001);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_AENC_SR, kSr[i]);
            }
            break;
        }

        case RATA_GRP_AENC_BITRATE: {
            *out_w = 140;
            int codec = (st && m && m->target_idx >= 0 && m->target_idx < RATA_MAX_NODES) ? st->nodes[m->target_idx].aenc_codec : 0;
            static const int kAac[4] = { 96, 128, 160, 192 };
            static const int kMp3[6] = { 128, 160, 192, 224, 256, 320 };
            const int* list = (codec == RATA_ACODEC_MP3) ? kMp3 : kAac;
            int n = (codec == RATA_ACODEC_MP3) ? 6 : 4;
            for (int i = 0; i < n; ++i) {
                wchar_t lbl[24];
                swprintf(lbl, 24, L"%d kbps", list[i]);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_AENC_BITRATE, list[i]);
            }
            break;
        }

        case RATA_GRP_AENC_BITS: {
            /* WAV: every PCM / float format; FLAC: 16 or 24-bit */
            *out_w = 150;
            int codec = (st && m && m->target_idx >= 0 && m->target_idx < RATA_MAX_NODES) ? st->nodes[m->target_idx].aenc_codec : 0;
            int n = (codec == RATA_ACODEC_FLAC) ? 2 : 5;
            for (int i = 0; i < n; ++i) {
                wchar_t lbl[32];
                swprintf(lbl, 32, L"%hs", rata_pcm_fmt_name(i));
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_AENC_BITS, i);
            }
            break;
        }

        case RATA_GRP_AENC_DITHER:
            *out_w = 250;
            add_item(out, out_cnt, L"Off (plain rounding)",          0, false, -1, RATA_ACT_AENC_DITHER, 0);
            add_item(out, out_cnt, L"TPDF (flat noise floor)",       0, false, -1, RATA_ACT_AENC_DITHER, 1);
            add_item(out, out_cnt, L"Shaped (noise moved up high)",  0, false, -1, RATA_ACT_AENC_DITHER, 2);
            break;

        case RATA_GRP_AENC_FLAC:
            *out_w = 200;
            for (int i = 0; i <= 8; ++i) {
                wchar_t lbl[40];
                swprintf(lbl, 40, i == 0 ? L"0 (fastest)" : i == 5 ? L"5 (default)" : i == 8 ? L"8 (smallest)" : L"%d", i);
                add_item(out, out_cnt, lbl, 0, false, -1, RATA_ACT_AENC_FLAC, i);
            }
            break;

        case RATA_GRP_EXP_MODE:
            *out_w = 230;
            add_item(out, out_cnt, L"Split (one file per encoder)", 0, false, -1, RATA_ACT_EXP_MODE, RATA_EXPORT_SPLIT);
            add_item(out, out_cnt, L"Single (one mixed file)",      0, false, -1, RATA_ACT_EXP_MODE, RATA_EXPORT_SINGLE);
            add_item(out, out_cnt, L"Both",                         0, false, -1, RATA_ACT_EXP_MODE, RATA_EXPORT_BOTH);
            break;

        case RATA_GRP_FX_CHOICE: {
            *out_w = 190;
            if (!st || !m || m->target_idx < 0 || m->target_idx >= RATA_MAX_NODES) break;
            const RataNode* fnd = &st->nodes[m->target_idx];
            const RataFxDef* def = rata_node_fx_def(fnd);
            if (!def || m->fx_param < 0 || m->fx_param >= def->n_params) break;
            const RataFxParamDesc* d = &def->params[m->fx_param];
            int cur = (int)lroundf(fnd->fx.val[m->fx_param]);
            for (int c = 0; c < d->n_choices; ++c) {
                wchar_t lbl[64];
                utf8_to_wide(d->choices[c], lbl, 64);
                add_item(out, out_cnt, lbl, RATA_ICON_CHECK, c == cur, -1, RATA_ACT_FX_CHOICE, (m->fx_param << 8) | c);
            }
            break;
        }

        case RATA_GRP_STR_SERVICE:
            *out_w = 150;
            for (int s = 0; s < RATA_STREAM_SERVICE_COUNT; ++s) {
                wchar_t nm[32];
                MultiByteToWideChar(CP_UTF8, 0, rata_stream_service_name(s), -1, nm, 32);
                add_item(out, out_cnt, nm, 0, false, -1, RATA_ACT_STR_SERVICE, s);
            }
            break;

        default:
            break;
    }
}

static int calc_panel_h(const MenuItem* items, int cnt) {
    int h = MENU_PAD_Y * 2;
    for (int i = 0; i < cnt; ++i) {
        h += items[i].is_sep ? MENU_SEP_H : MENU_ROW_H;
    }
    return h;
}

/* first: the panel's first row shown. Empty for a row that is not shown. */
static RECT calc_row_rect(RECT panel, const MenuItem* items, int cnt, int first, int row_idx) {
    int y = panel.top + MENU_PAD_Y;
    for (int i = first; i < cnt; ++i) {
        int rh = items[i].is_sep ? MENU_SEP_H : MENU_ROW_H;
        if (y + rh > panel.bottom - MENU_PAD_Y) break;
        if (i == row_idx) {
            return (RECT){ panel.left + 5, y + 1, panel.right - 5, y + rh - 1 };
        }
        y += rh;
    }
    return (RECT){ 0, 0, 0, 0 };
}

static int hit_panel_row(RECT panel, const MenuItem* items, int cnt, int first, int px, int py) {
    POINT pt = { px, py };
    if (!PtInRect(&panel, pt)) return -1;
    for (int i = 0; i < cnt; ++i) {
        if (items[i].is_sep || items[i].disabled) continue;
        RECT rr = calc_row_rect(panel, items, cnt, first, i);
        if (PtInRect(&rr, pt)) return i;
    }
    return -1;
}

static RECT clamp_panel_y(int x, int y, int w, int h, int ch) {
    int py = y;
    if (py + h > ch - 8) py = ch - h - 8;
    if (py < 38) py = 38;
    if (py + h > ch - 8) h = ch - 8 - py;                        /* the rest is scrolled to */
    if (h < MENU_ROW_H + 2 * MENU_PAD_Y) h = MENU_ROW_H + 2 * MENU_PAD_Y;
    return (RECT){ x, py, x + w, py + h };
}

/* The last first row: from there on all fits */
static int max_first(RECT panel, const MenuItem* items, int cnt) {
    int room = panel.bottom - panel.top - 2 * MENU_PAD_Y, i = cnt;
    while (i > 0) {
        room -= items[i - 1].is_sep ? MENU_SEP_H : MENU_ROW_H;
        if (room < 0) break;
        i--;
    }
    return i < cnt ? i : cnt > 0 ? cnt - 1 : 0;
}

/* Places cascade cleanly: expands rightward while all open levels fit, or expands leftward cleanly
 * so a deeper submenu NEVER overlaps its parent or grandparent panel! */
static void relayout_panels(RataMenuState* m, const RataAppState* st) {
    if (!m->open) return;
    memset(m->panel_vis, 0, sizeof(m->panel_vis));

    MenuItem (*items)[MAX_DYN_ITEMS] = g_items;
    int cnt[4] = { 0, 0, 0, 0 }, w[4] = { 0, 0, 0, 0 }, h[4] = { 0, 0, 0, 0 };
    int grp[4] = { m->root_group, m->open_sub[0], m->open_sub[1], m->open_sub[2] };

    int max_lvl = 0;
    build_group(grp[0], m, st, items[0], &cnt[0], &w[0]);
    h[0] = calc_panel_h(items[0], cnt[0]);

    for (int lvl = 1; lvl < 4; ++lvl) {
        if (grp[lvl] < 0) break;
        max_lvl = lvl;
        build_group(grp[lvl], m, st, items[lvl], &cnt[lvl], &w[lvl]);
        h[lvl] = calc_panel_h(items[lvl], cnt[lvl]);
    }

    int total_chain_w = w[0];
    for (int lvl = 1; lvl <= max_lvl; ++lvl) total_chain_w += w[lvl] - 4;
    bool go_left = (m->anchor_x + total_chain_w > m->client_w - 10) && (m->anchor_x - total_chain_w >= 8);

    int x0 = m->anchor_x;
    if (go_left) {
        x0 = m->anchor_x - w[0];
        if (x0 < 8) x0 = 8;
    } else if (x0 + w[0] > m->client_w - 10) {
        x0 = m->client_w - w[0] - 10;
    }
    if (x0 < 8) x0 = 8;

    m->panel_rc[0]  = clamp_panel_y(x0, m->anchor_y, w[0], h[0], m->client_h);
    m->panel_vis[0] = true;
    { int mf = max_first(m->panel_rc[0], items[0], cnt[0]); if (m->scroll[0] > mf) m->scroll[0] = mf; }

    for (int lvl = 1; lvl <= max_lvl; ++lvl) {
        int parent_row_y = m->panel_rc[lvl - 1].top;
        for (int i = 0; i < cnt[lvl - 1]; ++i) {
            if (items[lvl - 1][i].sub_group == grp[lvl]) {
                parent_row_y = calc_row_rect(m->panel_rc[lvl - 1], items[lvl - 1], cnt[lvl - 1], m->scroll[lvl - 1], i).top - MENU_PAD_Y;
                break;
            }
        }
        int px;
        if (go_left) {
            px = m->panel_rc[lvl - 1].left - w[lvl] + 4;
            if (px < 8) px = m->panel_rc[lvl - 1].right - 4;
        } else {
            px = m->panel_rc[lvl - 1].right - 4;
            if (px + w[lvl] > m->client_w - 8) {
                /* Fallback left of root panel so we still don't overlap lvl-1 */
                px = m->panel_rc[0].left - w[lvl] + 4;
                if (px < 8) px = 8;
            }
        }
        m->panel_rc[lvl]  = clamp_panel_y(px, parent_row_y, w[lvl], h[lvl], m->client_h);
        m->panel_vis[lvl] = true;
        int mf = max_first(m->panel_rc[lvl], items[lvl], cnt[lvl]);
        if (m->scroll[lvl] > mf) m->scroll[lvl] = mf;
    }
}

void rata_menu_open(RataMenuState* m, int x, int y, int client_w, int client_h, const RataAppState* st) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->open       = true;
    m->root_group = RATA_GRP_ROOT;
    m->anchor_x   = x;
    m->anchor_y   = y;
    m->client_w   = client_w;
    m->client_h   = client_h;
    m->target_idx = -1;
    m->hov_row[0] = 0;
    m->hov_row[1] = -1;
    m->hov_row[2] = -1;
    m->hov_row[3] = -1;
    m->open_sub[0]= RATA_GRP_ADD;
    m->open_sub[1]= -1;
    m->open_sub[2]= -1;
    relayout_panels(m, st);
}

void rata_menu_open_dropdown(RataMenuState* m, int group, RECT anchor, int client_w, int client_h, const RataAppState* st) {
    rata_menu_open_node_dropdown(m, group, -1, anchor, client_w, client_h, st);
}

void rata_menu_open_node_dropdown(RataMenuState* m, int group, int node_idx, RECT anchor, int client_w, int client_h, const RataAppState* st) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->open       = true;
    m->root_group = group;
    m->anchor_x   = anchor.left;
    m->anchor_y   = anchor.bottom + 4;
    m->client_w   = client_w;
    m->client_h   = client_h;
    m->target_idx = node_idx;
    m->hov_row[0] = -1;
    m->hov_row[1] = -1;
    m->hov_row[2] = -1;
    m->hov_row[3] = -1;
    m->open_sub[0]= -1;
    m->open_sub[1]= -1;
    m->open_sub[2]= -1;
    relayout_panels(m, st);
}

void rata_menu_open_fx_choice(RataMenuState* m, int node_idx, int param, RECT anchor, int client_w, int client_h, const RataAppState* st) {
    if (!m) return;
    rata_menu_open_node_dropdown(m, RATA_GRP_FX_CHOICE, node_idx, anchor, client_w, client_h, st);
    m->fx_param = param;
    relayout_panels(m, st);
}

void rata_menu_open_ctx(RataMenuState* m, int group, int target_idx, int x, int y, int client_w, int client_h, const RataAppState* st) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->open       = true;
    m->root_group = group;
    m->anchor_x   = x;
    m->anchor_y   = y;
    m->client_w   = client_w;
    m->client_h   = client_h;
    m->target_idx = target_idx;
    m->hov_row[0] = (group == RATA_GRP_BUS_CTX) ? 0 : -1;
    m->hov_row[1] = -1;
    m->hov_row[2] = -1;
    m->hov_row[3] = -1;
    m->open_sub[0]= (group == RATA_GRP_BUS_CTX) ? RATA_GRP_BUS_MANAGE : -1;
    m->open_sub[1]= -1;
    m->open_sub[2]= -1;
    relayout_panels(m, st);
}

void rata_menu_open_sel_ctx(RataMenuState* m, bool has_nodes, bool any_unmuted, int x, int y, int client_w, int client_h, const RataAppState* st) {
    if (!m) return;
    memset(m, 0, sizeof(*m));
    m->open            = true;
    m->root_group      = RATA_GRP_SEL_CTX;
    m->replace_node    = -1;
    m->anchor_x        = x;
    m->anchor_y        = y;
    m->client_w        = client_w;
    m->client_h        = client_h;
    m->target_idx      = -1;
    m->sel_has_nodes   = has_nodes;
    m->sel_any_unmuted = any_unmuted;
    m->sel_bypass      = -1;
    m->sel_cam         = -1;
    m->sel_variant     = -1;
    m->hov_row[0]      = -1;
    m->hov_row[1]      = -1;
    m->hov_row[2]      = -1;
    m->hov_row[3]      = -1;
    m->open_sub[0]     = -1;
    m->open_sub[1]     = -1;
    m->open_sub[2]     = -1;
    relayout_panels(m, st);
}

void rata_menu_close(RataMenuState* m) {
    if (!m) return;
    m->open = false;
    memset(m->panel_vis, 0, sizeof(m->panel_vis));
}

void rata_menu_relayout(RataMenuState* m, const RataAppState* st) {
    relayout_panels(m, st);
}

bool rata_menu_on_wheel(RataMenuState* m, int x, int y, int rows, const RataAppState* st) {
    if (!m || !m->open) return false;
    POINT pt = { x, y };
    for (int lvl = 3; lvl >= 0; --lvl) {
        if (!m->panel_vis[lvl] || !PtInRect(&m->panel_rc[lvl], pt)) continue;
        int cnt = 0, w = 0;
        build_group(lvl == 0 ? m->root_group : m->open_sub[lvl - 1], m, st, g_items[lvl], &cnt, &w);
        int mf = max_first(m->panel_rc[lvl], g_items[lvl], cnt), f = m->scroll[lvl] + rows;
        if (mf == 0) return false;
        f = f < 0 ? 0 : f > mf ? mf : f;
        if (f != m->scroll[lvl]) {
            m->scroll[lvl] = f;
            for (int k = lvl; k < 3; ++k) { m->open_sub[k] = -1; m->hov_row[k + 1] = -1; }
            relayout_panels(m, st);
            rata_menu_on_move(m, x, y, st);
        }
        return true;
    }
    return false;
}

bool rata_menu_on_move(RataMenuState* m, int x, int y, const RataAppState* st) {
    if (!m || !m->open) return false;
    bool changed = false;

    for (int lvl = 3; lvl >= 0; --lvl) {
        if (!m->panel_vis[lvl]) continue;
        int grp = (lvl == 0) ? m->root_group : m->open_sub[lvl - 1];
        MenuItem* items = g_items[lvl];
        int cnt = 0, w = 0;
        build_group(grp, m, st, items, &cnt, &w);

        int row = hit_panel_row(m->panel_rc[lvl], items, cnt, m->scroll[lvl], x, y);
        if (row >= 0) {
            if (m->hov_row[lvl] != row) {
                m->hov_row[lvl] = row;
                changed = true;
            }
            if (lvl < 3) {
                int sg = items[row].sub_group;
                if (m->open_sub[lvl] != sg) {
                    m->open_sub[lvl] = sg;
                    for (int k = lvl + 1; k < 3; ++k) m->open_sub[k] = -1;
                    for (int k = lvl + 1; k < 4; ++k) { m->hov_row[k] = -1; m->scroll[k] = 0; }
                    relayout_panels(m, st);
                    changed = true;
                }
            }
            return changed;
        }
    }
    return changed;
}

RataMenuResult rata_menu_on_click(RataMenuState* m, int x, int y, const RataAppState* st, bool* out_consumed) {
    RataMenuResult res = { RATA_ACT_NONE, 0 };
    if (out_consumed) *out_consumed = false;
    if (!m || !m->open) return res;

    for (int lvl = 3; lvl >= 0; --lvl) {
        if (!m->panel_vis[lvl]) continue;
        POINT pt = { x, y };
        if (!PtInRect(&m->panel_rc[lvl], pt)) continue;

        if (out_consumed) *out_consumed = true;
        int grp = (lvl == 0) ? m->root_group : m->open_sub[lvl - 1];
        MenuItem* items = g_items[lvl];
        int cnt = 0, w = 0;
        build_group(grp, m, st, items, &cnt, &w);

        int row = hit_panel_row(m->panel_rc[lvl], items, cnt, m->scroll[lvl], x, y);
        if (row >= 0) {
            if (items[row].sub_group >= 0 && lvl < 3) {
                if (m->open_sub[lvl] != items[row].sub_group) m->scroll[lvl + 1] = 0;
                m->open_sub[lvl] = items[row].sub_group;
                for (int k = lvl + 1; k < 3; ++k) { m->open_sub[k] = -1; m->scroll[k + 1] = 0; }
                relayout_panels(m, st);
                return res;
            }
            if (items[row].action != RATA_ACT_NONE) {
                res.action = items[row].action;
                res.param  = items[row].param;
                if (res.action != RATA_ACT_PERF_BIT) rata_menu_close(m);
                return res;
            }
        }
        return res;
    }

    rata_menu_close(m);
    if (out_consumed) *out_consumed = true;
    return res;
}

static bool item_is_checked(const MenuItem* it, const RataMenuState* m, const RataAppState* st) {
    if (!it || !st) return false;
    const RataViewConfig* cfg = &st->cfg;
    if (it->action == RATA_ACT_VIEW_DOTS) return cfg->show_dots;
    if (it->action == RATA_ACT_VIEW_GRID) return cfg->show_grid;
    if (it->action == RATA_ACT_PERF_LEVEL)  return cfg->perf == (uint32_t)it->param;
    if (it->action == RATA_ACT_PERF_BIT)    return (cfg->perf & (uint32_t)it->param) != 0u;
    if (it->action == RATA_ACT_PERF_CORES)  return cfg->perf_cores == it->param;
    if (it->action == RATA_ACT_PERF_DETAIL) return cfg->perf_detail == it->param;
    if (it->action == RATA_ACT_PERF_FPS)    return cfg->perf_fps == it->param;
    if (it->action == RATA_ACT_HDR_WHITE)   return cfg->hdr_white == it->param;
    if (it->action == RATA_ACT_HDR_PEAK)    return cfg->hdr_peak == it->param;
    if (it->zoom_pct > 0) {
        int cur_pct = (int)roundf(cfg->zoom * 100.0f);
        return (cur_pct == it->zoom_pct);
    }
    if (it->op_pct > 0) {
        int cur_op = (int)roundf(cfg->bg_opacity * 100.0f);
        return (cur_op == it->op_pct);
    }
    if (it->action >= RATA_ACT_SR_AUTO && it->action <= RATA_ACT_SR_96000) {
        return (cfg->sample_rate == (uint32_t)it->param);
    }
    if (it->routing_val >= 0 && m && m->target_idx >= 0 && m->target_idx < RATA_MAX_BUSES && st->buses[m->target_idx].used) {
        return st->buses[m->target_idx].ch_to == it->routing_val && st->buses[m->target_idx].ch_from == it->routing_val;
    }
    if ((it->action == RATA_ACT_LAYER_ASPECT || it->action == RATA_ACT_LAYER_FIT ||
         it->action == RATA_ACT_LAYER_FILTER || it->action == RATA_ACT_LAYER_BLEND) &&
        m && m->target_idx >= 0 && m->target_idx < RATA_MAX_WIRES && st->wires[m->target_idx].used) {
        const RataWire* wr = &st->wires[m->target_idx];
        if (it->action == RATA_ACT_LAYER_ASPECT) return (int)wr->vid_aspect == it->param;
        if (it->action == RATA_ACT_LAYER_FILTER) return (int)wr->vid_filter == it->param;
        if (it->action == RATA_ACT_LAYER_BLEND)  return (int)wr->vid_blend == it->param;
        return (int)wr->vid_fit == it->param;
    }
    if (m && m->target_idx >= 0 && m->target_idx < RATA_MAX_NODES && st->nodes[m->target_idx].used) {
        const RataNode* nd = &st->nodes[m->target_idx];
        if (it->action == RATA_ACT_AT_MIDI_IN_DEV) {
            if (it->param < 0) return nd->at_midi_in_name[0] == '\0';
            char u8[80] = "";
            WideCharToMultiByte(CP_UTF8, 0, it->label, -1, u8, sizeof(u8), NULL, NULL);
            return (_stricmp(nd->at_midi_in_name, u8) == 0);
        }
        if (it->action == RATA_ACT_AT_MIDI_CH)        return nd->at_midi_ch == it->param;
        if (it->action == RATA_ACT_AT_KEY)            return nd->at_key == it->param;
        if (it->action == RATA_ACT_AT_SCALE)          return (int)nd->at_scale == it->param;
        if (it->action == RATA_ACT_NODE_MODE_SHARED)    return nd->audio_mode == RATA_MODE_SHARED;
        if (it->action == RATA_ACT_NODE_MODE_EXCLUSIVE) return nd->audio_mode == RATA_MODE_EXCLUSIVE;
        if (it->action >= RATA_ACT_NODE_BUF_32 && it->action <= RATA_ACT_NODE_BUF_1024) {
            uint32_t cur_nb = nd->buf_samples ? nd->buf_samples : 64u;
            return cur_nb == (uint32_t)it->param;
        }
        if (it->action == RATA_ACT_SCR_RES)         return (int)nd->scr_res == it->param;
        if (it->action == RATA_ACT_SCR_ASPECT)      return (int)nd->scr_aspect == it->param;
        if (it->action == RATA_ACT_SCR_CROP_ASPECT) return (int)nd->scr_crop_aspect == it->param;
        if (it->action == RATA_ACT_SCR_FIT)         return (int)nd->scr_fit == it->param;
        if (it->action == RATA_ACT_SCR_FILTER)      return (int)nd->scr_filter == it->param;
        if (it->action == RATA_ACT_LAY_TRANS)       return (int)nd->lay_trans == it->param;
        if (it->action == RATA_ACT_SCR_FPS)     return (it->param > 0 && (int)nd->scr_fps * (nd->scr_fps_den == 1001 ? 1000 : 1) == it->param);
        if (it->action == RATA_ACT_VENC_PROFILE) return (int)nd->venc_profile == it->param;
        if (it->action == RATA_ACT_VENC_BFRAMES) return (int)nd->venc_bframes == it->param;
        if (it->action == RATA_ACT_EXP_TRACKS)   return (int)nd->exp_tracks == it->param;
        if (it->action == RATA_ACT_VENC_ENGINE) {
            if (it->param == -1) return nd->venc_engine[0] == '\0';
            if (it->param == -2) return strcmp(nd->venc_engine, "software") == 0;
            char names[8][RATA_VIDEO_ENGINE_NAME];
            return it->param < rata_video_engine_list(rata_venc_list(nd), 0, names, 8) && strcmp(names[it->param], nd->venc_engine) == 0;
        }
        if (it->action == RATA_ACT_SCR_BITRATE) return (it->param >= 0 && (int)nd->scr_bitrate_kbps == it->param);
    }
    return false;
}

void rata_menu_render(RataMenuState* m, RataSurface* s, const RataAppState* st, const RataTheme* th, HFONT font) {
    if (!m || !m->open || !s || !th) return;
    int cur_grp[4] = { m->root_group, m->open_sub[0], m->open_sub[1], m->open_sub[2] };
    float sh_alpha = (st->cfg.theme == RATA_THEME_DARK) ? 0.45f : 0.18f;

    for (int lvl = 0; lvl < 4; ++lvl) {
        if (!m->panel_vis[lvl]) continue;
        RECT pr = m->panel_rc[lvl];
        MenuItem* items = g_items[lvl];
        int cnt = 0, w = 0;
        build_group(cur_grp[lvl], m, st, items, &cnt, &w);

        /* Soft blurred drop shadow + elevated surface */
        rata_draw_soft_shadow(s, pr, 9.0f, 16.0f, 5.0f, sh_alpha);
        rata_fill_round_rect(s, pr, 8.0f, th->bg_surface, th->border, 0.90f);

        for (int i = 0; i < cnt; ++i) {
            RECT rr = calc_row_rect(pr, items, cnt, m->scroll[lvl], i);
            if (rr.bottom <= rr.top) continue;
            if (items[i].is_sep) {
                int sy = (rr.top + rr.bottom) / 2;
                rata_fill_rect(s, (RECT){ pr.left + 10, sy, pr.right - 10, sy + 1 }, th->border, 0.85f);
                continue;
            }

            bool hov = !items[i].disabled &&
                       ((m->hov_row[lvl] == i) ||
                        (lvl < 3 && items[i].sub_group >= 0 && m->open_sub[lvl] == items[i].sub_group));
            bool chk = item_is_checked(&items[i], m, st);

            if (hov) {
                rata_fill_round_rect(s, rr, 5.0f, th->accent_soft, th->accent, 0.35f);
            }

            COLORREF fg = items[i].disabled ? th->text_muted : (hov ? th->accent_hi : th->text);
            COLORREF ic = (chk || hov) ? th->accent_hi : th->text_muted;

            if (chk) {
                RECT cr = { rr.left + 6, rr.top, rr.left + 24, rr.bottom };
                rata_draw_svg_icon(s, RATA_ICON_CHECK, cr, 13.0f, th->accent_hi, 1.0f);
            } else if (items[i].has_icon) {
                RECT ir = { rr.left + 6, rr.top, rr.left + 24, rr.bottom };
                rata_draw_svg_icon(s, items[i].icon, ir, 13.5f, ic, 1.0f);
            }

            if (items[i].sub_group >= 0) {
                RECT ar = { rr.right - 20, rr.top, rr.right - 4, rr.bottom };
                rata_draw_svg_icon(s, RATA_ICON_CHEVRON_RIGHT, ar, 13.0f, hov ? th->accent_hi : th->text_muted, 1.0f);
            }

            GdiFlush();
            RECT tr = { rr.left + 28, rr.top, rr.right - (items[i].sub_group >= 0 ? 22 : 10), rr.bottom };
            rata_draw_text(s->hdc, tr, items[i].label, fg, font, DT_LEFT | DT_VCENTER);
            GdiFlush();
        }
        int mf = max_first(pr, items, cnt);
        if (mf > 0) {                                            /* where in the list */
            int track = pr.bottom - pr.top - 12, vis = cnt - mf;
            int th_h  = track * vis / cnt; if (th_h < 18) th_h = 18;
            int ty    = pr.top + 6 + (track - th_h) * m->scroll[lvl] / mf;
            rata_fill_round_rect(s, (RECT){ pr.right - 5, ty, pr.right - 2, ty + th_h }, 1.5f, th->border_strong, 0, 0.0f);
        }
    }
}
