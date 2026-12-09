#ifndef RATA_MENU_H
#define RATA_MENU_H

#include "common/rata_types.h"
#include "ui/rata_draw.h"
#include "ui/rata_theme.h"

typedef enum RataMenuAction {
    RATA_ACT_NONE = 0,
    RATA_ACT_ZOOM_PCT,
    RATA_ACT_ZOOM_SET_VALUE,
    RATA_ACT_LOCATE_CENTER,
    RATA_ACT_LOCATE_LEFT,
    RATA_ACT_LOCATE_RIGHT,
    RATA_ACT_LOCATE_TOP,
    RATA_ACT_LOCATE_BOTTOM,
    RATA_ACT_VIEW_DOTS,
    RATA_ACT_VIEW_GRID,
    RATA_ACT_ADD_INPUT,
    RATA_ACT_ADD_APP,
    RATA_ACT_ADD_LOOPBACK_SYS,
    RATA_ACT_ADD_LOOPBACK_DEV,
    RATA_ACT_ADD_BUS,
    RATA_ACT_ADD_BUS_NEW,
    RATA_ACT_ADD_OUTPUT,
    RATA_ACT_ADD_SCREEN,
    RATA_ACT_ADD_LAYOUT,
    RATA_ACT_ADD_LAYOUT_NEW,
    RATA_ACT_LAYOUT_RENAME,
    RATA_ACT_LAYOUT_DELETE,
    RATA_ACT_BUS_CHANNELS,          /* val: both ways */
    RATA_ACT_BUS_REGISTER,
    RATA_ACT_BUS_RENAME,
    RATA_ACT_BUS_UNREGISTER,
    RATA_ACT_BUS_DELETE,
    RATA_ACT_WIRE_MUTE,
    RATA_ACT_WIRE_DELETE,
    RATA_ACT_NODE_DELETE,
    RATA_ACT_SEL_ORG_CENTER,
    RATA_ACT_SEL_ORG_LEFT,
    RATA_ACT_SEL_ORG_RIGHT,
    RATA_ACT_SEL_ORG_TOP,
    RATA_ACT_SEL_ORG_BOTTOM,
    RATA_ACT_SEL_MUTE,
    RATA_ACT_SEL_DELETE,
    RATA_ACT_SEL_DELETE_WIRES,
    RATA_ACT_AT_KEY,
    RATA_ACT_AT_SCALE,
    RATA_ACT_AT_MIDI_IN_DEV,
    RATA_ACT_AT_MIDI_CH,        /* param: 0 all, 1..16 */
    RATA_ACT_BG_CHANGE,
    RATA_ACT_BG_REMOVE,
    RATA_ACT_BG_OP_10,
    RATA_ACT_BG_OP_20,
    RATA_ACT_BG_OP_30,
    RATA_ACT_BG_OP_40,
    RATA_ACT_BG_OP_50,
    RATA_ACT_BG_OP_60,
    RATA_ACT_BG_OP_70,
    RATA_ACT_BG_OP_80,
    RATA_ACT_BG_OP_90,
    RATA_ACT_BG_OP_100,
    RATA_ACT_BG_OP_SET,
    RATA_ACT_SR_AUTO,
    RATA_ACT_SR_44100,
    RATA_ACT_SR_48000,
    RATA_ACT_SR_88200,
    RATA_ACT_SR_96000,
    RATA_ACT_NODE_MODE_SHARED,
    RATA_ACT_NODE_MODE_EXCLUSIVE,
    RATA_ACT_NODE_BUF_32,
    RATA_ACT_NODE_BUF_64,
    RATA_ACT_NODE_BUF_128,
    RATA_ACT_NODE_BUF_256,
    RATA_ACT_NODE_BUF_512,
    RATA_ACT_NODE_BUF_1024,
    RATA_ACT_SCR_RES,
    RATA_ACT_SCR_ASPECT,
    RATA_ACT_SCR_FIT,
    RATA_ACT_SCR_FPS,
    RATA_ACT_SCR_BITRATE,
    RATA_ACT_LAYER_ASPECT,
    RATA_ACT_LAYER_FIT,
    RATA_ACT_SCR_CROP_ASPECT,
    RATA_ACT_ADD_AUDIO_PROC,   /* param: RataAudioProcType */
    RATA_ACT_ADD_VIDEO_PROC,   /* param: RataVideoProcType */
    RATA_ACT_ADD_AUDIO_ENC,
    RATA_ACT_ADD_VIDEO_ENC,
    RATA_ACT_ADD_EXPORT,
    RATA_ACT_APROC_TYPE,
    RATA_ACT_VPROC_TYPE,
    RATA_ACT_NODE_SR,          /* param: Hz, 0 = engine rate */
    RATA_ACT_VENC_CODEC,
    RATA_ACT_AENC_CODEC,
    RATA_ACT_AENC_SR,
    RATA_ACT_AENC_BITRATE,
    RATA_ACT_AENC_BITS,         /* param: sample format (RataPcmFormat) */
    RATA_ACT_AENC_DITHER,       /* param: RataDither */
    RATA_ACT_AENC_FLAC,         /* param: FLAC compression level 0..8 */
    RATA_ACT_VENC_JPEG_SUB,     /* param: MJPEG chroma subsampling 0..2 */
    RATA_ACT_EXP_MODE,
    RATA_ACT_INSERT_AUDIO_PROC, /* param: RataAudioProcType, inserted on the selected wires */
    RATA_ACT_INSERT_AUDIO_ONE,  /* the same, a single one for wires of several sources */
    RATA_ACT_INSERT_VIDEO_PROC, /* param: RataVideoProcType */
    RATA_ACT_SEL_ALIGN_H,       /* selected nodes on one row */
    RATA_ACT_SEL_ALIGN_V,       /* selected nodes in one column */
    RATA_ACT_ADD_STREAM,
    RATA_ACT_STR_SERVICE,       /* param: RataStreamService */
    RATA_ACT_SEL_BYPASS,        /* toggles bypass on the selected processors */
    RATA_ACT_SEL_CAM_REG,       /* registers / unregisters the selected Stream nodes' cameras */
    RATA_ACT_SEL_SWAP,          /* the two selected nodes trade places and wires, each keeping its settings */
    RATA_ACT_FX_CHOICE,         /* param: (parameter index << 8) | choice, on the target node */
    RATA_ACT_PRESET_NEW,        /* saves the selection as a new preset */
    RATA_ACT_PRESET_UPDATE,     /* param: preset index, overwritten with the selection */
    RATA_ACT_PRESET_APPLY,      /* param: preset index, placed at the menu position */
    RATA_ACT_PRESET_RENAME,     /* target_idx: preset index */
    RATA_ACT_PRESET_DELETE,     /* target_idx: preset index */
    RATA_ACT_PRESET_CATEGORY,   /* target_idx: preset index, param: RataPresetCat, -1 none */
    RATA_ACT_NOTE_ADD_MAP,      /* sticky note at the menu position */
    RATA_ACT_NOTE_ADD_NODE,     /* target_idx: node */
    RATA_ACT_NOTE_ADD_PARAM,    /* on the setting the menu was opened on */
    RATA_ACT_NOTE_EDIT,         /* target_idx: note */
    RATA_ACT_NOTE_DELETE,       /* target_idx: note */
    RATA_ACT_NOTE_COLOR,        /* target_idx: note, param: color */
    RATA_ACT_VAR_CREATE,        /* the selected nodes become a variant */
    RATA_ACT_VAR_OPEN,          /* target_idx: variant: its panel */
    RATA_ACT_VAR_RENAME,        /* target_idx: variant */
    RATA_ACT_VAR_ADD_POS,       /* target_idx: variant */
    RATA_ACT_VAR_BYPASS,        /* target_idx: variant; its input passes straight to its output */
    RATA_ACT_VAR_DELETE,        /* target_idx: variant; the nodes stay */
    RATA_ACT_VAR_KEY,           /* target_idx: variant * 32 + position: type its key */
    RATA_ACT_VAR_KEY_CLEAR,     /* target_idx: variant * 32 + position */
    RATA_ACT_VAR_DEL_POS,       /* target_idx: variant * 32 + position */
    RATA_ACT_VAR_POS_RENAME,    /* target_idx: variant * 32 + position */
    RATA_ACT_PWIRE_MUTE,        /* target_idx: port wire */
    RATA_ACT_PWIRE_DELETE,      /* target_idx: port wire */
    RATA_ACT_LOCATE_FIT,        /* everything on the map in view */
    RATA_ACT_LOCATE_FIT_SEL,    /* the selection in view */
    RATA_ACT_SEL_COPY,
    RATA_ACT_SEL_CUT,
    RATA_ACT_SEL_DUPLICATE,
    RATA_ACT_SEL_PARALLEL,
    RATA_ACT_SEL_RENAME,        /* the one selected node */
    RATA_ACT_SEL_COPY_SET,      /* settings of the one selected node */
    RATA_ACT_SEL_PASTE_SET,     /* onto the selected nodes of the same type */
    RATA_ACT_PASTE,             /* at the menu position */
    RATA_ACT_PROJECT_OPEN,
    RATA_ACT_PROJECT_SAVE,
    RATA_ACT_VENC_PROFILE,      /* param: H.264 profile 0..2 */
    RATA_ACT_VENC_BFRAMES,      /* param: 0..3 */
    RATA_ACT_VENC_ENGINE,       /* param: -1 auto, -2 software, else index in rata_video_engine_list */
    RATA_ACT_EXP_TRACKS,        /* param: RataExportTracks */
    RATA_ACT_SCR_FILTER,        /* param: RataScaleFilter (Video Encoder) */
    RATA_ACT_LAYER_FILTER,      /* param: RataScaleFilter (Layout view) */
    RATA_ACT_LAYER_BLEND,       /* param: RataBlendMode */
    RATA_ACT_LAY_TRANS,         /* param: RataTransition */
    RATA_ACT_ARRANGE_ALL,       /* the whole map laid out by its wiring (rata_arrange) */
    RATA_ACT_SEL_ARRANGE,       /* only the selected nodes */
    RATA_ACT_ADD_DRAWN,         /* param: 0 image file, 1 color, 2 text, 3 audio file, 4 video file */
    RATA_ACT_PERF_LEVEL,        /* param: RataPerf bits of the level */
    RATA_ACT_PERF_BIT,          /* param: one RataPerf bit; the menu stays open */
    RATA_ACT_PERF_CORES,        /* param: 0 auto, else the most for the sound */
    RATA_ACT_PERF_DETAIL,       /* param: RataMapDetail */
    RATA_ACT_PERF_FPS,          /* param: 0 auto, else pictures per second */
    RATA_ACT_SEVERAL,           /* several RATAs open at once, or not */
    RATA_ACT_SHARE_START,       /* this map for everyone in the network */
    RATA_ACT_SHARE_JOIN,        /* param: low half of the id of the workspace */
    RATA_ACT_SHARE_STOP,        /* the host stops sharing, a guest leaves */
    RATA_ACT_SHARE_VOICE,       /* shows or hides the own Group Voice */
    RATA_ACT_SHARE_GO,          /* target_idx: person: the map goes to their mouse */
    RATA_ACT_SHARE_OUT,         /* target_idx: person */
    RATA_ACT_SHARE_BAN,         /* target_idx: person */
    RATA_ACT_SHARE_UNBAN,       /* param: which */
    RATA_ACT_SHARE_PICS,        /* param: how good the pictures sent from here are, 0..3 */
    RATA_ACT_ADD_IMAGE_ENC,
    RATA_ACT_SEL_SIMPLIFY,      /* the selected chains of processors with as few as can be */
    RATA_ACT_SCREENSHOT,        /* param: RataImageFormat, + RATA_IMAGE_FORMAT_COUNT for the whole window */
    RATA_ACT_HDR_WHITE,         /* param: nits of the reference white */
    RATA_ACT_HDR_PEAK           /* param: nits of the peak */
} RataMenuAction;

typedef enum RataMenuGroup {
    RATA_GRP_ROOT = 0,
    RATA_GRP_ADD,
    RATA_GRP_ADD_INPUT,
    RATA_GRP_ADD_APPS,
    RATA_GRP_ADD_LOOPBACK,
    RATA_GRP_ADD_BUSES,
    RATA_GRP_ADD_OUTPUT,
    RATA_GRP_ADD_LAYOUTS,
    RATA_GRP_LAYOUT_CTX,
    RATA_GRP_ORG,
    RATA_GRP_SCREENSHOT,
    RATA_GRP_SHOT_MAP,
    RATA_GRP_SHOT_APP,
    RATA_GRP_ZOOM,
    RATA_GRP_LOCATE,
    RATA_GRP_VIEW,
    RATA_GRP_BUS_CTX,
    RATA_GRP_BUS_MANAGE,
    RATA_GRP_BUS_CHANNELS,
    RATA_GRP_NODE_CTX,
    RATA_GRP_WIRE_CTX,
    RATA_GRP_SEL_CTX,
    RATA_GRP_SEL_ORG,
    RATA_GRP_AT_KEY,
    RATA_GRP_AT_SCALE,
    RATA_GRP_AT_MIDI_IN,
    RATA_GRP_AT_MIDI_CH,
    RATA_GRP_CUSTOMIZE,
    RATA_GRP_BG,
    RATA_GRP_PERF,            /* Customize > Performance */
    RATA_GRP_PERF_BITS,
    RATA_GRP_PERF_CORES,
    RATA_GRP_PERF_DETAIL,
    RATA_GRP_PERF_FPS,
    RATA_GRP_HDR,             /* Customize > HDR */
    RATA_GRP_HDR_WHITE,
    RATA_GRP_HDR_PEAK,
    RATA_GRP_BG_OPACITY,
    RATA_GRP_SR,
    RATA_GRP_NODE_MODE,
    RATA_GRP_NODE_BUF,
    RATA_GRP_SCR_RES,
    RATA_GRP_SCR_ASPECT,
    RATA_GRP_SCR_FIT,
    RATA_GRP_SCR_FPS,
    RATA_GRP_SCR_BITRATE,
    RATA_GRP_LAYER_ASPECT,
    RATA_GRP_LAYER_FIT,
    RATA_GRP_CROP_ASPECT,
    RATA_GRP_ADD_AUDIO,     /* Add > Audio: Inputs, Apps, Loopbacks, Buses, Outputs */
    RATA_GRP_ADD_VIDEO,     /* Add > Video: Monitors, Cameras, App windows, Layouts */
    RATA_GRP_ADD_MONITORS,
    RATA_GRP_ADD_CAMERAS,
    RATA_GRP_ADD_WINDOWS,
    RATA_GRP_ADD_AUDIO_PROC,  /* Add > Audio > Processor */
    RATA_GRP_ADD_VIDEO_PROC,  /* Add > Video > Processor */
    RATA_GRP_APROC_TYPE,
    RATA_GRP_VPROC_TYPE,
    RATA_GRP_NODE_SR,
    RATA_GRP_VENC_CODEC,
    RATA_GRP_AENC_CODEC,
    RATA_GRP_AENC_SR,
    RATA_GRP_AENC_BITRATE,
    RATA_GRP_AENC_BITS,
    RATA_GRP_AENC_DITHER,
    RATA_GRP_AENC_FLAC,
    RATA_GRP_VENC_JPEG_SUB,
    RATA_GRP_EXP_MODE,
    RATA_GRP_INSERT_AUDIO,    /* Insert > audio processor types */
    RATA_GRP_INSERT_VIDEO,    /* Insert > video processor types */
    RATA_GRP_REPLACE_SRC,     /* Replace > source categories of the target node's media */
    RATA_GRP_SEL_ALIGN,       /* Organize > Align */
    RATA_GRP_ADD_EXPORT,      /* Add > Export: File, Stream */
    RATA_GRP_STR_SERVICE,
    RATA_GRP_FX_CHOICE,       /* choices of parameter fx_param of the target node */
    RATA_GRP_PRESET,          /* selection > Preset: New..., Update > */
    RATA_GRP_PRESET_UPDATE,   /* the presets the selection can overwrite */
    RATA_GRP_ADD_PRESET,      /* Add > Preset > the user's presets, then the categories */
    RATA_GRP_PRESET_CTX,      /* a preset in the library: Rename..., Category >, Delete */
    RATA_GRP_PRESET_MOVE,     /* the categories a preset can go to */
    RATA_GRP_NOTE_CTX,        /* a map note: Edit, Color >, Delete */
    RATA_GRP_NOTE_COLOR,
    RATA_GRP_PARAM_CTX,       /* a setting label of the inspector: Add Note */
    RATA_GRP_SEL_MOVE,        /* Organize > Move: Center, Left, Right, Top, Bottom */
    RATA_GRP_SEL_SIGNAL,      /* selection > Signal: Bypass, Mute */
    RATA_GRP_SEL_ADD,         /* selection > Add: Note, Variant */
    RATA_GRP_VAR_CTX,         /* the open variant's name: Open, Rename..., Add Position, Delete Variant */
    RATA_GRP_VTAB_CTX,        /* a position tab or chip: Rename..., Assign Key..., Clear Key, Delete Position */
    RATA_GRP_PWIRE_CTX,       /* a port wire: Mute, Delete Wire */
    RATA_GRP_ADD_AUDIO_ANA,   /* Add > Audio > Analyzer */
    RATA_GRP_ADD_VIDEO_ANA,   /* Add > Video > Analyzer */
    RATA_GRP_INSERT_AUDIO_ANA,/* Insert > Analyzer (audio) */
    RATA_GRP_INSERT_VIDEO_ANA,/* Insert > Analyzer (video) */
    RATA_GRP_INSERT_ONE,      /* Insert One for All > audio processor types */
    RATA_GRP_INSERT_ONE_ANA,  /* Insert One for All > Analyzer */
    RATA_GRP_SEL_EDIT,        /* Edit: copy, duplicate, rename, settings */
    RATA_GRP_VENC_PROFILE,
    RATA_GRP_VENC_BFRAMES,
    RATA_GRP_VENC_ENGINE,
    RATA_GRP_EXP_TRACKS,
    RATA_GRP_SCR_FILTER,
    RATA_GRP_LAYER_FILTER,
    RATA_GRP_LAYER_BLEND,
    RATA_GRP_LAY_TRANS,
    RATA_GRP_SHARE,           /* the shared workspace: share this map, or the ones in the network */
    RATA_GRP_SHARE_BANS,
    RATA_GRP_SHARE_PICS,
    RATA_GRP_PERSON,          /* someone in it: target_idx */
    RATA_GRP_PRESET_CAT,      /* + RataPresetCat: the presets of a category, to add */
    RATA_GRP_PRESET_CAT_UPD = RATA_GRP_PRESET_CAT + 16   /* + RataPresetCat: the same, to overwrite. Keep last. */
} RataMenuGroup;

/* Names of the video choices, also shown by the inspector */
const wchar_t* rata_scaler_label(int filter);
const wchar_t* rata_blend_label(int mode);
const wchar_t* rata_trans_label(int trans);

typedef struct RataMenuResult {
    RataMenuAction action;
    int32_t        param;
} RataMenuResult;

typedef struct RataMenuState {
    bool open;
    int  root_group;
    int  anchor_x;
    int  anchor_y;
    int  client_w;
    int  client_h;
    int  target_idx; /* target bus index or node index for contextual menus */
    bool sel_has_nodes;
    bool sel_any_unmuted;
    int  sel_bypass;     /* -1: no processor selected, 0: offer Bypass, 1: offer Remove Bypass */
    int  sel_cam;        /* -1: no Stream node selected, 0: offer Register Camera, 1: offer Unregister Camera */
    int  sel_node_cnt;  /* selected nodes (wire and selection menus) */
    int  ins_media;     /* RataMedia of the selected wires a processor can be inserted on, 0 = none/mixed */
    int  replace_node;  /* first selected node, offered for Replace (all selected nodes become one), -1 = none */
    bool replace_mixed; /* the selected nodes are of kinds no single node replaces */
    bool sel_chain;     /* only processors are selected, and several: offer Simplify Chain */
    bool sel_swap;      /* exactly two selected nodes of the same type: offer Swap */
    int  sel_variant;   /* the selection is one Variant node: its variant (target_idx too), -1 = no */
    bool ins_several;   /* those wires are audio and leave from several nodes: one processor for all or one for each */
    bool ins_loops;     /* one for all would feed itself */
    bool sel_joins;     /* deleting the selection joins wires across it: Delete with Wires is offered too */
    bool sel_parallel;  /* something selected can work beside itself: Duplicate in Parallel */
    bool sel_special;   /* a Variant node, Variant Input or Output is selected: no variant around it */
    bool sel_fixed_only;/* only Variant Input / Output are selected: nothing to delete or save */
    int  fx_param;      /* RATA_GRP_FX_CHOICE: parameter whose choices are listed */
    int  sel_note_cnt;  /* selected map notes (selection menu) */
    bool can_paste;     /* copied nodes are waiting (map menu) */
    bool can_copy_set;  /* one node whose settings can be copied */
    bool can_paste_set; /* copied settings fit a selected node */
    int  wire_from;     /* adding at the loose end of a wire: 1 = from an output pin, 2 = from an input pin */

    /* Active cascading path: up to 4 open levels */
    int  hov_row[4];
    int  open_sub[3];
    RECT panel_rc[4];
    int  scroll[4];      /* first row shown of a panel too long for the window */
    bool panel_vis[4];
} RataMenuState;

void rata_menu_open(RataMenuState* m, int x, int y, int client_w, int client_h, const RataAppState* st);
void rata_menu_open_dropdown(RataMenuState* m, int group, RECT anchor, int client_w, int client_h, const RataAppState* st);
void rata_menu_open_node_dropdown(RataMenuState* m, int group, int node_idx, RECT anchor, int client_w, int client_h, const RataAppState* st);
void rata_menu_open_fx_choice(RataMenuState* m, int node_idx, int param, RECT anchor, int client_w, int client_h, const RataAppState* st);
void rata_menu_open_ctx(RataMenuState* m, int group, int target_idx, int x, int y, int client_w, int client_h, const RataAppState* st);
void rata_menu_open_sel_ctx(RataMenuState* m, bool has_nodes, bool any_unmuted, int x, int y, int client_w, int client_h, const RataAppState* st);
void rata_menu_close(RataMenuState* m);
/* Submenu Replace offers for a node (its category), -1 when it has nothing to swap with */
int  rata_menu_replace_group(const RataAppState* st, int node);
/* Lays the panels out again after the caller changed the state the items depend on */
void rata_menu_relayout(RataMenuState* m, const RataAppState* st);

/* The wheel over a panel that does not fit: true when it moved it */
bool rata_menu_on_wheel(RataMenuState* m, int x, int y, int rows, const RataAppState* st);
bool rata_menu_on_move(RataMenuState* m, int x, int y, const RataAppState* st);
RataMenuResult rata_menu_on_click(RataMenuState* m, int x, int y, const RataAppState* st, bool* out_consumed);
void rata_menu_render(RataMenuState* m, RataSurface* s, const RataAppState* st, const RataTheme* th, HFONT font);

#endif
