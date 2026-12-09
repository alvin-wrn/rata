#ifndef COBJMACROS
#define COBJMACROS
#endif
#include "ui/rata_window.h"
#include "common/rata_config.h"
#include "common/rata_asio_reg.h"
#include "audio/rata_devices.h"
#include "audio/rata_enhance.h"
#include "audio/rata_audio.h"
#include "audio/rata_eq.h"
#include "audio/rata_simplify.h"
#include "audio/processors/rata_proc.h"
#include "audio/processors/rata_fxdsp.h"
#include "common/rata_fx.h"
#include "audio/rata_notesrc.h"
#include "audio/rata_midi.h"
#include "video/rata_screen.h"
#include "video/rata_export.h"
#include "video/rata_stream.h"
#include "video/rata_vfx.h"
#include "stream/rata_videnc.h"
#include "vcam/rata_vcam.h"
#include "common/rata_node.h"
#include "common/rata_text.h"
#include "common/rata_graph.h"
#include "common/rata_variant.h"
#include "common/rata_arrange.h"
#include "ui/rata_theme.h"
#include "ui/rata_draw.h"
#include "ui/rata_svg_icons.h"
#include "ui/rata_logo_data.h"
#include "ui/rata_canvas.h"
#include "ui/rata_hotkeys.h"
#include "common/rata_trigger.h"
#include "ui/rata_varpanel.h"
#include "ui/rata_analyzer.h"
#include "ui/rata_underlay.h"
#include "ui/rata_menu.h"
#include "ui/rata_notes.h"
#include "ui/rata_library.h"
#include "ui/rata_textedit.h"
#include "ui/rata_undo.h"
#include "ui/rata_diagnosis.h"
#include "ui/rata_match_view.h"
#include "ui/rata_shot.h"
#include "media/rata_avif.h"
#include "net/rata_remote.h"
#include "net/rata_files.h"
#include "video/rata_netvid.h"
#include "video/rata_media.h"
#include "ui/rata_team.h"
#include "common/rata_tables.h"
#include "common/rata_preset.h"
#include "common/rata_asio_ipc.h"

#include <windowsx.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <shellapi.h>
#include <wincodec.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wctype.h>

#define RATA_TB_H               34
#define RATA_SB_H               26
#define RATA_LEFT_W             340
#define RATA_RIGHT_MIN_W        340
#define RATA_RIGHT_MAX_W        640
#define RATA_TIMER_ANIM         1
#define RATA_TIMER_DEV_REFRESH  2
#define RATA_MSG_DEV_CHANGE     (WM_APP + 10)
#define RATA_MSG_DEV_READY      (WM_APP + 11)
#define RATA_MSG_SHOT_DONE      (WM_APP + 12)
#define RATA_MSG_SHARE          (WM_APP + 13)
#define RATA_MSG_SPACES         (WM_APP + 14)
#define RATA_MSG_REMOTE         (WM_APP + 15)
#define RATA_MSG_TRIGGER        (WM_APP + 16)

typedef enum RataModalMode {
    MODAL_NONE = 0,
    MODAL_ZOOM,
    MODAL_NEW_BUS,
    MODAL_RENAME_BUS,
    MODAL_NEW_LAYOUT,
    MODAL_RENAME_LAYOUT,
    MODAL_DSP_VAL,
    MODAL_BG_OPACITY,
    MODAL_EXPORT_NAME,
    MODAL_EXPORT_DIR,       /* the folder of another computer: it can only be written */
    MODAL_STREAM_SERVER,
    MODAL_STREAM_KEY,
    MODAL_PRESET_NAME,      /* new preset from the selection */
    MODAL_PRESET_RENAME,    /* modal_bus_idx: preset index */
    MODAL_RENAME_VARIANT,   /* modal_bus_idx: variant slot */
    MODAL_RENAME_POSITION,  /* modal_bus_idx: variant slot * RATA_VARIANT_MAX_POS + position */
    MODAL_RENAME_NODE,      /* modal_bus_idx: node */
    MODAL_NOTE,             /* the note editor (its own drawing and keys) */
    MODAL_SHARE_NAME,       /* how the workspace is called */
    MODAL_SHARE_USER,       /* modal_bus_idx: 0 to share it, 1 to join ws->join */
    MODAL_SHARE_PASS,       /* the same */
    MODAL_CONFIRM_CLOSE,    /* closing while recording or live: a question, no field */
    MODAL_SRC_TEXT          /* modal_node_idx: text source */
} RataModalMode;

typedef enum RataDspParamId {
    DSP_PARAM_GAIN_VAL = 0,
    DSP_PARAM_GAIN_MIN,
    DSP_PARAM_GAIN_MAX,
    DSP_PARAM_NORM_VAL,
    DSP_PARAM_NORM_MIN,
    DSP_PARAM_NORM_MAX,
    DSP_PARAM_AT_TRIG,
    DSP_PARAM_AT_WAIT,
    DSP_PARAM_COMP_THRESH,
    DSP_PARAM_COMP_RATIO,
    DSP_PARAM_COMP_ATT,
    DSP_PARAM_COMP_REL,
    DSP_PARAM_COMP_MAKEUP,
    DSP_PARAM_LIM_CEIL,
    DSP_PARAM_LIM_REL,
    DSP_PARAM_EQ_YMAX,
    DSP_PARAM_EQ_YMIN,
    DSP_PARAM_EQ_XMIN,
    DSP_PARAM_EQ_XMAX,
    DSP_PARAM_EQ_MIX,
    DSP_PARAM_COMP_MIX,
    DSP_PARAM_LIM_MIX,
    DSP_PARAM_VIB_MIX,
    DSP_PARAM_VIB_MIN,
    DSP_PARAM_VIB_MAX,
    DSP_PARAM_VIB_RATE,
    DSP_PARAM_VIB_TRIG,
    DSP_PARAM_VIB_WAIT,
    DSP_PARAM_VIB_DELAY,
    DSP_PARAM_SCR_W,
    DSP_PARAM_SCR_H,
    DSP_PARAM_SCR_FPS,
    DSP_PARAM_SCR_BITRATE,
    DSP_PARAM_VP_HUE,
    DSP_PARAM_VP_SAT,
    DSP_PARAM_VP_LIGHT,
    DSP_PARAM_TUNER_REF,
    DSP_PARAM_VENC_QUALITY,
    DSP_PARAM_VENC_MAX,
    DSP_PARAM_VENC_KEYINT,
    DSP_PARAM_VENC_SPEED,
    DSP_PARAM_GIF_COLORS,
    DSP_PARAM_AENC_OFFSET,
    DSP_PARAM_EXP_SPLIT_MIN,
    DSP_PARAM_EXP_SPLIT_MB,
    DSP_PARAM_STR_MIN
} RataDspParamId;

typedef struct RataEqUiBoxes {
    RECT btn;
    RECT reset;
    RECT plot;
    RECT ymax;
    RECT ymin;
    RECT xmin;
    RECT xmax;
    RECT mix_slider;
    RECT mix_val;
    RECT mode;          /* EQ: Bands | Draw */
    RECT pt_x;          /* the selected point, as numbers */
    RECT pt_y;
} RataEqUiBoxes;

typedef struct RataLayUiSlot {
    int  wire_idx;
    RECT minimap;
    RECT frame_rc;
    RECT box_rc;
    RECT corner_tl;
    RECT corner_tr;
    RECT corner_bl;
    RECT corner_br;
    RECT btn_black;
    RECT btn_hide;
    RECT btn_up;
    RECT btn_dn;
    RECT btn_reset;
    RECT btn_aspect;
    RECT btn_fit;
    RECT btn_lock_pos;
    RECT btn_lock_ar;
    RECT btn_center;
    RECT btn_left;
    RECT btn_right;
    RECT btn_top;
    RECT btn_bottom;
    RECT btn_solo;      /* bring to front, whole canvas */
    RECT btn_key;       /* its global hotkey */
    RECT btn_key_clr;
    RECT sld_opacity;   /* view opacity track */
    RECT btn_blend;
    RECT btn_filter;
} RataLayUiSlot;

/* Hit boxes of the inspector controls: cleared before every repaint, so a control that is
   not drawn for the shown node can never be clicked. */
typedef struct RataInspHits {
    RECT               r_insp_nd_mode;
    RECT               r_insp_nd_buf;
    RECT               r_insp_ch_pair[17];      /* Auto, then channels 1-2, 3-4 ... */
    struct { RECT r; int what, val; } bus_ui[48];
    int                bus_ui_cnt;
    RECT               r_insp_level[2];         /* [to app] a click forgets the clipping */
    RECT               r_insp_sr;
    RECT               r_insp_scr_rec;
    RECT               r_insp_scr_res;
    RECT               r_insp_scr_w;
    RECT               r_insp_scr_h;
    RECT               r_insp_scr_aspect;
    RECT               r_insp_scr_fit;
    RECT               r_insp_scr_fps;
    RECT               r_insp_scr_fps_lock;
    RECT               r_insp_scr_bitrate;
    RECT               r_insp_scr_cursor;
    RECT               r_insp_enh;              /* the audio enhancements of Windows */
    RECT               r_insp_scr_rot_dial;     /* Screen orientation: rotation dial */
    RECT               r_insp_scr_rot_pre[4];   /* -90 / 0 / 90 / 180 presets */
    RECT               r_insp_scr_flip_h;
    RECT               r_insp_scr_flip_v;
    RECT               r_insp_scr_orient_reset;
    RECT               r_insp_lay_fade;         /* Layout: length of the transition */
    RECT               r_insp_lay_trans;
    RECT               r_insp_lay_trans_var;
    RECT               r_insp_scr_filter;       /* Video Encoder */
    RECT               r_insp_src;              /* Screen: image file or text */
    RECT               r_insp_mk, r_insp_mk_while, r_insp_mk_off;            /* what flips the mute of a source */
    RECT               r_insp_med_file, r_insp_med_bar, r_insp_med[6];       /* a file that plays: which, its time, its buttons */
    double             med_dur;
    RECT               r_insp_src_font;         /* text source: font */
    RECT               r_insp_vc_lut;           /* Color: .cube file */
    RECT               r_insp_vc_lut_clr;
    RECT               r_insp_scr_crop_mm;
    RECT               r_insp_scr_crop_frame;
    RECT               r_insp_scr_crop_box;
    RECT               r_insp_scr_crop_tl;
    RECT               r_insp_scr_crop_tr;
    RECT               r_insp_scr_crop_bl;
    RECT               r_insp_scr_crop_br;
    RECT               r_insp_scr_crop_aspect;
    RECT               r_insp_scr_crop_lock_ar;
    RECT               r_insp_scr_crop_center;
    RECT               r_insp_scr_crop_left;
    RECT               r_insp_scr_crop_right;
    RECT               r_insp_scr_crop_top;
    RECT               r_insp_scr_crop_bottom;
    RECT               r_insp_scr_crop_reset;
    RECT               r_insp_vp_hsl_btn;
    RECT               r_insp_vp_hsl_reset;
    RECT               r_insp_vp_hue_slider;
    RECT               r_insp_vp_hue_val;
    RECT               r_insp_vp_sat_slider;
    RECT               r_insp_vp_sat_val;
    RECT               r_insp_vp_light_slider;
    RECT               r_insp_vp_light_val;
    RECT               r_insp_vp_cv_btn;
    RECT               r_insp_vp_cv_reset;
    RECT               r_insp_vp_cv_plot;
    RECT               r_insp_tuner_btn;
    RECT               r_insp_tuner_ref;
    RECT               r_insp_at_mode;
    RECT               r_insp_at_key;
    RECT               r_insp_at_scale;
    RECT               r_insp_at_piano;
    RECT               r_insp_at_piano_key[12];
    RECT               r_insp_at_midi_file;
    RECT               r_insp_at_trig_slider;
    RECT               r_insp_at_trig_val;
    RECT               r_insp_at_wait_slider;
    RECT               r_insp_at_wait_val;
    RECT               r_insp_at_midi_dev;
    RECT               r_insp_at_midi_ch;
    RECT               r_insp_at_kbd_oct_dn;
    RECT               r_insp_at_kbd_oct_up;
    RECT               r_insp_vib_btn;
    RECT               r_insp_vib_trig_btn;
    RECT               r_insp_vib_unit;
    RECT               r_insp_vib_min;
    RECT               r_insp_vib_max;
    RECT               r_insp_vib_rate_slider;
    RECT               r_insp_vib_rate_val;
    RECT               r_insp_vib_trig_slider;
    RECT               r_insp_vib_trig_val;
    RECT               r_insp_vib_wait_slider;
    RECT               r_insp_vib_wait_val;
    RECT               r_insp_vib_delay_slider;
    RECT               r_insp_vib_delay_val;
    RECT               r_insp_vib_mix_slider;
    RECT               r_insp_vib_mix_val;
    RECT               r_insp_comp_btn;
    RECT               r_insp_comp_thresh_slider;
    RECT               r_insp_comp_thresh_val;
    RECT               r_insp_comp_ratio_slider;
    RECT               r_insp_comp_ratio_val;
    RECT               r_insp_comp_att_val;
    RECT               r_insp_comp_rel_val;
    RECT               r_insp_comp_makeup_slider;
    RECT               r_insp_comp_makeup_val;
    RECT               r_insp_comp_mix_slider;
    RECT               r_insp_comp_mix_val;
    RECT               r_insp_lim_btn;
    RECT               r_insp_lim_ceil_slider;
    RECT               r_insp_lim_ceil_val;
    RECT               r_insp_lim_rel_val;
    RECT               r_insp_lim_mix_slider;
    RECT               r_insp_lim_mix_val;
    RECT               r_insp_gain_btn;
    RECT               r_insp_gain_val;
    RECT               r_insp_gain_min;
    RECT               r_insp_gain_max;
    RECT               r_insp_gain_slider;
    RECT               r_insp_norm_btn;
    RECT               r_insp_norm_val;
    RECT               r_insp_norm_min;
    RECT               r_insp_norm_max;
    RECT               r_insp_norm_slider;
    RataEqUiBoxes      eq_box;      /* EQ processor curve */
    /* Table-driven processors, indexed by parameter / curve */
    RECT               fx_on;
    RECT               fx_dyn;      /* Compressor / Limiter transfer graph */
    RECT               fx_room;     /* Reverb room designer */
    RECT               fx_val[RATA_FX_MAX_PARAMS];
    RECT               fx_min[RATA_FX_MAX_PARAMS];
    RECT               fx_max[RATA_FX_MAX_PARAMS];
    RECT               fx_slider[RATA_FX_MAX_PARAMS];
    RECT               fx_ctl[RATA_FX_MAX_PARAMS];   /* choice dropdown / toggle pill / Tap of a tempo */
    RECT               fx_tempo_all;
    RataEqUiBoxes      fx_cv[RATA_FX_MAX_CURVES];
    RECT               r_insp_proc_type;
    RECT               r_insp_vp_type;
    RECT               r_insp_venc_codec;
    RECT               r_insp_aenc_codec;
    RECT               r_insp_aenc_sr;
    RECT               r_insp_aenc_br;
    RECT               r_insp_aenc_bits;
    RECT               r_insp_aenc_dither;
    RECT               r_insp_aenc_flac;
    RECT               r_insp_venc_q;       /* quality slider: MJPEG, and constant quality of H.264 / HEVC */
    RECT               r_insp_venc_q_val;
    RECT               r_insp_venc_sub;     /* MJPEG chroma dropdown */
    RECT               r_insp_venc_color[4];
    RECT               r_insp_img_fmt[RATA_IMAGE_FORMAT_COUNT];
    RECT               r_insp_img_depth[RATA_IMAGE_DEPTH_COUNT];
    RECT               r_insp_venc_rc[RATA_VENC_RC_COUNT];
    RECT               r_insp_venc_max;
    RECT               r_insp_venc_speed;
    RECT               r_insp_venc_speed_val;
    RECT               r_insp_venc_key;
    RECT               r_insp_venc_bf;
    RECT               r_insp_venc_prof;
    RECT               r_insp_venc_engine;
    RECT               r_insp_aenc_off;
    RECT               r_insp_aenc_off_val;
    RECT               r_insp_exp_pause;
    RECT               r_insp_exp_tracks;
    RECT               r_insp_exp_split_min;
    RECT               r_insp_exp_split_mb;
    RECT               r_insp_str_dyn;
    RECT               r_insp_str_min;
    RECT               r_insp_exp_rec;
    RECT               r_insp_exp_mode;
    RECT               r_insp_exp_same;
    RECT               r_insp_exp_dir;
    RECT               r_insp_exp_open;
    RECT               r_insp_exp_mix_name;
    RECT               r_insp_exp_sec_dir[RATA_EXPORT_MAX_FILES];
    RECT               r_insp_exp_sec_name[RATA_EXPORT_MAX_FILES];
    RECT               r_insp_str_go;
    RECT               r_insp_str_vcam;
    RECT               r_insp_str_rtmp;
    RECT               r_insp_str_service;
    RECT               r_insp_str_server;
    RECT               r_insp_str_key;
    RECT               r_insp_str_install;
} RataInspHits;

typedef struct RataWinState {
    RataAppState*      app;
    RataSurface        surf;
    RataCanvasAnim     anim;
    RataMenuState      menu;
    RataDeviceWatcher* watcher;
    RataAudioEngine*   audio;

    HFONT              f_title;
    HFONT              f_reg;
    HFONT              f_sm;
    HFONT              f_bold;
    HFONT              f_xs;
    HFONT              f_note;             /* sticky notes: italic text, bold italic title, links */
    HFONT              f_note_title;
    HFONT              f_note_link;

    int                w;
    int                h;
    int                mouse_x;
    int                mouse_y;

    /* Middle-mouse map panning */
    bool               panning;
    int                pan_last_x;
    int                pan_last_y;

    /* Selection & Multi-node drag */
    bool               sel_nodes[RATA_MAX_NODES];
    bool               sel_wires[RATA_MAX_WIRES];
    bool               sel_notes[RATA_MAX_NOTES];
    RataNotesUi        notes_ui;
    /* Map note being moved (with the selection) or resized */
    int                note_drag;          /* -1 none */
    bool               note_resizing;
    float              note_drag_w0, note_drag_h0;
    float              note_start_x[RATA_MAX_NOTES];
    float              note_start_y[RATA_MAX_NOTES];
    int                param_note_node;    /* setting the param context menu was opened on */
    char               param_note_key[RATA_NOTE_KEY];
    int                replace_node;   /* node the next added node replaces (context menu Replace), -1 = none */
    int                hov_wire;
    int                hov_pin_node;
    bool               hov_pin_in;
    int                hov_pin_idx;

    bool               dragging_nodes;
    float              drag_origin_wx;
    float              drag_origin_wy;
    float              drag_start_x[RATA_MAX_NODES];
    float              drag_start_y[RATA_MAX_NODES];

    /* Pin-to-pin wiring */
    bool               wiring;
    int                wire_src_node;
    bool               wire_src_is_in;
    int                wire_src_pin;
    bool               loose;            /* a wire was let go over the empty map: the next node added takes it */
    int                hov_zone;         /* where the mouse was: 1 = plain map, 2 = inspector, 0 = anywhere else */
    double             tap_ms[8];        /* Tap of a tempo: the last taps */
    int                n_taps, tap_node;
    bool               anim_was;         /* paint_anim when the message being handled came in */
    float              wheel_rest;       /* part of a scroll step a touchpad has not filled yet */
    bool               set_clip_ok;      /* settings copied from a node (Ctrl+Shift+C) */
    RataNode           set_clip;

    /* Left-click marquee selection */
    bool               marquee;
    int                marq_x0, marq_y0, marq_x1, marq_y1;

    int                ctx_menu_x;
    int                ctx_menu_y;

    /* Modal input ("Set value...", "New Bus", "Rename Bus", "DSP Bound/Value") */
    RataModalMode      modal_mode;
    int                modal_bus_idx;
    int                modal_node_idx;
    int                modal_param_id;
    char               modal_title[64];
    char               modal_init[48];     /* the number as it was opened: left alone, nothing changes */
    int                modal_ih;           /* legacy number: its box in ih, -1 none */
    bool               modal_inline;       /* drawn in place of the number, not as a dialog */
    bool               press_insp;         /* the press being handled is on an inspector control */
    char               modal_buf[256];     /* UTF-8 copy of modal_w, read by the commits */
    wchar_t            modal_w[256];
    RataTextEdit       modal_te;
    RECT               r_modal_box;
    RECT               r_modal_input;
    RECT               r_modal_cancel;
    RECT               r_modal_ok;

    /* Docked Library (left): everything that can go on the map */
    bool               left_open;
    RataLibrary        lib;
    DWORD              last_apps_poll;
    RECT               r_bus_panel;         /* the library panel while shown */

    /* Drag-and-drop from the library onto the map */
    bool               panel_drag_pending;
    bool               panel_dragging;
    int                panel_drag_start_x;
    int                panel_drag_start_y;
    RataLibItem        panel_drag_item;

    /* Note editor (MODAL_NOTE) */
    int                note_edit;
    bool               note_new;
    wchar_t            note_buf[RATA_NOTE_TEXT];
    RataTextEdit       note_te;
    wchar_t            note_title[RATA_NOTE_TITLE];
    RataTextEdit       note_title_te;
    RataUndo           undo;
    /* Simplify Chain: what is being worked out, and what it started from */
    RataSimplify*      simplify;
    RataSimplifyChain* sim_was;
    int                sim_was_n;
    DWORD              undo_poll_ms;
    bool               undo_was_busy;
    int                note_focus;         /* 0 text, 1 title */
    bool               note_mouse_sel;     /* dragging a selection in the text */
    RECT               r_note_title;
    int                note_scroll;
    int                note_color;
    RECT               r_note_sw[RATA_NOTE_COLORS];

    /* Docked right sticky node DSP inspector (opened on double-click, closed on X) */
    int                insp_node_idx;
    int                insp_drag_slider; /* 0=none, 1=vol, 2=norm, 5=thresh, 6=ratio, 7=makeup, 8=lim_ceil, 9..12=dry/wet mix */
    int                eq_drag_kind;     /* 0 = Corrective EQ, 1 = Tonal EQ */
    int                eq_drag_pt;       /* -1 or point index */
    /* Pointer the drags follow: the mouse, or a tenth of its movement with Shift */
    float              vd_x, vd_y;
    float              vd_x0, vd_y0;     /* where it began */
    int                vd_px, vd_py;     /* last real mouse position */
    bool               vd_fine;
    bool               fx_scrubbing;     /* a number is being dragged (not just pressed) */
    int                fx_range_part;    /* range control: 0 low end, 1 high end, 2 both */
    bool               fx_seg[RATA_FX_MAX_PARAMS];   /* choice drawn as a row of buttons */
    uint8_t            cv_sel[RATA_FX_MAX_CURVES];   /* selected point of each curve + 1, 0 none */
    int                cv_sel_node;
    bool               underlay;         /* a curve shows the live spectrum: the inspector keeps repainting */
    bool               eq_draw;          /* EQ graph: the mouse draws the curve (else it moves the bands) */
    int                insp_scroll;
    int                insp_max_scroll;
    RECT               r_insp_panel;
    RECT               r_insp_content;
    RECT               r_insp_close;
    RECT               r_insp_mute;
    /* Animation-only repaint: when only an inspector meter/graph is animating, the map and
       library are untouched, so paint_window keeps them from the last frame and redraws just the
       inspector over a saved copy of the canvas behind its (translucent) panel. */
    bool               paint_anim;
    bool               paint_from_timer; /* this repaint was triggered by the animation timer */
    DWORD              last_anim_paint;
    float              paint_ms;           /* what a whole picture takes, about */
    RataShot*          shot;             /* a screenshot being written */
    wchar_t            shot_msg[96];     /* what to say when it is */
    bool               insp_bg_valid;    /* the surface keeps the canvas behind the inspector panel */
    bool               lib_cache_valid;  /* ...and the library panel; reused on timer-driven repaints */
    RataInspHits       ih;
    int                scr_crop_drag_mode; /* -1=none, 0=move, 1=TL, 2=TR, 3=BL, 4=BR */
    float              scr_crop_dx;
    float              scr_crop_dy;
    float              scr_crop_dw;
    float              scr_crop_dh;
    int                scr_crop_mx;
    int                scr_crop_my;
    RECT               scr_crop_frame;
    RataLayUiSlot      lay_ui[RATA_MAX_LAYOUT_LAYERS];
    int                lay_ui_cnt;
    int                lay_drag_wire;
    int                lay_op_wire;        /* view whose opacity is being dragged */
    int                hk_cap_wire;        /* Layout view whose hotkey is being typed (-1 none) */
    uint32_t           hk_sig;             /* what the registered hotkeys were made from */
    bool               hk_reg[RATA_MAX_WIRES];
    /* Variants */
    bool               sel_pwires[RATA_MAX_PORT_WIRES];   /* selected port wires */
    int                hov_pwire;
    int                hov_tab_node;       /* Variant node whose position tab is under the mouse */
    int                hov_tab;
    RataVarPanel       vpanel;             /* the open variant's panel (app->map_scope != 0) */
    RataVarPanelHit    vp_hov;
    uint32_t           var_sig;            /* rata_variant_signature at the last rebuild */
    int                mk_cap;             /* source whose mute key is being pressed, -1 none */
    uint32_t           mk_sig;             /* of what rata_trigger was asked for */
    WPARAM             mk_eat;             /* the key that was it: not for the window, until it is let go */
    int                vhk_cap;            /* position whose key is being typed: var * RATA_VARIANT_MAX_POS + pos, -1 none */
    uint32_t           vhk_sig;
    bool               vhk_reg[RATA_MAX_VARIANTS * RATA_VARIANT_MAX_POS];
    int                lay_drag_mode; /* 0=move, 1=TL, 2=TR, 3=BL, 4=BR */
    float              lay_drag_vx;
    float              lay_drag_vy;
    float              lay_drag_vw;
    float              lay_drag_vh;
    int                lay_drag_mx;
    int                lay_drag_my;
    RECT               lay_drag_frame;

    /* Hitboxes */
    RECT               r_tb_library;
    RECT               r_tb_freeze;    /* with analyzers on the map */
    int                hov_an;         /* the analyzer under the mouse, -1 none */
    bool               an_live, an_pics;   /* audio analyzers on the screen: painted all the time; video: per picture */
    bool               an_settle;      /* just frozen: those out of view too go to the instant */
    RECT               r_tb_min;
    RECT               r_tb_max;
    RECT               r_tb_close;
    RECT               r_sb_zoom;
    RECT               r_sb_theme;

    uint32_t*          bg_src_px;
    int                bg_src_w;
    int                bg_src_h;
    uint32_t*          bg_scaled_px;
    int                bg_scaled_w;
    int                bg_scaled_h;
    uint32_t           bg_ver;           /* changes with the pixels of the scaled picture */

    wchar_t            toast[128];
    DWORD              toast_until;
    volatile LONG      dev_enum_busy;
    LONG               dev_enum_again;     /* RATA_ENUM_*: asked for while one was running */
    RataDeviceList*    devs_pending;       /* arrived while a menu was showing the old list */
    DWORD              menu_open_ms;
    uint32_t           last_scr_pv_seq;
    bool               releasing_mouse;    /* our own ReleaseCapture: the drag ends normally */
    int                drag0_node;         /* the inspector's node and the views as the last press found them (Esc) */
    RataNode           drag0_nd;
    RataWire           drag0_wires[RATA_MAX_WIRES];
    bool               close_ok;           /* closing was confirmed */
    int                awake;              /* 0 no, 1 system, 2 system and display kept on (recording, live) */
    bool               save_fail_told;

    /* Shared workspace */
    RataShare*         share;              /* NULL: the map is only of this RATA */
    RataTeam           team;
    char               share_pass[RATA_LAN_PASS];            /* the last one this map was shared with; not kept on disk */
    RataLanSpace       join;               /* the one about to be joined */
    RataAppState*      own;                /* guest: the own map and its steps, waiting */
    RataUndo           own_undo;
    const RataNode*    share_was;          /* the nodes before what others just did */
    uint32_t           share_told;         /* rata_config_edits when the others were told */
    DWORD              share_told_ms, share_moved, share_blink;
    uint16_t           share_port[RATA_SHARE_PEOPLE];        /* where their sound and pictures go */
    bool               share_port_told[RATA_SHARE_PEOPLE], share_people;
    RataHold           hold0[4];           /* what is held here: the first ones and how many */
    int                n_hold;
    int                share_no;
    uint32_t           share_sum[RATA_MAX_NODES];            /* what was last told about each recording and stream of here */
    bool               share_looking;
    bool               share_file, share_drawn;              /* a file came; something to draw */
} RataWinState;

#define FX_DRAG_VALUE 300   /* insp_drag_slider: the number of parameter n - 300 */
#define FX_DRAG_BAND  100   /* eq_drag_kind: band n - 100 of the EQ */

static float clampf_ui(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

/* As wide as the user made it, leaving room for the map */
static int insp_width(const RataWinState* ws) {
    int w = ws->app->cfg.insp_w, room = ws->w - 360;
    if (w > room)             w = room;
    if (w > RATA_RIGHT_MAX_W) w = RATA_RIGHT_MAX_W;
    return w < RATA_RIGHT_MIN_W ? RATA_RIGHT_MIN_W : w;
}

static void release_mouse(RataWinState* ws) {
    ws->releasing_mouse = true;
    ReleaseCapture();
    ws->releasing_mouse = false;
}

static bool preset_commit_modal(RataWinState* ws);

/* Dry/Wet controls of the Audio Processor types that have one (indices match DSP_PARAM_*_MIX) */
#define RATA_INSP_MIX_N 4

static float* insp_mix_ptr(RataNode* nd, int idx) {
    if (!nd) return NULL;
    switch (idx) {
        case 0: return &nd->eq.mix;
        case 1: return &nd->comp_mix;
        case 2: return &nd->lim_mix;
        case 3: return &nd->vib_mix;
        default: return NULL;
    }
}

static void insp_mix_rects(const RataWinState* ws, int idx, RECT* out_sl, RECT* out_val) {
    RECT sl = {0}, vr = {0};
    switch (idx) {
        case 0: sl = ws->ih.eq_box.mix_slider;   vr = ws->ih.eq_box.mix_val;   break;
        case 1: sl = ws->ih.r_insp_comp_mix_slider;   vr = ws->ih.r_insp_comp_mix_val;   break;
        case 2: sl = ws->ih.r_insp_lim_mix_slider;    vr = ws->ih.r_insp_lim_mix_val;    break;
        case 3: sl = ws->ih.r_insp_vib_mix_slider;    vr = ws->ih.r_insp_vib_mix_val;    break;
        default: break;
    }
    if (out_sl)  *out_sl  = sl;
    if (out_val) *out_val = vr;
}

static const char* insp_mix_title(int idx) {
    static const char* kTitles[RATA_INSP_MIX_N] = {
        "EQ Dry/Wet (%)",
        "Compressor Dry/Wet (%)", "Limiter Dry/Wet (%)", "Vibrato Dry/Wet (%)"
    };
    return (idx >= 0 && idx < RATA_INSP_MIX_N) ? kTitles[idx] : "Dry/Wet (%)";
}
/* UTF-8 -> wide for labels (four rotating buffers: several may be used in one call) */
static const wchar_t* wtxt(const char* s) {
    static wchar_t buf[4][96];
    static int k = 0;
    k = (k + 1) & 3;
    buf[k][0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, s ? s : "", -1, buf[k], 96);
    return buf[k];
}
static void free_bg_images(RataWinState* ws) {
    if (!ws) return;
    free(ws->bg_src_px);    ws->bg_src_px = NULL;
    free(ws->bg_scaled_px); ws->bg_scaled_px = NULL;
    ws->bg_src_w = ws->bg_src_h = 0;
    ws->bg_scaled_w = ws->bg_scaled_h = 0;
}

static bool load_bg_image_file(RataWinState* ws, const wchar_t* path) {
    if (!ws) return false;
    free_bg_images(ws);
    if (!path || !path[0]) return false;

    HRESULT hr_co = CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    IWICImagingFactory* fac = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IWICImagingFactory, (void**)&fac);
    if (FAILED(hr) || !fac) {
        if (SUCCEEDED(hr_co)) CoUninitialize();
        return false;
    }

    bool ok = false;
    IWICBitmapDecoder* dec = NULL;
    if (SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(fac, path, NULL, GENERIC_READ,
                                                              WICDecodeMetadataCacheOnDemand, &dec)) && dec) {
        IWICBitmapFrameDecode* frame = NULL;
        if (SUCCEEDED(IWICBitmapDecoder_GetFrame(dec, 0, &frame)) && frame) {
            IWICFormatConverter* conv = NULL;
            if (SUCCEEDED(IWICImagingFactory_CreateFormatConverter(fac, &conv)) && conv) {
                if (SUCCEEDED(IWICFormatConverter_Initialize(conv, (IWICBitmapSource*)frame,
                                                             &GUID_WICPixelFormat32bppBGRA,
                                                             WICBitmapDitherTypeNone, NULL, 0.0,
                                                             WICBitmapPaletteTypeCustom))) {
                    UINT iw = 0, ih = 0;
                    if (SUCCEEDED(IWICFormatConverter_GetSize(conv, &iw, &ih)) && iw > 0 && ih > 0 && iw <= 8192 && ih <= 8192) {
                        uint32_t* buf = (uint32_t*)malloc((size_t)iw * (size_t)ih * sizeof(uint32_t));
                        if (buf) {
                            UINT stride = iw * 4u;
                            UINT bytes  = stride * ih;
                            if (SUCCEEDED(IWICFormatConverter_CopyPixels(conv, NULL, stride, bytes, (BYTE*)buf))) {
                                ws->bg_src_px = buf;
                                ws->bg_src_w  = (int)iw;
                                ws->bg_src_h  = (int)ih;
                                ok = true;
                            } else {
                                free(buf);
                            }
                        }
                    }
                }
                IWICFormatConverter_Release(conv);
            }
            IWICBitmapFrameDecode_Release(frame);
        }
        IWICBitmapDecoder_Release(dec);
    }
    IWICImagingFactory_Release(fac);
    if (SUCCEEDED(hr_co)) CoUninitialize();
    return ok;
}

/* Device lists are always read on a worker: a slow driver never stops the window */
#define RATA_ENUM_SOURCES 1   /* open apps, windows, screens, cameras */
#define RATA_ENUM_ALL     2   /* and the audio devices */

typedef struct DevEnumJob { HWND hwnd; LONG what; } DevEnumJob;

static DWORD WINAPI dev_enum_worker_proc(LPVOID param) {
    DevEnumJob job = *(DevEnumJob*)param;
    free(param);
    RataDeviceList* dl = (RataDeviceList*)calloc(1, sizeof(RataDeviceList));
    if (dl) {
        if (job.what == RATA_ENUM_ALL) rata_devices_enum(dl);
        else                           rata_devices_enum_apps(dl);   /* reads the screens too */
    }
    /* Without a list too: the window has to know this one is over */
    if (!PostMessageW(job.hwnd, RATA_MSG_DEV_READY, (WPARAM)job.what, (LPARAM)dl)) free(dl);
    return 0;
}

static void start_async_dev_enum(HWND hwnd, RataWinState* ws, LONG what) {
    if (!hwnd || !ws) return;
    if (InterlockedCompareExchange(&ws->dev_enum_busy, 1, 0) != 0) {
        /* A device may come after the running one looked: once more when it is done */
        if (what > ws->dev_enum_again) ws->dev_enum_again = what;
        return;
    }
    DevEnumJob* job = (DevEnumJob*)malloc(sizeof(DevEnumJob));
    HANDLE th = NULL;
    if (job) {
        job->hwnd = hwnd;
        job->what = what;
        th = CreateThread(NULL, 0, dev_enum_worker_proc, job, 0, NULL);
    }
    if (th) {
        CloseHandle(th);
    } else {
        free(job);
        InterlockedExchange(&ws->dev_enum_busy, 0);
    }
}

/* A finished list into the state; true when something in it changed */
static bool take_device_list(RataWinState* ws, RataDeviceList* dl) {
    RataDeviceList* d = &ws->app->devs;
    if (memcmp(d, dl, sizeof(*d)) == 0) return false;
    memcpy(d, dl, sizeof(*d));
    return true;
}

static void ensure_bg_cover_cache(RataWinState* ws, int vw, int vh) {
    if (!ws || !ws->bg_src_px || ws->bg_src_w <= 0 || ws->bg_src_h <= 0 || vw <= 0 || vh <= 0) return;
    if (ws->bg_scaled_px && ws->bg_scaled_w == vw && ws->bg_scaled_h == vh) return;
    ws->bg_ver++;

    uint32_t* out = (uint32_t*)realloc(ws->bg_scaled_px, (size_t)vw * (size_t)vh * sizeof(uint32_t));
    if (!out) return;
    ws->bg_scaled_px = out;
    ws->bg_scaled_w  = vw;
    ws->bg_scaled_h  = vh;

    int* x0_lut = (int*)malloc((size_t)vw * sizeof(int));
    int* x1_lut = (int*)malloc((size_t)vw * sizeof(int));
    int* tx_lut = (int*)malloc((size_t)vw * sizeof(int));
    if (!x0_lut || !x1_lut || !tx_lut) {
        free(x0_lut); free(x1_lut); free(tx_lut);
        return;
    }

    int sw = ws->bg_src_w, sh = ws->bg_src_h;
    float sc_x = (float)vw / (float)sw;
    float sc_y = (float)vh / (float)sh;
    float sc   = (sc_x > sc_y) ? sc_x : sc_y;
    float inv_sc = 1.0f / sc;
    float ox = 0.5f * ((float)sw - (float)vw * inv_sc);
    float oy = 0.5f * ((float)sh - (float)vh * inv_sc);

    for (int x = 0; x < vw; ++x) {
        float fx = ox + ((float)x + 0.5f) * inv_sc - 0.5f;
        int ix0 = (int)floorf(fx);
        int ix1 = ix0 + 1;
        int itx = (int)((fx - (float)ix0) * 256.0f + 0.5f);
        if (ix0 < 0)   { ix0 = 0; itx = 0; }
        if (ix1 >= sw) { ix1 = sw - 1; }
        if (ix0 >= sw) { ix0 = sw - 1; itx = 0; }
        if (itx < 0) itx = 0;
        if (itx > 256) itx = 256;
        x0_lut[x] = ix0;
        x1_lut[x] = ix1;
        tx_lut[x] = itx;
    }

    const uint32_t* src = ws->bg_src_px;
    for (int y = 0; y < vh; ++y) {
        float fy = oy + ((float)y + 0.5f) * inv_sc - 0.5f;
        int y0 = (int)floorf(fy);
        int y1 = y0 + 1;
        int ity = (int)((fy - (float)y0) * 256.0f + 0.5f);
        if (y0 < 0)   { y0 = 0; ity = 0; }
        if (y1 >= sh) { y1 = sh - 1; }
        if (y0 >= sh) { y0 = sh - 1; ity = 0; }
        if (ity < 0) ity = 0;
        if (ity > 256) ity = 256;
        int inv_ty = 256 - ity;

        const uint32_t* r0 = &src[y0 * sw];
        const uint32_t* r1 = &src[y1 * sw];
        uint32_t* dst = &out[y * vw];

        for (int x = 0; x < vw; ++x) {
            int ix0 = x0_lut[x], ix1 = x1_lut[x];
            int itx = tx_lut[x], inv_tx = 256 - itx;
            uint32_t w00 = (uint32_t)(inv_tx * inv_ty);
            uint32_t w10 = (uint32_t)(itx    * inv_ty);
            uint32_t w01 = (uint32_t)(inv_tx * ity);
            uint32_t w11 = (uint32_t)(itx    * ity);

            uint32_t p00 = r0[ix0], p10 = r0[ix1];
            uint32_t p01 = r1[ix0], p11 = r1[ix1];

            uint32_t ca = (w00 * ((p00 >> 24) & 0xFFu) + w10 * ((p10 >> 24) & 0xFFu) +
                           w01 * ((p01 >> 24) & 0xFFu) + w11 * ((p11 >> 24) & 0xFFu) + 32768u) >> 16;
            uint32_t cr = (w00 * ((p00 >> 16) & 0xFFu) + w10 * ((p10 >> 16) & 0xFFu) +
                           w01 * ((p01 >> 16) & 0xFFu) + w11 * ((p11 >> 16) & 0xFFu) + 32768u) >> 16;
            uint32_t cg = (w00 * ((p00 >> 8)  & 0xFFu) + w10 * ((p10 >> 8)  & 0xFFu) +
                           w01 * ((p01 >> 8)  & 0xFFu) + w11 * ((p11 >> 8)  & 0xFFu) + 32768u) >> 16;
            uint32_t cb = (w00 * ( p00        & 0xFFu) + w10 * ( p10        & 0xFFu) +
                           w01 * ( p01        & 0xFFu) + w11 * ( p11        & 0xFFu) + 32768u) >> 16;
            dst[x] = (ca << 24) | (cr << 16) | (cg << 8) | cb;
        }
    }
    free(x0_lut); free(x1_lut); free(tx_lut);
}

static void set_toast(RataWinState* ws, const wchar_t* msg, DWORD ms) {
    if (!ws || !msg) return;
    wcsncpy(ws->toast, msg, 127);
    ws->toast[127] = L'\0';
    ws->toast_until = GetTickCount() + ms;
}

static int get_active_insp_node(const RataWinState* ws) {
    if (!ws || !ws->app) return -1;
    int idx = ws->insp_node_idx;
    if (idx < 0 || idx >= RATA_MAX_NODES || !ws->app->nodes[idx].used) return -1;
    if (rata_variant_is_special(ws->app->nodes[idx].kind)) return -1;   /* no settings: double-click opens it */
    return idx;
}

/* The whole map area between the title and status bars */
static RECT get_base_vp(const RataWinState* ws) {
    int bottom = ws->h - RATA_SB_H;
    if (bottom < RATA_TB_H) bottom = RATA_TB_H;
    return (RECT){ 0, RATA_TB_H, ws->w, bottom };
}

/* The map being worked on: the main map, or the inside of the open variant in its panel */
static RECT get_canvas_vp(const RataWinState* ws) {
    if (ws->app && ws->app->map_scope && ws->vpanel.map.right > ws->vpanel.map.left) return ws->vpanel.map;
    return get_base_vp(ws);
}

static RECT norm_rect(int x0, int y0, int x1, int y1) {
    return (RECT){
        (x0 < x1) ? x0 : x1,
        (y0 < y1) ? y0 : y1,
        (x0 > x1) ? x0 : x1,
        (y0 > y1) ? y0 : y1
    };
}

static void save_window_placement(HWND hwnd, RataAppState* st) {
    if (!hwnd || !st) return;
    WINDOWPLACEMENT wp;
    memset(&wp, 0, sizeof(wp));
    wp.length = sizeof(wp);
    if (GetWindowPlacement(hwnd, &wp)) {
        st->cfg.win_max = (wp.showCmd == SW_SHOWMAXIMIZED);
        st->cfg.win_x   = wp.rcNormalPosition.left;
        st->cfg.win_y   = wp.rcNormalPosition.top;
        st->cfg.win_w   = wp.rcNormalPosition.right  - wp.rcNormalPosition.left;
        st->cfg.win_h   = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
        st->cfg.win_pos_valid = true;
    }
    rata_config_clamp(&st->cfg);
    rata_config_save(st);
}

static void delete_node_and_wires(RataWinState* ws, int node_idx) {
    if (!ws || node_idx < 0 || node_idx >= RATA_MAX_NODES) return;
    RataAppState* st = ws->app;
    if (st->nodes[node_idx].kind == RATA_NODE_EXPORT) {
        rata_export_stop(node_idx);   /* files are finalized in the background */
    }
    if (st->nodes[node_idx].kind == RATA_NODE_STREAM) rata_stream_stop(node_idx);
    st->nodes[node_idx].used = false;
    ws->sel_nodes[node_idx]  = false;
    if (ws->insp_node_idx == node_idx) {
        ws->insp_node_idx = -1;
        rata_screen_preview_sync(-1, NULL);
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        if (st->wires[w].used && (st->wires[w].src_node == node_idx || st->wires[w].dst_node == node_idx)) {
            st->wires[w].used = false;
            ws->sel_wires[w]  = false;
        }
    }
    /* Its node and setting notes go with it */
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (nt->used && nt->kind != RATA_NOTE_MAP && nt->node == node_idx) {
            nt->used = false;
            ws->sel_notes[n] = false;
        }
    }
    if (ws->notes_ui.open_node == node_idx)       ws->notes_ui.open_node = -1;
    if (ws->notes_ui.open_param_node == node_idx) ws->notes_ui.open_param_node = -1;
}

/* Right before a node with inputs and outputs is deleted (its wires go here), what came into its input pin k goes on to
   where its output pin k went: A -> B -> C becomes A -> C. Port wires of variants count as
   ends too (a port -> B -> C becomes port -> C). Joins the rules refuse are left out. */
static int add_wire_copy(RataAppState* st, const RataWire* w);

typedef struct BridgeEnd {
    int      node, pin;        /* the other end (a Variant / Variant In / Out pin for a port wire) */
    int      bpin;             /* the pin of the deleted node */
    bool     muted;
    RataWire props;            /* outgoing ends: the settings the joined wire keeps */
} BridgeEnd;

static bool is_sidechain_pin(const RataAppState* st, int node, int in_pin) {
    return in_pin == 2 && node >= 0 && node < RATA_MAX_NODES && rata_node_has_sidechain(&st->nodes[node]);
}

static void bridge_node(RataAppState* st, int b) {
    int nin = 0, nout = 0;
    rata_graph_pin_counts(st, b, &nin, &nout);
    if (nin <= 0 || nout <= 0) return;
    static BridgeEnd ins[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES], outs[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES];
    int ni = 0, no = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived) continue;
        if (wr->dst_node == b && wr->src_node != b) {
            if (is_sidechain_pin(st, b, wr->dst_pin)) continue;   /* never heard: nothing to join */
            BridgeEnd e = { wr->src_node, wr->src_pin, wr->dst_pin, wr->muted, *wr };
            ins[ni++] = e;
        } else if (wr->src_node == b && wr->dst_node != b) {
            BridgeEnd e = { wr->dst_node, wr->dst_pin, wr->src_pin, wr->muted, *wr };
            outs[no++] = e;
        }
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        int sn, sp, dn, dp;
        if (st->pwires[i].parked || !rata_variant_pwire_ends(st, i, &sn, &sp, &dn, &dp)) continue;
        const RataWire* pr = &st->pwires[i].props;
        if (dn == b && sn != b && is_sidechain_pin(st, b, dp)) continue;
        if (dn == b && sn != b) { BridgeEnd e = { sn, sp, dp, pr->muted, *pr }; ins[ni++] = e; }
        else if (sn == b && dn != b) { BridgeEnd e = { dn, dp, sp, pr->muted, *pr }; outs[no++] = e; }
        else continue;
        st->pwires[i].used = false;
    }
    /* Its own wires go first: an input that takes a single one (pictures) has to be free for the new one */
    for (int w = 0; w < rata_top.wires; ++w) if (st->wires[w].used && (st->wires[w].src_node == b || st->wires[w].dst_node == b)) st->wires[w].used = false;
    for (int i = 0; i < ni; ++i) {
        int k = ins[i].bpin % nout;
        for (int o = 0; o < no; ++o) {
            if (outs[o].bpin != k) continue;
            const BridgeEnd* a = &ins[i];
            const BridgeEnd* c = &outs[o];
            bool a_port = rata_variant_is_special(st->nodes[a->node].kind);
            bool c_port = rata_variant_is_special(st->nodes[c->node].kind);
            if (!a_port && !c_port) {
                RataWire nw = c->props;
                nw.src_node = a->node;
                nw.src_pin  = a->pin;
                nw.dst_node = c->node;
                nw.dst_pin  = c->pin;
                nw.muted    = a->muted || c->muted;
                add_wire_copy(st, &nw);
            } else {
                rata_variant_connect_pins(st, a->node, a->pin, c->node, c->pin, NULL);
            }
        }
    }
}

/* The node is becoming one without a Sidechain input: its wires there go */
static void drop_sidechain(RataWinState* ws, int node) {
    RataAppState* st = ws->app;
    int n = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used || wr->dst_node != node || wr->dst_pin != 2) continue;
        if (!wr->derived) n++;
        wr->used = false;
        ws->sel_wires[w] = false;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire* p = &st->pwires[i];
        bool node_in = p->inner ? (p->side == 0) : (p->side == 1);
        if (!p->used || p->node != node || !node_in || p->node_pin != 2) continue;
        p->used = false;
        ws->sel_pwires[i] = false;
        n++;
    }
    if (n) set_toast(ws, L"This processor has no Sidechain input: its wires there were removed", 2600);
}

/* Something goes into a selected node and out of it again: deleting it can join what it leaves apart */
static bool selection_joins(const RataWinState* ws) {
    const RataAppState* st = ws->app;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !ws->sel_nodes[i] || rata_variant_is_special(st->nodes[i].kind)) continue;
        bool in = false, out = false;
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* wr = &st->wires[w];   /* the ones made from port wires count too */
            if (!wr->used) continue;
            if (wr->dst_node == i && !is_sidechain_pin(st, i, wr->dst_pin)) in = true;
            if (wr->src_node == i) out = true;
        }
        for (int k = 0; k < rata_top.pwires; ++k) {
            int sn, sp, dn, dp;
            if (!st->pwires[k].used || st->pwires[k].parked || !rata_variant_pwire_ends(st, k, &sn, &sp, &dn, &dp)) continue;
            if (dn == i && !is_sidechain_pin(st, i, dp)) in = true;
            if (sn == i) out = true;
        }
        if (in && out) return true;
    }
    return false;
}

/* Deletes the selected nodes (join: their wires joined across, see bridge_node), the selected wires
   that touch none of them and the selected map notes. A selected Variant node dissolves its
   variant; Variant In / Out stay (they belong to the variant). */
/* Out of what is about to be deleted: the own Group Voice, which is only hidden, and what someone else is holding */
static void delete_spare(RataWinState* ws) {
    for (int i = 0; ws->share && i < rata_top.nodes; ++i) {
        if (!ws->sel_nodes[i] || !ws->app->nodes[i].used) continue;
        const int who = rata_share_held(ws->share, i, 0u, true);
        if (ws->app->nodes[i].kind == RATA_NODE_VOICE) {
            ws->app->nodes[i].hidden = true;
            set_toast(ws, L"Hidden. The map's menu, Shared Workspace, brings it back", 3000);
        } else if (who >= 0) {
            set_toast(ws, L"What someone else is changing stays", 2400);
        } else continue;
        ws->sel_nodes[i] = false;
    }
}

static void delete_selection(RataWinState* ws, bool join) {
    RataAppState* st = ws->app;
    delete_spare(ws);
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (ws->sel_pwires[i] && st->pwires[i].used) st->pwires[i].used = false;
    }
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    rata_variant_rebuild(st);
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived || !ws->sel_wires[w]) continue;
        bool touches = (st->nodes[wr->src_node].used && ws->sel_nodes[wr->src_node]) ||
                       (st->nodes[wr->dst_node].used && ws->sel_nodes[wr->dst_node]);
        if (touches) continue;   /* goes with its node, joined across */
        wr->used = false;
        ws->sel_wires[w] = false;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !ws->sel_nodes[i]) continue;
        RataNodeKind k = st->nodes[i].kind;
        if (k == RATA_NODE_VARIANT) { rata_variant_dissolve(st, (int)st->nodes[i].var_ref - 1); continue; }
        if (k == RATA_NODE_VAR_IN || k == RATA_NODE_VAR_OUT) continue;
        if (join) bridge_node(st, i);
        delete_node_and_wires(ws, i);
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        if (st->notes[n].used && ws->sel_notes[n]) {
            st->notes[n].used = false;
            ws->sel_notes[n]  = false;
        }
    }
    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    rata_variant_rebuild(st);
}
/* The registered cameras of the Stream nodes about to be deleted (`single`, or the
   selection when -1) are unregistered first, with one UAC prompt; if Windows declines,
   nothing is deleted, like a registered ASIO bus */
static bool release_cameras(HWND hwnd, RataWinState* ws, int single) {
    RataAppState* st = ws->app;
    int nodes[64], n = 0;
    for (int i = 0; i < rata_top.nodes && n < 64; ++i) {
        const RataNode* nd = &st->nodes[i];
        bool pick = (single >= 0) ? (i == single) : ws->sel_nodes[i];
        if (!pick || !nd->used || nd->kind != RATA_NODE_STREAM || nd->str_cam_reg == RATA_VCAM_UNREGISTERED) continue;
        if (!rata_share_mine(nd->owner)) {
            set_toast(ws, L"Its camera is registered on another computer: it has to be unregistered there first", 3200);
            return false;
        }
        nodes[n++] = i;
    }
    if (n == 0) return true;
    for (int i = 0; i < n; ++i) rata_stream_stop(nodes[i]);   /* the camera leaves Windows first */
    if (rata_stream_cam_register(hwnd, st, nodes, n, true)) return true;
    set_toast(ws, n == 1 ? L"The camera could not be unregistered: the Stream node was kept"
                         : L"The cameras could not be unregistered: nothing was deleted", 2600);
    return false;
}

static bool pick_folder_dialog(HWND owner, wchar_t* out, size_t cap) {
    if (!out || cap == 0) return false;
    IFileOpenDialog* pfd = NULL;
    HRESULT hr = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
                                  &IID_IFileOpenDialog, (void**)&pfd);
    if (FAILED(hr) || !pfd) return false;

    DWORD opts = 0;
    if (SUCCEEDED(IFileOpenDialog_GetOptions(pfd, &opts))) {
        IFileOpenDialog_SetOptions(pfd, opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    }
    IFileOpenDialog_SetTitle(pfd, L"Select export folder");
    bool ok = false;
    if (SUCCEEDED(IFileOpenDialog_Show(pfd, owner))) {
        IShellItem* psi = NULL;
        if (SUCCEEDED(IFileOpenDialog_GetResult(pfd, &psi)) && psi) {
            LPWSTR path = NULL;
            if (SUCCEEDED(IShellItem_GetDisplayName(psi, SIGDN_FILESYSPATH, &path)) && path) {
                wcsncpy(out, path, cap - 1);
                out[cap - 1] = L'\0';
                CoTaskMemFree(path);
                ok = (out[0] != L'\0');
            }
            IShellItem_Release(psi);
        }
    }
    IFileOpenDialog_Release(pfd);
    return ok;
}

/* Wires of channels the bus has no more. Returns how many went. */
static int prune_bus_wires(RataAppState* st, const RataBus* b) {
    int n = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        const RataNode *sn = &st->nodes[wr->src_node], *dn = &st->nodes[wr->dst_node];
        if ((sn->kind == RATA_NODE_BUS && sn->bus_id == b->id && wr->src_pin >= b->ch_from) ||
            (dn->kind == RATA_NODE_BUS && dn->bus_id == b->id && wr->dst_pin >= b->ch_to)) {
            wr->used = false;
            n++;
        }
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire* p = &st->pwires[i];
        if (!p->used || p->node < 0 || p->node >= RATA_MAX_NODES || st->nodes[p->node].kind != RATA_NODE_BUS || st->nodes[p->node].bus_id != b->id) continue;
        bool node_in = p->inner ? (p->side == 0) : (p->side == 1);
        if (p->node_pin >= (node_in ? b->ch_to : b->ch_from)) { p->used = false; n++; }
    }
    return n;
}

static float get_screen_crop_norm_ar(const RataNode* nd) {
    if (!nd || nd->scr_crop_aspect == RATA_ASP_FREE) return 0.0f;
    RataNode full_nd = *nd;
    full_nd.scr_crop_w = 1.0f;
    full_nd.scr_crop_h = 1.0f;
    float sar = rata_screen_get_aspect_float(&full_nd, RATA_ASP_SOURCE);
    float tar = rata_screen_get_aspect_float(&full_nd, nd->scr_crop_aspect);
    if (sar <= 0.05f || tar <= 0.05f) return 0.0f;
    float norm_ar = tar / sar;
    if (norm_ar < 0.05f) norm_ar = 0.05f;
    return norm_ar;
}

static void apply_screen_crop_aspect(RataNode* nd) {
    float norm_ar = get_screen_crop_norm_ar(nd);
    if (norm_ar <= 0.01f) return;

    float cx = nd->scr_crop_x + 0.5f * nd->scr_crop_w;
    float cy = nd->scr_crop_y + 0.5f * nd->scr_crop_h;
    float nw = (nd->scr_crop_w >= 0.05f) ? nd->scr_crop_w : 0.05f;
    float nh = nw / norm_ar;
    if (nh > 1.0f) { nh = 1.0f; nw = nh * norm_ar; }
    if (nw > 1.0f) { nw = 1.0f; nh = nw / norm_ar; }
    if (nw < 0.05f) { nw = 0.05f; nh = nw / norm_ar; }
    if (nh < 0.05f) { nh = 0.05f; nw = nh * norm_ar; }
    if (nw > 1.0f) nw = 1.0f;
    if (nh > 1.0f) nh = 1.0f;

    float nx = cx - 0.5f * nw;
    float ny = cy - 0.5f * nh;
    if (nx < 0.0f) nx = 0.0f;
    if (ny < 0.0f) ny = 0.0f;
    if (nx + nw > 1.0f) nx = 1.0f - nw;
    if (ny + nh > 1.0f) ny = 1.0f - nh;
    nd->scr_crop_x = nx;
    nd->scr_crop_y = ny;
    nd->scr_crop_w = nw;
    nd->scr_crop_h = nh;
}

static void apply_wire_container_aspect(RataAppState* st, int wire_idx) {
    if (!st || wire_idx < 0 || wire_idx >= RATA_MAX_WIRES) return;
    RataWire* wr = &st->wires[wire_idx];
    if (!wr->used || wr->vid_aspect == RATA_ASP_FREE) return;
    if (wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES ||
        wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) return;
    const RataNode* src_nd = &st->nodes[wr->src_node];
    const RataNode* lay_nd = &st->nodes[wr->dst_node];
    if (!src_nd->used || !lay_nd->used) return;

    uint32_t rw = 1920u, rh = 1080u;
    rata_screen_resolve_dims(lay_nd, &rw, &rh);
    float tar = rata_screen_get_aspect_float(src_nd, wr->vid_aspect);
    if (tar <= 0.05f || rw < 2u || rh < 2u) return;

    /* Normalized canvas box ratio so pixel container (vid_w*rw)/(vid_h*rh) equals tar */
    float norm_ar = tar * ((float)rh / (float)rw);
    if (norm_ar < 0.05f) norm_ar = 0.05f;

    float cx = wr->vid_x + 0.5f * wr->vid_w;
    float cy = wr->vid_y + 0.5f * wr->vid_h;
    float nw = (wr->vid_w >= 0.08f) ? wr->vid_w : 0.08f;
    float nh = nw / norm_ar;
    if (nh > 1.0f && wr->vid_h <= 1.01f) {
        nh = (wr->vid_h >= 0.08f) ? wr->vid_h : 1.0f;
        if (nh > 1.0f) nh = 1.0f;
        nw = nh * norm_ar;
    }
    if (nw > 1.0f && wr->vid_w <= 1.01f) {
        nw = 1.0f;
        nh = nw / norm_ar;
    }
    if (nw < 0.08f) { nw = 0.08f; nh = nw / norm_ar; }
    if (nh < 0.08f) { nh = 0.08f; nw = nh * norm_ar; }
    wr->vid_w = nw;
    wr->vid_h = nh;
    wr->vid_x = cx - 0.5f * nw;
    wr->vid_y = cy - 0.5f * nh;
}

static void sync_screen_node_preview_and_layouts(RataAppState* st, int screen_node_idx) {
    if (!st) return;
    if (screen_node_idx >= 0) {
        for (int w = 0; w < rata_top.wires; ++w) {
            RataWire* wr = &st->wires[w];
            if (!wr->used || wr->src_node != screen_node_idx) continue;
            if (wr->dst_node >= 0 && wr->dst_node < RATA_MAX_NODES &&
                st->nodes[wr->dst_node].used && st->nodes[wr->dst_node].kind == RATA_NODE_LAYOUT &&
                wr->dst_pin == 0 && wr->vid_aspect == RATA_ASP_SOURCE) {
                apply_wire_container_aspect(st, w);
            }
        }
        rata_screen_preview_sync(screen_node_idx, st);
    }
    rata_export_update_live(st);
}

/* True while the node takes part in a running recording: an Export node recording, or an
   encoder wired into one. Settings that change the file format are locked meanwhile. */
static bool node_is_recording(const RataAppState* st, int node_idx) {
    if (!st || node_idx < 0 || node_idx >= RATA_MAX_NODES || !st->nodes[node_idx].used) return false;
    const RataNode* nd = &st->nodes[node_idx];
    if (nd->kind == RATA_NODE_EXPORT) return rata_export_is_recording(node_idx);
    if (nd->kind == RATA_NODE_STREAM) return rata_stream_is_live(node_idx);
    if (!rata_node_is_encoder(nd->kind)) return false;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (wr->used && wr->src_node == node_idx &&
            (rata_export_is_recording(wr->dst_node) || rata_stream_is_live(wr->dst_node))) return true;
    }
    return false;
}

/* A video node's settings changed: refresh the preview and running encoders */
static void refresh_video_node(RataAppState* st, int node_idx) {
    rata_screen_preview_sync(node_idx, st);
    rata_export_update_live(st);
}
/* "base", or "base 2", "base 3"... so new nodes of one kind are told apart */
static void unique_node_name(const RataAppState* st, const char* base, char* out, size_t cap) {
    snprintf(out, cap, "%s", base);
    for (int k = 2; k < 1000; ++k) {
        bool taken = false;
        for (int i = 0; i < rata_top.nodes && !taken; ++i) {
            /* `out` may be a node's own name (a type change renames in place): not a clash */
            taken = st->nodes[i].used && st->nodes[i].name != out && strcmp(st->nodes[i].name, out) == 0;
        }
        if (!taken) return;
        /* The number always fits: a long name gives up its end, between two characters */
        char num[16];
        int  nl = snprintf(num, sizeof(num), " %d", k);
        size_t keep = strlen(base);
        if (cap <= (size_t)nl + 1) return;
        if (keep > cap - 1 - (size_t)nl) {
            keep = cap - 1 - (size_t)nl;
            while (keep > 0 && ((unsigned char)base[keep] & 0xC0) == 0x80) keep--;
        }
        memcpy(out, base, keep);
        memcpy(out + keep, num, (size_t)nl + 1);
    }
}

/* ---- Graph editing: Replace, Insert, Align ------------------------------------------------- */

/* Adds a copy of a wire (mute flag and Layout placement included).
   Returns 1 when added, 2 when that wire already exists, 0 when not allowed or no room. */
static int add_wire_copy(RataAppState* st, const RataWire* w) {
    for (int i = 0; i < rata_top.wires; ++i) {
        const RataWire* e = &st->wires[i];
        if (e->used && e->src_node == w->src_node && e->src_pin == w->src_pin &&
            e->dst_node == w->dst_node && e->dst_pin == w->dst_pin) return 2;
    }
    if (!rata_graph_can_connect(st, w->src_node, w->src_pin, w->dst_node, w->dst_pin)) return 0;
    int i = rata_take_wire_slot(st);
    if (i < 0) return 0;
    st->wires[i]          = *w;
    st->wires[i].used     = true;
    st->wires[i].parked   = false;
    st->wires[i].derived  = false;
    st->wires[i].pw_owner = -1;
    st->wires[i].variant  = st->nodes[w->src_node].variant;
    st->wires[i].vpos     = st->nodes[w->src_node].vpos;
    return 1;
}

/* Media of a wire a processor can be inserted on: audio or video signal wires, not the
   encoder -> Export ones. RATA_MEDIA_NONE otherwise. */
static RataMedia wire_insert_media(const RataAppState* st, int w) {
    const RataWire* wr = &st->wires[w];
    if (!wr->used || wr->src_node < 0 || wr->src_node >= RATA_MAX_NODES ||
        wr->dst_node < 0 || wr->dst_node >= RATA_MAX_NODES) return RATA_MEDIA_NONE;
    if (rata_node_is_encoder(st->nodes[wr->src_node].kind) || rata_node_is_export(st->nodes[wr->dst_node].kind)) {
        return RATA_MEDIA_NONE;
    }
    return rata_graph_pin_media(st, wr->src_node, false, wr->src_pin);
}

/* A port wire takes a processor like a wire: its media, none toward an export or from an encoder */
static RataMedia pwire_insert_media(const RataAppState* st, int pw) {
    int sn, sp, dn, dp;
    if (pw < 0 || pw >= RATA_MAX_PORT_WIRES || !st->pwires[pw].used || !rata_variant_pwire_ends(st, pw, &sn, &sp, &dn, &dp)) {
        return RATA_MEDIA_NONE;
    }
    if (rata_node_is_encoder(st->nodes[sn].kind) || rata_node_is_export(st->nodes[dn].kind)) return RATA_MEDIA_NONE;
    return rata_variant_port_media(st->pwires[pw].port_pin);
}

/* Common insert media of the selected wires; 0 when none are selected, media are mixed or
   one of them cannot take a processor */
static int sel_insert_media(const RataWinState* ws) {
    int media = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        if (!ws->app->wires[w].used || !ws->sel_wires[w]) continue;
        RataMedia m = wire_insert_media(ws->app, w);
        if (m == RATA_MEDIA_NONE || (media != 0 && (int)m != media)) return 0;
        media = (int)m;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (!ws->sel_pwires[i] || !ws->app->pwires[i].used) continue;
        RataMedia m = pwire_insert_media(ws->app, i);
        if (m == RATA_MEDIA_NONE || (media != 0 && (int)m != media)) return 0;
        media = (int)m;
    }
    return media;
}

/* Replace: the new node takes the place and the outside wires of the old ones (one node, or
   every node of a selection: they all become this single node), then the old ones go.
   Wires between the old nodes go with them. Pins map by index (wrapping when the new node
   has fewer); wires the new node cannot take are dropped and reported. */
static void replace_nodes_with(RataWinState* ws, const bool* olds, int new_idx) {
    RataAppState* st = ws->app;
    RataNode* nn = &st->nodes[new_idx];
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    int n_old = 0, n_muted = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!olds[i] || i == new_idx || !st->nodes[i].used) continue;
        const RataNode* on = &st->nodes[i];
        if (on->x < x0) x0 = on->x;
        if (on->y < y0) y0 = on->y;
        if (on->x + on->w > x1) x1 = on->x + on->w;
        if (on->y + on->h > y1) y1 = on->y + on->h;
        n_old++;
        if (on->muted) n_muted++;
    }
    if (n_old == 0) return;
    nn->x     = 0.5f * (x0 + x1 - nn->w);
    nn->y     = 0.5f * (y0 + y1 - nn->h);
    nn->muted = (n_muted == n_old);

    static RataWire saved[RATA_MAX_WIRES];
    int ns = 0, lost = 0;
    bool new_sc = rata_node_has_sidechain(nn);
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived) continue;   /* port wires were moved above */
        bool s_old = wr->src_node >= 0 && wr->src_node < RATA_MAX_NODES && olds[wr->src_node];
        bool d_old = wr->dst_node >= 0 && wr->dst_node < RATA_MAX_NODES && olds[wr->dst_node];
        if (s_old == d_old) continue;   /* both inside: dropped with the old nodes */
        if (d_old && !new_sc && is_sidechain_pin(st, wr->dst_node, wr->dst_pin)) { lost++; continue; }   /* not into L or R */
        saved[ns++] = *wr;
    }
    /* Node notes move to the new node; setting notes only when it has the same settings */
    for (int n = 0; n < rata_top.notes; ++n) {
        RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind == RATA_NOTE_MAP || nt->node < 0 || nt->node >= RATA_MAX_NODES || !olds[nt->node]) continue;
        const RataNode* on = &st->nodes[nt->node];
        bool same_settings = (on->kind == nn->kind && on->proc_type == nn->proc_type);
        if (nt->kind == RATA_NOTE_NODE || same_settings) nt->node = new_idx;
    }
    /* Inside a variant the new node takes the old one's place there, port wires included */
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!olds[i] || i == new_idx || !st->nodes[i].used) continue;
        if (st->nodes[i].variant && rata_variant_kind_ok(nn->kind)) {
            nn->variant = st->nodes[i].variant;
            nn->vpos    = st->nodes[i].vpos;
        }
        break;
    }
    for (int p = 0; p < rata_top.pwires; ++p) {
        RataPortWire* pw = &st->pwires[p];
        if (!pw->used || pw->node < 0 || pw->node >= RATA_MAX_NODES || pw->node == new_idx || !olds[pw->node]) continue;
        if (pw->inner != (nn->variant != 0)) continue;
        int nin2 = 0, nout2 = 0;
        rata_graph_pin_counts(st, new_idx, &nin2, &nout2);
        bool node_in = pw->inner ? (pw->side == 0) : (pw->side == 1);
        int n = node_in ? nin2 : nout2;
        if (n <= 0) continue;
        if (node_in && !new_sc && is_sidechain_pin(st, pw->node, pw->node_pin)) { pw->used = false; lost++; continue; }
        pw->node = new_idx;
        pw->node_pin %= n;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (olds[i] && i != new_idx && st->nodes[i].used) delete_node_and_wires(ws, i);
    }

    int nin = 0, nout = 0;
    rata_graph_pin_counts(st, new_idx, &nin, &nout);
    for (int i = 0; i < ns; ++i) {
        RataWire c  = saved[i];
        bool     ok = true;
        if (olds[c.src_node]) {
            if (nout <= 0) ok = false;
            else { c.src_node = new_idx; c.src_pin %= nout; }
        } else {
            if (nin <= 0) ok = false;
            else { c.dst_node = new_idx; c.dst_pin %= nin; }
        }
        if (!ok || add_wire_copy(st, &c) == 0) lost++;
    }
    if (lost > 0) {
        wchar_t msg[96];
        swprintf(msg, 96, L"Replaced \u2014 %d wire%ls could not be kept", lost, lost == 1 ? L"" : L"s");
        set_toast(ws, msg, 2600);
    }
}

/* The two selected nodes, when exactly two are */
static bool selected_pair(const RataWinState* ws, int* a, int* b) {
    int n = 0;
    *a = *b = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!ws->app->nodes[i].used || !ws->sel_nodes[i]) continue;
        if (n == 0) *a = i; else if (n == 1) *b = i;
        n++;
    }
    return n == 2;
}

/* Same kind, or kinds that replace each other (two processors, two inputs...) */
static bool nodes_swappable(const RataAppState* st, int a, int b) {
    if (a < 0 || b < 0 || !st->nodes[a].used || !st->nodes[b].used) return false;
    if (st->nodes[a].variant != st->nodes[b].variant) return false;   /* one inside a variant, one out */
    if (rata_variant_is_special(st->nodes[a].kind) || rata_variant_is_special(st->nodes[b].kind)) return false;
    if (st->nodes[a].kind == st->nodes[b].kind) return true;
    int ga = rata_menu_replace_group(st, a);
    return ga >= 0 && ga == rata_menu_replace_group(st, b);
}

/* a and b trade places on the map and in the wiring, each keeping its own settings and
   notes: a chain A -> B becomes B -> A */
static void swap_nodes(RataWinState* ws, int a, int b) {
    RataAppState* st = ws->app;
    if (!nodes_swappable(st, a, b)) return;
    if (node_is_recording(st, a) || node_is_recording(st, b)) {
        set_toast(ws, L"Can't swap a node that is recording or live", 2400);
        return;
    }
    RataNode* na = &st->nodes[a];
    RataNode* nb = &st->nodes[b];
    float cax = na->x + 0.5f * na->w, cay = na->y + 0.5f * na->h;
    float cbx = nb->x + 0.5f * nb->w, cby = nb->y + 0.5f * nb->h;
    na->x = cbx - 0.5f * na->w;  na->y = cby - 0.5f * na->h;
    nb->x = cax - 0.5f * nb->w;  nb->y = cay - 0.5f * nb->h;

    int ain = 0, aout = 0, bin = 0, bout = 0;
    rata_graph_pin_counts(st, a, &ain, &aout);
    rata_graph_pin_counts(st, b, &bin, &bout);
    int lost = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (!wr->used) continue;
        bool ok = true;
        if (wr->src_node == a || wr->src_node == b) {
            int to = (wr->src_node == a) ? b : a, n = (to == a) ? aout : bout;
            if (n <= 0) ok = false; else { wr->src_node = to; wr->src_pin %= n; }
        }
        if (wr->dst_node == a || wr->dst_node == b) {
            int to = (wr->dst_node == a) ? b : a, n = (to == a) ? ain : bin;
            if (n <= 0 || (is_sidechain_pin(st, wr->dst_node, wr->dst_pin) && !rata_node_has_sidechain(&st->nodes[to]))) ok = false; else { wr->dst_node = to; wr->dst_pin %= n; }
        }
        if (!ok) { wr->used = false; ws->sel_wires[w] = false; lost++; }
    }
    /* Two wires the pin folding made identical: one stays */
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* x = &st->wires[w];
        if (!x->used) continue;
        for (int k = w + 1; k < rata_top.wires; ++k) {
            RataWire* y = &st->wires[k];
            if (y->used && y->src_node == x->src_node && y->dst_node == x->dst_node &&
                y->src_pin == x->src_pin && y->dst_pin == x->dst_pin) {
                y->used = false; ws->sel_wires[k] = false; lost++;
            }
        }
    }

    int both[2] = { a, b };
    for (int k = 0; k < 2; ++k) {
        int i = both[k];
        if (st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    if (get_active_insp_node(ws) >= 0) rata_screen_preview_sync(get_active_insp_node(ws), st);   /* the one previewed */
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (st->nodes[i].used && st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    if (lost > 0) {
        wchar_t msg[96];
        swprintf(msg, 96, L"Swapped — %d wire%ls could not be kept", lost, lost == 1 ? L"" : L"s");
        set_toast(ws, msg, 2600);
    }
}

static void replace_node_wires(RataWinState* ws, int old_idx, int new_idx) {
    static bool one[RATA_MAX_NODES];
    memset(one, 0, sizeof(one));
    one[old_idx] = true;
    replace_nodes_with(ws, one, new_idx);
}
static bool connect_any(RataAppState* st, int sn, int sp, int dn, int dp);

/* The wire let go over the empty map goes to the node just added there: its first pins that take
   it. A stereo pair comes whole (the other channel along the same way). */
static void loose_wire_connect(RataWinState* ws, int slot) {
    RataAppState* st = ws->app;
    int from = ws->wire_src_node, p0 = ws->wire_src_pin;
    bool from_in = ws->wire_src_is_in;
    ws->loose = false;
    if (from < 0 || from >= RATA_MAX_NODES || from == slot || !st->nodes[from].used) return;
    int fi = 0, fo = 0, ni = 0, no = 0;
    rata_canvas_node_pin_counts(st, from, &fi, &fo);
    rata_canvas_node_pin_counts(st, slot, &ni, &no);
    int n_from = from_in ? fi : fo, n_new = from_in ? no : ni, made = 0;
    RataMedia md = rata_graph_pin_media(st, from, from_in, p0);
    bool pair = md == RATA_MEDIA_AUDIO && n_from >= 2 && n_new >= 2 && p0 < 2 && !rata_node_is_export(st->nodes[from].kind) &&
                rata_graph_pin_media(st, from, from_in, 1 - p0) == md;
    for (int k = 0; k < (pair ? 2 : 1); ++k) {
        int fp = k ? 1 - p0 : p0;
        for (int t = 0; t < n_new; ++t) {
            int np = pair ? (fp + t) % n_new : t;
            if (from_in ? connect_any(st, slot, np, from, fp) : connect_any(st, from, fp, slot, np)) { made++; break; }
        }
    }
    if (!made) { set_toast(ws, L"Added: this wire can't go to it", 2200); return; }
    rata_variant_rebuild(st);
    int ex = from_in ? from : slot;
    if (st->nodes[ex].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, ex);
    rata_export_update_live(st);
}

static int add_node_at_screen_ex(RataWinState* ws, RataNodeKind kind, int proc_type, const char* name,
                                 const wchar_t* dev_id, uint32_t bus_id, int sx, int sy) {
    RataAppState* st = ws->app;
    if (st->map_scope && !rata_variant_kind_ok(kind)) {
        set_toast(ws, L"Only sources, processors and layouts can go in a variant", 2400);
        return -1;
    }
    int slot = rata_take_node_slot(st);
    if (slot < 0) {
        set_toast(ws, L"Maximum number of nodes reached", 2000);
        return -1;
    }
    RECT vp = get_canvas_vp(ws);
    float wx = 0.0f, wy = 0.0f;
    rata_canvas_screen_to_world(&st->cfg, vp, (float)sx, (float)sy, &wx, &wy);

    RataNode* nd = &st->nodes[slot];
    memset(nd, 0, sizeof(*nd));
    nd->used   = true;
    nd->kind   = kind;
    nd->w      = 168.0f;
    nd->h      = 68.0f;
    nd->x      = wx - 0.5f * nd->w;
    nd->y      = wy - 0.5f * nd->h;
    if (kind == RATA_NODE_LAYOUT) nd->layout_id = bus_id;
    else                          nd->bus_id    = bus_id;
    nd->proc_type = proc_type;
    rata_node_init_defaults(nd);
    snprintf(nd->name, sizeof(nd->name), "%s", (name && name[0]) ? name : "Node");
    if (dev_id && dev_id[0]) wcsncpy(nd->dev_id, dev_id, 255);
    rata_node_source_defaults(nd);

    int repl = ws->replace_node;
    ws->replace_node = -1;
    if (repl >= 0 && repl < RATA_MAX_NODES && repl != slot && st->nodes[repl].used) {
        if (ws->sel_nodes[repl]) {
            /* Replace on a selection: every selected node becomes this one */
            static bool olds[RATA_MAX_NODES];
            memcpy(olds, ws->sel_nodes, sizeof(olds));
            olds[slot] = false;
            replace_nodes_with(ws, olds, slot);
        } else {
            replace_node_wires(ws, repl, slot);
        }
        rata_export_update_live(st);
    }
    if (!st->nodes[slot].variant && st->map_scope) {
        /* added inside a variant: it joins the shown position */
        rata_variant_join(st, (int)st->map_scope - 1, slot);
    }

    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    ws->sel_nodes[slot] = true;
    if (ws->loose) loose_wire_connect(ws, slot);
    rata_audio_sync(ws->audio);
    rata_config_save(st);
    return slot;
}

static void add_node_at_screen(RataWinState* ws, RataNodeKind kind, const char* name, const wchar_t* dev_id, uint32_t bus_id, int sx, int sy) {
    add_node_at_screen_ex(ws, kind, 0, name, dev_id, bus_id, sx, sy);
}

static void clear_selection(RataWinState* ws);
static void mute_selection(HWND hwnd, RataWinState* ws);

/* One wire between two pins, a port wire when either end is a Variant node's */
static bool connect_any(RataAppState* st, int sn, int sp, int dn, int dp) {
    if (rata_variant_is_special(st->nodes[sn].kind) || rata_variant_is_special(st->nodes[dn].kind)) {
        const char* err = NULL;
        return rata_variant_connect_pins(st, sn, sp, dn, dp, &err);
    }
    return rata_canvas_add_wire(st, sn, sp, dn, dp);
}

typedef struct WireEnd { int node, pin; float x, y; } WireEnd;

static int cmp_wire_end(const void* a, const void* b) {
    const WireEnd *p = (const WireEnd*)a, *q = (const WireEnd*)b;
    if (fabsf(p->y - q->y) > 34.0f) return p->y < q->y ? -1 : 1;
    if (p->x != q->x) return p->x < q->x ? -1 : 1;
    return p->node - q->node;
}

/* The audio pins that follow (node, pin) on that side: of the node, and when it is selected with others, of the ones
   after it, as they are read on the map. single: only that pin of each node. */
static int pins_after(const RataWinState* ws, int node, int pin, bool is_in, bool single, WireEnd* out, int cap) {
    const RataAppState* st = ws->app;
    static WireEnd nodes[RATA_MAX_NODES];
    int n = 0, first = 0, cnt = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (i != node && !(ws->sel_nodes[node] && ws->sel_nodes[i] && rata_canvas_node_shown(st, i))) continue;
        nodes[n++] = (WireEnd){ i, 0, st->nodes[i].x, st->nodes[i].y };
    }
    qsort(nodes, (size_t)n, sizeof(nodes[0]), cmp_wire_end);
    while (nodes[first].node != node) first++;
    for (int k = first; k < n; ++k) {
        int i = nodes[k].node, nin, nout;
        rata_graph_pin_counts(st, i, &nin, &nout);
        for (int p = k == first || single ? pin : 0; p < (is_in ? nin : nout) && cnt < cap; ++p) {
            if (rata_graph_pin_media(st, i, is_in, p) != RATA_MEDIA_AUDIO || (is_in && is_sidechain_pin(st, i, p) && !(k == first && p == pin))) continue;
            out[cnt++] = (WireEnd){ i, p, 0.0f, 0.0f };
            if (single && st->nodes[i].kind != RATA_NODE_BUS) break;     /* the channels of a bus are what they go to, one for each */
        }
    }
    return cnt;
}

/* Shift: from these two pins on, one wire after another until one side ends. False: not sound, or nothing to do. */
static bool wire_rest(RataWinState* ws, int sn, int sp, int dn, int dp, bool single) {
    RataAppState* st = ws->app;
    static WireEnd s[RATA_MAX_NODES], d[RATA_MAX_NODES];
    if (rata_graph_pin_media(st, sn, false, sp) != RATA_MEDIA_AUDIO || rata_graph_pin_media(st, dn, true, dp) != RATA_MEDIA_AUDIO) return false;
    int ns = pins_after(ws, sn, sp, false, single, s, RATA_MAX_NODES), nd = pins_after(ws, dn, dp, true, single, d, RATA_MAX_NODES), made = 0;
    for (int i = 0; i < ns && i < nd; ++i) if (connect_any(st, s[i].node, s[i].pin, d[i].node, d[i].pin)) made++;
    if (!made) return false;
    rata_variant_rebuild(st);
    for (int i = 0; i < nd && i < ns; ++i) if (st->nodes[d[i].node].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, d[i].node);
    rata_export_update_live(st);
    rata_audio_sync(ws->audio);
    rata_config_save(st);
    wchar_t msg[48];
    swprintf(msg, 48, L"%d wire%ls connected in order", made, made == 1 ? L"" : L"s");
    set_toast(ws, msg, 1800);
    return true;
}

/* What is selected to insert on: wires and port wires as one list */
typedef struct InsWire {
    int      sn, sp, dn, dp;
    int      wire, pwire;      /* the one it was, -1 the other */
    int      group;            /* processor it goes through */
    uint32_t outs;             /* outputs of the processor that take its place */
    RataWire props;            /* mute and Layout placement */
} InsWire;

static int selected_wires(const RataWinState* ws, InsWire* e) {
    const RataAppState* st = ws->app;
    int n = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        if (!wr->used || wr->derived || !ws->sel_wires[w]) continue;
        InsWire x = { wr->src_node, wr->src_pin, wr->dst_node, wr->dst_pin, w, -1, 0, 0u, *wr };
        e[n++] = x;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        InsWire x = { 0, 0, 0, 0, -1, i, 0, 0u, st->pwires[i].props };
        if (!ws->sel_pwires[i] || !st->pwires[i].used || !rata_variant_pwire_ends(st, i, &x.sn, &x.sp, &x.dn, &x.dp)) continue;
        e[n++] = x;
    }
    return n;
}

/* The selected wires leave from several nodes: one processor for all of them, or one per node */
static bool insert_several(const RataWinState* ws) {
    static InsWire e[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES];
    int n = selected_wires(ws, e);
    for (int i = 1; i < n; ++i) if (e[i].sn != e[0].sn) return true;
    return false;
}

/* One processor for all would feed itself: one of the wires goes on to where another begins */
static bool insert_one_loops(const RataWinState* ws) {
    const RataAppState* st = ws->app;
    static InsWire e[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES];
    static bool on[RATA_MAX_NODES];
    int n = selected_wires(ws, e);
    memset(on, 0, sizeof(on));
    for (int i = 0; i < n; ++i) if (st->nodes[e[i].dn].kind != RATA_NODE_BUS) on[e[i].dn] = true;   /* a Bus may feed back */
    for (bool more = true; more; ) {
        more = false;
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* wr = &st->wires[w];
            if (!wr->used || wr->derived || !on[wr->src_node] || on[wr->dst_node] || st->nodes[wr->dst_node].kind == RATA_NODE_BUS) continue;
            on[wr->dst_node] = more = true;
        }
        for (int i = 0; i < rata_top.pwires; ++i) {
            int sn, sp, dn, dp;
            if (st->pwires[i].parked || !rata_variant_pwire_ends(st, i, &sn, &sp, &dn, &dp)) continue;
            if (!on[sn] || on[dn] || st->nodes[dn].kind == RATA_NODE_BUS) continue;
            on[dn] = more = true;
        }
    }
    for (int i = 0; i < n; ++i) if (on[e[i].sn]) return true;
    return false;
}

/* A wire or port wire with the settings of another (NULL: new ones) */
static bool connect_like(RataAppState* st, int sn, int sp, int dn, int dp, const RataWire* props, bool muted) {
    if (props && !rata_variant_is_special(st->nodes[sn].kind) && !rata_variant_is_special(st->nodes[dn].kind)) {
        RataWire c = *props;
        c.src_node = sn; c.src_pin = sp; c.dst_node = dn; c.dst_pin = dp; c.muted = muted;
        return add_wire_copy(st, &c) != 0;
    }
    if (!connect_any(st, sn, sp, dn, dp)) return false;
    for (int w = 0; w < rata_top.wires; ++w) {
        RataWire* wr = &st->wires[w];
        if (wr->used && !wr->derived && wr->src_node == sn && wr->src_pin == sp && wr->dst_node == dn && wr->dst_pin == dp) wr->muted = muted;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        int a, ap, b, bp;
        if (st->pwires[i].parked || !rata_variant_pwire_ends(st, i, &a, &ap, &b, &bp) || a != sn || ap != sp || b != dn || bp != dp) continue;
        if (props) {
            const RataWire was = st->pwires[i].props;
            RataWire* p = &st->pwires[i].props;
            *p = *props;
            p->used = was.used; p->derived = was.derived; p->parked = was.parked; p->pw_owner = was.pw_owner;
            p->variant = was.variant; p->vpos = was.vpos;
            p->src_node = was.src_node; p->src_pin = was.src_pin; p->dst_node = was.dst_node; p->dst_pin = was.dst_pin;
        }
        st->pwires[i].props.muted = muted;
    }
    return true;
}

/* Which of the pins in the set it is */
static int pin_rank(uint32_t set, int pin) {
    int r = 0;
    for (int k = 0; k < pin && k < 32; ++k) if (set & (1u << k)) r++;
    return r;
}

/* Insert: a processor takes the place of the selected wires, one per source node or (one) a
   single one for all of them. Its inputs take the source pins in order (L to the first, R to the
   second) and its outputs go where the wires went, with their mute and Layout placement. A source
   with a single pin feeds every input whose output is used, so no pin is left without wire.
   With several sources, a muted wire stays muted on its own side. */
static void insert_processors(RataWinState* ws, bool audio, int ptype, bool one) {
    RataAppState* st = ws->app;
    static InsWire e[RATA_MAX_WIRES + RATA_MAX_PORT_WIRES];
    if (sel_insert_media(ws) != (int)(audio ? RATA_MEDIA_AUDIO : RATA_MEDIA_VIDEO)) {
        set_toast(ws, L"A processor can only be inserted on wires of one media", 2200);
        return;
    }
    const int n = selected_wires(ws, e);
    if (n == 0) return;
    if (one && insert_one_loops(ws)) { set_toast(ws, L"One processor for all these wires would feed itself", 2400); return; }

    /* The processors, before any wire is touched */
    int created[RATA_MAX_NODES], ncreated = 0, lost = 0;
    const RECT vp = get_canvas_vp(ws);
    ws->replace_node = -1;
    for (int i = 0; i < n; ++i) e[i].group = -1;
    for (int i = 0; i < n; ++i) {
        if (e[i].group >= 0) continue;
        float x = 0.0f, y = 0.0f, sx = 0.0f, sy = 0.0f;
        int   m = 0;
        for (int j = i; j < n; ++j) {
            if (!one && e[j].sn != e[i].sn) continue;
            const RataNode *a = &st->nodes[e[j].sn], *b = &st->nodes[e[j].dn];
            x += 0.5f * (a->x + 0.5f * a->w + b->x + 0.5f * b->w);
            y += 0.5f * (a->y + 0.5f * a->h + b->y + 0.5f * b->h);
            m++;
        }
        x /= (float)m; y /= (float)m;
        rata_canvas_world_to_screen(&st->cfg, vp, x, y, &sx, &sy);
        char nm[64];
        unique_node_name(st, audio ? rata_audio_proc_name(ptype) : rata_video_proc_name(ptype), nm, sizeof(nm));
        int P = add_node_at_screen_ex(ws, audio ? RATA_NODE_AUDIO_PROC : RATA_NODE_VIDEO_PROC, ptype, nm, NULL, 0, (int)lroundf(sx), (int)lroundf(sy));
        if (P < 0) break;                                   /* no room: the wires left stay as they are */
        RataNode* nd = &st->nodes[P];
        nd->x = x - 0.5f * nd->w;
        nd->y = y - 0.5f * nd->h;
        float side = 0.0f;
        for (int k = 0; k < ncreated; ++k) {                /* beside the others, not over them */
            const RataNode* o = &st->nodes[created[k]];
            if (nd->x < o->x + o->w + 16.0f && o->x < nd->x + nd->w + 16.0f && nd->y < o->y + o->h + 16.0f && o->y < nd->y + nd->h + 16.0f) {
                if (side == 0.0f) side = nd->x < o->x ? -1.0f : 1.0f;
                nd->x = side < 0.0f ? o->x - nd->w - 32.0f : o->x + o->w + 32.0f;
                k = -1;
            }
        }
        if (!rata_variant_is_special(st->nodes[e[i].sn].kind)) {
            nd->variant = st->nodes[e[i].sn].variant;       /* inserted inside a variant: it joins that position */
            nd->vpos    = st->nodes[e[i].sn].vpos;
        }
        for (int j = i; j < n; ++j) if (one || e[j].sn == e[i].sn) e[j].group = ncreated;
        created[ncreated++] = P;
    }
    for (int i = 0; i < n; ++i) {
        if (e[i].group < 0) continue;
        if (e[i].wire >= 0) st->wires[e[i].wire].used = false;
        else                st->pwires[e[i].pwire].used = false;
    }
    rata_variant_rebuild(st);

    for (int g = 0; g < ncreated; ++g) {
        const int P = created[g];
        int nin = 0, nout = 0;
        rata_graph_pin_counts(st, P, &nin, &nout);
        if (rata_node_has_sidechain(&st->nodes[P])) nin = 2;   /* the sound goes through L and R */
        if (nin <= 0 || nout <= 0) continue;
        const uint32_t all = (1u << nout) - 1u;
        for (int i = 0; i < n; ++i) {
            if (e[i].group != g) continue;
            uint32_t from = 0u, to = 0u;                       /* pins of its source, and of where it goes */
            for (int j = 0; j < n; ++j) {
                if (e[j].group != g) continue;
                if (e[j].sn == e[i].sn) from |= 1u << (e[j].sp & 31);
                if (e[j].dn == e[i].dn) to   |= 1u << (e[j].dp & 31);
            }
            if (from & (from - 1u))  e[i].outs = 1u << (pin_rank(from, e[i].sp) % nout);
            else if (to & (to - 1u)) e[i].outs = 1u << (pin_rank(to, e[i].dp) % nout);
            else                     e[i].outs = all;
        }
        for (int i = 0; i < n; ++i) {                          /* in: each source pin once */
            if (e[i].group != g) continue;
            uint32_t from = 0u, outs = 0u;
            bool first = true, muted = true;
            for (int j = 0; j < n; ++j) {
                if (e[j].group != g || e[j].sn != e[i].sn) continue;
                from |= 1u << (e[j].sp & 31);
                if (e[j].sp != e[i].sp) continue;
                if (j < i) first = false;
                outs  |= e[j].outs;
                muted  = muted && e[j].props.muted;
            }
            if (!first) continue;
            const bool pins = (from & (from - 1u)) != 0u;
            for (int k = 0; k < nin; ++k) {
                if (pins ? k != pin_rank(from, e[i].sp) % nin : !(outs & (1u << (k % nout)))) continue;
                if (!connect_like(st, e[i].sn, e[i].sp, P, k, NULL, one && muted)) lost++;
            }
        }
        for (int i = 0; i < n; ++i) {                          /* out: wires that meet become one */
            for (int k = 0; e[i].group == g && k < nout; ++k) {
                if (!(e[i].outs & (1u << k))) continue;
                bool first = true, muted = true;
                for (int j = 0; j < n; ++j) {
                    if (e[j].group != g || e[j].dn != e[i].dn || e[j].dp != e[i].dp || !(e[j].outs & (1u << k))) continue;
                    if (j < i) first = false;
                    muted = muted && e[j].props.muted;
                }
                if (first && !connect_like(st, P, k, e[i].dn, e[i].dp, &e[i].props, muted)) lost++;
            }
        }
    }
    rata_variant_rebuild(st);

    clear_selection(ws);
    for (int i = 0; i < ncreated; ++i) ws->sel_nodes[created[i]] = true;
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    if (lost > 0) {
        wchar_t msg[96];
        swprintf(msg, 96, L"Inserted \u2014 %d wire%ls could not be connected", lost, lost == 1 ? L"" : L"s");
        set_toast(ws, msg, 2600);
    }
}

static void map_fit(HWND hwnd, RataWinState* ws, bool sel);
static bool undo_busy(HWND hwnd, const RataWinState* ws);

/* A repair or a match that was accepted: its processors take the place of the analyzer, which is done
   and goes, in a column; what comes after moves down if they need more room. What an earlier proposal of the analyzer left there is
   replaced; when it was the same processors they only take the new settings. */
static void apply_chain(HWND hwnd, RataWinState* ws, int node, const RataRepairStep* step, int n)
{
    RataAppState* st = ws->app;
    if (node < 0 || node >= RATA_MAX_NODES || !st->nodes[node].used || n <= 0) return;
    int  c[RATA_REPAIR_STEPS + 2], m = rata_diagnosis_chain(st, node, c, RATA_REPAIR_STEPS + 2);
    bool same = m == n;
    wchar_t msg[96];
    for (int i = 0; i < n && same; ++i) same = st->nodes[c[i]].proc_type == step[i].type;
    if (same) {
        for (int i = 0; i < n; ++i) { st->nodes[c[i]].fx = step[i].fx; st->nodes[c[i]].bypass = false; }
        swprintf(msg, 96, L"New settings for the %d processor%ls that followed", n, n == 1 ? L"" : L"s");
    } else {
        int used = 0;
        for (int i = 0; i < rata_top.nodes; ++i) used += st->nodes[i].used;
        if (used - m + n > RATA_MAX_NODES) { set_toast(ws, L"There is no room for these processors: the map is full", 2600); return; }
        const RataNode at = st->nodes[node];
        int src = node, made = 0;
        for (int i = 0; i < m; ++i) { bridge_node(st, c[i]); delete_node_and_wires(ws, c[i]); }
        for (int i = 0; i < n; ++i) {
            int outs = 0;
            clear_selection(ws);
            for (int w = 0; w < rata_top.wires; ++w) {
                if (!st->wires[w].used || st->wires[w].src_node != src || st->wires[w].derived) continue;
                ws->sel_wires[w] = true; outs++;
            }
            for (int w = 0; w < rata_top.pwires; ++w) {
                int sn, spn, dn, dp;
                if (!st->pwires[w].used || !rata_variant_pwire_ends(st, w, &sn, &spn, &dn, &dp) || sn != src) continue;
                ws->sel_pwires[w] = true; outs++;
            }
            int P = -1;
            if (outs) {
                insert_processors(ws, true, step[i].type, false);
                for (int k = 0; k < rata_top.nodes && P < 0; ++k) if (ws->sel_nodes[k]) P = k;
            } else {
                char nm[64];
                RECT vp = get_canvas_vp(ws);
                unique_node_name(st, rata_audio_proc_name(step[i].type), nm, sizeof(nm));
                ws->replace_node = -1;
                P = add_node_at_screen_ex(ws, RATA_NODE_AUDIO_PROC, step[i].type, nm, NULL, 0, (vp.left + vp.right) / 2, (vp.top + vp.bottom) / 2);
                if (P >= 0) {
                    st->nodes[P].variant = at.variant; st->nodes[P].vpos = at.vpos;
                    rata_canvas_add_wire(st, src, 0, P, 0);
                    rata_canvas_add_wire(st, src, 1, P, 1);
                }
            }
            if (P < 0 || P == src) break;
            st->nodes[P].fx = step[i].fx;
            st->nodes[P].advised = true;
            c[made++] = src = P;
            if (made > RATA_REPAIR_STEPS) break;
        }
        if (!made) return;
        /* In a column under the node (wires go down); what comes after it makes room */
        static bool after[RATA_MAX_NODES];
        memset(after, 0, sizeof(after));
        after[src] = true;
        for (bool more = true; more;) {
            more = false;
            for (int w = 0; w < rata_top.wires; ++w) {
                const RataWire* q = &st->wires[w];
                if (q->used && after[q->src_node] && !after[q->dst_node] && q->dst_node != node) after[q->dst_node] = more = true;
            }
        }
        const float gap = 40.0f;
        float y = at.y, push = 0.0f;
        for (int i = 0; i < made; ++i) {
            RataNode* p = &st->nodes[c[i]];
            p->x = at.x + 0.5f * (at.w - p->w); p->y = y;
            y += p->h + gap;
            after[c[i]] = false;
        }
        for (int i = 0; i < rata_top.nodes; ++i) {
            const RataNode* q = &st->nodes[i];
            if (q->used && after[i] && q->variant == at.variant && q->vpos == at.vpos && y - q->y > push) push = y - q->y;
        }
        for (int i = 0; i < rata_top.nodes; ++i) {
            RataNode* q = &st->nodes[i];
            if (q->used && after[i] && q->variant == at.variant && q->vpos == at.vpos) q->y += push;
        }
        n = made;
        swprintf(msg, 96, L"%d processor%ls in the place of the analyzer", made, made == 1 ? L"" : L"s");
    }
    bridge_node(st, node);
    delete_node_and_wires(ws, node);
    clear_selection(ws);
    for (int i = 0; i < n; ++i) ws->sel_nodes[c[i]] = true;
    ws->insp_node_idx = c[0];
    map_fit(hwnd, ws, false);
    rata_variant_rebuild(st);
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    set_toast(ws, msg, 2600);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* ---- Simplify Chain ---- */

static bool is_processor(const RataNode* nd) { return nd->used && (nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC); }

static bool sel_is_chain(const RataWinState* ws)
{
    int n = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!ws->app->nodes[i].used || !ws->sel_nodes[i]) continue;
        if (!is_processor(&ws->app->nodes[i])) return false;
        n++;
    }
    return n >= 2;
}

/* The processor all of what i gives goes to, when it gets nothing else (but its Sidechain); -1: no */
static int chain_next(const RataAppState* st, int i)
{
    const int  need = st->nodes[i].kind == RATA_NODE_AUDIO_PROC ? 2 : 1;
    const bool sound = need == 2;
    int to = -1, n = 0;
    uint32_t pins = 0u;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* q = &st->wires[w];
        if (!q->used || q->src_node != i) continue;
        if (q->derived || q->muted || q->src_pin != q->dst_pin || q->src_pin >= need || (to >= 0 && q->dst_node != to)) return -1;
        to = q->dst_node; pins |= 1u << q->src_pin; n++;
    }
    if (n != need || pins != (1u << need) - 1u || to == i) return -1;
    const RataNode *a = &st->nodes[i], *b = &st->nodes[to];
    if (!is_processor(b) || b->kind != a->kind || a->variant != b->variant || a->vpos != b->vpos || a->muted || b->muted) return -1;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* q = &st->wires[w];
        if (q->used && q->dst_node == to && q->src_node != i && !(sound && is_sidechain_pin(st, to, q->dst_pin))) return -1;
    }
    for (int w = 0; w < rata_top.pwires; ++w) {
        int sn, sp, dn, dp;
        if (!st->pwires[w].used || !rata_variant_pwire_ends(st, w, &sn, &sp, &dn, &dp)) continue;
        if (sn == i || (dn == to && !(sound && is_sidechain_pin(st, to, dp)))) return -1;
    }
    return to;
}

static bool sidechain_fed(const RataAppState* st, int i)
{
    if (!is_sidechain_pin(st, i, 2)) return false;
    for (int w = 0; w < rata_top.wires; ++w) if (st->wires[w].used && st->wires[w].dst_node == i && st->wires[w].dst_pin == 2) return true;
    for (int w = 0; w < rata_top.pwires; ++w) {
        int sn, sp, dn, dp;
        if (st->pwires[w].used && rata_variant_pwire_ends(st, w, &sn, &sp, &dn, &dp) && dn == i && dp == 2) return true;
    }
    return false;
}

static void chains_free(RataSimplifyChain* c, int n)
{
    for (int i = 0; c && i < n; ++i) free(c[i].step);
    free(c);
}

static void simplify_stop(RataWinState* ws)
{
    rata_simplify_free(ws->simplify);
    chains_free(ws->sim_was, ws->sim_was_n);
    ws->simplify = NULL; ws->sim_was = NULL; ws->sim_was_n = 0;
}

static void simplify_start(HWND hwnd, RataWinState* ws)
{
    const RataAppState* st = ws->app;
    static int  nx[RATA_MAX_NODES];
    static bool follows[RATA_MAX_NODES];
    if (ws->simplify) { set_toast(ws, L"A chain is being simplified already", 1800); InvalidateRect(hwnd, NULL, FALSE); return; }
    if (!sel_is_chain(ws)) { set_toast(ws, L"Select the processors of a chain, and only processors, to simplify it", 2600); InvalidateRect(hwnd, NULL, FALSE); return; }
    memset(follows, 0, sizeof(follows));
    for (int i = 0; i < rata_top.nodes; ++i) {
        nx[i] = ws->sel_nodes[i] && is_processor(&st->nodes[i]) ? chain_next(st, i) : -1;
        if (nx[i] >= 0 && !ws->sel_nodes[nx[i]]) nx[i] = -1;
        if (nx[i] >= 0) follows[nx[i]] = true;
    }
    RataSimplifyChain *c = (RataSimplifyChain*)calloc(RATA_MAX_NODES, sizeof(*c)), *was = (RataSimplifyChain*)calloc(RATA_MAX_NODES, sizeof(*c));
    int  nc = 0, np = 0;
    bool ok = c && was;
    for (int i = 0; i < rata_top.nodes && ok; ++i) {
        if (nx[i] < 0 || follows[i]) continue;                /* the first of a chain */
        int n = 1;
        for (int k = i; nx[k] >= 0; k = nx[k]) n++;
        c[nc].step   = (RataSimplifyStep*)calloc((size_t)n, sizeof(RataSimplifyStep));
        was[nc].step = (RataSimplifyStep*)calloc((size_t)n, sizeof(RataSimplifyStep));
        ok = c[nc].step && was[nc].step;
        for (int k = i, m = 0; ok && m < n; k = nx[k], ++m) {
            c[nc].step[m].nd = st->nodes[k]; c[nc].step[m].from = k; c[nc].step[m].side = sidechain_fed(st, k);
            was[nc].step[m] = c[nc].step[m];
        }
        c[nc].n = was[nc].n = n;
        np += n; nc++;
    }
    if (!ok || !nc) {
        chains_free(c, nc + (ok ? 0 : 1)); chains_free(was, nc + (ok ? 0 : 1));
        if (ok) set_toast(ws, L"These processors are not one after another: each has to go only to the next one", 3200);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    ws->sim_was = was; ws->sim_was_n = nc;
    ws->simplify = rata_simplify_start(c, nc, rata_audio_get_sr(ws->audio));
    if (!ws->simplify) { simplify_stop(ws); return; }
    wchar_t msg[96];
    swprintf(msg, 96, L"Looking for fewer processors that do the same as these %d…", np);
    set_toast(ws, msg, 600000);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Whether the chain is still the one the result is for */
static bool chain_same(const RataAppState* st, const RataSimplifyChain* c)
{
    for (int i = 0; i < c->n; ++i) {
        const RataNode *a = &c->step[i].nd, *b = &st->nodes[c->step[i].from];
        if (!is_processor(b) || a->kind != b->kind || a->proc_type != b->proc_type || a->bypass != b->bypass || a->variant != b->variant || a->vpos != b->vpos ||
            memcmp(&a->fx, &b->fx, sizeof(a->fx)) || memcmp(&a->vp_curve, &b->vp_curve, sizeof(a->vp_curve)) || a->vp_hsl_on != b->vp_hsl_on || a->vp_hue != b->vp_hue ||
            a->vp_sat != b->vp_sat || a->vp_light != b->vp_light || wcscmp(a->vc_lut_path, b->vc_lut_path) || a->vib_on != b->vib_on || a->at_mode != b->at_mode ||
            a->vib_min_st != b->vib_min_st || a->vib_max_st != b->vib_max_st || a->vib_mix != b->vib_mix || a->vib_rate_ms != b->vib_rate_ms ||
            c->step[i].side != sidechain_fed(st, c->step[i].from)) return false;
        if (i + 1 < c->n && chain_next(st, c->step[i].from) != c->step[i + 1].from) return false;
    }
    return true;
}

/* A shorter chain is there: what is left of it takes its new settings and the first places, the rest goes
   and the wires are joined across it */
static void simplify_poll(HWND hwnd, RataWinState* ws)
{
    RataAppState* st = ws->app;
    const RataSimplifyResult* r = rata_simplify_result(ws->simplify);
    if (!r || undo_busy(hwnd, ws)) return;
    int   was = 0, now = 0, changed = 0;
    float diff = 0.0f;
    bool  video = false, done = false;
    for (int q = 0; q < r->n; ++q) {
        const RataSimplifyChain *c = &r->chain[q], *o = &ws->sim_was[q];
        if (c->n >= o->n) { was += o->n; now += o->n; continue; }
        if (!chain_same(st, o)) { changed++; continue; }
        static bool keep[RATA_MAX_NODES];
        memset(keep, 0, sizeof(keep));
        for (int i = 0; i < c->n; ++i) keep[c->step[i].from] = true;
        if (!done) { rata_undo_poll(&ws->undo, st, false, GetTickCount(), true); clear_selection(ws); done = true; }
        const bool insp_gone = ws->insp_node_idx >= 0 && ws->insp_node_idx < RATA_MAX_NODES && !keep[ws->insp_node_idx];
        for (int i = 0, k = 0; i < o->n; ++i) {
            const int at = o->step[i].from;
            if (!keep[at]) continue;
            const RataNode *s = &c->step[k].nd, place = st->nodes[o->step[k].from];
            RataNode* nd = &st->nodes[at];
            RataNode  t  = *s;                             /* everything but what the node is */
            memcpy(t.name, nd->name, sizeof(t.name));
            memcpy(t.dev_id, nd->dev_id, sizeof(t.dev_id));
            t.used = true; t.muted = nd->muted; t.bypass = false; t.advised = false;
            t.variant = nd->variant; t.vpos = nd->vpos; t.parked = nd->parked; t.var_ref = nd->var_ref;
            t.x = o->step[k].from == at ? nd->x : place.x; t.y = o->step[k].from == at ? nd->y : place.y;
            t.w = nd->w; t.h = nd->h;
            if (t.proc_type != nd->proc_type) {
                const bool  aud = nd->kind == RATA_NODE_AUDIO_PROC;
                const char* own = aud ? rata_audio_proc_name(nd->proc_type) : rata_video_proc_name(nd->proc_type);
                if (is_sidechain_pin(st, at, 2) && !rata_node_has_sidechain(&t)) drop_sidechain(ws, at);
                if (strncmp(nd->name, own, strlen(own)) == 0) {
                    nd->name[0] = t.name[0] = '\0';
                    unique_node_name(st, aud ? rata_audio_proc_name(t.proc_type) : rata_video_proc_name(t.proc_type), t.name, sizeof(t.name));
                }
            }
            *nd = t;
            ws->sel_nodes[at] = true;
            if (insp_gone && k == 0) ws->insp_node_idx = at;
            k++;
        }
        for (int i = 0; i < o->n; ++i) {
            const int at = o->step[i].from;
            if (keep[at]) continue;
            bridge_node(st, at);
            delete_node_and_wires(ws, at);
        }
        if (st->nodes[o->step[0].from].kind == RATA_NODE_VIDEO_PROC) video = true;
        for (int i = 0; i < c->n && video; ++i) refresh_video_node(st, c->step[i].from);
        was += o->n; now += c->n;
        if (c->diff > diff) diff = c->diff;
    }
    simplify_stop(ws);
    wchar_t msg[128];
    if (done) {
        rata_variant_rebuild(st);
        rata_audio_sync(ws->audio);
        rata_export_update_live(st);
        rata_config_save(st);
        if (diff < 0.05f || video) swprintf(msg, 128, L"%d processors are now %d and nothing else changes (Ctrl+Z: as before)", was, now);
        else                       swprintf(msg, 128, L"%d processors are now %d, at most %.1f dB apart (Ctrl+Z: as before)", was, now, (double)diff);
        set_toast(ws, msg, 4500);
    } else if (changed) {
        set_toast(ws, L"The chain changed meanwhile, so it was left as it is", 2800);
    } else {
        set_toast(ws, L"It can't be done with fewer processors", 2600);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Order along an alignment line: position on the line, ties broken by the other axis */
static bool align_before(const RataAppState* st, int a, int b, bool horizontal) {
    const RataNode* na = &st->nodes[a];
    const RataNode* nb = &st->nodes[b];
    float pa = horizontal ? na->x : na->y, pb = horizontal ? nb->x : nb->y;
    if (pa != pb) return pa < pb;
    return horizontal ? (na->y < nb->y) : (na->x < nb->x);
}

/* Align: the selected nodes share one row (or column) at their average center; nodes that
   would overlap on it are pushed apart in their current order. */
static void align_selected(RataWinState* ws, bool horizontal) {
    RataAppState* st = ws->app;
    int idx[RATA_MAX_NODES];
    int n = 0;
    float sum = 0.0f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !ws->sel_nodes[i]) continue;
        idx[n++] = i;
        sum += horizontal ? (st->nodes[i].y + 0.5f * st->nodes[i].h) : (st->nodes[i].x + 0.5f * st->nodes[i].w);
    }
    if (n < 2) return;
    /* Order along the line (before moving, so ties follow the other axis) */
    for (int a = 1; a < n; ++a) {
        int v = idx[a], b = a - 1;
        while (b >= 0 && align_before(st, v, idx[b], horizontal)) { idx[b + 1] = idx[b]; b--; }
        idx[b + 1] = v;
    }
    float c = sum / (float)n;
    for (int k = 0; k < n; ++k) {
        RataNode* nd = &st->nodes[idx[k]];
        if (horizontal) nd->y = c - 0.5f * nd->h;
        else            nd->x = c - 0.5f * nd->w;
    }
    const float gap = 24.0f;
    for (int k = 1; k < n; ++k) {
        RataNode* pv = &st->nodes[idx[k - 1]];
        RataNode* nd = &st->nodes[idx[k]];
        if (horizontal) { float mn = pv->x + pv->w + gap; if (nd->x < mn) nd->x = mn; }
        else            { float mn = pv->y + pv->h + gap; if (nd->y < mn) nd->y = mn; }
    }
}

static void modal_sync_buf(RataWinState* ws) {
    int b = WideCharToMultiByte(CP_UTF8, 0, ws->modal_w, -1, ws->modal_buf, (int)sizeof(ws->modal_buf), NULL, NULL);
    if (b <= 0) ws->modal_buf[0] = '\0';
}

static void open_modal(RataWinState* ws, RataModalMode mode, int bus_idx, const char* init_txt) {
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
static void copy_trunc(char* dst, size_t cap, const char* src) {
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

static bool modal_is_wide(const RataWinState* ws) {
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
static bool modal_field_key(HWND hwnd, RataWinState* ws, UINT vk) {
    RataTeRules r = modal_rules(ws);
    bool changed = false;
    if (!rata_te_key(&ws->modal_te, hwnd, vk, &r, &changed)) return false;
    if (changed) modal_sync_buf(ws);
    return true;
}
static void modal_field_char(RataWinState* ws, wchar_t ch) {
    RataTeRules r = modal_rules(ws);
    if (rata_te_char(&ws->modal_te, ch, &r)) modal_sync_buf(ws);
}

static double round_half_up_val(double v, int decimals) {
    double sc = 1.0;
    for (int i = 0; i < decimals; ++i) sc *= 10.0;
    double r = (v >= 0.0) ? floor(v * sc + 0.5) : ceil(v * sc - 0.5);
    if (r == 0.0) return 0.0;
    return r / sc;
}

static void num_text(double v, int decimals, char* out, size_t cap) {
    snprintf(out, cap, "%.*f", decimals > 0 ? decimals : 0, round_half_up_val(v, decimals));
    if (strchr(out, '.')) {   /* 250 and not 250.00 */
        size_t n = strlen(out);
        while (n > 1 && out[n - 1] == '0') out[--n] = '\0';
        if (n > 1 && out[n - 1] == '.') out[--n] = '\0';
    }
}

static void open_dsp_modal(RataWinState* ws, int node_idx, int param_id, const char* title, float init_val, int decimals) {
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

/* Modal ids of the table-driven processors (above every DSP_PARAM_* id) */
#define FX_MODAL_PARAM 0x10000   /* | (which << 8) | parameter; which: 0 = value, 1 = min, 2 = max */
#define FX_MODAL_CURVE 0x20000   /* | (curve << 8) | which; which: 0 = y max, 1 = y min, 2 = x min, 3 = x max,
                                    4 / 5 = x / y of the selected point */
static void fx_set_curve_bound(RataEqCurve* c, int kind, int which, float v);
static void fx_set_curve_point(RataEqCurve* c, int kind, int k, bool is_y, float v);
static void fx_set_checked(RataFxSettings* fx, const RataFxDef* def, int i, float v);

/* Text source: dev_id = "TXT:font|text" */
static const wchar_t* src_text(const RataNode* nd) {
    const wchar_t* bar = wcschr(nd->dev_id + 4, L'|');
    return bar ? bar + 1 : nd->dev_id + 4;
}
static void src_text_font(const RataNode* nd, wchar_t out[LF_FACESIZE]) {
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
static void src_text_edit(RataWinState* ws, int ni) {
    char u8[256];
    if (WideCharToMultiByte(CP_UTF8, 0, src_text(&ws->app->nodes[ni]), -1, u8, sizeof(u8), NULL, NULL) <= 0) u8[0] = '\0';
    ws->modal_node_idx = ni;
    snprintf(ws->modal_title, sizeof(ws->modal_title), "Text (\\n starts a new line)");
    open_modal(ws, MODAL_SRC_TEXT, -1, u8);
}
static void src_font_pick(HWND hwnd, RataWinState* ws, int ni) {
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
static bool src_image_pick(HWND hwnd, RataWinState* ws, wchar_t id[256]) {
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

static void media_name(const wchar_t* path, char out[44]) {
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
static bool media_pick(HWND hwnd, RataWinState* ws, bool video, wchar_t path[260], RataMediaInfo* in) {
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

static int media_add(RataWinState* ws, const wchar_t* path, const RataMediaInfo* in, bool video, int sx, int sy) {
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
static void media_add_both(RataWinState* ws, const wchar_t* path, const RataMediaInfo* in, int sx, int sy) {
    const bool alone = ws->replace_node >= 0 || ws->loose;
    const int  v = media_add(ws, path, in, true, sx, sy);
    if (v < 0 || alone || !in->audio) return;
    const int a = media_add(ws, path, in, false, sx + (int)(190.0f * ws->app->cfg.zoom), sy);
    if (a >= 0) ws->sel_nodes[v] = true;
}

/* What the file of a node is and does; of another computer, as it told */
typedef struct MediaFar { RataMediaInfo info; RataMediaNow now; DWORD at; bool known; } MediaFar;
static MediaFar* s_med_far;                  /* one per node, when first needed */

static bool media_state(const RataNode* nd, RataMediaInfo* in, RataMediaNow* now) {
    if (rata_share_mine(nd->owner)) return rata_media_peek(nd->dev_id + 4, in) && rata_media_now(nd->dev_id + 4, now);
    const int i = rata_share_node_at(rata_share_now(), nd);
    if (!s_med_far || i < 0 || !s_med_far[i].known) return false;
    *in  = s_med_far[i].info;
    *now = s_med_far[i].now;
    now->pos = rata_media_later(now, (double)(GetTickCount() - s_med_far[i].at) * 0.001);
    return true;
}

static void media_time(double s, wchar_t out[24]) {
    const int t = (int)s, d = (int)((s - (double)t) * 10.0);
    if (t >= 3600) swprintf(out, 24, L"%d:%02d:%02d.%d", t / 3600, t / 60 % 60, t % 60, d);
    else           swprintf(out, 24, L"%d:%02d.%d", t / 60, t % 60, d);
}

/* insp_drag_slider 35 moves it, 36 and 37 where it starts and ends */
static void media_drag(RataWinState* ws, int ni, int x, bool done) {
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
static bool media_click(HWND hwnd, RataWinState* ws, int ni, POINT pt) {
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
static void modal_unit(const RataWinState* ws, char* out, size_t cap) {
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

static bool share_commit_modal(HWND hwnd, RataWinState* ws);

static void commit_modal(HWND hwnd, RataWinState* ws) {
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

/* ---- Library, presets and notes ------------------------------------------------------------ */

static void apply_menu_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int target_idx);
static void take_screenshot(HWND hwnd, RataWinState* ws, bool app, RataImageFormat fmt);
static void variant_resync(HWND hwnd, RataWinState* ws, const RataNode* before);
static void variant_panel_open(HWND hwnd, RataWinState* ws, int v);
static void variant_panel_layout(RataWinState* ws);
static void vhotkeys_sync(HWND hwnd, RataWinState* ws);
static void variant_panel_close(HWND hwnd, RataWinState* ws);
static void project_dialog(HWND hwnd, RataWinState* ws, bool save);
static void variant_switch_ui(HWND hwnd, RataWinState* ws, int v, int pos);
static void variant_add_pos_ui(HWND hwnd, RataWinState* ws, int v);
static void variant_key_capture(HWND hwnd, RataWinState* ws, int v, int p);
static void variant_delete_pos_ui(HWND hwnd, RataWinState* ws, int v, int pos);
static void variant_dissolve_ui(HWND hwnd, RataWinState* ws, int v);
static void variant_create_ui(HWND hwnd, RataWinState* ws);
static void toast_utf8(RataWinState* ws, const char* msg, DWORD ms);
static void share_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int who);
static RECT team_area(const RataWinState* ws);

/* Middle of the map area left visible by the side panels */
static void visible_map_center(const RataWinState* ws, int* out_x, int* out_y) {
    RECT vp = get_canvas_vp(ws);
    int l = vp.left, r = vp.right;
    if (ws->left_open && !IsRectEmpty(&ws->r_bus_panel)) l = ws->r_bus_panel.right;
    if (get_active_insp_node(ws) >= 0 && !IsRectEmpty(&ws->r_insp_panel)) r = ws->r_insp_panel.left;
    if (r - l < 80) { l = vp.left; r = vp.right; }
    *out_x = (l + r) / 2;
    *out_y = (vp.top + vp.bottom) / 2;
}

static void render_library(RataWinState* ws, const RataTheme* th) {
    ws->lib.open = ws->left_open;
    if (!ws->menu.open) ws->lib.ctx_item = -1;
    if (!ws->left_open) ws->lib.search_focus = false;
    RECT r = { 0, RATA_TB_H, RATA_LEFT_W, ws->h - RATA_SB_H };
    RataLibFonts f = { ws->f_title, ws->f_bold, ws->f_reg, ws->f_sm, ws->f_xs };
    rata_library_render(&ws->lib, &ws->surf, r, ws->app, th, &f, (POINT){ ws->mouse_x, ws->mouse_y });
    ws->r_bus_panel = ws->lib.r_panel;
}

/* Apps and windows come and go: polled while the library shows them */
static bool lib_poll_sources(HWND hwnd, RataWinState* ws, bool now) {
    if (!ws->left_open || !rata_library_shows_sources(&ws->lib)) return false;
    DWORD t = GetTickCount();
    if (!now && (uint32_t)(t - ws->last_apps_poll) < 1500u) return false;
    ws->last_apps_poll = t;
    start_async_dev_enum(hwnd, ws, RATA_ENUM_SOURCES);   /* RATA_MSG_DEV_READY shows them */
    return false;
}

/* A library entry made into its node at (sx, sy). Device entries are found again by id, so a
   device list that changed meanwhile still adds the device that was picked. */
static void lib_add_item(HWND hwnd, RataWinState* ws, const RataLibItem* it, int sx, int sy) {
    RataAppState* st = ws->app;
    RataMenuResult res = it->act;
    if (it->dev_id[0]) {
        int found = -1;
        const RataDeviceList* d = &st->devs;
        switch (res.action) {
        case RATA_ACT_ADD_INPUT:
            for (uint32_t i = 0; i < d->num_inputs; ++i) if (wcscmp(d->inputs[i].id, it->dev_id) == 0) { found = (int)i; break; }
            break;
        case RATA_ACT_ADD_OUTPUT:
        case RATA_ACT_ADD_LOOPBACK_DEV:
            for (uint32_t i = 0; i < d->num_outputs; ++i) if (wcscmp(d->outputs[i].id, it->dev_id) == 0) { found = (int)i; break; }
            break;
        case RATA_ACT_ADD_APP:
            for (uint32_t i = 0; i < d->num_apps; ++i) {
                wchar_t key[256];
                swprintf(key, 256, L"APP:%ls", d->apps[i].exe);
                if (_wcsicmp(key, it->dev_id) == 0) { found = (int)i; break; }
            }
            break;
        case RATA_ACT_ADD_SCREEN:
            for (uint32_t i = 0; i < d->num_screens; ++i) if (_wcsicmp(d->screens[i].id, it->dev_id) == 0) { found = (int)i; break; }
            break;
        default:
            found = res.param;
            break;
        }
        if (found < 0) {
            set_toast(ws, L"That source is no longer available", 2000);
            InvalidateRect(hwnd, NULL, FALSE);
            return;
        }
        res.param = found;
    }
    ws->ctx_menu_x   = sx;
    ws->ctx_menu_y   = sy;
    ws->replace_node = -1;
    apply_menu_action(hwnd, ws, res, it->ctx_idx);
    InvalidateRect(hwnd, NULL, FALSE);
}

static const char* lib_kind_label(RataNodeKind k, int proc_type) {
    if (k == RATA_NODE_AUDIO_PROC && rata_aproc_is_analyzer(proc_type)) return "AUDIO ANALYZER";
    if (k == RATA_NODE_VIDEO_PROC && rata_vproc_is_analyzer(proc_type)) return "VIDEO ANALYZER";
    switch (k) {
    case RATA_NODE_INPUT:      return "INPUT";
    case RATA_NODE_LOOPBACK:   return "LOOPBACK";
    case RATA_NODE_APP:        return "APP";
    case RATA_NODE_BUS:        return "APP BUS";
    case RATA_NODE_OUTPUT:     return "OUTPUT";
    case RATA_NODE_SCREEN:     return "SCREEN";
    case RATA_NODE_LAYOUT:     return "LAYOUT";
    case RATA_NODE_AUDIO_PROC: return "AUDIO PROCESSOR";
    case RATA_NODE_VIDEO_PROC: return "VIDEO PROCESSOR";
    case RATA_NODE_AUDIO_ENC:  return "AUDIO ENCODER";
    case RATA_NODE_VIDEO_ENC:  return "VIDEO ENCODER";
    case RATA_NODE_IMAGE_ENC:  return "IMAGE ENCODER";
    case RATA_NODE_EXPORT:     return "FILE EXPORT";
    case RATA_NODE_STREAM:     return "STREAM EXPORT";
    case RATA_NODE_VOICE:      return "GROUP VOICE";
    default:                   return "PRESET";
    }
}

/* Left click in the library; false when pt is not on it */
static bool lib_lbutton(HWND hwnd, RataWinState* ws, POINT pt) {
    RataLibrary* lib = &ws->lib;
    if (!ws->left_open || !PtInRect(&lib->r_panel, pt)) {
        if (lib->search_focus) { lib->search_focus = false; InvalidateRect(hwnd, NULL, FALSE); }
        return false;
    }
    InvalidateRect(hwnd, NULL, FALSE);
    if (PtInRect(&lib->r_close, pt)) {
        ws->left_open = false;
        lib->search_focus = false;
        return true;
    }
    if (PtInRect(&lib->r_search_clear, pt)) {
        lib->search[0] = L'\0';
        rata_te_reset(&lib->search_te, false);
        lib->search_focus = true;
        return true;
    }
    if (PtInRect(&lib->r_search, pt)) {
        bool was = lib->search_focus;
        lib->search_focus = true;
        rata_te_mouse_down(&lib->search_te, ws->surf.hdc, pt.x, was && (GetKeyState(VK_SHIFT) & 0x8000) != 0, false);
        SetCapture(hwnd);
        lib_poll_sources(hwnd, ws, true);
        return true;
    }
    lib->search_focus = false;
    for (int t = 0; t < RATA_LIB_SECTION_COUNT; ++t) {
        if (!PtInRect(&lib->r_tabs[t], pt)) continue;
        lib->section   = t;
        lib->search[0] = L'\0';
        rata_te_reset(&lib->search_te, false);
        if (t == RATA_LIB_PRESETS) rata_preset_refresh();
        lib_poll_sources(hwnd, ws, true);
        return true;
    }
    int g = rata_library_header_at(lib, pt);
    if (g >= 0) {
        rata_library_toggle_group(lib, g);
        return true;
    }
    const RataLibItem* it = rata_library_item_at(lib, pt);
    if (!it) return true;
    if (it->action_row) {
        int cx, cy;
        visible_map_center(ws, &cx, &cy);
        lib_add_item(hwnd, ws, it, cx, cy);
        return true;
    }
    ws->panel_drag_item    = *it;
    ws->panel_drag_pending = true;
    ws->panel_dragging     = false;
    ws->panel_drag_start_x = pt.x;
    ws->panel_drag_start_y = pt.y;
    SetCapture(hwnd);
    return true;
}

static bool lib_rbutton(HWND hwnd, RataWinState* ws, POINT pt) {
    RataLibrary* lib = &ws->lib;
    if (!ws->left_open || !PtInRect(&lib->r_panel, pt)) return false;
    const RataLibItem* it = rata_library_item_at(lib, pt);
    if (it && !it->action_row && it->ctx != RATA_LIB_CTX_NONE) {
        int grp = (it->ctx == RATA_LIB_CTX_BUS) ? RATA_GRP_BUS_CTX : (it->ctx == RATA_LIB_CTX_LAYOUT) ? RATA_GRP_LAYOUT_CTX : RATA_GRP_PRESET_CTX;
        lib->ctx_item = (int)(it - lib->items);
        rata_menu_open_ctx(&ws->menu, grp, it->ctx_idx, pt.x, pt.y, ws->w, ws->h - RATA_SB_H, ws->app);
    }
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

static void render_drag_ghost(RataWinState* ws, const RataTheme* th) {
    if (!ws->panel_dragging) return;
    RataSurface* s = &ws->surf;
    const RataLibItem* it = &ws->panel_drag_item;
    const int gw = 168, gh = 68;
    int gx = ws->mouse_x - gw / 2;
    int gy = ws->mouse_y - gh / 2;
    RECT rc = { gx, gy, gx + gw, gy + gh };
    rata_draw_soft_shadow(s, rc, 9.0f, 14.0f, 4.0f, 0.45f);
    rata_fill_round_rect(s, rc, 9.0f, th->accent_soft, th->accent_hi, 0.92f);
    RECT ir = { rc.left + 10, rc.top + 10, rc.left + 30, rc.top + 30 };
    rata_draw_svg_icon(s, it->icon, ir, 16.0f, it->col, 1.0f);
    GdiFlush();
    rata_draw_text_utf8(s->hdc, (RECT){ ir.right + 4, rc.top + 10, rc.right - 10, rc.top + 30 },
                        lib_kind_label(it->kind, (int)it->act.param), it->col, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text_utf8(s->hdc, (RECT){ rc.left + 10, rc.top + 34, rc.right - 10, rc.bottom - 8 },
                        it->name, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    GdiFlush();
}

/* ---- Notes ---------------------------------------------------------------------------------- */

static int notes_selected_count(const RataWinState* ws) {
    int c = 0;
    for (int n = 0; n < rata_top.notes; ++n) if (ws->app->notes[n].used && ws->sel_notes[n]) c++;
    return c;
}

static void note_editor_open(RataWinState* ws, int note, bool is_new) {
    if (note < 0 || note >= RATA_MAX_NOTES || !ws->app->notes[note].used) return;
    const RataNote* n = &ws->app->notes[note];
    ws->note_edit     = note;
    ws->note_new      = is_new;
    ws->note_color    = n->color;
    ws->note_buf[0]   = L'\0';
    ws->note_title[0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, n->text, -1, ws->note_buf, RATA_NOTE_TEXT);
    MultiByteToWideChar(CP_UTF8, 0, n->title, -1, ws->note_title, RATA_NOTE_TITLE);
    ws->note_buf[RATA_NOTE_TEXT - 1]    = L'\0';
    ws->note_title[RATA_NOTE_TITLE - 1] = L'\0';
    rata_te_bind(&ws->note_te, ws->note_buf, RATA_NOTE_TEXT, true);
    rata_te_bind(&ws->note_title_te, ws->note_title, RATA_NOTE_TITLE, false);
    ws->note_focus     = 0;
    ws->note_mouse_sel = false;
    ws->note_scroll    = 0;
    ws->modal_mode     = MODAL_NOTE;
}

/* A new note of (kind, node, key) or a map note at screen (sx, sy), opened for writing */
static void note_add(RataWinState* ws, int kind, int node, const char* key, int sx, int sy) {
    RataAppState* st = ws->app;
    int slot = rata_take_note_slot(st);
    if (slot < 0) { set_toast(ws, L"Maximum number of notes reached", 2000); return; }
    RataNote* n = &st->notes[slot];
    memset(n, 0, sizeof(*n));
    n->used = true;
    n->kind = (uint8_t)kind;
    n->node = node;
    n->w = 200.0f;
    n->h = 130.0f;
    /* Same color as the notes already on that node / setting, else the next one around */
    int first = (kind == RATA_NOTE_MAP) ? -1 : rata_notes_first(st, kind, node, key);
    if (first >= 0 && first != slot) n->color = st->notes[first].color;
    else {
        int used = 0;
        for (int i = 0; i < rata_top.notes; ++i) if (i != slot && st->notes[i].used) used++;
        n->color = (uint8_t)(used % RATA_NOTE_COLORS);
    }
    if (key) snprintf(n->key, sizeof(n->key), "%s", key);
    if (kind == RATA_NOTE_MAP) {
        RECT vp = get_canvas_vp(ws);
        float wx = 0.0f, wy = 0.0f;
        rata_canvas_screen_to_world(&st->cfg, vp, (float)sx, (float)sy, &wx, &wy);
        n->x = wx;
        n->y = wy;
        if (st->map_scope) {
            /* inside a variant: the note belongs to the shown position */
            n->variant = st->map_scope;
            n->vpos    = st->variants[st->map_scope - 1].active;
        }
    } else if (kind == RATA_NOTE_NODE) {
        ws->notes_ui.open_node = node;
    } else {
        ws->notes_ui.open_param_node = node;
        snprintf(ws->notes_ui.open_param_key, sizeof(ws->notes_ui.open_param_key), "%s", key ? key : "");
    }
    note_editor_open(ws, slot, true);
}

static void note_delete(RataWinState* ws, int note) {
    RataAppState* st = ws->app;
    if (note < 0 || note >= RATA_MAX_NOTES || !st->notes[note].used) return;
    RataNote* n = &st->notes[note];
    int kind = n->kind, node = n->node;
    char key[RATA_NOTE_KEY];
    snprintf(key, sizeof(key), "%s", n->key);
    n->used = false;
    ws->sel_notes[note] = false;
    if (kind == RATA_NOTE_NODE && ws->notes_ui.open_node == node && rata_notes_count(st, kind, node, NULL) == 0) ws->notes_ui.open_node = -1;
    if (kind == RATA_NOTE_PARAM && ws->notes_ui.open_param_node == node && rata_notes_count(st, kind, node, key) == 0) ws->notes_ui.open_param_node = -1;
    rata_config_save(st);
}

static void note_editor_close(RataWinState* ws, bool save) {
    RataAppState* st = ws->app;
    int ni = ws->note_edit;
    ws->modal_mode = MODAL_NONE;
    ws->note_edit  = -1;
    if (ni < 0 || ni >= RATA_MAX_NOTES || !st->notes[ni].used) return;
    RataNote* n = &st->notes[ni];
    if (!save) {
        if (ws->note_new) note_delete(ws, ni);
        return;
    }
    /* Trailing blank lines dropped; the text kept whole up to what the note holds */
    size_t len = wcslen(ws->note_buf);
    while (len > 0 && (ws->note_buf[len - 1] == L'\n' || ws->note_buf[len - 1] == L' ')) ws->note_buf[--len] = L'\0';
    size_t tl = wcslen(ws->note_title);
    while (tl > 0 && ws->note_title[tl - 1] == L' ') ws->note_title[--tl] = L'\0';
    const wchar_t* tp = ws->note_title;
    while (*tp == L' ') { ++tp; --tl; }
    if (len == 0 && tl == 0 && ws->note_new && n->kind != RATA_NOTE_MAP) {
        note_delete(ws, ni);
        return;
    }
    int bytes = WideCharToMultiByte(CP_UTF8, 0, ws->note_buf, (int)len, n->text, RATA_NOTE_TEXT - 1, NULL, NULL);
    if (bytes < 0) bytes = 0;
    n->text[bytes] = '\0';
    bytes = WideCharToMultiByte(CP_UTF8, 0, tp, (int)tl, n->title, RATA_NOTE_TITLE - 1, NULL, NULL);
    if (bytes < 0) bytes = 0;
    n->title[bytes] = '\0';
    n->color = (uint8_t)ws->note_color;
    rata_config_save(st);
}

/* Room for text: the note keeps its text and title as UTF-8 */
static bool note_room_text(void* ctx, const wchar_t* t) {
    (void)ctx;
    return WideCharToMultiByte(CP_UTF8, 0, t, -1, NULL, 0, NULL, NULL) - 1 <= RATA_NOTE_TEXT - 1;
}
static bool note_room_title(void* ctx, const wchar_t* t) {
    (void)ctx;
    return WideCharToMultiByte(CP_UTF8, 0, t, -1, NULL, 0, NULL, NULL) - 1 <= RATA_NOTE_TITLE - 1;
}
static const RataTeRules g_note_text_rules  = { NULL, note_room_text, NULL };
static const RataTeRules g_note_title_rules = { NULL, note_room_title, NULL };

/* Wrapped lines of the note text: starts[i] is the first character of line i */
static int note_layout(HDC hdc, HFONT f, const wchar_t* t, int width, int* starts, int max_lines) {
    HGDIOBJ of = SelectObject(hdc, f);
    int n = 0, s = 0, len = (int)wcslen(t);
    for (;;) {
        if (n >= max_lines) break;
        starts[n++] = s;
        int e = s;
        while (e < len && t[e] != L'\n') ++e;
        int seg = e - s;
        int fit = seg;
        SIZE sz;
        if (seg > 0) GetTextExtentExPointW(hdc, t + s, seg, width, &fit, NULL, &sz);
        if (fit >= seg) {
            if (e >= len) break;
            s = e + 1;           /* past the line break */
            continue;
        }
        if (fit < 1) fit = 1;
        int brk = -1;
        for (int k = s + fit; k > s; --k) if (t[k - 1] == L' ') { brk = k; break; }
        s = (brk > s) ? brk : s + fit;
    }
    SelectObject(hdc, of);
    return n;
}

static int note_line_of(const int* starts, int n, int caret) {
    int l = 0;
    for (int i = 0; i < n; ++i) if (starts[i] <= caret) l = i;
    return l;
}

static int note_text_w(HDC hdc, HFONT f, const wchar_t* t, int n) {
    if (n <= 0) return 0;
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, t, n, &sz);
    SelectObject(hdc, of);
    return (int)sz.cx;
}

/* Character of line `l` nearest to x (relative to the text left) */
static int note_hit_line(HDC hdc, HFONT f, const wchar_t* t, const int* starts, int n, int l, int x) {
    int len = (int)wcslen(t);
    int s = starts[l];
    int e = (l + 1 < n) ? starts[l + 1] : len;
    if (e > s && (t[e - 1] == L'\n' || (l + 1 < n && t[e - 1] == L' '))) --e;
    int best = s, best_d = 1 << 30;
    for (int k = s; k <= e; ++k) {
        int d = abs(note_text_w(hdc, f, t + s, k - s) - x);
        if (d < best_d) { best_d = d; best = k; }
    }
    return best;
}

#define NOTE_ED_W   460
#define NOTE_ED_H   372
#define NOTE_MAX_LINES 160
#define NOTE_INK    RGB(40, 34, 20)
#define NOTE_SOFT   RGB(120, 108, 80)
#define NOTE_SEL    RGB(40, 100, 230)   /* selection on paper: the accent vanishes on yellow */

static void note_editor_rects(RataWinState* ws) {
    int mx = (ws->w - NOTE_ED_W) / 2, my = (ws->h - NOTE_ED_H) / 2;
    ws->r_modal_box    = (RECT){ mx, my, mx + NOTE_ED_W, my + NOTE_ED_H };
    ws->r_modal_input  = (RECT){ mx + 18, my + 50, mx + NOTE_ED_W - 18, my + NOTE_ED_H - 60 };
    ws->r_note_title   = (RECT){ ws->r_modal_input.left + 14, ws->r_modal_input.top + 16,
                                 ws->r_modal_input.right - 14, ws->r_modal_input.top + 44 };
    ws->r_modal_cancel = (RECT){ mx + NOTE_ED_W - 248, my + NOTE_ED_H - 44, mx + NOTE_ED_W - 140, my + NOTE_ED_H - 16 };
    ws->r_modal_ok     = (RECT){ mx + NOTE_ED_W - 130, my + NOTE_ED_H - 44, mx + NOTE_ED_W - 18, my + NOTE_ED_H - 16 };
    for (int c = 0; c < RATA_NOTE_COLORS; ++c) {
        int x = mx + 18 + c * 28;
        ws->r_note_sw[c] = (RECT){ x, my + NOTE_ED_H - 42, x + 22, my + NOTE_ED_H - 20 };
    }
}

/* The text area of the editor (below the title) */
static RECT note_text_rect(const RataWinState* ws) {
    RECT tr = ws->r_modal_input;
    return (RECT){ tr.left + 14, ws->r_note_title.bottom + 8, tr.right - 14, tr.bottom - 26 };
}

static int note_line_h(HDC hdc, HFONT f) {
    HGDIOBJ of = SelectObject(hdc, f);
    TEXTMETRICW tm;
    GetTextMetricsW(hdc, &tm);
    SelectObject(hdc, of);
    return (int)tm.tmHeight + 2;
}

/* End of line l without its line break / wrapping space */
static int note_line_end(const wchar_t* t, const int* starts, int n, int l) {
    int len = (int)wcslen(t);
    int e = (l + 1 < n) ? starts[l + 1] : len;
    if (e > starts[l] && l + 1 < n && (t[e - 1] == L'\n' || t[e - 1] == L' ')) --e;
    return e;
}

static void render_note_editor(RataWinState* ws, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    const RataAppState* st = ws->app;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    bool dark = (st->cfg.theme == RATA_THEME_DARK);
    rata_fill_rect(s, (RECT){ 0, RATA_TB_H, ws->w, ws->h - RATA_SB_H }, RGB(0, 0, 0), dark ? 0.45f : 0.25f);
    note_editor_rects(ws);
    rata_draw_soft_shadow(s, ws->r_modal_box, 10.0f, 18.0f, 6.0f, dark ? 0.50f : 0.22f);
    rata_fill_round_rect(s, ws->r_modal_box, 10.0f, th->bg_surface, th->border, 0.95f);

    /* The note itself: square paper of its color, adhesive strip on top */
    COLORREF paper = rata_note_color(ws->note_color);
    RECT tr = ws->r_modal_input;
    rata_draw_soft_shadow(s, tr, 1.0f, 8.0f, 3.0f, dark ? 0.35f : 0.15f);
    rata_fill_rect(s, tr, paper, 1.0f);
    rata_fill_rect(s, (RECT){ tr.left, tr.top, tr.right, tr.top + 9 },
                   RGB(GetRValue(paper) * 94 / 100, GetGValue(paper) * 94 / 100, GetBValue(paper) * 94 / 100), 1.0f);
    RECT tl = ws->r_note_title;
    rata_fill_rect(s, (RECT){ tl.left, tl.bottom + 1, tl.right, tl.bottom + 2 }, NOTE_SOFT, ws->note_focus == 1 ? 0.75f : 0.30f);

    for (int c = 0; c < RATA_NOTE_COLORS; ++c) {
        RECT r = ws->r_note_sw[c];
        bool on = (c == ws->note_color), hv = PtInRect(&r, mpt);
        if (on) rata_fill_round_rect(s, (RECT){ r.left - 3, r.top - 3, r.right + 3, r.bottom + 3 }, 7.0f, th->accent, th->accent, 0.0f);
        rata_fill_round_rect(s, r, 5.0f, rata_note_color(c), hv ? th->text : th->border_strong, hv ? 1.2f : 0.6f);
    }
    bool hc = PtInRect(&ws->r_modal_cancel, mpt), ho = PtInRect(&ws->r_modal_ok, mpt);
    rata_fill_round_rect(s, ws->r_modal_cancel, 6.0f, hc ? th->bg_hover : th->bg_chrome, th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_modal_ok,     6.0f, ho ? th->accent_hi : th->accent, th->accent, 0.0f);

    /* Header */
    wchar_t title[160] = L"Note";
    if (ws->note_edit >= 0 && ws->note_edit < RATA_MAX_NOTES) {
        const RataNote* n = &st->notes[ws->note_edit];
        wchar_t w[96] = L"";
        if (n->kind == RATA_NOTE_MAP) {
            wcscpy(title, L"Map note");
        } else if (n->kind == RATA_NOTE_NODE && n->node >= 0 && n->node < RATA_MAX_NODES) {
            MultiByteToWideChar(CP_UTF8, 0, st->nodes[n->node].name, -1, w, 96);
            swprintf(title, 160, L"Node note · %ls", w);
        } else {
            MultiByteToWideChar(CP_UTF8, 0, rata_note_key_label(n->key), -1, w, 96);
            swprintf(title, 160, L"Note · %ls", w);
        }
    }
    GdiFlush();
    int mx = ws->r_modal_box.left, my = ws->r_modal_box.top;
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 12, mx + NOTE_ED_W - 18, my + 40 }, title, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 12, mx + NOTE_ED_W - 18, my + 40 }, L"Tab: title / text · Ctrl+Enter to save",
                   th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_cancel, L"Cancel", th->text_soft, ws->f_reg, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_ok, L"Save", th->accent_text, ws->f_bold, DT_CENTER | DT_VCENTER);

    /* Title field */
    if (!ws->note_title[0]) {
        rata_draw_text(s->hdc, tl, L"Title (optional)", NOTE_SOFT, ws->f_note_title, DT_LEFT | DT_VCENTER);
    }
    {
        RataTeStyle ts = { 0 };
        ts.font      = ws->f_note_title;
        ts.text      = NOTE_INK;
        ts.sel_bg    = NOTE_SEL;
        ts.sel_alpha = 0.32f;
        ts.caret     = NOTE_INK;
        ts.focused   = (ws->note_focus == 1);
        rata_te_draw_line(&ws->note_title_te, s, (RECT){ tl.left - 8, tl.top, tl.right + 8, tl.bottom }, &ts);
    }

    /* Text, wrapped by hand so the caret and the selection can be placed */
    static int starts[NOTE_MAX_LINES];
    RECT in = note_text_rect(ws);
    HFONT f = ws->f_note;
    int n = note_layout(s->hdc, f, ws->note_buf, in.right - in.left, starts, NOTE_MAX_LINES);
    int lh = note_line_h(s->hdc, f);
    int vis = (in.bottom - in.top) / lh;
    if (vis < 1) vis = 1;
    RataTextEdit* te = &ws->note_te;
    int cl = note_line_of(starts, n, te->caret);
    if (cl < ws->note_scroll) ws->note_scroll = cl;
    if (cl >= ws->note_scroll + vis) ws->note_scroll = cl - vis + 1;
    if (ws->note_scroll > n - 1) ws->note_scroll = (n > 0) ? n - 1 : 0;
    if (ws->note_scroll < 0) ws->note_scroll = 0;
    int len = (int)wcslen(ws->note_buf);
    if (len == 0) {
        rata_draw_text(s->hdc, (RECT){ in.left, in.top, in.right, in.top + lh }, L"Why this setup, what to remember…",
                       NOTE_SOFT, f, DT_LEFT | DT_TOP);
    }
    int sa, sb;
    rata_te_sel(te, &sa, &sb);
    bool focus_text = (ws->note_focus == 0);
    if (focus_text && sb > sa) {
        GdiFlush();
        for (int l = ws->note_scroll; l < n && l < ws->note_scroll + vis; ++l) {
            int a = starts[l], e = note_line_end(ws->note_buf, starts, n, l);
            int next = (l + 1 < n) ? starts[l + 1] : len;
            int s0 = sa > a ? sa : a, s1 = sb < e ? sb : e;
            bool past = (sb > e && sa < next && next > e);   /* the line break is selected too */
            if (s1 < s0 && !past) continue;
            if (s1 < s0) s1 = s0 = e;
            int x0 = in.left + note_text_w(s->hdc, f, ws->note_buf + a, s0 - a);
            int x1 = in.left + note_text_w(s->hdc, f, ws->note_buf + a, s1 - a) + (past ? 5 : 0);
            int y = in.top + (l - ws->note_scroll) * lh;
            if (x1 > x0) rata_fill_rect(s, (RECT){ x0, y, x1, y + lh }, NOTE_SEL, 0.32f);
        }
    }
    GdiFlush();
    for (int l = ws->note_scroll; l < n && l < ws->note_scroll + vis; ++l) {
        int a = starts[l], b = (l + 1 < n) ? starts[l + 1] : len;
        while (b > a && ws->note_buf[b - 1] == L'\n') --b;
        if (b <= a) continue;
        int y = in.top + (l - ws->note_scroll) * lh;
        HGDIOBJ of = SelectObject(s->hdc, f);
        SetBkMode(s->hdc, TRANSPARENT);
        SetTextColor(s->hdc, NOTE_INK);
        RECT clip = { in.left - 2, in.top, in.right + 4, in.bottom };
        rata_text_out(s->hdc, in.left, y, &clip, ws->note_buf + a, b - a);
        SelectObject(s->hdc, of);
    }
    GdiFlush();
    if (focus_text && sb == sa && ((GetTickCount() / 500u) & 1u) == 0u) {
        int cx = in.left + note_text_w(s->hdc, f, ws->note_buf + starts[cl], te->caret - starts[cl]);
        int cy = in.top + (cl - ws->note_scroll) * lh;
        rata_fill_rect(s, (RECT){ cx, cy + 1, cx + 2, cy + lh - 1 }, NOTE_INK, 1.0f);
    }
    wchar_t cnt[32];
    int bytes = WideCharToMultiByte(CP_UTF8, 0, ws->note_buf, -1, NULL, 0, NULL, NULL) - 1;
    swprintf(cnt, 32, L"%d / %d", bytes, RATA_NOTE_TEXT - 1);
    rata_draw_text(s->hdc, (RECT){ tr.left, tr.bottom - 22, tr.right - 10, tr.bottom - 4 },
                   cnt, NOTE_SOFT, ws->f_sm, DT_RIGHT | DT_VCENTER);
    GdiFlush();
}

/* Caret moves by line: dir 2 up, 3 down, 4 line start, 5 line end. Returns false when Up
   leaves the first line (the title is above). */
static bool note_move_caret(RataWinState* ws, int dir, bool extend) {
    RataTextEdit* te = &ws->note_te;
    int len = (int)wcslen(ws->note_buf);
    static int starts[NOTE_MAX_LINES];
    RECT in = note_text_rect(ws);
    HDC hdc = ws->surf.hdc;
    HFONT f = ws->f_note;
    int n = note_layout(hdc, f, ws->note_buf, in.right - in.left, starts, NOTE_MAX_LINES);
    int cl = note_line_of(starts, n, te->caret);
    if (dir == 4) { rata_te_move(te, starts[cl], extend); return true; }
    if (dir == 5) { rata_te_move(te, note_line_end(ws->note_buf, starts, n, cl), extend); return true; }
    int x = note_text_w(hdc, f, ws->note_buf + starts[cl], te->caret - starts[cl]);
    int tl = cl + (dir == 3 ? 1 : -1);
    if (tl < 0) {
        if (!extend) return false;
        rata_te_move(te, 0, true);
        return true;
    }
    if (tl >= n) { rata_te_move(te, len, extend); return true; }
    rata_te_move(te, note_hit_line(hdc, f, ws->note_buf, starts, n, tl, x), extend);
    return true;
}

/* Character of the text under pt */
static int note_hit_point(RataWinState* ws, POINT pt) {
    static int starts[NOTE_MAX_LINES];
    RECT in = note_text_rect(ws);
    HDC hdc = ws->surf.hdc;
    HFONT f = ws->f_note;
    int n = note_layout(hdc, f, ws->note_buf, in.right - in.left, starts, NOTE_MAX_LINES);
    int lh = note_line_h(hdc, f);
    int dy = pt.y - in.top;
    int l = ws->note_scroll + (dy < 0 ? -1 : dy / lh);
    if (l < 0) return 0;
    if (l >= n) return (int)wcslen(ws->note_buf);
    return note_hit_line(hdc, f, ws->note_buf, starts, n, l, pt.x - in.left);
}

/* Keys of the note editor (WM_KEYDOWN); true when used */
static bool note_editor_key(HWND hwnd, RataWinState* ws, WPARAM vk) {
    bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (vk == VK_ESCAPE) {
        note_editor_close(ws, false);
    } else if (vk == VK_TAB) {
        ws->note_focus ^= 1;
    } else if (ws->note_focus == 1) {
        if (vk == VK_DOWN) ws->note_focus = 0;
        else if (!rata_te_key(&ws->note_title_te, hwnd, (UINT)vk, &g_note_title_rules, NULL)) return false;
    } else {
        switch (vk) {
        case VK_UP:   if (!note_move_caret(ws, 2, shift)) ws->note_focus = 1; break;
        case VK_DOWN: note_move_caret(ws, 3, shift); break;
        case VK_HOME: if (ctrl) rata_te_key(&ws->note_te, hwnd, (UINT)vk, &g_note_text_rules, NULL); else note_move_caret(ws, 4, shift); break;
        case VK_END:  if (ctrl) rata_te_key(&ws->note_te, hwnd, (UINT)vk, &g_note_text_rules, NULL); else note_move_caret(ws, 5, shift); break;
        default:
            if (!rata_te_key(&ws->note_te, hwnd, (UINT)vk, &g_note_text_rules, NULL)) return false;
        }
    }
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

/* Characters of the note editor (WM_CHAR) */
static void note_editor_char(HWND hwnd, RataWinState* ws, wchar_t ch) {
    if (ch == L'\n') {                      /* Ctrl+Enter */
        note_editor_close(ws, true);
    } else if (ws->note_focus == 1) {
        if (ch == L'\r') ws->note_focus = 0;   /* Enter in the title: on to the text */
        else rata_te_char(&ws->note_title_te, ch, &g_note_title_rules);
    } else {
        rata_te_char(&ws->note_te, ch, &g_note_text_rules);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void note_editor_click(HWND hwnd, RataWinState* ws, POINT pt, bool dbl) {
    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    if (PtInRect(&ws->r_modal_ok, pt))          note_editor_close(ws, true);
    else if (PtInRect(&ws->r_modal_cancel, pt)) note_editor_close(ws, false);
    else if (PtInRect(&ws->r_note_title, pt)) {
        bool was = (ws->note_focus == 1);
        ws->note_focus = 1;
        rata_te_mouse_down(&ws->note_title_te, ws->surf.hdc, pt.x, shift && was, dbl);
        if (!dbl) SetCapture(hwnd);
    } else if (PtInRect(&ws->r_modal_input, pt)) {
        bool was = (ws->note_focus == 0);
        ws->note_focus = 0;
        int p = note_hit_point(ws, pt);
        if (dbl) {
            rata_te_select_word(&ws->note_te, p);
        } else {
            rata_te_move(&ws->note_te, p, shift && was);
            ws->note_mouse_sel = true;
            SetCapture(hwnd);
        }
    } else {
        for (int c = 0; c < RATA_NOTE_COLORS; ++c) if (PtInRect(&ws->r_note_sw[c], pt)) ws->note_color = c;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Mouse selection in the text fields: drag (true when one is selecting) and release */
static bool text_fields_drag(RataWinState* ws, int x, int y) {
    HDC hdc = ws->surf.hdc;
    if (ws->modal_mode == MODAL_NOTE) {
        if (ws->note_title_te.mouse_sel) { rata_te_mouse_move(&ws->note_title_te, hdc, x); return true; }
        if (ws->note_mouse_sel) { rata_te_move(&ws->note_te, note_hit_point(ws, (POINT){ x, y }), true); return true; }
        return false;
    }
    if (ws->modal_mode != MODAL_NONE) {
        if (ws->modal_te.mouse_sel) { rata_te_mouse_move(&ws->modal_te, hdc, x); return true; }
        return false;
    }
    if (ws->lib.search_te.mouse_sel) { rata_te_mouse_move(&ws->lib.search_te, hdc, x); return true; }
    return false;
}

static bool text_fields_release(HWND hwnd, RataWinState* ws) {
    bool any = ws->note_title_te.mouse_sel || ws->note_mouse_sel || ws->modal_te.mouse_sel || ws->lib.search_te.mouse_sel;
    ws->note_title_te.mouse_sel = false;
    ws->note_mouse_sel          = false;
    ws->modal_te.mouse_sel      = false;
    ws->lib.search_te.mouse_sel = false;
    if (any) {
        release_mouse(ws);
        InvalidateRect(hwnd, NULL, FALSE);
    }
    return any;
}

/* Opens a web link of a note in the browser (only http / https addresses are ever detected) */
static void note_open_link(HWND hwnd, RataWinState* ws, const RataNoteHit* h) {
    if (h->note < 0 || h->note >= RATA_MAX_NOTES || !ws->app->notes[h->note].used) return;
    wchar_t t[RATA_NOTE_TEXT];
    t[0] = L'\0';
    MultiByteToWideChar(CP_UTF8, 0, ws->app->notes[h->note].text, -1, t, RATA_NOTE_TEXT);
    int tl = (int)wcslen(t);
    if (h->off < 0 || h->off >= tl) return;
    /* The whole link the clicked piece belongs to */
    int a = h->off;
    while (a > 0 && rata_note_link_len(t, a) == 0) --a;
    int ll = rata_note_link_len(t, a);
    if (ll <= 0 || a + ll < h->off) return;
    wchar_t url[RATA_NOTE_TEXT + 16];
    int k = 0;
    if (towlower(t[a]) == L'w') { wcscpy(url, L"https://"); k = 8; }
    memcpy(url + k, t + a, (size_t)ll * sizeof(wchar_t));
    url[k + ll] = L'\0';
    ShellExecuteW(hwnd, L"open", url, NULL, NULL, SW_SHOWNORMAL);
}

/* Inspector labels become note anchors while the inspector is drawn */
typedef struct NoteHookCtx {
    RataWinState* ws;
    COLORREF      soft, muted, title;
} NoteHookCtx;
static NoteHookCtx g_note_hook;
static bool        g_note_right;   /* the next label is a setting's too, though at the right edge */

static void note_text_hook(void* ctx, HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT f, UINT fmt) {
    NoteHookCtx* c = (NoteHookCtx*)ctx;
    RataNotesUi* ui = &c->ws->notes_ui;
    if (!g_note_right) {
        if (fmt & (DT_CENTER | DT_RIGHT)) return;
        if (r.left < ui->insp_left + 8 || r.left > ui->insp_left + 16) return;
    }
    bool is_title = (col == c->title);
    if (col != c->soft && col != c->muted && !is_title) return;
    size_t n = wcslen(txt);
    if (n < 2 || n > 40) return;
    for (size_t i = 0; i < n; ++i) if (iswdigit(txt[i]) || txt[i] == L'%') return;
    if (ui->n_anchors >= RATA_NOTE_MAX_ANCHORS) return;
    char key[RATA_NOTE_KEY];
    int off = 0;
    if (is_title) { key[0] = '#'; key[1] = ' '; off = 2; }
    int b = WideCharToMultiByte(CP_UTF8, 0, txt, (int)n, key + off, RATA_NOTE_KEY - 1 - off, NULL, NULL);
    if (b <= 0) return;
    key[off + b] = '\0';
    if (rata_notes_anchor_find(ui, key)) return;
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, txt, (int)n, &sz);
    SelectObject(hdc, of);
    int top = (fmt & DT_VCENTER) ? (r.top + r.bottom - (int)sz.cy) / 2 : r.top;
    if (fmt & DT_RIGHT) r.left = r.right - (int)sz.cx;
    RataNoteAnchor* a = &ui->anchors[ui->n_anchors++];
    a->r = (RECT){ r.left - 2, top - 2, r.left + (int)sz.cx + 4, top + (int)sz.cy + 2 };
    snprintf(a->key, sizeof(a->key), "%s", key);
}

/* A click on a note tab / card (layer 0: on the map, 1: by the inspector) */
static void notes_click(HWND hwnd, RataWinState* ws, const RataNoteHit* h) {
    RataNotesUi* ui = &ws->notes_ui;
    switch (h->type) {
    case RATA_NH_NODE_TAB:
        ui->open_node = (ui->open_node == h->node) ? -1 : h->node;
        break;
    case RATA_NH_PARAM_TAB:
        if (ui->open_param_node == h->node && strcmp(ui->open_param_key, h->key) == 0) {
            ui->open_param_node = -1;
        } else {
            ui->open_param_node = h->node;
            snprintf(ui->open_param_key, sizeof(ui->open_param_key), "%s", h->key);
        }
        break;
    case RATA_NH_CARD:
        note_editor_open(ws, h->note, false);
        break;
    case RATA_NH_CARD_DEL:
        note_delete(ws, h->note);
        break;
    case RATA_NH_CARD_ADD:
        note_add(ws, h->key[0] ? RATA_NOTE_PARAM : RATA_NOTE_NODE, h->node, h->key[0] ? h->key : NULL, 0, 0);
        break;
    case RATA_NH_LINK:
        note_open_link(hwnd, ws, h);
        break;
    default:
        break;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Kind of note element under pt (cursor shapes), RATA_NH_NONE when none */
static int note_hit_type_at(RataWinState* ws, POINT pt) {
    const RataNoteHit* h = rata_notes_hit(&ws->notes_ui, pt, 1);
    if (h) return h->type;
    RECT vp = get_canvas_vp(ws);
    if (!PtInRect(&vp, pt)) return RATA_NH_NONE;
    if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt)) return RATA_NH_NONE;
    if (ws->left_open && PtInRect(&ws->lib.r_panel, pt)) return RATA_NH_NONE;
    h = rata_notes_hit(&ws->notes_ui, pt, 0);
    if (!h) return RATA_NH_NONE;
    if (rata_canvas_hit_node(ws->app, vp, pt.x, pt.y) >= 0) return RATA_NH_NONE;
    return h->type;
}

/* ---- Presets -------------------------------------------------------------------------------- */

static int find_bus_by_name(const RataAppState* st, const char* name) {
    for (int b = 0; b < rata_top.buses; ++b) if (st->buses[b].used && strcmp(st->buses[b].name, name) == 0) return b;
    return -1;
}

static int find_layout_by_name(const RataAppState* st, const char* name) {
    for (int l = 0; l < rata_top.layouts; ++l) if (st->layouts[l].used && strcmp(st->layouts[l].name, name) == 0) return l;
    return -1;
}

/* The preset's device node matched to this machine: same id, else same name. False: missing. */
static bool preset_resolve_device(const RataAppState* st, RataNode* nd, const char* dev_name) {
    const RataDeviceList* d = &st->devs;
    switch (nd->kind) {
    case RATA_NODE_INPUT:
        for (uint32_t i = 0; i < d->num_inputs; ++i) if (wcscmp(d->inputs[i].id, nd->dev_id) == 0) return true;
        for (uint32_t i = 0; dev_name[0] && i < d->num_inputs; ++i) {
            if (strcmp(d->inputs[i].name, dev_name) == 0) { wcsncpy(nd->dev_id, d->inputs[i].id, 255); return true; }
        }
        return d->num_inputs + d->num_outputs == 0;
    case RATA_NODE_OUTPUT:
    case RATA_NODE_LOOPBACK:
        if (nd->kind == RATA_NODE_LOOPBACK && (!nd->dev_id[0] || wcscmp(nd->dev_id, L"SYSTEM_LOOPBACK") == 0)) return true;
        for (uint32_t i = 0; i < d->num_outputs; ++i) if (wcscmp(d->outputs[i].id, nd->dev_id) == 0) return true;
        for (uint32_t i = 0; dev_name[0] && i < d->num_outputs; ++i) {
            if (strcmp(d->outputs[i].name, dev_name) == 0) { wcsncpy(nd->dev_id, d->outputs[i].id, 255); return true; }
        }
        return d->num_inputs + d->num_outputs == 0;
    case RATA_NODE_SCREEN:
        if (wcsncmp(nd->dev_id, L"MON:", 4) != 0 && wcsncmp(nd->dev_id, L"CAM:", 4) != 0) return true;
        for (uint32_t i = 0; i < d->num_screens; ++i) if (_wcsicmp(d->screens[i].id, nd->dev_id) == 0) return true;
        for (uint32_t i = 0; dev_name[0] && i < d->num_screens; ++i) {
            if (strcmp(d->screens[i].name, dev_name) == 0 && wcsncmp(d->screens[i].id, nd->dev_id, 4) == 0) {
                wcsncpy(nd->dev_id, d->screens[i].id, 255);
                return true;
            }
        }
        return d->num_screens == 0;
    default:
        return true;
    }
}

/* The device of a node that only names what it is for (RATA_ROLE_*), found on this machine. A
   node the preset left with its generic name takes the device's. Roles without a device stay as
   they are and show as missing. */
static void preset_role_set(RataNode* nd, const wchar_t* id, const char* dev_name) {
    static const char* const kGeneric[] = { "Microphone", "Instrument", "Speakers / Headphones", "Screen", "Camera", "Second Camera" };
    wcsncpy(nd->dev_id, id, 255);
    nd->dev_id[255] = L'\0';
    rata_node_source_defaults(nd);
    for (int i = 0; i < (int)(sizeof(kGeneric) / sizeof(kGeneric[0])); ++i) {
        if (strcmp(nd->name, kGeneric[i]) == 0) { copy_trunc(nd->name, sizeof(nd->name), dev_name); return; }
    }
}

static void preset_resolve_roles(RataAppState* st, RataPreset* p) {
    bool video = false;
    for (int i = 0; i < p->n_nodes; ++i) if (p->nodes[i].used && p->nodes[i].kind == RATA_NODE_SCREEN) video = true;
    if (video) rata_devices_enum_screens(&st->devs);
    const RataDeviceList* d = &st->devs;
    int in = d->num_inputs ? 0 : -1, out = d->num_outputs ? 0 : -1, mon = -1, cam[2] = { -1, -1 };
    for (int i = 0; i < (int)d->num_inputs; ++i)  if (d->inputs[i].is_default)  { in = i; break; }
    for (int i = 0; i < (int)d->num_outputs; ++i) if (d->outputs[i].is_default) { out = i; break; }
    for (int i = 0; i < (int)d->num_screens; ++i) {
        const RataScreenTarget* s = &d->screens[i];
        if (s->kind == RATA_SCR_MONITOR && (mon < 0 || (s->is_primary && !d->screens[mon].is_primary))) mon = i;
        if (s->kind == RATA_SCR_CAMERA) {
            if (cam[0] < 0) cam[0] = i;
            else if (cam[1] < 0) cam[1] = i;
        }
    }
    bool has_mic = false;
    for (int i = 0; i < p->n_nodes; ++i) if (p->nodes[i].used && wcscmp(p->nodes[i].dev_id, RATA_ROLE_MIC) == 0) has_mic = true;
    for (int i = 0; i < p->n_nodes; ++i) {
        RataNode* nd = &p->nodes[i];
        if (!nd->used) continue;
        bool inst = wcscmp(nd->dev_id, RATA_ROLE_INST) == 0;
        if (nd->kind == RATA_NODE_INPUT && in >= 0 && (inst || wcscmp(nd->dev_id, RATA_ROLE_MIC) == 0)) {
            /* An instrument beside a microphone: the second input of the same interface, or
               another device when that one has a single channel */
            int k = in;
            if (has_mic && inst) {
                if (d->inputs[in].channels == 1 && d->num_inputs > 1) {
                    k = (in == 0) ? 1 : 0;
                } else if (d->inputs[in].channels != 1) {
                    for (int w = 0; w < p->n_wires; ++w) if (p->wires[w].used && p->wires[w].src_node == i) p->wires[w].src_pin = 1;
                }
            }
            preset_role_set(nd, d->inputs[k].id, d->inputs[k].name);
        } else if (nd->kind == RATA_NODE_OUTPUT && out >= 0 && wcscmp(nd->dev_id, RATA_ROLE_OUT) == 0) {
            preset_role_set(nd, d->outputs[out].id, d->outputs[out].name);
        } else if (nd->kind == RATA_NODE_SCREEN) {
            int k = (wcscmp(nd->dev_id, RATA_ROLE_SCREEN) == 0) ? mon : (wcscmp(nd->dev_id, RATA_ROLE_CAMERA) == 0) ? cam[0] :
                    (wcscmp(nd->dev_id, RATA_ROLE_CAM2) == 0) ? cam[1] : -1;
            if (k >= 0) preset_role_set(nd, d->screens[k].id, d->screens[k].name);
        } else if (nd->kind == RATA_NODE_LAYOUT && p->new_layouts) {
            /* Its own layout each time: one with the same name may be in use */
            char base[48];
            copy_trunc(base, sizeof(base), p->ref_name[i]);
            for (int k = 2; k < 100; ++k) {
                if (find_layout_by_name(st, p->ref_name[i]) < 0) break;
                snprintf(p->ref_name[i], sizeof(p->ref_name[0]), "%.40s %d", base, k);
            }
        }
    }
}

/* Places the nodes of p (freed here) centered at screen (sx, sy) and selects them. done: what to
   say when it went well ("“Voice” added", "Pasted"). out_map (optional, RATA_MAX_NODES):
   the slot each node of p got, -1 for none. */
static bool preset_insert(HWND hwnd, RataWinState* ws, RataPreset* p, const wchar_t* done, int sx, int sy, int* out_map) {
    RataAppState* st = ws->app;
    preset_resolve_roles(st, p);

    int need = 0, room = 0;
    for (int i = 0; i < p->n_nodes; ++i) if (p->nodes[i].used) need++;
    for (int i = 0; i < RATA_MAX_NODES; ++i) if (rata_node_slot_free(st, i)) room++;
    if (need > room) {
        free(p);
        set_toast(ws, L"Not enough room on the map for these nodes (node limit)", 2600);
        return false;
    }
    /* Inside an open variant the preset's nodes join its shown position: sources, processors
       and layouts only, no variants */
    uint8_t scope = st->map_scope;
    if (scope) {
        bool fits = true;
        for (int i = 0; i < p->n_nodes && fits; ++i) {
            const RataNode* nd = &p->nodes[i];
            if (nd->used && (nd->variant || rata_variant_is_special(nd->kind) || !rata_variant_kind_ok(nd->kind))) fits = false;
        }
        if (!fits) {
            free(p);
            set_toast(ws, L"This can't go inside a variant: only sources, processors and layouts", 2800);
            return false;
        }
    }
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < p->n_nodes; ++i) {
        const RataNode* nd = &p->nodes[i];
        if (!nd->used || nd->variant) continue;   /* a variant's inside moves with it */
        if (nd->x < x0) x0 = nd->x;
        if (nd->y < y0) y0 = nd->y;
        if (nd->x + nd->w > x1) x1 = nd->x + nd->w;
        if (nd->y + nd->h > y1) y1 = nd->y + nd->h;
    }
    for (int i = 0; i < p->n_notes; ++i) {
        const RataNote* n = &p->notes[i];
        if (!n->used || n->kind != RATA_NOTE_MAP || n->variant) continue;
        if (n->x < x0) x0 = n->x;
        if (n->y < y0) y0 = n->y;
        if (n->x + n->w > x1) x1 = n->x + n->w;
        if (n->y + n->h > y1) y1 = n->y + n->h;
    }
    if (x1 < x0) { free(p); set_toast(ws, L"There is nothing in it", 1800); return false; }

    RECT vp = get_canvas_vp(ws);
    float wx = 0.0f, wy = 0.0f;
    rata_canvas_screen_to_world(&st->cfg, vp, (float)sx, (float)sy, &wx, &wy);
    float dx = wx - 0.5f * (x0 + x1), dy = wy - 0.5f * (y0 + y1);

    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    ws->replace_node = -1;

    static int map[RATA_MAX_NODES];
    int missing = 0, streams = 0, dropped = 0, muted_out = 0;
    for (int i = 0; i < RATA_MAX_NODES; ++i) map[i] = -1;
    /* The preset's variants get free variant slots; without one their nodes come in plain
       (the active position only) */
    int vmap[RATA_MAX_VARIANTS];
    for (int v = 0; v < RATA_MAX_VARIANTS; ++v) {
        vmap[v] = -1;
        if (!p->variants[v].used) continue;
        for (int k = 0; k < RATA_MAX_VARIANTS; ++k) {
            if (st->variants[k].used) continue;
            bool taken = false;
            for (int j = 0; j < v && !taken; ++j) taken = (vmap[j] == k);
            if (taken) continue;
            vmap[v] = k;
            rata_top_raise(&rata_top.variants, k);
            break;
        }
        if (vmap[v] < 0) { dropped++; continue; }
        RataVariant* va = &st->variants[vmap[v]];
        *va = p->variants[v];
        va->used = true;
        va->view_zoom = 0.0f;   /* fitted when it first opens */
        for (int q = 0; q < va->n_pos && q < RATA_VARIANT_MAX_POS; ++q) {
            RataHotkeyOwner self = { RATA_HKO_POSITION, vmap[v], q };
            if (va->hotkey[q] && rata_hotkey_owner(st, va->hotkey[q], &self, NULL, NULL, 0)) va->hotkey[q] = 0;
        }
        if (st->next_variant_id == 0) st->next_variant_id = 1;
        va->id = st->next_variant_id++;
        if (va->active >= va->n_pos) va->active = 0;
    }
    for (int i = 0; i < p->n_nodes; ++i) {
        RataNode* nd = &p->nodes[i];
        if (!nd->used) continue;
        if (rata_variant_is_special(nd->kind)) {
            /* the Variant, Variant In and Out nodes come with their variant only */
            int rv = (int)nd->var_ref - 1;
            if (rv < 0 || rv >= RATA_MAX_VARIANTS || vmap[rv] < 0) continue;
            nd->var_ref = (uint8_t)(vmap[rv] + 1);
        } else {
            nd->var_ref = 0;
        }
        int pv = (int)nd->variant - 1;
        if (scope) {
            nd->variant = scope;
            nd->vpos    = st->variants[scope - 1].active;
            nd->parked  = false;
        } else if (pv >= 0 && (pv >= RATA_MAX_VARIANTS || vmap[pv] < 0)) {
            if (nd->parked) continue;
            nd->variant = 0; nd->vpos = 0;
        } else if (pv >= 0) {
            nd->variant = (uint8_t)(vmap[pv] + 1);
        } else {
            nd->parked = false;
        }
        nd->x += dx;
        nd->y += dy;
        if (nd->kind == RATA_NODE_BUS) {
            const char* bn = p->ref_name[i][0] ? p->ref_name[i] : nd->name;
            int b = find_bus_by_name(st, bn);
            if (b < 0) {
                b = rata_take_bus_slot(st);
                if (b < 0) { dropped++; continue; }
                RataBus* bs = &st->buses[b];
                rata_bus_init(bs);
                if (p->ref_bus[i].ch_to) { *bs = p->ref_bus[i]; bs->used = true; }
                if (!bs->ch_from) bs->ch_from = bs->ch_to;
                bs->id = st->next_bus_id++;
                snprintf(bs->name, sizeof(bs->name), "%s", bn);
            }
            nd->bus_id = st->buses[b].id;
            snprintf(nd->name, sizeof(nd->name), "%s", st->buses[b].name);
        } else if (nd->kind == RATA_NODE_LAYOUT) {
            const char* ln = p->ref_name[i][0] ? p->ref_name[i] : nd->name;
            int l = find_layout_by_name(st, ln);
            if (l < 0) {
                l = rata_take_layout_slot(st);
                if (l < 0) { dropped++; continue; }
                RataLayout* ly = &st->layouts[l];
                memset(ly, 0, sizeof(*ly));
                ly->used = true;
                ly->id   = st->next_layout_id++;
                snprintf(ly->name, sizeof(ly->name), "%s", ln);
            }
            nd->layout_id     = st->layouts[l].id;
            nd->lay_solo_wire = -1;
            snprintf(nd->name, sizeof(nd->name), "%s", st->layouts[l].name);
        } else if (nd->kind == RATA_NODE_STREAM) {
            nd->str_cam_id  = (st->next_cam_id <= RATA_VCAM_MAX_ID) ? st->next_cam_id++ : 0;
            nd->str_cam_reg = RATA_VCAM_UNREGISTERED;
            nd->str_key[0]  = '\0';
            if (nd->str_vcam) streams++;
        } else if (nd->kind == RATA_NODE_OUTPUT && nd->muted) {
            muted_out++;
        }
        if (!preset_resolve_device(st, nd, p->dev_name[i])) missing++;
        if (nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC || rata_node_is_encoder(nd->kind) ||
            nd->kind == RATA_NODE_EXPORT || nd->kind == RATA_NODE_STREAM) {
            char base[64], nm[64];
            snprintf(base, sizeof(base), "%s", nd->name);
            unique_node_name(st, base, nm, sizeof(nm));
            if (strcmp(nm, base) != 0) {
                /* "Compressor 2" taken: number on from "Compressor", not "Compressor 2 2" */
                size_t n = strlen(base), e = n;
                while (e > 0 && base[e - 1] >= '0' && base[e - 1] <= '9') e--;
                if (e < n && e > 1 && base[e - 1] == ' ') {
                    base[e - 1] = '\0';
                    unique_node_name(st, base, nm, sizeof(nm));
                }
            }
            snprintf(nd->name, sizeof(nd->name), "%s", nm);
        }
        int slot = rata_take_node_slot(st);
        if (slot < 0) { dropped++; continue; }
        st->nodes[slot] = *nd;
        st->nodes[slot].used = !nd->parked;
        map[i] = slot;
        if (!nd->parked && nd->variant == scope) ws->sel_nodes[slot] = true;
    }
    /* Export sections point at the preset's encoders: now at their new slots */
    for (int i = 0; i < p->n_nodes; ++i) {
        if (map[i] < 0 || st->nodes[map[i]].kind != RATA_NODE_EXPORT) continue;
        RataNode* nd = &st->nodes[map[i]];
        for (int f = 0; f < RATA_EXPORT_MAX_FILES; ++f) {
            int e = nd->exp_files[f].enc_node;
            if (e >= 0) nd->exp_files[f].enc_node = (e < p->n_nodes) ? map[e] : -1;
        }
    }
    for (int w = 0; w < p->n_wires; ++w) {
        RataWire c = p->wires[w];
        if (!c.used || c.src_node < 0 || c.src_node >= p->n_nodes || c.dst_node < 0 || c.dst_node >= p->n_nodes) continue;
        if (map[c.src_node] < 0 || map[c.dst_node] < 0) continue;
        c.src_node = map[c.src_node];
        c.dst_node = map[c.dst_node];
        if (c.parked || st->nodes[c.src_node].parked || st->nodes[c.dst_node].parked) {
            /* a wire of a position not shown: kept as it is, checked when the position comes in */
            if (!c.parked || !st->nodes[c.src_node].parked || !st->nodes[c.dst_node].parked) continue;
            int k = rata_take_wire_slot(st);
            if (k < 0) continue;
            c.used     = false;
            c.derived  = false;
            c.pw_owner = -1;
            c.variant  = st->nodes[c.src_node].variant;
            st->wires[k] = c;
            continue;
        }
        if (c.vid_hotkey && rata_hotkey_owner(st, c.vid_hotkey, NULL, NULL, NULL, 0)) c.vid_hotkey = 0;   /* one key, one job */
        add_wire_copy(st, &c);
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        RataPortWire c = p->pwires[i];
        if (!c.used || c.variant >= RATA_MAX_VARIANTS || vmap[c.variant] < 0) continue;
        if (c.node >= 0) {
            if (c.node >= p->n_nodes || map[c.node] < 0) continue;
            c.node = map[c.node];
        }
        c.variant = (uint8_t)vmap[c.variant];
        if (c.props.vid_hotkey && rata_hotkey_owner(st, c.props.vid_hotkey, NULL, NULL, NULL, 0)) c.props.vid_hotkey = 0;
        int k = rata_take_pwire_slot(st);
        if (k >= 0) st->pwires[k] = c;
    }
    if (out_map) memcpy(out_map, map, sizeof(map));
    rata_variant_rebuild(st);
    int notes_lost = 0;
    for (int i = 0; i < p->n_notes; ++i) {
        RataNote nt = p->notes[i];
        if (!nt.used) continue;
        if (nt.kind == RATA_NOTE_MAP) {
            nt.x += dx;
            nt.y += dy;
            nt.node = -1;
            /* A note of a variant that came along stays in its position */
            int pv = (int)nt.variant - 1;
            if (pv >= 0 && pv < RATA_MAX_VARIANTS && vmap[pv] >= 0) {
                nt.variant = (uint8_t)(vmap[pv] + 1);
                if (nt.parked) nt.used = false;
            } else {
                if (nt.parked) continue;
                nt.variant = scope;   /* inside an open variant: its shown position */
                nt.vpos    = scope ? st->variants[scope - 1].active : 0;
            }
        } else {
            nt.variant = 0; nt.vpos = 0; nt.parked = false;
            if (nt.node < 0 || nt.node >= p->n_nodes || map[nt.node] < 0) continue;
            nt.node = map[nt.node];
        }
        int slot = rata_take_note_slot(st);
        if (slot < 0) { notes_lost++; continue; }
        st->notes[slot] = nt;
        if (nt.kind == RATA_NOTE_MAP && nt.used && nt.variant == scope) ws->sel_notes[slot] = true;
    }
    free(p);

    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!ws->sel_nodes[i]) continue;
        if (st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    rata_asio_sync_registry(st, rata_share_mine);
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);

    wchar_t msg[240];
    if (missing > 0) {
        swprintf(msg, 240, L"%ls · %d device%ls not found: right-click › Replace", done, missing, missing == 1 ? L"" : L"s");
    } else if (streams > 0) {
        swprintf(msg, 240, L"%ls · register the Stream camera from its node menu", done);
    } else if (dropped > 0 || notes_lost > 0) {
        swprintf(msg, 240, L"%ls · some items did not fit", done);
    } else if (muted_out > 0) {
        swprintf(msg, 240, L"%ls · its output is muted: put headphones on, then unmute it", done);
    } else {
        swprintf(msg, 240, L"%ls", done);
    }
    set_toast(ws, msg, (missing > 0 || muted_out > 0) ? 4200 : 2400);
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

static void preset_apply(HWND hwnd, RataWinState* ws, int idx, int sx, int sy) {
    int np = 0;
    const RataPresetInfo* pl = rata_preset_list(&np);
    if (idx < 0 || idx >= np) return;
    wchar_t wn[96], done[120];
    MultiByteToWideChar(CP_UTF8, 0, pl[idx].name, -1, wn, 96);
    wn[95] = L'\0';
    swprintf(done, 120, L"“%ls” added", wn);
    RataPreset* p = rata_preset_load(pl[idx].path);
    if (!p) { set_toast(ws, L"This preset could not be read", 2200); return; }
    preset_insert(hwnd, ws, p, done, sx, sy, NULL);
}

/* ---- Copy, paste, duplicate ---------------------------------------------------------------------
   The selection goes through the preset writer and reader, so wires, variants, notes and devices
   come along as they do with a preset (a stream key never does). On the clipboard it is the preset
   text in a format of its own. */
static UINT clip_format(void) {
    static UINT f;
    if (!f) f = RegisterClipboardFormatW(L"RATA nodes");
    return f;
}

static bool clip_temp_path(wchar_t* out) {
    wchar_t dir[MAX_PATH];
    DWORD n = GetTempPathW(MAX_PATH, dir);
    return n > 0 && n < MAX_PATH && GetTempFileNameW(dir, L"rat", 0, out) != 0;
}

static bool clip_anything_selected(const RataWinState* ws) {
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (nd->used && ws->sel_nodes[i] && (nd->kind == RATA_NODE_VARIANT || !rata_variant_is_special(nd->kind))) return true;
    }
    for (int n = 0; n < rata_top.notes; ++n) if (ws->app->notes[n].used && ws->app->notes[n].kind == RATA_NOTE_MAP && ws->sel_notes[n]) return true;
    return false;
}

static bool sel_copy(HWND hwnd, RataWinState* ws) {
    wchar_t path[MAX_PATH];
    if (!clip_anything_selected(ws) || !clip_temp_path(path)) return false;
    bool ok = false;
    if (rata_preset_save(ws->app, ws->sel_nodes, ws->sel_notes, path)) {
        FILE* f = _wfopen(path, L"rb");
        if (f) {
            fseek(f, 0, SEEK_END);
            long n = ftell(f);
            rewind(f);
            HGLOBAL h = n > 0 ? GlobalAlloc(GMEM_MOVEABLE, sizeof(uint32_t) + (size_t)n) : NULL;
            uint8_t* d = h ? (uint8_t*)GlobalLock(h) : NULL;
            if (d) {
                uint32_t len = (uint32_t)n;
                memcpy(d, &len, sizeof(len));
                ok = fread(d + sizeof(len), 1, (size_t)n, f) == (size_t)n;
                GlobalUnlock(h);
                if (ok) {
                    ok = OpenClipboard(hwnd) != 0;
                    if (ok) {
                        EmptyClipboard();
                        ok = SetClipboardData(clip_format(), h) != NULL;
                        CloseClipboard();
                    }
                }
            }
            if (h && !ok) GlobalFree(h);
            fclose(f);
        }
    }
    DeleteFileW(path);
    set_toast(ws, ok ? L"Copied" : L"Could not copy", 1200);
    InvalidateRect(hwnd, NULL, FALSE);
    return ok;
}

static void sel_paste(HWND hwnd, RataWinState* ws, int sx, int sy) {
    wchar_t path[MAX_PATH];
    if (!IsClipboardFormatAvailable(clip_format()) || !clip_temp_path(path)) return;
    bool ok = false;
    if (OpenClipboard(hwnd)) {
        HGLOBAL h = GetClipboardData(clip_format());
        const uint8_t* d = h ? (const uint8_t*)GlobalLock(h) : NULL;
        if (d) {
            uint32_t len = 0;
            size_t have = GlobalSize(h);
            if (have > sizeof(len)) memcpy(&len, d, sizeof(len));
            FILE* f = (len > 0 && len <= have - sizeof(len)) ? _wfopen(path, L"wb") : NULL;
            if (f) {
                ok = fwrite(d + sizeof(len), 1, len, f) == len;
                if (fclose(f) != 0) ok = false;
            }
            GlobalUnlock(h);
        }
        CloseClipboard();
    }
    RataPreset* p = ok ? rata_preset_load(path) : NULL;
    DeleteFileW(path);
    if (!p) { set_toast(ws, L"What was copied could not be read", 2000); InvalidateRect(hwnd, NULL, FALSE); return; }
    p->new_layouts = true;
    preset_insert(hwnd, ws, p, L"Pasted", sx, sy, NULL);
}

/* A copy beside the selection; the clipboard stays as it is */
static void sel_duplicate(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    wchar_t path[MAX_PATH];
    if (!clip_anything_selected(ws) || !clip_temp_path(path)) return;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || !ws->sel_nodes[i] || (rata_variant_is_special(nd->kind) && nd->kind != RATA_NODE_VARIANT)) continue;
        x0 = fminf(x0, nd->x); y0 = fminf(y0, nd->y); x1 = fmaxf(x1, nd->x + nd->w); y1 = fmaxf(y1, nd->y + nd->h);
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind != RATA_NOTE_MAP || !ws->sel_notes[n]) continue;
        x0 = fminf(x0, nt->x); y0 = fminf(y0, nt->y); x1 = fmaxf(x1, nt->x + nt->w); y1 = fmaxf(y1, nt->y + nt->h);
    }
    RataPreset* p = rata_preset_save(st, ws->sel_nodes, ws->sel_notes, path) ? rata_preset_load(path) : NULL;
    DeleteFileW(path);
    if (!p) { set_toast(ws, L"Could not duplicate", 1800); InvalidateRect(hwnd, NULL, FALSE); return; }
    p->new_layouts = true;
    float sx = 0.0f, sy = 0.0f;
    rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), 0.5f * (x0 + x1) + (x1 - x0) + 32.0f, 0.5f * (y0 + y1), &sx, &sy);
    preset_insert(hwnd, ws, p, L"Duplicated", (int)roundf(sx), (int)roundf(sy), NULL);
}

/* ---- Duplicate in Parallel ----------------------------------------------------------------------
   The copy works beside the original: what feeds it and what it feeds are the same nodes. Only what
   changes the signal is copied (processors, encoders, variants); sources, buses, layouts and
   destinations in the selection are shared by both. */
static bool parallel_kind(const RataNode* nd) {
    return nd->used && (nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC ||
                        nd->kind == RATA_NODE_VARIANT || rata_node_is_encoder(nd->kind));
}

static bool parallel_any(const RataWinState* ws) {
    for (int i = 0; i < rata_top.nodes; ++i) if (ws->sel_nodes[i] && parallel_kind(&ws->app->nodes[i])) return true;
    return false;
}

/* The settings a repeated wire starts with: the same, its Layout view in front, its key left to the first */
static RataWire parallel_props(const RataAppState* st, const RataWire* from, int dst_node) {
    RataWire c = *from;
    c.vid_hotkey = 0;
    if (st->nodes[dst_node].kind == RATA_NODE_LAYOUT) {
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* o = &st->wires[w];
            if (o->used && o->dst_node == dst_node && o->vid_z >= c.vid_z) c.vid_z = o->vid_z + 1;
        }
    }
    return c;
}

/* A port wire sn:sp -> dn:dp with the settings of another one */
static bool parallel_port_wire(RataAppState* st, int sn, int sp, int dn, int dp, const RataWire* from) {
    RataWire props = parallel_props(st, from, dn);
    if (!rata_variant_connect_pins(st, sn, sp, dn, dp, NULL)) return false;
    for (int k = 0; k < rata_top.pwires; ++k) {
        int a, ap, b, bp;
        if (!st->pwires[k].used || st->pwires[k].parked || !rata_variant_pwire_ends(st, k, &a, &ap, &b, &bp)) continue;
        if (a != sn || ap != sp || b != dn || bp != dp) continue;
        st->pwires[k].props = props;
        /* the engine wires made just now hold the default settings: made again from these */
        for (int w = 0; w < rata_top.wires; ++w) {
            if (st->wires[w].used && st->wires[w].derived && st->wires[w].pw_owner == k) st->wires[w].used = false;
        }
        rata_variant_rebuild(st);
        break;
    }
    return true;
}

static void sel_parallel(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    static bool     pick[RATA_MAX_NODES];
    static int      num[RATA_MAX_NODES], placed[RATA_MAX_NODES], twin[RATA_MAX_NODES];
    static RataWire wires[RATA_MAX_WIRES];
    static RataPortWire pwires[RATA_MAX_PORT_WIRES];
    bool var_in[RATA_MAX_VARIANTS];
    wchar_t path[MAX_PATH];
    if (!parallel_any(ws)) { set_toast(ws, L"Select a processor, an encoder or a variant to put another one beside it", 2400); InvalidateRect(hwnd, NULL, FALSE); return; }
    if (!clip_temp_path(path)) return;

    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        pick[i] = ws->sel_nodes[i] && parallel_kind(nd);
        if (!pick[i]) continue;
        x0 = fminf(x0, nd->x); y0 = fminf(y0, nd->y); x1 = fmaxf(x1, nd->x + nd->w); y1 = fmaxf(y1, nd->y + nd->h);
    }
    /* To the right, past whatever is in the way */
    const float gap = 32.0f;
    float dx = x1 - x0 + gap;
    for (int guard = 0; guard < rata_top.nodes; ++guard) {
        float push = 0.0f;
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (!pick[i]) continue;
            const RataNode* a = &st->nodes[i];
            for (int j = 0; j < rata_top.nodes; ++j) {
                const RataNode* b = &st->nodes[j];
                if (!b->used || b->variant != a->variant) continue;
                if (a->y >= b->y + b->h || a->y + a->h <= b->y) continue;
                if (a->x + dx >= b->x + b->w + 0.5f * gap || a->x + dx + a->w + 0.5f * gap <= b->x) continue;
                push = fmaxf(push, b->x + b->w + gap - (a->x + dx));
            }
        }
        if (push <= 0.0f) break;
        dx += push;
    }

    rata_preset_numbers(st, pick, num, var_in);
    memcpy(wires, st->wires, sizeof(wires));
    memcpy(pwires, st->pwires, sizeof(pwires));
    RataPreset* p = rata_preset_save(st, pick, NULL, path) ? rata_preset_load(path) : NULL;
    DeleteFileW(path);
    if (!p) { set_toast(ws, L"Could not duplicate", 1800); InvalidateRect(hwnd, NULL, FALSE); return; }
    p->new_layouts = true;
    /* port wire ends while the originals are the only ones */
    static int pe[RATA_MAX_PORT_WIRES][4];
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (!pwires[i].used || pwires[i].parked || !rata_variant_pwire_ends(st, i, &pe[i][0], &pe[i][1], &pe[i][2], &pe[i][3])) pe[i][0] = -1;
    }
    float sx = 0.0f, sy = 0.0f;
    rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), 0.5f * (x0 + x1) + dx, 0.5f * (y0 + y1), &sx, &sy);
    if (!preset_insert(hwnd, ws, p, L"Duplicated in parallel", (int)roundf(sx), (int)roundf(sy), placed)) { InvalidateRect(hwnd, NULL, FALSE); return; }

    for (int i = 0; i < rata_top.nodes; ++i) {
        twin[i] = (pick[i] && num[i] >= 0) ? placed[num[i]] : -1;
        if (twin[i] < 0) continue;
        st->nodes[twin[i]].x = st->nodes[i].x + dx;   /* not rounded to the screen's pixels */
        st->nodes[twin[i]].y = st->nodes[i].y;
    }
    int lost = 0;
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* o = &wires[w];
        if (!o->used || o->derived) continue;
        int s = twin[o->src_node], d = twin[o->dst_node];
        if ((s < 0) == (d < 0)) continue;   /* untouched, or between two copies: came with them */
        RataWire c = parallel_props(st, o, o->dst_node);
        if (s >= 0) c.src_node = s; else c.dst_node = d;
        if (add_wire_copy(st, &c) == 0) lost++;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (pe[i][0] < 0) continue;
        int s = twin[pe[i][0]], d = twin[pe[i][2]];
        if ((s < 0) == (d < 0)) continue;
        if (!parallel_port_wire(st, s >= 0 ? s : pe[i][0], pe[i][1], d >= 0 ? d : pe[i][2], pe[i][3], &pwires[i].props)) lost++;
    }
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (st->nodes[i].used && st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    if (lost > 0) {
        wchar_t msg[140];
        swprintf(msg, 140, L"Duplicated in parallel \u2014 %d wire%ls could not be repeated (one input only, or no room)", lost, lost == 1 ? L"" : L"s");
        set_toast(ws, msg, 3000);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The one selected node, else the one in the inspector; -1 when several are selected */
static int sel_one_node(const RataWinState* ws) {
    int one = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!ws->app->nodes[i].used || !ws->sel_nodes[i]) continue;
        if (one >= 0) return -1;
        one = i;
    }
    return one >= 0 ? one : get_active_insp_node(ws);
}

static bool settings_kind(const RataNode* nd) {
    return nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC || rata_node_is_encoder(nd->kind);
}

static bool settings_fit(const RataWinState* ws, int i) {
    const RataNode* nd = &ws->app->nodes[i];
    return ws->set_clip_ok && nd->used && nd->kind == ws->set_clip.kind && nd->proc_type == ws->set_clip.proc_type &&
           !node_is_recording(ws->app, i);
}

static void settings_copy(HWND hwnd, RataWinState* ws) {
    int i = sel_one_node(ws);
    if (i < 0 || !settings_kind(&ws->app->nodes[i])) {
        set_toast(ws, L"Select one processor or encoder to copy its settings", 2200);
    } else {
        ws->set_clip    = ws->app->nodes[i];
        ws->set_clip_ok = true;
        set_toast(ws, L"Settings copied", 1200);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void settings_paste(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    int n = 0, one = sel_one_node(ws);
    for (int i = 0; i < rata_top.nodes; ++i) {
        if ((!ws->sel_nodes[i] && i != one) || !settings_fit(ws, i)) continue;
        RataNode* nd = &st->nodes[i];
        RataNode  t  = ws->set_clip;   /* everything but what the node is and where it stands */
        memcpy(t.name, nd->name, sizeof(t.name));
        memcpy(t.dev_id, nd->dev_id, sizeof(t.dev_id));
        t.bus_id = nd->bus_id; t.layout_id = nd->layout_id;
        t.muted  = nd->muted;  t.bypass    = nd->bypass;
        t.x = nd->x; t.y = nd->y; t.w = nd->w; t.h = nd->h;
        t.variant = nd->variant; t.vpos = nd->vpos; t.parked = nd->parked; t.var_ref = nd->var_ref;
        *nd = t;
        if (nd->kind != RATA_NODE_AUDIO_PROC && nd->kind != RATA_NODE_AUDIO_ENC) refresh_video_node(st, i);
        n++;
    }
    if (n) {
        rata_audio_sync(ws->audio);
        rata_export_update_live(st);
        rata_config_save(st);
        wchar_t msg[64];
        swprintf(msg, 64, n == 1 ? L"Settings pasted" : L"Settings pasted to %d nodes", n);
        set_toast(ws, msg, 1400);
    } else {
        set_toast(ws, ws->set_clip_ok ? L"The copied settings are for another type of node" : L"No settings copied yet (Ctrl+Shift+C)", 2200);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void node_rename_open(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    int i = sel_one_node(ws);
    if (i < 0) return;
    const RataNode* nd = &st->nodes[i];
    if (rata_variant_is_special(nd->kind)) {
        int v = (int)nd->var_ref - 1;
        if (v >= 0 && v < RATA_MAX_VARIANTS && st->variants[v].used) open_modal(ws, MODAL_RENAME_VARIANT, v, st->variants[v].name);
    } else if (nd->kind == RATA_NODE_BUS) {
        for (int b = 0; b < rata_top.buses; ++b) if (st->buses[b].used && st->buses[b].id == nd->bus_id) { open_modal(ws, MODAL_RENAME_BUS, b, st->buses[b].name); break; }
    } else if (nd->kind == RATA_NODE_LAYOUT) {
        for (int l = 0; l < rata_top.layouts; ++l) if (st->layouts[l].used && st->layouts[l].id == nd->layout_id) { open_modal(ws, MODAL_RENAME_LAYOUT, l, st->layouts[l].name); break; }
    } else {
        open_modal(ws, MODAL_RENAME_NODE, i, nd->name);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* What the nodes and notes of the map in view (or the selected ones) take up; false: nothing there */
static bool map_bounds(const RataWinState* ws, bool sel, float* bx0, float* by0, float* bx1, float* by1) {
    const RataAppState* st = ws->app;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i) || (sel && !ws->sel_nodes[i])) continue;
        x0 = fminf(x0, nd->x); y0 = fminf(y0, nd->y); x1 = fmaxf(x1, nd->x + nd->w); y1 = fmaxf(y1, nd->y + nd->h);
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind != RATA_NOTE_MAP || nt->variant != rata_canvas_scope() || (sel && !ws->sel_notes[n])) continue;
        x0 = fminf(x0, nt->x); y0 = fminf(y0, nt->y); x1 = fmaxf(x1, nt->x + nt->w); y1 = fmaxf(y1, nt->y + nt->h);
    }
    *bx0 = x0; *by0 = y0; *bx1 = x1; *by1 = y1;
    return x1 >= x0;
}

/* Everything on the map in view (or the selection) in the part the side panels leave free */
static void map_fit(HWND hwnd, RataWinState* ws, bool sel) {
    RataAppState* st = ws->app;
    float x0, y0, x1, y1;
    if (!map_bounds(ws, sel, &x0, &y0, &x1, &y1)) return;
    RECT vp = get_canvas_vp(ws);
    int cx, cy, half;
    visible_map_center(ws, &cx, &cy);
    half = cx - vp.left;
    if (ws->left_open && !IsRectEmpty(&ws->r_bus_panel) && cx - ws->r_bus_panel.right >= 40) half = cx - ws->r_bus_panel.right;
    float z = fminf(2.0f * (float)half / (x1 - x0 + 80.0f), (float)(vp.bottom - vp.top) / (y1 - y0 + 80.0f));
    z = clampf_ui(z, RATA_ZOOM_MIN, 1.0f);
    rata_canvas_animate_to(&st->cfg, &ws->anim, z, 0.5f * (x0 + x1) - ((float)cx - 0.5f * (float)(vp.left + vp.right)) / z,
                           0.5f * (y0 + y1) - ((float)cy - 0.5f * (float)(vp.top + vp.bottom)) / z);
    rata_config_save(st);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Arrange: the map shown laid out by its wiring, or only the selected nodes (two at least, else
   all). The view follows when the result does not fit in it. */
static void map_arrange(HWND hwnd, RataWinState* ws, bool sel) {
    RataAppState* st = ws->app;
    int n_sel = 0;
    for (int i = 0; i < rata_top.nodes; ++i) if (rata_canvas_node_shown(st, i) && ws->sel_nodes[i]) n_sel++;
    if (n_sel < 2) sel = false;
    if (!rata_arrange(st, rata_canvas_scope(), sel ? ws->sel_nodes : NULL, sel ? ws->sel_notes : NULL)) {
        set_toast(ws, L"Already arranged", 1200);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    rata_config_save(st);
    RECT vp = get_canvas_vp(ws);
    int cx, cy;
    visible_map_center(ws, &cx, &cy);
    if (ws->left_open && !IsRectEmpty(&ws->r_bus_panel) && ws->r_bus_panel.right < cx) vp.left = ws->r_bus_panel.right;
    if (get_active_insp_node(ws) >= 0 && !IsRectEmpty(&ws->r_insp_panel) && ws->r_insp_panel.left > cx) vp.right = ws->r_insp_panel.left;
    bool out = false;
    for (int i = 0; i < rata_top.nodes && !out; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i) || (sel && !ws->sel_nodes[i])) continue;
        float x0, y0, x1, y1;
        rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), nd->x, nd->y, &x0, &y0);
        rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), nd->x + nd->w, nd->y + nd->h, &x1, &y1);
        out = x0 < (float)vp.left || y0 < (float)vp.top || x1 > (float)vp.right || y1 > (float)vp.bottom;
    }
    for (int n = 0; n < rata_top.notes && !out; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind != RATA_NOTE_MAP || nt->variant != rata_canvas_scope() || (sel && !ws->sel_notes[n])) continue;
        float x0, y0, x1, y1;
        rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), nt->x, nt->y, &x0, &y0);
        rata_canvas_world_to_screen(&st->cfg, get_canvas_vp(ws), nt->x + nt->w, nt->y + nt->h, &x1, &y1);
        out = x0 < (float)vp.left || y0 < (float)vp.top || x1 > (float)vp.right || y1 > (float)vp.bottom;
    }
    if (out) map_fit(hwnd, ws, sel);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Arrows: the selected nodes and notes, 8 units (Shift 1) */
static bool sel_nudge(HWND hwnd, RataWinState* ws, float dx, float dy) {
    RataAppState* st = ws->app;
    bool any = false;
    for (int i = 0; i < rata_top.nodes; ++i) if (rata_canvas_node_shown(st, i) && ws->sel_nodes[i]) { st->nodes[i].x += dx; st->nodes[i].y += dy; any = true; }
    for (int n = 0; n < rata_top.notes; ++n) {
        if (st->notes[n].used && st->notes[n].kind == RATA_NOTE_MAP && ws->sel_notes[n]) { st->notes[n].x += dx; st->notes[n].y += dy; any = true; }
    }
    if (any) { rata_config_save(st); InvalidateRect(hwnd, NULL, FALSE); }
    return any;
}

static bool preset_save_to(RataWinState* ws, const wchar_t* path, const char* name, bool update) {
    bool ok = rata_preset_save(ws->app, ws->sel_nodes, ws->sel_notes, path);
    rata_preset_refresh();
    wchar_t wn[96], msg[160];
    MultiByteToWideChar(CP_UTF8, 0, name, -1, wn, 96);
    if (ok) swprintf(msg, 160, update ? L"Preset “%ls” updated" : L"Preset “%ls” saved", wn);
    else    swprintf(msg, 160, L"Preset “%ls” could not be saved", wn);
    set_toast(ws, msg, 2400);
    return ok;
}

static void preset_trim_name(const char* in, char* out, size_t cap) {
    while (*in == ' ') ++in;
    copy_trunc(out, cap, in);
    size_t l = strlen(out);
    while (l > 0 && (out[l - 1] == ' ' || out[l - 1] == '.')) out[--l] = '\0';
}

/* New preset / rename: false keeps the modal open (name not usable) */
static bool preset_commit_modal(RataWinState* ws) {
    char name[96];
    preset_trim_name(ws->modal_buf, name, sizeof(name));
    wchar_t path[MAX_PATH];
    if (!name[0] || !rata_preset_path_for(name, path, MAX_PATH)) {
        set_toast(ws, L"Type a name (without < > : \" / \\ | ? *)", 2400);
        return false;
    }
    if (ws->modal_mode == MODAL_PRESET_NAME) {
        if (GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
            set_toast(ws, L"A preset with that name exists: pick another or use Preset › Update", 2800);
            return false;
        }
        preset_save_to(ws, path, name, false);
        return true;
    }
    int np = 0;
    const RataPresetInfo* pl = rata_preset_list(&np);
    int idx = ws->modal_bus_idx;
    if (idx < 0 || idx >= np) return true;
    if (_wcsicmp(pl[idx].path, path) == 0 && strcmp(pl[idx].name, name) == 0) return true;
    if (_wcsicmp(pl[idx].path, path) != 0 && GetFileAttributesW(path) != INVALID_FILE_ATTRIBUTES) {
        set_toast(ws, L"A preset with that name exists", 2200);
        return false;
    }
    if (!MoveFileW(pl[idx].path, path)) {
        set_toast(ws, L"The preset could not be renamed", 2200);
        return true;
    }
    rata_preset_refresh();
    set_toast(ws, L"Preset renamed", 1600);
    return true;
}

/* Deleted to the Recycle Bin, so it can be restored */
static void preset_delete(RataWinState* ws, int idx) {
    int np = 0;
    const RataPresetInfo* pl = rata_preset_list(&np);
    if (idx < 0 || idx >= np) return;
    wchar_t from[MAX_PATH + 2];
    memset(from, 0, sizeof(from));
    wcsncpy(from, pl[idx].path, MAX_PATH - 1);   /* double-NUL terminated */
    SHFILEOPSTRUCTW op;
    memset(&op, 0, sizeof(op));
    op.wFunc  = FO_DELETE;
    op.pFrom  = from;
    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT | FOF_NOERRORUI;
    bool ok = SHFileOperationW(&op) == 0 && !op.fAnyOperationsAborted;
    rata_preset_refresh();
    set_toast(ws, ok ? L"Preset moved to the Recycle Bin" : L"The preset could not be deleted", 2200);
}

/* Default name of a new preset: the selected processor's name when one, else "Preset N" */
static void preset_default_name(const RataWinState* ws, char* out, size_t cap) {
    for (int k = 1; k <= RATA_MAX_PRESETS; ++k) {
        snprintf(out, cap, "Preset %d", k);
        wchar_t path[MAX_PATH];
        if (rata_preset_path_for(out, path, MAX_PATH) && GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return;
    }
    (void)ws;
}

static void bus_changed(RataWinState* ws, const RataBus* b) {
    RataAppState* st = ws->app;
    int lost = prune_bus_wires(st, b);
    if (lost > 0) {
        wchar_t msg[80];
        rata_variant_rebuild(st);
        swprintf(msg, 80, L"%d wire%ls of channels it has no more %ls removed", lost, lost == 1 ? L"" : L"s", lost == 1 ? L"was" : L"were");
        set_toast(ws, msg, 2600);
    }
    rata_audio_sync(ws->audio);
    rata_config_save(st);
}

/* Settings of a bus in the inspector: every box there says what it sets */
enum { BUS_SET_TO = 1, BUS_SET_FROM, BUS_SET_EXCLUSIVE, BUS_SET_FORMAT, BUS_SET_BUFFER, BUS_SET_RATE, BUS_SET_NAMES, BUS_SET_REGISTER };

static void bus_set(HWND hwnd, RataWinState* ws, const RataNode* nd, int what, int val) {
    RataAppState* st = ws->app;
    int bi = -1;
    for (int b = 0; b < rata_top.buses && bi < 0; ++b) if (st->buses[b].used && st->buses[b].id == nd->bus_id) bi = b;
    if (bi < 0) return;
    RataBus* b  = &st->buses[bi];
    int      ch = val < 1 ? 1 : val > RATA_BUS_CH ? RATA_BUS_CH : val;
    switch (what) {
    case BUS_SET_TO:        b->ch_to     = (uint16_t)ch;  break;
    case BUS_SET_FROM:      b->ch_from   = (uint16_t)ch;  break;
    case BUS_SET_EXCLUSIVE: b->exclusive = val != 0;      break;
    case BUS_SET_FORMAT:    b->format    = (uint8_t)val;  break;
    case BUS_SET_BUFFER:    b->buffer    = (uint16_t)val; break;
    case BUS_SET_RATE:      b->rate_lock = val != 0;      break;
    case BUS_SET_NAMES:     b->names     = val != 0;      break;
    case BUS_SET_REGISTER: {
        RataMenuResult r = { val ? RATA_ACT_BUS_REGISTER : RATA_ACT_BUS_UNREGISTER, 0 };
        apply_menu_action(hwnd, ws, r, bi);
        return;
    }
    default: return;
    }
    bus_changed(ws, b);
}

static void apply_menu_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int target_idx) {
    RataAppState* st = ws->app;
    RataViewConfig* cfg = &st->cfg;

    switch (res.action) {
        case RATA_ACT_ZOOM_PCT: {
            int pct = res.param;
            rata_canvas_animate_to(cfg, &ws->anim, (float)pct / 100.0f, cfg->pan_x, cfg->pan_y);
            wchar_t msg[48];
            swprintf(msg, 48, L"Zoom: %d%%", pct);
            set_toast(ws, msg, 1200);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_ZOOM_SET_VALUE: {
            char init[16];
            snprintf(init, sizeof(init), "%d", (int)roundf(cfg->zoom * 100.0f));
            open_modal(ws, MODAL_ZOOM, -1, init);
            break;
        }
        case RATA_ACT_LOCATE_CENTER:
        case RATA_ACT_LOCATE_LEFT:
        case RATA_ACT_LOCATE_RIGHT:
        case RATA_ACT_LOCATE_TOP:
        case RATA_ACT_LOCATE_BOTTOM: {
            RataLocateTarget tgt = RATA_LOCATE_CENTER;
            if (res.action == RATA_ACT_LOCATE_LEFT)        tgt = RATA_LOCATE_LEFT;
            else if (res.action == RATA_ACT_LOCATE_RIGHT)  tgt = RATA_LOCATE_RIGHT;
            else if (res.action == RATA_ACT_LOCATE_TOP)    tgt = RATA_LOCATE_TOP;
            else if (res.action == RATA_ACT_LOCATE_BOTTOM) tgt = RATA_LOCATE_BOTTOM;
            if (!rata_canvas_locate(cfg, &ws->anim, st->nodes, rata_top.nodes, tgt)) {
                set_toast(ws, L"No nodes on map \u2014 centering origin (0, 0)", 2200);
            }
            rata_config_save(st);
            break;
        }
        case RATA_ACT_VIEW_DOTS:
            cfg->show_dots = !cfg->show_dots;
            rata_config_save(st);
            break;
        case RATA_ACT_VIEW_GRID:
            cfg->show_grid = !cfg->show_grid;
            rata_config_save(st);
            break;
        case RATA_ACT_SEVERAL: {
            bool on = !rata_config_several();
            if (!rata_config_set_several(on)) set_toast(ws, L"That setting can't be written", 2600);
            else set_toast(ws, on ? L"Opening RATA again opens another one, with its own map" : L"Opening RATA again shows the one that is open", 3000);
            break;
        }
        case RATA_ACT_SHARE_START:
        case RATA_ACT_SHARE_JOIN:
        case RATA_ACT_SHARE_STOP:
        case RATA_ACT_SHARE_VOICE:
        case RATA_ACT_SHARE_GO:
        case RATA_ACT_SHARE_OUT:
        case RATA_ACT_SHARE_BAN:
        case RATA_ACT_SHARE_PICS:
        case RATA_ACT_SHARE_UNBAN:
            share_action(hwnd, ws, res, target_idx);
            break;
        case RATA_ACT_PERF_LEVEL:
        case RATA_ACT_PERF_BIT:
        case RATA_ACT_PERF_CORES:
            if (res.action == RATA_ACT_PERF_LEVEL)    cfg->perf = (uint32_t)res.param;
            else if (res.action == RATA_ACT_PERF_BIT) cfg->perf ^= (uint32_t)res.param;
            else                                      cfg->perf_cores = (uint8_t)res.param;
            rata_audio_sync(ws->audio);
            rata_export_update_live(st);
            rata_stream_update_live(st);
            rata_config_save(st);
            break;
        case RATA_ACT_PERF_DETAIL:
            cfg->perf_detail = (uint8_t)res.param;
            rata_config_save(st);
            break;
        case RATA_ACT_PERF_FPS:
            cfg->perf_fps = (uint8_t)res.param;
            rata_config_save(st);
            break;
        case RATA_ACT_ADD_INPUT: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_inputs) {
                add_node_at_screen(ws, RATA_NODE_INPUT, st->devs.inputs[i].name, st->devs.inputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_APP: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_apps) {
                wchar_t dev_key[256];
                swprintf(dev_key, 256, L"APP:%ls", st->devs.apps[i].exe);
                add_node_at_screen(ws, RATA_NODE_APP, st->devs.apps[i].name, dev_key, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_LOOPBACK_SYS:
            add_node_at_screen(ws, RATA_NODE_LOOPBACK, "System Loopback", L"SYSTEM_LOOPBACK", 0, ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        case RATA_ACT_ADD_LOOPBACK_DEV: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_outputs) {
                char nm[64];
                snprintf(nm, sizeof(nm), "LB: %s", st->devs.outputs[i].name);
                add_node_at_screen(ws, RATA_NODE_LOOPBACK, nm, st->devs.outputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_BUS: {
            int bi = (int)res.param;
            if (bi >= 0 && bi < RATA_MAX_BUSES && st->buses[bi].used) {
                add_node_at_screen(ws, RATA_NODE_BUS, st->buses[bi].name, NULL, st->buses[bi].id, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_BUS_NEW: {
            char def_name[32];
            snprintf(def_name, sizeof(def_name), "RATA App %u", (unsigned)st->next_bus_id);
            open_modal(ws, MODAL_NEW_BUS, -1, def_name);
            break;
        }
        case RATA_ACT_ADD_OUTPUT: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_outputs) {
                add_node_at_screen(ws, RATA_NODE_OUTPUT, st->devs.outputs[i].name, st->devs.outputs[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_SCREEN: {
            uint32_t i = (uint32_t)res.param;
            if (i < st->devs.num_screens) {
                add_node_at_screen(ws, RATA_NODE_SCREEN, st->devs.screens[i].name, st->devs.screens[i].id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_DRAWN: {
            static const wchar_t* const kId[3] = { L"", L"COL:", L"TXT:Segoe UI|Text" };
            wchar_t id[256];
            char base[64], nm[64];
            if (res.param == 3 || res.param == 4) {
                wchar_t path[260] = L"";
                RataMediaInfo in;
                if (!media_pick(hwnd, ws, res.param == 4, path, &in)) { ws->replace_node = -1; break; }
                if (res.param == 4) media_add_both(ws, path, &in, ws->ctx_menu_x, ws->ctx_menu_y);
                else                media_add(ws, path, &in, false, ws->ctx_menu_x, ws->ctx_menu_y);
                break;
            }
            int  k = (res.param == 1 || res.param == 2) ? (int)res.param : 0;
            wcscpy(id, kId[k]);
            snprintf(base, sizeof(base), "%s", k == 1 ? "Color" : "Text");
            if (k == 0) {
                if (!src_image_pick(hwnd, ws, id)) { ws->replace_node = -1; break; }
                const wchar_t* bn = wcsrchr(id, L'\\');
                char u8[780];
                if (WideCharToMultiByte(CP_UTF8, 0, bn ? bn + 1 : id + 4, -1, u8, sizeof(u8), NULL, NULL) <= 0) strcpy(u8, "Image");
                copy_trunc(base, 44, u8);
            }
            unique_node_name(st, base, nm, 48);
            int ni = add_node_at_screen_ex(ws, RATA_NODE_SCREEN, 0, nm, id, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            if (ni >= 0 && k == 2) src_text_edit(ws, ni);
            break;
        }
        case RATA_ACT_ADD_LAYOUT: {
            int li = (int)res.param;
            if (li >= 0 && li < RATA_MAX_LAYOUTS && st->layouts[li].used) {
                add_node_at_screen(ws, RATA_NODE_LAYOUT, st->layouts[li].name, NULL, st->layouts[li].id, ws->ctx_menu_x, ws->ctx_menu_y);
            }
            break;
        }
        case RATA_ACT_ADD_LAYOUT_NEW: {
            char def_name[32];
            snprintf(def_name, sizeof(def_name), "Layout %u", (unsigned)st->next_layout_id);
            open_modal(ws, MODAL_NEW_LAYOUT, -1, def_name);
            break;
        }
        case RATA_ACT_LAYOUT_RENAME:
            if (target_idx >= 0 && target_idx < RATA_MAX_LAYOUTS && st->layouts[target_idx].used) {
                open_modal(ws, MODAL_RENAME_LAYOUT, target_idx, st->layouts[target_idx].name);
            }
            break;
        case RATA_ACT_LAYOUT_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_LAYOUTS && st->layouts[target_idx].used) {
                uint32_t dead_id = st->layouts[target_idx].id;
                for (int n = 0; n < rata_top.nodes; ++n) {
                    if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_LAYOUT && st->nodes[n].layout_id == dead_id) {
                        delete_node_and_wires(ws, n);
                    }
                }
                st->layouts[target_idx].used = false;
                set_toast(ws, L"Layout deleted", 1500);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_CHANNELS:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                st->buses[target_idx].ch_to = st->buses[target_idx].ch_from = (uint16_t)res.param;
                bus_changed(ws, &st->buses[target_idx]);
            }
            break;
        case RATA_ACT_BUS_REGISTER:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                if (rata_asio_register_bus(hwnd, &st->buses[target_idx])) {
                    st->buses[target_idx].registered = true;
                    set_toast(ws, L"Bus registered in Windows ASIO", 1800);
                } else {
                    set_toast(ws, L"Registration requires Administrator approval", 2400);
                }
                rata_asio_sync_registry(st, rata_share_mine);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_UNREGISTER:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                if (rata_asio_unregister_bus(hwnd, &st->buses[target_idx])) {
                    st->buses[target_idx].registered = false;
                    set_toast(ws, L"Bus unregistered (kept in Buses list)", 2000);
                } else {
                    set_toast(ws, L"Could not unregister bus (permissions)", 2400);
                }
                rata_asio_sync_registry(st, rata_share_mine);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_BUS_RENAME:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                open_modal(ws, MODAL_RENAME_BUS, target_idx, st->buses[target_idx].name);
            }
            break;
        case RATA_ACT_BUS_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_BUSES && st->buses[target_idx].used) {
                RataBus* b = &st->buses[target_idx];
                if (b->registered && !rata_asio_unregister_bus(hwnd, b)) {
                    set_toast(ws, L"Could not unregister bus before deleting", 2400);
                    break;
                }
                uint32_t bid = b->id;
                for (int n = 0; n < rata_top.nodes; ++n) {
                    if (st->nodes[n].used && st->nodes[n].kind == RATA_NODE_BUS && st->nodes[n].bus_id == bid) {
                        delete_node_and_wires(ws, n);
                    }
                }
                memset(b, 0, sizeof(*b));
                set_toast(ws, L"Bus deleted", 1600);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_WIRE_MUTE:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used) {
                st->wires[target_idx].muted = !st->wires[target_idx].muted;
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_WIRE_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used) {
                st->wires[target_idx].used = false;
                ws->sel_wires[target_idx]  = false;
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_NODE_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (!release_cameras(hwnd, ws, target_idx)) break;
                bridge_node(st, target_idx);
                delete_node_and_wires(ws, target_idx);
                rata_variant_rebuild(st);
                variant_resync(hwnd, ws, NULL);
            }
            break;
        case RATA_ACT_SEL_ORG_CENTER:
        case RATA_ACT_SEL_ORG_LEFT:
        case RATA_ACT_SEL_ORG_RIGHT:
        case RATA_ACT_SEL_ORG_TOP:
        case RATA_ACT_SEL_ORG_BOTTOM: {
            RataLocateTarget dir = RATA_LOCATE_CENTER;
            if (res.action == RATA_ACT_SEL_ORG_LEFT)        dir = RATA_LOCATE_LEFT;
            else if (res.action == RATA_ACT_SEL_ORG_RIGHT)  dir = RATA_LOCATE_RIGHT;
            else if (res.action == RATA_ACT_SEL_ORG_TOP)    dir = RATA_LOCATE_TOP;
            else if (res.action == RATA_ACT_SEL_ORG_BOTTOM) dir = RATA_LOCATE_BOTTOM;
            if (rata_canvas_organize_selected(st, ws->sel_nodes, dir)) {
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_SEL_SWAP: {
            int a, b;
            if (selected_pair(ws, &a, &b)) swap_nodes(ws, a, b);
            break;
        }
        case RATA_ACT_VAR_CREATE:
            variant_create_ui(hwnd, ws);
            break;
        case RATA_ACT_VAR_OPEN:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS && st->variants[target_idx].used) {
                variant_panel_open(hwnd, ws, target_idx);
            }
            break;
        case RATA_ACT_VAR_RENAME:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS && st->variants[target_idx].used) {
                open_modal(ws, MODAL_RENAME_VARIANT, target_idx, st->variants[target_idx].name);
            }
            break;
        case RATA_ACT_VAR_ADD_POS:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS) variant_add_pos_ui(hwnd, ws, target_idx);
            break;
        case RATA_ACT_VAR_BYPASS:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS && st->variants[target_idx].used) {
                int bn = rata_variant_node(st, target_idx, RATA_NODE_VARIANT);
                if (bn >= 0) {
                    st->nodes[bn].bypass = !st->nodes[bn].bypass;
                    rata_variant_rebuild(st);
                    variant_resync(hwnd, ws, NULL);
                    set_toast(ws, st->nodes[bn].bypass ? L"Bypassed · the signal passes through unchanged" : L"Bypass removed", 1600);
                }
            }
            break;
        case RATA_ACT_VAR_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_VARIANTS) variant_dissolve_ui(hwnd, ws, target_idx);
            break;
        case RATA_ACT_VAR_KEY:
        case RATA_ACT_VAR_KEY_CLEAR:
        case RATA_ACT_VAR_DEL_POS:
        case RATA_ACT_VAR_POS_RENAME: {
            int v = target_idx / RATA_VARIANT_MAX_POS, p = target_idx % RATA_VARIANT_MAX_POS;
            if (target_idx < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || p >= st->variants[v].n_pos) break;
            if (res.action == RATA_ACT_VAR_POS_RENAME) {
                open_modal(ws, MODAL_RENAME_POSITION, target_idx, st->variants[v].pos_name[p]);
            } else if (res.action == RATA_ACT_VAR_KEY) {
                variant_key_capture(hwnd, ws, v, p);
            } else if (res.action == RATA_ACT_VAR_KEY_CLEAR) {
                st->variants[v].hotkey[p] = 0;
                vhotkeys_sync(hwnd, ws);
                rata_config_save(st);
            } else {
                variant_delete_pos_ui(hwnd, ws, v, p);
            }
            break;
        }
        case RATA_ACT_PWIRE_MUTE:
            if (target_idx >= 0 && target_idx < RATA_MAX_PORT_WIRES && st->pwires[target_idx].used) {
                st->pwires[target_idx].props.muted = !st->pwires[target_idx].props.muted;
                rata_variant_rebuild(st);
                variant_resync(hwnd, ws, NULL);
            }
            break;
        case RATA_ACT_PWIRE_DELETE:
            if (target_idx >= 0 && target_idx < RATA_MAX_PORT_WIRES && st->pwires[target_idx].used) {
                rata_variant_remove_pwire(st, target_idx);
                ws->sel_pwires[target_idx] = false;
                variant_resync(hwnd, ws, NULL);
            }
            break;
        case RATA_ACT_SEL_ALIGN_H:
        case RATA_ACT_SEL_ALIGN_V:
            align_selected(ws, res.action == RATA_ACT_SEL_ALIGN_H);
            rata_config_save(st);
            break;
        case RATA_ACT_ARRANGE_ALL: map_arrange(hwnd, ws, false); break;
        case RATA_ACT_SCREENSHOT:  take_screenshot(hwnd, ws, res.param >= RATA_IMAGE_FORMAT_COUNT, (RataImageFormat)(res.param % RATA_IMAGE_FORMAT_COUNT)); break;
        case RATA_ACT_SEL_ARRANGE: map_arrange(hwnd, ws, true);  break;
        case RATA_ACT_INSERT_AUDIO_PROC:
        case RATA_ACT_INSERT_AUDIO_ONE:
        case RATA_ACT_INSERT_VIDEO_PROC: {
            bool aud = (res.action != RATA_ACT_INSERT_VIDEO_PROC);
            int pt = (int)res.param;
            if (pt >= 0 && pt < (aud ? RATA_APROC_COUNT : RATA_VPROC_COUNT)) {
                insert_processors(ws, aud, pt, res.action == RATA_ACT_INSERT_AUDIO_ONE);
                variant_resync(hwnd, ws, NULL);
            }
            break;
        }
        case RATA_ACT_SEL_BYPASS: {
            bool any_off = false;
            for (int i = 0; i < rata_top.nodes; ++i) {
                const RataNode* nd = &st->nodes[i];
                if (nd->used && ws->sel_nodes[i] && rata_node_can_bypass(nd) && !nd->bypass) any_off = true;
            }
            bool vid = false, var = false;
            for (int i = 0; i < rata_top.nodes; ++i) {
                RataNode* nd = &st->nodes[i];
                if (!nd->used || !ws->sel_nodes[i] || !rata_node_can_bypass(nd)) continue;
                nd->bypass = any_off;
                vid = vid || (nd->kind == RATA_NODE_VIDEO_PROC);
                var = var || (nd->kind == RATA_NODE_VARIANT);
            }
            if (vid) refresh_video_node(st, ws->insp_node_idx); /* preview stays on the inspected node */
            if (var) { rata_variant_rebuild(st); variant_resync(hwnd, ws, NULL); } /* remakes the derived wires */
            else { rata_audio_sync(ws->audio); rata_config_save(st); }
            set_toast(ws, any_off ? L"Bypassed \u00B7 the signal passes through unchanged" : L"Bypass removed", 1600);
            break;
        }
        case RATA_ACT_SEL_CAM_REG: {
            int nodes[64], n = 0;
            bool all_reg = true, any_live = false;
            for (int i = 0; i < rata_top.nodes && n < 64; ++i) {
                const RataNode* nd = &st->nodes[i];
                if (!nd->used || !ws->sel_nodes[i] || nd->kind != RATA_NODE_STREAM || !rata_share_mine(nd->owner)) continue;
                nodes[n++] = i;
                if (nd->str_cam_reg != RATA_VCAM_REGISTERED) all_reg = false;
                if (rata_stream_is_live(i)) any_live = true;
            }
            if (n == 0) { set_toast(ws, L"A camera is registered from its own computer", 2400); break; }
            if (all_reg && any_live) {
                set_toast(ws, L"End the stream before unregistering its camera", 2000);
                break;
            }
            for (int i = 0; i < n; ++i) {   /* registering: assign ids missing for any reason */
                RataNode* nd = &st->nodes[nodes[i]];
                if (!nd->str_cam_id && st->next_cam_id <= RATA_VCAM_MAX_ID) nd->str_cam_id = st->next_cam_id++;
            }
            bool ok = rata_stream_cam_register(hwnd, st, nodes, n, all_reg);
            if (all_reg) set_toast(ws, ok ? L"Camera unregistered (the node stays)" : L"Could not unregister the camera (permission declined?)", 2400);
            else         set_toast(ws, ok ? L"Camera registered" : L"Camera not registered (permission declined?)", 2400);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_SEL_MUTE:
            mute_selection(hwnd, ws);
            break;
        case RATA_ACT_SEL_DELETE:
        case RATA_ACT_SEL_DELETE_WIRES: {
            if (!release_cameras(hwnd, ws, -1)) break;
            delete_selection(ws, res.action == RATA_ACT_SEL_DELETE);
            variant_resync(hwnd, ws, NULL);
            break;
        }
        case RATA_ACT_PROJECT_OPEN:   project_dialog(hwnd, ws, false); break;
        case RATA_ACT_PROJECT_SAVE:   project_dialog(hwnd, ws, true);  break;
        case RATA_ACT_LOCATE_FIT:     map_fit(hwnd, ws, false); break;
        case RATA_ACT_LOCATE_FIT_SEL: map_fit(hwnd, ws, true);  break;
        case RATA_ACT_SEL_SIMPLIFY:   simplify_start(hwnd, ws); break;
        case RATA_ACT_SEL_COPY:       sel_copy(hwnd, ws); break;
        case RATA_ACT_SEL_CUT:
            if (sel_copy(hwnd, ws) && release_cameras(hwnd, ws, -1)) {
                delete_selection(ws, true);
                variant_resync(hwnd, ws, NULL);
            }
            break;
        case RATA_ACT_SEL_DUPLICATE:  sel_duplicate(hwnd, ws); break;
        case RATA_ACT_SEL_PARALLEL:   sel_parallel(hwnd, ws); break;
        case RATA_ACT_SEL_RENAME:     node_rename_open(hwnd, ws); break;
        case RATA_ACT_SEL_COPY_SET:   settings_copy(hwnd, ws); break;
        case RATA_ACT_SEL_PASTE_SET:  settings_paste(hwnd, ws); break;
        case RATA_ACT_PASTE:          sel_paste(hwnd, ws, ws->ctx_menu_x, ws->ctx_menu_y); break;
        case RATA_ACT_PRESET_NEW: {
            char nm[96];
            preset_default_name(ws, nm, sizeof(nm));
            open_modal(ws, MODAL_PRESET_NAME, -1, nm);
            break;
        }
        case RATA_ACT_PRESET_UPDATE: {
            int np = 0;
            const RataPresetInfo* pl = rata_preset_list(&np);
            if (res.param >= 0 && res.param < np) {
                wchar_t path[260];
                char nm[96];
                wcsncpy(path, pl[res.param].path, 259);
                path[259] = L'\0';
                snprintf(nm, sizeof(nm), "%s", pl[res.param].name);
                preset_save_to(ws, path, nm, true);
            }
            break;
        }
        case RATA_ACT_PRESET_APPLY:
            preset_apply(hwnd, ws, res.param, ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        case RATA_ACT_PRESET_RENAME: {
            int np = 0;
            const RataPresetInfo* pl = rata_preset_list(&np);
            if (target_idx >= 0 && target_idx < np) open_modal(ws, MODAL_PRESET_RENAME, target_idx, pl[target_idx].name);
            break;
        }
        case RATA_ACT_PRESET_DELETE:
            preset_delete(ws, target_idx);
            break;
        case RATA_ACT_PRESET_CATEGORY: {
            int np = 0;
            const RataPresetInfo* pl = rata_preset_list(&np);
            if (target_idx < 0 || target_idx >= np || pl[target_idx].cat == res.param) break;
            bool ok = rata_preset_set_category(pl[target_idx].path, res.param);
            rata_preset_refresh();
            wchar_t wc[64], msg[128];
            MultiByteToWideChar(CP_UTF8, 0, res.param >= 0 ? rata_preset_cat_name(res.param) : "Your presets", -1, wc, 64);
            if (ok) swprintf(msg, 128, L"Preset moved to “%ls”", wc);
            else    swprintf(msg, 128, L"The preset could not be moved");
            set_toast(ws, msg, 2000);
            break;
        }
        case RATA_ACT_NOTE_ADD_MAP:
            note_add(ws, RATA_NOTE_MAP, -1, NULL, ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        case RATA_ACT_NOTE_ADD_NODE:
            if (res.param >= 0 && res.param < RATA_MAX_NODES && st->nodes[res.param].used) {
                note_add(ws, RATA_NOTE_NODE, res.param, NULL, 0, 0);
            }
            break;
        case RATA_ACT_NOTE_ADD_PARAM:
            if (ws->param_note_node >= 0 && ws->param_note_node < RATA_MAX_NODES && st->nodes[ws->param_note_node].used) {
                note_add(ws, RATA_NOTE_PARAM, ws->param_note_node, ws->param_note_key, 0, 0);
            }
            break;
        case RATA_ACT_NOTE_EDIT:
            note_editor_open(ws, target_idx, false);
            break;
        case RATA_ACT_NOTE_DELETE:
            note_delete(ws, target_idx);
            break;
        case RATA_ACT_NOTE_COLOR:
            if (target_idx >= 0 && target_idx < RATA_MAX_NOTES && st->notes[target_idx].used && res.param >= 0 && res.param < RATA_NOTE_COLORS) {
                st->notes[target_idx].color = (uint8_t)res.param;
                rata_config_save(st);
            }
            break;
        case RATA_ACT_AT_MIDI_IN_DEV: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                if (res.param < 0) {
                    st->nodes[ni].at_midi_in_name[0] = '\0';
                } else {
                    RataMidiInputInfo devs[RATA_MAX_MIDI_IN];
                    int n = rata_midi_enum_inputs(devs, RATA_MAX_MIDI_IN);
                    for (int k = 0; k < n; ++k) {
                        if (devs[k].id == (int)res.param) {
                            snprintf(st->nodes[ni].at_midi_in_name, sizeof(st->nodes[ni].at_midi_in_name), "%s", devs[k].name);
                            break;
                        }
                    }
                }
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_AT_MIDI_CH: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                st->nodes[ni].at_midi_ch = (uint8_t)res.param;
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_AT_KEY: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                int k = (int)res.param % 12;
                if (k < 0) k += 12;
                st->nodes[ni].at_key = k;
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        }
        case RATA_ACT_AT_SCALE: {
            int ni = ws->menu.target_idx;
            if (ni >= 0 && ni < RATA_MAX_NODES && st->nodes[ni].used) {
                int sc = (int)res.param;
                if (sc >= 0 && sc < RATA_SCALE_COUNT) {
                    st->nodes[ni].at_scale = (RataAtScale)sc;
                    rata_audio_sync(ws->audio);
                    rata_config_save(st);
                }
            }
            break;
        }
        case RATA_ACT_BG_CHANGE: {
            wchar_t fbuf[260] = L"";
            if (st->cfg.bg_image_path[0]) wcsncpy(fbuf, st->cfg.bg_image_path, 259);
            OPENFILENAMEW ofn;
            memset(&ofn, 0, sizeof(ofn));
            ofn.lStructSize = sizeof(ofn);
            ofn.hwndOwner   = hwnd;
            ofn.lpstrFilter = L"Images (*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.gif)\0*.png;*.jpg;*.jpeg;*.bmp;*.webp;*.gif\0All Files (*.*)\0*.*\0";
            ofn.lpstrFile   = fbuf;
            ofn.nMaxFile    = 260;
            ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
            if (GetOpenFileNameW(&ofn)) {
                if (load_bg_image_file(ws, fbuf)) {
                    wcsncpy(st->cfg.bg_image_path, fbuf, 259);
                    st->cfg.bg_image_path[259] = L'\0';
                    set_toast(ws, L"Background image updated", 1800);
                    rata_config_save(st);
                } else {
                    set_toast(ws, L"Could not load image file", 2200);
                }
            }
            break;
        }
        case RATA_ACT_BG_REMOVE:
            st->cfg.bg_image_path[0] = L'\0';
            free_bg_images(ws);
            set_toast(ws, L"Background image removed", 1600);
            rata_config_save(st);
            break;
        case RATA_ACT_BG_OP_10:  case RATA_ACT_BG_OP_20:  case RATA_ACT_BG_OP_30:
        case RATA_ACT_BG_OP_40:  case RATA_ACT_BG_OP_50:  case RATA_ACT_BG_OP_60:
        case RATA_ACT_BG_OP_70:  case RATA_ACT_BG_OP_80:  case RATA_ACT_BG_OP_90:
        case RATA_ACT_BG_OP_100: {
            int pct = (int)res.param;
            st->cfg.bg_opacity = (float)pct / 100.0f;
            wchar_t msg[64];
            swprintf(msg, 64, L"Background opacity: %d%%", pct);
            set_toast(ws, msg, 1500);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_BG_OP_SET: {
            char init[16];
            snprintf(init, sizeof(init), "%d", (int)round_half_up_val((double)st->cfg.bg_opacity * 100.0, 0));
            open_modal(ws, MODAL_BG_OPACITY, -1, init);
            break;
        }
        case RATA_ACT_SR_AUTO:  case RATA_ACT_SR_44100: case RATA_ACT_SR_48000:
        case RATA_ACT_SR_88200: case RATA_ACT_SR_96000: {
            cfg->sample_rate = (uint32_t)res.param;
            wchar_t msg[64];
            if (cfg->sample_rate == 0u) swprintf(msg, 64, L"Sample Rate: Auto (Follow Host)");
            else                        swprintf(msg, 64, L"Sample Rate: %u Hz", (unsigned)cfg->sample_rate);
            set_toast(ws, msg, 1600);
            rata_audio_sync(ws->audio);
            rata_config_save(st);
            break;
        }
        case RATA_ACT_NODE_MODE_SHARED:
        case RATA_ACT_NODE_MODE_EXCLUSIVE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                st->nodes[target_idx].audio_mode = (res.action == RATA_ACT_NODE_MODE_EXCLUSIVE)
                                                 ? RATA_MODE_EXCLUSIVE : RATA_MODE_SHARED;
                set_toast(ws, (res.action == RATA_ACT_NODE_MODE_EXCLUSIVE) ? L"Node Mode: Exclusive" : L"Node Mode: Shared", 1400);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_NODE_BUF_32:   case RATA_ACT_NODE_BUF_64:  case RATA_ACT_NODE_BUF_128:
        case RATA_ACT_NODE_BUF_256:  case RATA_ACT_NODE_BUF_512: case RATA_ACT_NODE_BUF_1024:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                st->nodes[target_idx].buf_samples = (uint32_t)res.param;
                wchar_t msg[64];
                swprintf(msg, 64, L"Node Buffer: %u samples", (unsigned)st->nodes[target_idx].buf_samples);
                set_toast(ws, msg, 1400);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_SCR_RES:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing resolution", 1800);
                } else {
                    int r = (int)res.param;
                    if (r == RATA_SCR_RES_CUSTOM) {
                        uint32_t rw = 1920u, rh = 1080u;
                        rata_venc_size(st, target_idx, &rw, &rh);
                        st->nodes[target_idx].scr_w = rw;
                        st->nodes[target_idx].scr_h = rh;
                        open_dsp_modal(ws, target_idx, DSP_PARAM_SCR_W, "Width (px)", (float)rw, 0);
                    } else if (r >= 0 && r < RATA_SCR_RES_COUNT) {
                        st->nodes[target_idx].scr_res = (RataScreenResPreset)r;
                    }
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_SCR_ASPECT:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing aspect ratio", 1800);
                } else if (res.param >= 0 && res.param < RATA_ASP_COUNT) {
                    st->nodes[target_idx].scr_aspect = (RataScreenAspect)res.param;
                    rata_screen_preview_sync(target_idx, st);
                    rata_export_update_live(st);

                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_SCR_FIT:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (res.param >= 0 && res.param < RATA_SCR_FIT_CNT) {
                    st->nodes[target_idx].scr_fit = (RataScreenFit)res.param;
                    rata_screen_preview_sync(target_idx, st);
                    rata_export_update_live(st);

                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_SCR_FILTER:
        case RATA_ACT_LAY_TRANS:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used && res.param >= 0) {
                if (res.action == RATA_ACT_SCR_FILTER) st->nodes[target_idx].scr_filter = (uint8_t)(res.param < RATA_SCALER_COUNT ? res.param : 0);
                else                                   st->nodes[target_idx].lay_trans  = (uint8_t)(res.param < RATA_TRANS_COUNT ? res.param : 0);
                rata_screen_preview_sync(target_idx, st);
                rata_export_update_live(st);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_LAYER_FILTER:
        case RATA_ACT_LAYER_BLEND:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used && res.param >= 0) {
                if (res.action == RATA_ACT_LAYER_FILTER) st->wires[target_idx].vid_filter = (uint8_t)(res.param < RATA_SCALER_COUNT ? res.param : 0);
                else                                     st->wires[target_idx].vid_blend  = (uint8_t)(res.param < RATA_BLEND_COUNT ? res.param : 0);
                rata_export_update_live(st);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_SCR_FPS:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing FPS", 1800);
                } else if (res.param < 0) {
                    const RataNode* fn = &st->nodes[target_idx];
                    bool frac = fn->scr_fps_den == 1001;
                    open_dsp_modal(ws, target_idx, DSP_PARAM_SCR_FPS, "Frame Rate (5 - 120, 59.94 ... fps)",
                                   frac ? (float)fn->scr_fps / 1.001f : (float)fn->scr_fps, frac ? 3 : 0);
                } else if (res.param >= 5 && res.param <= 120000) {
                    bool frac = res.param >= 1000;      /* 60000 = 60000 / 1001 */
                    st->nodes[target_idx].scr_fps     = (uint32_t)(frac ? res.param / 1000 : res.param);
                    st->nodes[target_idx].scr_fps_den = frac ? 1001 : 1;
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_SCR_BITRATE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing bitrate", 1800);
                } else if (res.param < 0) {
                    float cur_mbps = st->nodes[target_idx].scr_bitrate_kbps ? ((float)st->nodes[target_idx].scr_bitrate_kbps * 0.001f) : 8.0f;
                    open_dsp_modal(ws, target_idx, DSP_PARAM_SCR_BITRATE, "Bitrate (Mbps, 0=Auto)", cur_mbps, 1);
                } else if (res.param >= 0) {
                    st->nodes[target_idx].scr_bitrate_kbps = (uint32_t)res.param;
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_LAYER_ASPECT:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used) {
                if (res.param >= 0 && res.param < RATA_ASP_COUNT) {
                    st->wires[target_idx].vid_aspect = (RataScreenAspect)res.param;
                    apply_wire_container_aspect(st, target_idx);
                    rata_export_update_live(st);
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_LAYER_FIT:
            if (target_idx >= 0 && target_idx < RATA_MAX_WIRES && st->wires[target_idx].used) {
                if (res.param >= 0 && res.param < RATA_SCR_FIT_CNT) {
                    st->wires[target_idx].vid_fit = (RataScreenFit)res.param;
                    rata_export_update_live(st);
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_ADD_AUDIO_PROC:
        case RATA_ACT_ADD_VIDEO_PROC: {
            bool aud = (res.action == RATA_ACT_ADD_AUDIO_PROC);
            int pt = (int)res.param;
            if (pt < 0 || pt >= (aud ? RATA_APROC_COUNT : RATA_VPROC_COUNT)) break;
            char nm[64];
            unique_node_name(st, aud ? rata_audio_proc_name(pt) : rata_video_proc_name(pt), nm, sizeof(nm));
            add_node_at_screen_ex(ws, aud ? RATA_NODE_AUDIO_PROC : RATA_NODE_VIDEO_PROC, pt, nm, NULL, 0,
                                  ws->ctx_menu_x, ws->ctx_menu_y);
            break;
        }
        case RATA_ACT_ADD_AUDIO_ENC:
        case RATA_ACT_ADD_VIDEO_ENC:
        case RATA_ACT_ADD_IMAGE_ENC:
        case RATA_ACT_ADD_EXPORT:
        case RATA_ACT_ADD_STREAM: {
            RataNodeKind k = (res.action == RATA_ACT_ADD_AUDIO_ENC) ? RATA_NODE_AUDIO_ENC
                           : (res.action == RATA_ACT_ADD_VIDEO_ENC) ? RATA_NODE_VIDEO_ENC
                           : (res.action == RATA_ACT_ADD_IMAGE_ENC) ? RATA_NODE_IMAGE_ENC
                           : (res.action == RATA_ACT_ADD_STREAM)    ? RATA_NODE_STREAM : RATA_NODE_EXPORT;
            const char* base = (k == RATA_NODE_AUDIO_ENC) ? "Audio Encoder" : (k == RATA_NODE_VIDEO_ENC) ? "Video Encoder"
                             : (k == RATA_NODE_IMAGE_ENC) ? "Image Encoder"
                             : (k == RATA_NODE_STREAM) ? "Stream" : "File";
            char nm[64];
            unique_node_name(st, base, nm, sizeof(nm));
            int slot = add_node_at_screen_ex(ws, k, 0, nm, NULL, 0, ws->ctx_menu_x, ws->ctx_menu_y);
            if (k == RATA_NODE_STREAM && slot >= 0) {
                /* Every Stream node brings its own camera, registered now (like an ASIO bus) */
                RataNode* nd = &st->nodes[slot];
                if (st->next_cam_id <= RATA_VCAM_MAX_ID) nd->str_cam_id = st->next_cam_id++;
                rata_config_save(st);
                char why[96];
                if (!rata_stream_vcam_supported(why, sizeof(why))) {
                    set_toast(ws, L"Stream added \u00B7 the virtual camera needs Windows 11", 2600);
                } else {
                    InvalidateRect(hwnd, NULL, FALSE);
                    UpdateWindow(hwnd);
                    wchar_t cn[80], msg[160];
                    rata_stream_cam_name(nd, cn, 80);
                    if (rata_stream_cam_register(hwnd, st, &slot, 1, false)) {
                        swprintf(msg, 160, L"Camera registered \u00B7 apps list it as \u201C%ls\u201D while live", cn);
                        set_toast(ws, msg, 3000);
                    } else {
                        set_toast(ws, L"Camera not registered \u00B7 right-click the node > Register Camera", 3000);
                    }
                }
            }
            break;
        }
        case RATA_ACT_APROC_TYPE:
        case RATA_ACT_VPROC_TYPE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                RataNode* nd = &st->nodes[target_idx];
                bool aud = (res.action == RATA_ACT_APROC_TYPE);
                int pt = (int)res.param;
                if ((aud && nd->kind != RATA_NODE_AUDIO_PROC) || (!aud && nd->kind != RATA_NODE_VIDEO_PROC)) break;
                if (pt < 0 || pt >= (aud ? RATA_APROC_COUNT : RATA_VPROC_COUNT) || pt == nd->proc_type) break;
                /* A new type starts from its defaults; the name follows when it was the type's name */
                bool auto_name = strncmp(nd->name, aud ? rata_audio_proc_name(nd->proc_type) : rata_video_proc_name(nd->proc_type),
                                         strlen(aud ? rata_audio_proc_name(nd->proc_type) : rata_video_proc_name(nd->proc_type))) == 0;
                bool muted = nd->muted;
                if (is_sidechain_pin(st, target_idx, 2)) {
                    RataNode to = *nd;
                    to.proc_type = pt;
                    if (!rata_node_has_sidechain(&to)) drop_sidechain(ws, target_idx);
                }
                nd->proc_type = pt;
                rata_node_init_defaults(nd);
                nd->muted = muted;
                if (auto_name) {
                    nd->name[0] = '\0';
                    unique_node_name(st, aud ? rata_audio_proc_name(pt) : rata_video_proc_name(pt), nd->name, sizeof(nd->name));
                }
                if (!aud) refresh_video_node(st, target_idx);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_FX_CHOICE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                RataNode* nd = &st->nodes[target_idx];
                const RataFxDef* def = rata_node_fx_def(nd);
                int pi = (int)(res.param >> 8), ch = (int)(res.param & 0xFF);
                if (def && pi >= 0 && pi < def->n_params && def->params[pi].kind == RATA_FXP_CHOICE) {
                    rata_fx_set_value(&nd->fx, def, pi, (float)ch);
                    if (nd->kind == RATA_NODE_VIDEO_PROC)  refresh_video_node(st, target_idx);
                    else if (nd->kind == RATA_NODE_SCREEN) sync_screen_node_preview_and_layouts(st, target_idx);
                    else rata_audio_sync(ws->audio);
                    rata_config_save(st);
                }
            }
            break;
        case RATA_ACT_NODE_SR:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                st->nodes[target_idx].sample_rate = (uint32_t)res.param;
                wchar_t msg[64];
                if (res.param == 0) swprintf(msg, 64, L"Node sample rate: engine rate");
                else                swprintf(msg, 64, L"Node sample rate: %d Hz", (int)res.param);
                set_toast(ws, msg, 1500);
                rata_audio_sync(ws->audio);
                rata_config_save(st);
            }
            break;
        case RATA_ACT_VENC_CODEC:
        case RATA_ACT_AENC_CODEC:
        case RATA_ACT_AENC_SR:
        case RATA_ACT_AENC_BITRATE:
        case RATA_ACT_AENC_BITS:
        case RATA_ACT_AENC_DITHER:
        case RATA_ACT_AENC_FLAC:
        case RATA_ACT_VENC_JPEG_SUB:
        case RATA_ACT_VENC_PROFILE:
        case RATA_ACT_VENC_BFRAMES:
        case RATA_ACT_VENC_ENGINE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used) {
                RataNode* nd = &st->nodes[target_idx];
                if (node_is_recording(st, target_idx)) {
                    set_toast(ws, L"Stop recording before changing the format", 1800);
                    break;
                }
                switch (res.action) {
                case RATA_ACT_VENC_CODEC: {
                    nd->venc_codec = (RataVideoCodec)res.param;
                    char names[8][RATA_VIDEO_ENGINE_NAME];      /* a card that does not do this one: whichever does */
                    const int n = nd->venc_engine[0] && strcmp(nd->venc_engine, "software") != 0 && !rata_video_codec_is_avi(nd->venc_codec) && nd->venc_codec != RATA_VCODEC_GIF
                                ? rata_video_engine_list(rata_venc_list(nd), 0, names, 8) : -1;
                    bool found = n < 0;
                    for (int k = 0; k < n; ++k) found = found || strcmp(names[k], nd->venc_engine) == 0;
                    if (!found) nd->venc_engine[0] = '\0';
                    break;
                }
                case RATA_ACT_AENC_CODEC:
                    nd->aenc_codec = (RataAudioCodec)res.param;
                    /* Lossy formats only exist at 44.1/48 kHz; MP3 has no 96 kbps */
                    if ((nd->aenc_codec == RATA_ACODEC_AAC || nd->aenc_codec == RATA_ACODEC_MP3) &&
                        nd->aenc_sample_rate != 44100u) nd->aenc_sample_rate = 48000u;
                    if (nd->aenc_codec == RATA_ACODEC_AAC && nd->aenc_bitrate_kbps > 192u) nd->aenc_bitrate_kbps = 192u;
                    if (nd->aenc_codec == RATA_ACODEC_MP3 && nd->aenc_bitrate_kbps < 128u) nd->aenc_bitrate_kbps = 128u;
                    break;
                case RATA_ACT_AENC_SR:      nd->aenc_sample_rate  = (uint32_t)res.param; break;
                case RATA_ACT_AENC_BITRATE: nd->aenc_bitrate_kbps = (uint32_t)res.param; break;
                case RATA_ACT_AENC_DITHER:  if (res.param >= 0 && res.param < 3) nd->aenc_dither = (uint8_t)res.param; break;
                case RATA_ACT_AENC_FLAC:    if (res.param >= 0 && res.param <= 8) nd->aenc_flac_level = (uint8_t)res.param; break;
                case RATA_ACT_VENC_JPEG_SUB: if (res.param >= 0 && res.param < 3) nd->venc_jpeg_sub = (uint8_t)res.param; break;
                case RATA_ACT_VENC_PROFILE:  if (res.param >= 0 && res.param < 3) nd->venc_profile = (uint8_t)res.param; break;
                case RATA_ACT_VENC_BFRAMES:  if (res.param >= 0 && res.param <= 3) nd->venc_bframes = (uint8_t)res.param; break;
                case RATA_ACT_VENC_ENGINE: {
                    char names[8][RATA_VIDEO_ENGINE_NAME];
                    int  n = rata_video_engine_list(rata_venc_list(nd), 0, names, 8);
                    if (res.param == -1)                        nd->venc_engine[0] = '\0';
                    else if (res.param == -2)                   snprintf(nd->venc_engine, sizeof(nd->venc_engine), "software");
                    else if (res.param >= 0 && res.param < n)   snprintf(nd->venc_engine, sizeof(nd->venc_engine), "%s", names[res.param]);
                    break;
                }
                default:                    if (res.param >= 0 && res.param < 5) nd->aenc_fmt = (uint8_t)res.param; break;
                }
                rata_config_save(st);
            }
            break;
        case RATA_ACT_EXP_MODE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used &&
                st->nodes[target_idx].kind == RATA_NODE_EXPORT && res.param >= 0 && res.param < RATA_EXPORT_MODE_COUNT) {
                st->nodes[target_idx].exp_mode = (RataExportMode)res.param;
                rata_config_save(st);
            }
            break;
        case RATA_ACT_EXP_TRACKS:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used &&
                st->nodes[target_idx].kind == RATA_NODE_EXPORT && res.param >= 0 && res.param < RATA_TRACKS_COUNT) {
                st->nodes[target_idx].exp_tracks = (uint8_t)res.param;
                rata_config_save(st);
            }
            break;
        case RATA_ACT_STR_SERVICE:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used &&
                st->nodes[target_idx].kind == RATA_NODE_STREAM && res.param >= 0 && res.param < RATA_STREAM_SERVICE_COUNT) {
                st->nodes[target_idx].str_service = (RataStreamService)res.param;
                rata_config_save(st);
            }
            break;
        case RATA_ACT_SCR_CROP_ASPECT:
            if (target_idx >= 0 && target_idx < RATA_MAX_NODES && st->nodes[target_idx].used &&
                st->nodes[target_idx].kind == RATA_NODE_SCREEN) {
                if (res.param >= 0 && res.param < RATA_ASP_COUNT) {
                    st->nodes[target_idx].scr_crop_aspect = (RataScreenAspect)res.param;
                    apply_screen_crop_aspect(&st->nodes[target_idx]);
                    sync_screen_node_preview_and_layouts(st, target_idx);
                    rata_config_save(st);
                }
            }
            break;
        default:
            break;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Sliders of the encoder inspectors (insp_drag_slider): 27 quality, 40 effort or colors, 41 sync offset */
static void enc_slider_set(RataNode* nd, int id, float t, bool fine) {
    t = clampf_ui(t, 0.0f, 1.0f);
    if (id == 27) {
        uint8_t q = (uint8_t)(1 + lroundf(t * 99.0f));
        *rata_venc_quality(nd) = q;
    } else if (id == 40) {
        if (nd->venc_codec == RATA_VCODEC_GIF) nd->venc_gif_colors = (uint16_t)lroundf(powf(2.0f, 1.0f + 7.0f * t));
        else                                   nd->venc_speed = (uint8_t)lroundf(t * 100.0f);
    } else if (id == 41) {
        int ms = (int)lroundf(-1000.0f + t * 2000.0f);
        nd->aenc_offset_ms = (int16_t)((!fine && abs(ms) < 12) ? 0 : ms);
    }
}

/* Presses on the sliders, their numbers and the other settings of the encoders. True when used. */
static bool handle_encoder_click(HWND hwnd, RataWinState* ws, int idx, POINT pt) {
    RataNode* nd = &ws->app->nodes[idx];
    struct { const RECT* track; int id; } sl[3] = {
        { &ws->ih.r_insp_venc_q, 27 }, { &ws->ih.r_insp_venc_speed, 40 }, { &ws->ih.r_insp_aenc_off, 41 }
    };
    struct { const RECT* r; int grp; } dd[3] = {
        { &ws->ih.r_insp_venc_prof, RATA_GRP_VENC_PROFILE }, { &ws->ih.r_insp_venc_bf, RATA_GRP_VENC_BFRAMES },
        { &ws->ih.r_insp_venc_engine, RATA_GRP_VENC_ENGINE }
    };
    const bool gif = nd->venc_codec == RATA_VCODEC_GIF;
    struct { const RECT* r; int id; const char* title; float v; int dec; } num[5] = {
        { &ws->ih.r_insp_venc_q_val, DSP_PARAM_VENC_QUALITY, "Quality (1..100)", (float)*rata_venc_quality(nd), 0 },
        { &ws->ih.r_insp_venc_max, DSP_PARAM_VENC_MAX, "Peak bitrate (0 = auto, Mbps)", (float)nd->venc_max_kbps * 0.001f, 1 },
        { &ws->ih.r_insp_venc_speed_val, gif ? DSP_PARAM_GIF_COLORS : DSP_PARAM_VENC_SPEED, gif ? "Colors in each picture (2..256)" : "Effort: 100 = best picture (0..100)",
          gif ? (float)nd->venc_gif_colors : (float)nd->venc_speed, 0 },
        { &ws->ih.r_insp_venc_key, DSP_PARAM_VENC_KEYINT, "Keyframe every (0 = auto, s)", (float)nd->venc_keyint_ds * 0.1f, 1 },
        { &ws->ih.r_insp_aenc_off_val, DSP_PARAM_AENC_OFFSET, "Sync offset (-1000..1000 ms)", (float)nd->aenc_offset_ms, 0 }
    };
    int slider = -1, menu = -1, number = -1, rc = -1, color = -1, fmt = -1, depth = -1;
    for (int k = 0; k < 3; ++k) {
        RECT hit = *sl[k].track;
        if (hit.right > hit.left) { InflateRect(&hit, 0, 5); if (PtInRect(&hit, pt)) slider = k; }
        if (PtInRect(dd[k].r, pt)) menu = k;
    }
    for (int k = 0; k < 5; ++k) if (PtInRect(num[k].r, pt)) number = k;
    for (int k = 0; k < RATA_VENC_RC_COUNT; ++k) if (PtInRect(&ws->ih.r_insp_venc_rc[k], pt)) rc = k;
    for (int k = 0; k < 4; ++k) if (PtInRect(&ws->ih.r_insp_venc_color[k], pt)) color = k;
    for (int k = 0; k < RATA_IMAGE_FORMAT_COUNT; ++k) if (PtInRect(&ws->ih.r_insp_img_fmt[k], pt)) fmt = k;
    for (int k = 0; k < RATA_IMAGE_DEPTH_COUNT; ++k) if (PtInRect(&ws->ih.r_insp_img_depth[k], pt)) depth = k;
    if (slider < 0 && menu < 0 && number < 0 && rc < 0 && color < 0 && fmt < 0 && depth < 0) return false;

    if (node_is_recording(ws->app, idx)) {
        set_toast(ws, L"Stop recording before changing the format", 1800);
    } else if (slider >= 0) {
        RECT tr = *sl[slider].track;
        ws->insp_drag_slider = sl[slider].id;
        enc_slider_set(nd, sl[slider].id, (float)(pt.x - tr.left) / (float)(tr.right - tr.left), false);
        SetCapture(hwnd);
    } else if (menu >= 0) {
        char names[1][RATA_VIDEO_ENGINE_NAME];
        if (dd[menu].grp == RATA_GRP_VENC_ENGINE && rata_video_engine_list(RATA_VIDEO_LIST_H264, 0, names, 1) < 0)
            set_toast(ws, L"Still looking for the encoders of this computer", 1600);
        else
            rata_menu_open_node_dropdown(&ws->menu, dd[menu].grp, idx, *dd[menu].r, ws->w, ws->h, ws->app);
    } else if (number >= 0) {
        open_dsp_modal(ws, idx, num[number].id, num[number].title, num[number].v, num[number].dec);
    } else if (color >= 0 || fmt >= 0 || depth >= 0) {
        if (color >= 0) nd->venc_color = (uint8_t)color;
        if (fmt >= 0)   nd->img_fmt = (uint8_t)fmt;
        if (depth >= 0) nd->img_depth = (uint8_t)depth;
        refresh_video_node(ws->app, idx);
        rata_config_save(ws->app);
    } else {
        if (gif) nd->venc_gif_dither = (uint8_t)rc;
        else     nd->venc_rc = (uint8_t)rc;
        rata_config_save(ws->app);
    }
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

static void open_export_name_modal(RataWinState* ws, int exp_node, int section, const char* cur) {
    ws->modal_node_idx = exp_node;
    ws->modal_param_id = section;   /* -1 = single file */
    snprintf(ws->modal_title, sizeof(ws->modal_title), "%s",
             section < 0 ? "Single file name: {date} {time} {take} {node}" : "File name: {date} {time} {take} {node}");
    open_modal(ws, MODAL_EXPORT_NAME, -1, cur);
}

static void open_folder_in_shell(HWND hwnd, const wchar_t* dir) {
    wchar_t full[260];
    if (dir && dir[0]) { wcsncpy(full, dir, 259); full[259] = L'\0'; }
    else rata_screen_default_save_dir(full, 260);
    CreateDirectoryW(full, NULL);
    ShellExecuteW(hwnd, L"open", full, NULL, NULL, SW_SHOWNORMAL);
}

/* ---- Recording and going live, here or on the computer of the node ----
   What is wanted is said, not "the other way round": two people pressing Record at once start it once */
enum { SHARE_M_PORT = 64, SHARE_M_DO, SHARE_M_SAID, SHARE_M_REC, SHARE_M_LIVE, SHARE_M_KEY_ASK, SHARE_M_KEY, SHARE_M_MEDIA };
enum { DO_REC, DO_PAUSE, DO_LIVE };
typedef struct ShareDo { uint16_t node; uint8_t what, on; } ShareDo;

static void node_do_here(RataWinState* ws, ShareDo d, char* said, size_t cap) {
    RataAppState* st = ws->app;
    const int idx = d.node;
    char msg[160] = "";
    said[0] = '\0';
    if (idx >= RATA_MAX_NODES || !st->nodes[idx].used || st->nodes[idx].kind != (d.what == DO_LIVE ? RATA_NODE_STREAM : RATA_NODE_EXPORT)) return;
    if (d.what == DO_LIVE) {
        if (rata_stream_is_live(idx) == (d.on != 0)) return;
        if (!d.on) { rata_stream_stop(idx); snprintf(said, cap, "Stream ended"); return; }
        const RataNode* nd = &st->nodes[idx];
        if (ws->share && !rata_share_is_host(ws->share) && nd->str_rtmp && strcmp(nd->str_key, RATA_SHARE_KEY_MASK) == 0) {
            rata_share_send(ws->share, 0, SHARE_M_KEY_ASK, &d, sizeof(d), false);       /* it goes on when it comes */
            return;
        }
        if (rata_stream_start(idx, st, msg, sizeof(msg))) snprintf(said, cap, "Live");
        else snprintf(said, cap, "%s", msg[0] ? msg : "Cannot go live");
        return;
    }
    RataExportStatus es;
    rata_export_get_status(idx, &es);
    if (d.what == DO_PAUSE) {
        if (!es.recording || es.paused == (d.on != 0)) return;
        rata_export_pause(idx, d.on != 0);
        snprintf(said, cap, d.on ? "Recording paused" : "Recording goes on");
    } else if (es.finishing) {
        snprintf(said, cap, "Still saving the previous files");
    } else if (es.recording != (d.on != 0)) {
        if (!d.on) { rata_export_stop(idx); snprintf(said, cap, "Stopped \xC2\xB7 finishing files"); return; }
        rata_export_sync_sections(st, idx);
        if (rata_export_start(idx, st, msg, sizeof(msg))) snprintf(said, cap, rata_export_only_images(st, idx) ? "Saving the image" : "Recording started");
        else snprintf(said, cap, "%s", msg[0] ? msg : "Cannot start recording");
    }
}

static void node_do(RataWinState* ws, int idx, int what, bool on) {
    const ShareDo d = { (uint16_t)idx, (uint8_t)what, on };
    char said[200];
    int  who = -1;
    if (!rata_canvas_node_elsewhere(ws->app, &ws->app->nodes[idx], &who)) {
        node_do_here(ws, d, said, sizeof(said));
        if (said[0]) toast_utf8(ws, said, strncmp(said, "Cannot", 6) == 0 ? 2600 : 1800);
        return;
    }
    if (!ws->share || who < 0) { set_toast(ws, L"Its computer is not here now", 2400); return; }
    rata_share_tell(ws->share);                    /* with the settings it has now */
    rata_share_send(ws->share, who, SHARE_M_DO, &d, sizeof(d), false);
}

/* A folder for the files: one of here is chosen, one of another computer written */
static bool export_dir_write(RataWinState* ws, int idx, int section, const wchar_t* now) {
    int  who;
    char u8[256];
    if (!rata_canvas_node_elsewhere(ws->app, &ws->app->nodes[idx], &who)) return false;
    if (WideCharToMultiByte(CP_UTF8, 0, now, -1, u8, (int)sizeof(u8), NULL, NULL) <= 0) u8[0] = '\0';
    ws->modal_node_idx = idx;
    ws->modal_param_id = section;
    const RataPerson* p = rata_share_person(ws->share, who);
    snprintf(ws->modal_title, sizeof(ws->modal_title), "Folder on %.32s's computer", p ? p->name : "its");
    open_modal(ws, MODAL_EXPORT_DIR, -1, u8);
    return true;
}

/* Export node inspector clicks: Record/Stop, mode, folders and file names */
static void handle_export_click(HWND hwnd, RataWinState* ws, int idx, POINT pt) {
    RataAppState* st = ws->app;
    RataNode* nd = &st->nodes[idx];
    RataExportStatus es;
    rata_export_get_status(idx, &es);

    if (PtInRect(&ws->ih.r_insp_exp_rec, pt)) {
        node_do(ws, idx, DO_REC, !es.recording);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    if (PtInRect(&ws->ih.r_insp_exp_pause, pt)) {
        node_do(ws, idx, DO_PAUSE, !es.paused);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    if (PtInRect(&ws->ih.r_insp_exp_open, pt)) {
        open_folder_in_shell(hwnd, nd->exp_dir);
        return;
    }
    bool hit_any = PtInRect(&ws->ih.r_insp_exp_mode, pt) || PtInRect(&ws->ih.r_insp_exp_same, pt) ||
                   PtInRect(&ws->ih.r_insp_exp_dir, pt) || PtInRect(&ws->ih.r_insp_exp_mix_name, pt) ||
                   PtInRect(&ws->ih.r_insp_exp_tracks, pt) || PtInRect(&ws->ih.r_insp_exp_split_min, pt) ||
                   PtInRect(&ws->ih.r_insp_exp_split_mb, pt);
    for (int i = 0; i < RATA_EXPORT_MAX_FILES; ++i) {
        hit_any = hit_any || PtInRect(&ws->ih.r_insp_exp_sec_dir[i], pt) || PtInRect(&ws->ih.r_insp_exp_sec_name[i], pt);
    }
    if (!hit_any) return;
    if (es.recording || es.finishing) {
        set_toast(ws, L"Stop recording before changing export settings", 1800);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }

    if (PtInRect(&ws->ih.r_insp_exp_mode, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_EXP_MODE, idx, ws->ih.r_insp_exp_mode, ws->w, ws->h, st);
    } else if (PtInRect(&ws->ih.r_insp_exp_tracks, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_EXP_TRACKS, idx, ws->ih.r_insp_exp_tracks, ws->w, ws->h, st);
    } else if (PtInRect(&ws->ih.r_insp_exp_split_min, pt)) {
        open_dsp_modal(ws, idx, DSP_PARAM_EXP_SPLIT_MIN, "New file every (0 = off, min)", (float)nd->exp_split_min, 0);
    } else if (PtInRect(&ws->ih.r_insp_exp_split_mb, pt)) {
        open_dsp_modal(ws, idx, DSP_PARAM_EXP_SPLIT_MB, "New file at about (0 = off, GB)", (float)nd->exp_split_mb * 0.001f, 2);
    } else if (PtInRect(&ws->ih.r_insp_exp_same, pt)) {
        nd->exp_same_dir = !nd->exp_same_dir;
        rata_config_save(st);
    } else if (PtInRect(&ws->ih.r_insp_exp_dir, pt)) {
        wchar_t sel[260] = L"";
        if (nd->exp_dir[0]) wcsncpy(sel, nd->exp_dir, 259);
        if (!export_dir_write(ws, idx, -1, nd->exp_dir) && pick_folder_dialog(hwnd, sel, 260) && sel[0]) {
            wcsncpy(nd->exp_dir, sel, 259);
            nd->exp_dir[259] = L'\0';
            rata_config_save(st);
        }
    } else if (PtInRect(&ws->ih.r_insp_exp_mix_name, pt)) {
        open_export_name_modal(ws, idx, -1, nd->exp_mix_name);
    } else {
        for (int i = 0; i < RATA_EXPORT_MAX_FILES; ++i) {
            RataExportFile* ef = &nd->exp_files[i];
            if (PtInRect(&ws->ih.r_insp_exp_sec_dir[i], pt)) {
                wchar_t sel[260] = L"";
                wcsncpy(sel, rata_text_w_get(ef->dir), 259);
                if (!export_dir_write(ws, idx, i, sel) && pick_folder_dialog(hwnd, sel, 260) && sel[0]) {
                    ef->dir = rata_text_w(sel);
                    rata_config_save(st);
                }
                break;
            }
            if (PtInRect(&ws->ih.r_insp_exp_sec_name[i], pt)) {
                open_export_name_modal(ws, idx, i, rata_text_get(ef->name));
                break;
            }
        }
    }
    InvalidateRect(hwnd, NULL, FALSE);
}
/* Stream node inspector clicks */
static void handle_stream_click(HWND hwnd, RataWinState* ws, int idx, POINT pt) {
    RataAppState* st = ws->app;
    RataNode* nd = &st->nodes[idx];
    bool live = rata_stream_is_live(idx);

    if (PtInRect(&ws->ih.r_insp_str_go, pt)) {
        node_do(ws, idx, DO_LIVE, !live);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    if (PtInRect(&ws->ih.r_insp_str_install, pt)) {
        bool reg = nd->str_cam_reg == RATA_VCAM_REGISTERED;
        if (live && reg) {
            set_toast(ws, L"End the stream before unregistering its camera", 1800);
        } else {
            if (!nd->str_cam_id && st->next_cam_id <= RATA_VCAM_MAX_ID) nd->str_cam_id = st->next_cam_id++;
            bool ok = rata_stream_cam_register(hwnd, st, &idx, 1, reg);
            if (reg) set_toast(ws, ok ? L"Camera unregistered (the node stays)" : L"Could not unregister the camera (permission declined?)", 2400);
            else     set_toast(ws, ok ? L"Camera registered" : L"Camera not registered (permission declined?)", 2400);
            rata_config_save(st);
        }
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    bool hit_any = PtInRect(&ws->ih.r_insp_str_vcam, pt) || PtInRect(&ws->ih.r_insp_str_rtmp, pt) ||
                   PtInRect(&ws->ih.r_insp_str_service, pt) || PtInRect(&ws->ih.r_insp_str_server, pt) ||
                   PtInRect(&ws->ih.r_insp_str_key, pt) || PtInRect(&ws->ih.r_insp_str_dyn, pt) ||
                   PtInRect(&ws->ih.r_insp_str_min, pt);
    if (!hit_any) return;
    if (live) {
        set_toast(ws, L"End the stream before changing its settings", 1800);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    if (PtInRect(&ws->ih.r_insp_str_vcam, pt)) {
        nd->str_vcam = !nd->str_vcam;
        rata_config_save(st);
    } else if (PtInRect(&ws->ih.r_insp_str_rtmp, pt)) {
        nd->str_rtmp = !nd->str_rtmp;
        rata_config_save(st);
    } else if (PtInRect(&ws->ih.r_insp_str_service, pt)) {
        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_STR_SERVICE, idx, ws->ih.r_insp_str_service, ws->w, ws->h, st);
    } else if (PtInRect(&ws->ih.r_insp_str_server, pt)) {
        ws->modal_node_idx = idx;
        snprintf(ws->modal_title, sizeof(ws->modal_title), "Server URL (rtmp:// or rtmps://)");
        open_modal(ws, MODAL_STREAM_SERVER, -1, nd->str_server);
    } else if (PtInRect(&ws->ih.r_insp_str_key, pt)) {
        ws->modal_node_idx = idx;
        snprintf(ws->modal_title, sizeof(ws->modal_title), "Stream key (Ctrl+V to paste)");
        open_modal(ws, MODAL_STREAM_KEY, -1, nd->str_key);
    } else if (PtInRect(&ws->ih.r_insp_str_dyn, pt)) {
        nd->str_dyn = !nd->str_dyn;
        rata_config_save(st);
    } else if (PtInRect(&ws->ih.r_insp_str_min, pt)) {
        open_dsp_modal(ws, idx, DSP_PARAM_STR_MIN, "Lowest bitrate (0 = auto, Mbps)", (float)nd->str_min_kbps * 0.001f, 1);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static void draw_tb_logo(RataSurface* s, int dx, int dy) {
    if (!s || !s->px) return;
    if (s->scale > 1) {              /* finer than the screen: from the larger sizes of the icon */
        int   n  = RATA_TB_LOGO_SIZE * s->scale;
        HICON ic = (HICON)LoadImageW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(101), IMAGE_ICON, n, n, 0);
        if (ic) {
            int save = SaveDC(s->hdc);
            SetMapMode(s->hdc, MM_TEXT);
            DrawIconEx(s->hdc, dx * s->scale, dy * s->scale, ic, n, n, 0, NULL, DI_NORMAL);
            RestoreDC(s->hdc, save);
            DestroyIcon(ic);
            return;
        }
    }
    for (int sy = 0; sy < RATA_TB_LOGO_SIZE; ++sy) {
        int py = dy + sy;
        if (py < 0 || py >= s->h) continue;
        for (int sx = 0; sx < RATA_TB_LOGO_SIZE; ++sx) {
            int px = dx + sx;
            if (px < 0 || px >= s->w) continue;
            uint32_t c = kRataTbLogoARGB[sy * RATA_TB_LOGO_SIZE + sx];
            uint32_t a = (c >> 24) & 0xFFu;
            if (a == 0) continue;
            COLORREF col = RGB((c >> 16) & 0xFFu, (c >> 8) & 0xFFu, c & 0xFFu);
            rata_blend_px(s, px, py, col, (float)a / 255.0f);
        }
    }
}

static int measure_text_w(HDC hdc, HFONT f, const wchar_t* s) {
    SIZE sz = { 0, 0 };
    HGDIOBJ of = SelectObject(hdc, f);
    GetTextExtentPoint32W(hdc, s, (int)wcslen(s), &sz);
    SelectObject(hdc, of);
    return (int)sz.cx;
}

static bool map_has_analyzers(const RataAppState* st) {
    for (int i = 0; i < rata_top.nodes; ++i) if (st->nodes[i].used && rata_node_is_analyzer(&st->nodes[i])) return true;
    return false;
}

static void toggle_freeze(HWND hwnd, RataWinState* ws) {
    rata_analyzer_freeze(!rata_analyzer_frozen());
    ws->an_settle = rata_analyzer_frozen();
    InvalidateRect(hwnd, NULL, FALSE);
}

static void render_titlebar(RataWinState* ws, HWND hwnd, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    RECT tb = { 0, 0, ws->w, RATA_TB_H };
    rata_fill_rect(s, tb, th->bg_chrome, 1.0f);
    rata_fill_rect(s, (RECT){ 0, RATA_TB_H - 1, ws->w, RATA_TB_H }, th->border, 0.9f);

    draw_tb_logo(s, 10, (RATA_TB_H - RATA_TB_LOGO_SIZE) / 2);

    const wchar_t* ltxt = ws->left_open ? L"Library: Shown" : L"Library: Hidden";
    int w_lib = measure_text_w(s->hdc, ws->f_sm, ltxt) + 16;

    int cur_x = 94;
    ws->r_tb_library = (RECT){ cur_x, 5, cur_x + w_lib, RATA_TB_H - 6 };

    bool h_lib = PtInRect(&ws->r_tb_library, mpt);
    if (h_lib || ws->left_open) {
        rata_fill_round_rect(s, ws->r_tb_library, 5.0f, th->accent_soft, th->accent, h_lib ? 0.45f : 0.20f);
    }

    /* Freeze: every analyzer at the same instant */
    const wchar_t* ftxt = rata_analyzer_frozen() ? L"Analyzers: Frozen" : L"Analyzers: Live";
    bool any = map_has_analyzers(ws->app);
    SetRectEmpty(&ws->r_tb_freeze);
    if (any) ws->r_tb_freeze = (RECT){ ws->r_tb_library.right + 8, 5, ws->r_tb_library.right + 24 + measure_text_w(s->hdc, ws->f_sm, ftxt), RATA_TB_H - 6 };
    bool h_fr = PtInRect(&ws->r_tb_freeze, mpt);
    if (any && (h_fr || rata_analyzer_frozen())) rata_fill_round_rect(s, ws->r_tb_freeze, 5.0f, th->accent_soft, th->accent, h_fr ? 0.45f : 0.20f);

    /* Right: Min / Max / Close */
    int bw = 38;
    ws->r_tb_close = (RECT){ ws->w - bw,     0, ws->w,          RATA_TB_H - 1 };
    ws->r_tb_max   = (RECT){ ws->w - bw * 2, 0, ws->w - bw,     RATA_TB_H - 1 };
    ws->r_tb_min   = (RECT){ ws->w - bw * 3, 0, ws->w - bw * 2, RATA_TB_H - 1 };

    bool h_min   = PtInRect(&ws->r_tb_min,   mpt);
    bool h_max   = PtInRect(&ws->r_tb_max,   mpt);
    bool h_close = PtInRect(&ws->r_tb_close, mpt);

    if (h_min)   rata_fill_rect(s, ws->r_tb_min,   th->bg_hover, 1.0f);
    if (h_max)   rata_fill_rect(s, ws->r_tb_max,   th->bg_hover, 1.0f);
    if (h_close) rata_fill_rect(s, ws->r_tb_close, th->danger,   1.0f);

    rata_draw_svg_icon(s, RATA_ICON_MINIMIZE, ws->r_tb_min, 14.0f,
                       h_min ? th->text : th->text_muted, 1.0f);
    rata_draw_svg_icon(s, IsZoomed(hwnd) ? RATA_ICON_RESTORE : RATA_ICON_MAXIMIZE,
                       ws->r_tb_max, 13.0f, h_max ? th->text : th->text_muted, 1.0f);
    rata_draw_svg_icon(s, RATA_ICON_CLOSE, ws->r_tb_close, 14.0f,
                       h_close ? RGB(255, 255, 255) : th->text_muted, 1.0f);

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ 40, 0, 90, RATA_TB_H }, L"RATA", th->text, ws->f_title, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_tb_library, ltxt, (h_lib || ws->left_open) ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    if (any) rata_draw_text(s->hdc, ws->r_tb_freeze, ftxt, (h_fr || rata_analyzer_frozen()) ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

static int render_insp_mix_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                               bool active, float mix, RECT* out_slider, RECT* out_val, POINT mpt);

static int eq_x_to_px(RECT pr, float x_norm) {
    if (x_norm < 0.0f) x_norm = 0.0f;
    if (x_norm > 1.0f) x_norm = 1.0f;
    return pr.left + (int)roundf(x_norm * (float)(pr.right - pr.left - 1));
}

/* Between pixels, for curves */
static float eq_y_to_pyf(RECT pr, const RataEqCurve* c, float y_db) {
    float span = c->y_max - c->y_min;
    if (span < 0.1f) span = 1.0f;
    float t = (y_db - c->y_min) / span;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return (float)(pr.bottom - 1) - t * (float)(pr.bottom - pr.top - 1);
}

static int eq_y_to_py(RECT pr, const RataEqCurve* c, float y_db) {
    return pr.bottom - 1 - (int)roundf((float)(pr.bottom - 1) - eq_y_to_pyf(pr, c, y_db));
}

static void draw_insp_slider(RataWinState* ws, const RataTheme* th, RECT track,
                             float val, float vmin, float vmax, COLORREF fill_col) {
    RataSurface* s = &ws->surf;
    int ky = (track.top + track.bottom) / 2;
    RECT bar = { track.left, ky - 2, track.right, ky + 2 };
    rata_fill_round_rect(s, bar, 2.0f, th->bg_chrome, th->border, 0.7f);
    float span = vmax - vmin;
    float t = (span > 1e-4f) ? ((val - vmin) / span) : 0.5f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    int tw = track.right - track.left;
    int fw = (int)roundf(t * (float)tw);
    if (fw > 2) {
        RECT fr = { track.left, ky - 2, track.left + fw, ky + 2 };
        rata_fill_round_rect(s, fr, 2.0f, fill_col, fill_col, 0.0f);
    }
    int kx = track.left + fw;
    if (kx < track.left + 4)  kx = track.left + 4;
    if (kx > track.right - 4) kx = track.right - 4;
    rata_draw_circle_aa(s, (float)kx, (float)ky, 4.5f, th->text, 1.0f);
    rata_draw_circle_aa(s, (float)kx, (float)ky, 2.2f, fill_col, 1.0f);
}

static int render_eq_section(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                             int kind, const wchar_t* title, const RataEqCurve* ec) {
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    RataEqUiBoxes* bx = &ws->ih.eq_box;

    bx->btn   = (RECT){ px + 12, y, px + 144, y + 22 };
    bx->reset = (RECT){ px + pw - 68, y, px + pw - 14, y + 22 };
    rata_fill_round_rect(s, bx->btn, 5.0f,
                         ec->enabled ? th->accent : (PtInRect(&bx->btn, mpt) ? th->bg_hover : th->bg_chrome),
                         ec->enabled ? th->accent_hi : th->border, ec->enabled ? 0.0f : 0.7f);
    rata_fill_round_rect(s, bx->reset, 5.0f,
                         PtInRect(&bx->reset, mpt) ? th->bg_hover : th->bg_chrome, th->border, 0.7f);

    GdiFlush();
    rata_draw_text(s->hdc, bx->btn, title, ec->enabled ? th->accent_text : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, bx->reset, L"Reset", th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);

    y += 28;
    int gx = px + 12;
    int gw = pw - 26;
    int plot_h = 128;

    RECT pr = { gx + 48, y, gx + gw, y + plot_h };
    bx->plot = pr;
    bx->ymax = (RECT){ gx, pr.top, gx + 44, pr.top + 18 };
    bx->ymin = (RECT){ gx, pr.bottom - 18, gx + 44, pr.bottom };
    bx->xmin = (RECT){ pr.left, pr.bottom + 4, pr.left + 56, pr.bottom + 22 };
    bx->xmax = (RECT){ pr.right - 64, pr.bottom + 4, pr.right, pr.bottom + 22 };

    rata_fill_round_rect(s, pr, 6.0f, th->bg_canvas, th->border, 0.9f);

    if (ec->y_min < 0.0f && ec->y_max > 0.0f) {
        int zy = eq_y_to_py(pr, ec, 0.0f);
        rata_fill_rect(s, (RECT){ pr.left + 1, zy, pr.right - 1, zy + 1 }, th->border_strong, 0.9f);
    }

    static const float kTickHz[8] = { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f };
    float fmin = ec->x_min > 5.0f ? ec->x_min : 5.0f;
    float fmax = ec->x_max > fmin + 10.0f ? ec->x_max : (fmin + 100.0f);
    float lspan = logf(fmax / fmin);
    for (int t = 0; t < 8; ++t) {
        if (kTickHz[t] <= fmin * 1.15f || kTickHz[t] >= fmax * 0.85f) continue;
        float xn = logf(kTickHz[t] / fmin) / (lspan > 1e-5f ? lspan : 1.0f);
        int tx = eq_x_to_px(pr, xn);
        rata_fill_rect(s, (RECT){ tx, pr.top + 1, tx + 1, pr.bottom - 1 }, th->border, 0.45f);
    }

    int plot_w = pr.right - pr.left;
    int zy_clamp = eq_y_to_py(pr, ec, 0.0f);
    COLORREF curve_col = ec->enabled ? th->accent_hi : th->text_muted;
    rata_path_start();
    for (int dx = 0; dx < plot_w; ++dx) {
        float xn = (float)dx / (float)(plot_w > 1 ? plot_w - 1 : 1);
        int cur_x = pr.left + dx;
        float yf = eq_y_to_pyf(pr, ec, rata_eq_eval(ec, xn));
        int cur_y = (int)roundf(yf);
        int y0 = cur_y < zy_clamp ? cur_y : zy_clamp;
        int y1 = cur_y > zy_clamp ? cur_y : zy_clamp;
        if (y1 > y0 && (dx & 1) == 0) {
            rata_fill_rect(s, (RECT){ cur_x, y0, cur_x + 1, y1 }, curve_col, 0.20f);
        }
        rata_path_to((float)cur_x, yf);
    }
    rata_path_stroke(s, 2.0f, curve_col, 0.95f);

    for (int k = 0; k < ec->num_pts; ++k) {
        float px_k = (float)eq_x_to_px(pr, ec->pts[k].x_norm);
        float py_k = (float)eq_y_to_py(pr, ec, ec->pts[k].y_db);
        float dx = (float)mpt.x - px_k, dy = (float)mpt.y - py_k;
        bool hov = (dx * dx + dy * dy <= 64.0f) || (ws->eq_drag_kind == kind && ws->eq_drag_pt == k);
        if (hov) {
            rata_draw_circle_aa(s, px_k, py_k, 7.0f, curve_col, 0.35f);
        }
        rata_draw_circle_aa(s, px_k, py_k, hov ? 5.0f : 4.0f, hov ? th->text : curve_col, 1.0f);
    }

    rata_fill_round_rect(s, bx->ymax, 4.0f, th->bg_chrome, PtInRect(&bx->ymax, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, bx->ymin, 4.0f, th->bg_chrome, PtInRect(&bx->ymin, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, bx->xmin, 4.0f, th->bg_chrome, PtInRect(&bx->xmin, mpt) ? th->accent : th->border, 0.8f);
    rata_fill_round_rect(s, bx->xmax, 4.0f, th->bg_chrome, PtInRect(&bx->xmax, mpt) ? th->accent : th->border, 0.8f);

    wchar_t ey_hi[24], ey_lo[24], ex_lo[24], ex_hi[24];
    swprintf(ey_hi, 24, L"%+.0fdB", ec->y_max);
    swprintf(ey_lo, 24, L"%+.0fdB", ec->y_min);
    swprintf(ex_lo, 24, L"%.0f Hz", ec->x_min);
    if (ec->x_max >= 1000.0f) swprintf(ex_hi, 24, L"%.1f kHz", ec->x_max * 0.001f);
    else                      swprintf(ex_hi, 24, L"%.0f Hz", ec->x_max);

    GdiFlush();
    rata_draw_text(s->hdc, bx->ymax, ey_hi, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, bx->ymin, ey_lo, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, bx->xmin, ex_lo, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, bx->xmax, ex_hi, th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    if (ec->y_min < 0.0f && ec->y_max > 0.0f) {
        int zy = eq_y_to_py(pr, ec, 0.0f);
        if (zy > pr.top + 20 && zy < pr.bottom - 20) {
            rata_draw_text(s->hdc, (RECT){ gx, zy - 9, gx + 44, zy + 9 }, L"0 dB", th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
        }
    }
    rata_draw_text(s->hdc, (RECT){ gx, pr.bottom + 24, gx + gw, pr.bottom + 40 },
                   L"Click: add/drag  \u00B7  Dbl-click: 0dB  \u00B7  Right-click: del", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    GdiFlush();
    return render_insp_mix_row(ws, th, px, pw, pr.bottom + 45, ec->enabled, ec->mix, &bx->mix_slider, &bx->mix_val, mpt);
}

static int render_insp_mix_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                               bool active, float mix, RECT* out_slider, RECT* out_val, POINT mpt) {
    RataSurface* s = &ws->surf;
    float m = mix;
    if (m < 0.0f) m = 0.0f;
    if (m > 1.0f) m = 1.0f;
    *out_slider = (RECT){ px + 70, y + 5, px + pw - 74, y + 17 };
    *out_val    = (RECT){ px + pw - 68, y + 1, px + pw - 14, y + 21 };

    rata_fill_round_rect(s, *out_val, 4.0f, th->bg_chrome,
                         PtInRect(out_val, mpt) ? th->accent : th->border, 0.75f);
    draw_insp_slider(ws, th, *out_slider, m * 100.0f, 0.0f, 100.0f,
                     active ? th->accent_hi : th->text_muted);

    wchar_t mbuf[16];
    swprintf(mbuf, 16, L"%.0f%%", m * 100.0f);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 1, px + 66, y + 21 }, L"Dry/Wet", th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, *out_val, mbuf, active ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    return y + 22;
}

static int draw_at_piano(RataWinState* ws, const RataTheme* th, const RataNode* nd,
                         int px, int pw, int y, int now, POINT mpt) {
    RataSurface* s = &ws->surf;
    int gx = px + 12;
    int gw = pw - 26;
    int gh = 32;
    ws->ih.r_insp_at_piano = (RECT){ gx, y, gx + gw, y + gh };

    static const bool kIsSharp[12] = {
        false, true, false, true, false, false, true, false, true, false, true, false
    };
    static const wchar_t* kNames[12] = {
        L"C", L"C#", L"D", L"D#", L"E", L"F", L"F#", L"G", L"G#", L"A", L"A#", L"B"
    };

    uint16_t sc_mask = (nd->at_mode == RATA_AT_SCALE) ? rata_notesrc_scale_mask(nd->at_scale) : 0x0FFFu;
    uint16_t u_mask  = (nd->at_note_mask & 0x0FFFu);
    if (u_mask == 0u) u_mask = 0x0FFFu;

    for (int pc = 0; pc < 12; ++pc) {
        int x0 = gx + (pc * gw) / 12;
        int x1 = gx + ((pc + 1) * gw) / 12 - 2;
        if (x1 <= x0 + 6) x1 = x0 + 6;
        RECT kr = { x0, y, x1, y + gh };
        ws->ih.r_insp_at_piano_key[pc] = kr;

        bool in_scale = true;
        if (nd->at_mode == RATA_AT_SCALE) {
            int deg = ((pc - nd->at_key) % 12 + 12) % 12;
            in_scale = ((sc_mask & (1u << deg)) != 0u);
        }
        bool enabled = in_scale && ((u_mask & (1u << pc)) != 0u);
        bool sharp   = kIsSharp[pc];
        bool hov     = in_scale && PtInRect(&kr, mpt);

        COLORREF fill, bdr;
        if (!in_scale) {
            fill = sharp ? th->bg_chrome : th->bg_canvas;
            bdr  = th->border;
        } else if (enabled) {
            if (sharp) {
                fill = nd->fx.on ? (hov ? th->accent : th->bg_input) : (hov ? th->bg_hover : th->bg_chrome);
            } else {
                fill = nd->fx.on ? (hov ? th->accent_hi : th->accent_soft) : (hov ? th->bg_hover : th->bg_surface);
            }
            bdr = nd->fx.on ? th->accent : th->border_strong;
        } else {
            fill = sharp ? th->bg_chrome : th->bg_canvas;
            bdr  = hov ? th->accent : th->border;
        }
        rata_fill_round_rect(s, kr, 3.0f, fill, bdr, enabled && nd->fx.on ? 1.0f : 0.7f);
    }

    GdiFlush();
    for (int pc = 0; pc < 12; ++pc) {
        bool in_scale = true;
        if (nd->at_mode == RATA_AT_SCALE) {
            int deg = ((pc - nd->at_key) % 12 + 12) % 12;
            in_scale = ((sc_mask & (1u << deg)) != 0u);
        }
        if (!in_scale) continue;
        bool enabled = ((u_mask & (1u << pc)) != 0u);
        bool hov = PtInRect(&ws->ih.r_insp_at_piano_key[pc], mpt);
        COLORREF tcol = enabled
            ? (nd->fx.on ? ((hov && kIsSharp[pc]) ? th->accent_text : th->accent_hi) : th->text_soft)
            : th->text_muted;
        rata_draw_text(s->hdc, ws->ih.r_insp_at_piano_key[pc], kNames[pc], tcol, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
    GdiFlush();
    if (now >= 0) {                              /* the one that sounds */
        RECT k = ws->ih.r_insp_at_piano_key[now % 12];
        rata_fill_rect(s, (RECT){ k.left + 4, k.bottom - 4, k.right - 4, k.bottom - 2 }, th->accent_hi, 1.0f);
    }
    return y + gh;
}

static void draw_minimap_dot_grid(RataSurface* s, RECT mm, const RataTheme* th) {
    for (int gy = mm.top + 8; gy < mm.bottom - 4; gy += 12) {
        for (int gx = mm.left + 8; gx < mm.right - 4; gx += 12) {
            rata_draw_circle_aa(s, (float)gx, (float)gy, 1.0f, th->dot_minor, 0.78f);
        }
    }
}

static void draw_preview_widget(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                                bool recording, uint32_t out_w, uint32_t out_h) {
    RataSurface* s = &ws->surf;
    int pv_w = pw - 26;
    int pv_h = 176;
    RECT pv_box = { px + 12, y, px + 12 + pv_w, y + pv_h };
    rata_fill_round_rect(s, pv_box, 6.0f, th->bg_canvas, recording ? RGB(244, 63, 94) : th->border_strong, 0.9f);
    RECT pv_inner = { pv_box.left + 2, pv_box.top + 2, pv_box.right - 2, pv_box.bottom - 2 };
    uint32_t draw_pw = 0, draw_ph = 0;
    GdiFlush();
    int pv_stride = 0;
    RECT pv_at = { 0, 0, pv_inner.right - pv_inner.left, pv_inner.bottom - pv_inner.top };
    uint32_t* pv_px = rata_surface_pixels(s, pv_inner, &pv_stride);
    if (pv_px && rata_screen_preview_blit(pv_px, pv_stride, pv_at.bottom, pv_at, th->bg_canvas, &draw_pw, &draw_ph)) {
        rata_surface_pixels_draw(s, pv_inner);
    } else {
        rata_draw_text(s->hdc, pv_inner, L"Capturing live preview...", th->text_muted, ws->f_sm, DT_CENTER | DT_VCENTER);
    }
    RECT pv_pill = { pv_inner.left + 6, pv_inner.top + 6, pv_inner.left + 132, pv_inner.top + 22 };
    rata_fill_round_rect(s, pv_pill, 4.0f,
                         recording ? RGB(220, 38, 38) : th->bg_chrome,
                         recording ? RGB(220, 38, 38) : th->border, 0.85f);
    GdiFlush();
    wchar_t pv_tag[40];
    if (recording) swprintf(pv_tag, 40, L"\x25CF REC \u00B7 %ux%u", (unsigned)out_w, (unsigned)out_h);
    else           swprintf(pv_tag, 40, L"\x25CF LIVE \u00B7 %ux%u", (unsigned)out_w, (unsigned)out_h);
    rata_draw_text(s->hdc, pv_pill, pv_tag, recording ? RGB(255, 255, 255) : th->accent_hi, ws->f_sm, DT_CENTER | DT_VCENTER);

    /* A camera in this preview cannot be opened: say why instead of showing black. */
    long cam_hr = rata_screen_get_cam_error();
    if (cam_hr != 0) {
        wchar_t msg[200];
        if ((unsigned long)cam_hr == 0x80070490ul && rata_screen_running_from_virtual_drive()) {
            swprintf(msg, 200, L"Camera blocked by Windows: RATA is running from Google Drive. "
                               L"Run rata.exe from a local folder (e.g. C:\\) to use cameras.");
        } else {
            swprintf(msg, 200, L"Camera unavailable (0x%08lX) \u00B7 retrying...", (unsigned long)cam_hr);
        }
        RECT ban = { pv_inner.left + 6, pv_inner.bottom - 46, pv_inner.right - 6, pv_inner.bottom - 6 };
        rata_fill_round_rect(s, ban, 4.0f, RGB(60, 16, 24), th->danger, 0.92f);
        GdiFlush();
        RECT tr = { ban.left + 8, ban.top + 2, ban.right - 8, ban.bottom - 2 };
        rata_draw_text(s->hdc, tr, msg, RGB(255, 220, 225), ws->f_sm, DT_CENTER | DT_VCENTER | DT_WORDBREAK);
    }
}

static int draw_scr_slider_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y,
                               const wchar_t* label, float val, float vmin, float vmax,
                               const wchar_t* val_txt, bool active,
                               RECT* out_slider, RECT* out_val, POINT mpt) {
    RataSurface* s = &ws->surf;
    *out_slider = (RECT){ px + 58, y + 5, px + pw - 78, y + 17 };
    *out_val    = (RECT){ px + pw - 72, y + 1, px + pw - 14, y + 21 };
    rata_fill_round_rect(s, *out_val, 4.0f, th->bg_chrome,
                         PtInRect(out_val, mpt) ? th->accent : th->border, 0.75f);
    draw_insp_slider(ws, th, *out_slider, val, vmin, vmax,
                     active ? th->accent_hi : th->text_muted);
    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ px + 12, y + 1, px + 56, y + 21 }, label, th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, *out_val, val_txt, active ? th->accent_hi : th->text_soft, ws->f_sm, DT_CENTER | DT_VCENTER);
    return y + 24;
}

static void fx_dial_pt(float cx, float cy, float r, float a_deg, float* x, float* y);
static void fx_arc(RataSurface* s, float cx, float cy, float r, float a0, float a1, float thick, COLORREF col, float alpha);

/* Screen rotation dial: the absolute angle under the mouse, drawn to the 45 degree marks
   within 2 degrees; Shift steps by 15 degrees */
static void scr_rot_drag(RataWinState* ws, int sni, POINT pt) {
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

static int  render_fx_inspector(RataWinState* ws, const RataTheme* th, const RataNode* nd, int px, int pw, int y, POINT mpt);
static void insp_hint(RataWinState* ws, const RataTheme* th, int px, int pw, int y, const wchar_t* txt, COLORREF col);
static void draw_insp_box(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* lbl, bool on, POINT mpt);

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

/* Video Processor: preview of its output and the controls of its type */
static int render_fx_inspector(RataWinState* ws, const RataTheme* th, const RataNode* nd,
                               int px, int pw, int y, POINT mpt);

static void draw_insp_box(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* lbl, bool on, POINT mpt);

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


static void draw_insp_box(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* lbl, bool on, POINT mpt);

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

static void draw_insp_sep(RataSurface* s, const RataTheme* th, int px, int pw, int y) {
    rata_fill_rect(s, (RECT){ px + 10, y, px + pw - 14, y + 1 }, th->border_strong, 0.72f);
}

/* Dropdown-style box: fills, hover border and centered label */
static void draw_insp_box(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* lbl, bool on, POINT mpt) {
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
static void fx_arc(RataSurface* s, float cx, float cy, float r, float a0, float a1, float thick, COLORREF col, float alpha);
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

static void fx_dial_pt(float cx, float cy, float r, float a_deg, float* x, float* y) {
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

static void fx_arc(RataSurface* s, float cx, float cy, float r, float a0, float a1, float thick, COLORREF col, float alpha) {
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
static bool key_down(int vk) { return (GetKeyState(vk) & 0x8000) != 0; }

static void vdrag_begin(RataWinState* ws, float x, float y) {
    ws->vd_x  = ws->vd_x0 = x;
    ws->vd_y  = ws->vd_y0 = y;
    ws->vd_px = ws->mouse_x;
    ws->vd_py = ws->mouse_y;
    ws->vd_fine = false;
}

static void vdrag_move(RataWinState* ws, int x, int y) {
    float k = 1.0f;
    if (key_down(VK_SHIFT)) { k = 0.1f; ws->vd_fine = true; }
    ws->vd_x += (float)(x - ws->vd_px) * k;
    ws->vd_y += (float)(y - ws->vd_py) * k;
    ws->vd_px = x;
    ws->vd_py = y;
}

/* After fine movement the pointer is no longer over the handle: it must not run away past the ends */
static void vdrag_keep_in(RataWinState* ws, RECT r) {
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
static bool dyn_is_graph_node(const RataNode* nd) {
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

static void dyn_graph_drag(RataWinState* ws, RataNode* nd, bool start) {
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
static void rvb_room_drag(RataWinState* ws, RataNode* nd, bool start) {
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

static bool notes_lbutton(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, POINT pt) {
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

static bool notes_dblclk(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt) {
    if      (PtInRect(&ws->ih.r_insp_at_trig_slider, pt)) nd->at_midi_trig_db = -40.0f;
    else if (PtInRect(&ws->ih.r_insp_at_wait_slider, pt)) nd->at_midi_wait_s = 1.0f;
    else return false;
    rata_audio_sync(ws->audio);
    rata_config_save(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

static int render_fx_inspector(RataWinState* ws, const RataTheme* th, const RataNode* nd,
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
static void fx_set_curve_bound(RataEqCurve* c, int kind, int which, float v) {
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
static void fx_set_curve_point(RataEqCurve* c, int kind, int k, bool is_y, float v) {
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
static void fx_notify(RataWinState* ws, int ni) {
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
static void fx_set_checked(RataFxSettings* fx, const RataFxDef* def, int i, float v) {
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
static bool fx_wheel_at(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt, float notches, bool fine) {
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
static bool eq_band_wheel(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt, float notches, bool fine) {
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

static void fx_open_value(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, int i, int which) {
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
static bool analyzer_lbutton(HWND hwnd, RataWinState* ws, RECT vp, int node, int x, int y) {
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
static bool fx_insp_lbutton(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, POINT pt) {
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
static void fx_insp_drag_slider(RataWinState* ws, RataNode* nd) {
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
static void fx_insp_drag_point(RataWinState* ws, RataNode* nd) {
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
static bool fx_insp_dblclk(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt) {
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
static bool fx_insp_rbutton(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt) {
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
static void modal_tab(HWND hwnd, RataWinState* ws, int dir) {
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
static void modal_nudge(RataWinState* ws, int dir) {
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
static void modal_leave_inline(HWND hwnd, RataWinState* ws) {
    if (ws->modal_mode != MODAL_DSP_VAL || !ws->modal_inline) return;
    ws->modal_te.mouse_sel = false;
    commit_modal(hwnd, ws);
    ws->modal_mode = MODAL_NONE;
    rata_undo_poll(&ws->undo, ws->app, false, GetTickCount(), true);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Tuner: the A4 it measures from. Dragged sideways (4 pixels a Hz, Shift a tenth), wheel, typed. */
static float g_tuner_ref0;
static void tuner_ref_set(RataWinState* ws, RataNode* nd, float hz) {
    nd->tuner_ref = clampf_ui(hz, 390.0f, 494.0f);
    rata_audio_sync(ws->audio);
    rata_config_save(ws->app);
}
static void tuner_ref_drag(RataWinState* ws, RataNode* nd) {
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

static bool fx_over_number(const RataWinState* ws, POINT pt) {
    int sni = get_active_insp_node(ws);
    if (sni < 0 || ws->menu.open || !PtInRect(&ws->r_insp_content, pt)) return false;
    if (PtInRect(&ws->ih.r_insp_tuner_ref, pt)) return true;
    if (!rata_node_fx_def(&ws->app->nodes[sni])) return false;
    for (int i = 0; i < RATA_FX_MAX_PARAMS; ++i) if (PtInRect(&ws->ih.fx_val[i], pt)) return true;
    return false;
}

static int render_audio_proc_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd,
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

static uint32_t s_clip_seen[RATA_MAX_NODES][2];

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

static void render_node_inspector(RataWinState* ws, const RataTheme* th) {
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

static void render_statusbar(RataWinState* ws, const RataTheme* th) {
    RataSurface* s = &ws->surf;
    RataViewConfig* cfg = &ws->app->cfg;
    POINT mpt = { ws->mouse_x, ws->mouse_y };

    int top = ws->h - RATA_SB_H;
    RECT sb = { 0, top, ws->w, ws->h };
    rata_fill_rect(s, sb, th->bg_chrome, 1.0f);
    rata_fill_rect(s, (RECT){ 0, top, ws->w, top + 1 }, th->border, 0.9f);

    ws->r_sb_zoom  = (RECT){ ws->w - 74,  top + 3, ws->w - 10, top + RATA_SB_H - 3 };
    ws->r_sb_theme = (RECT){ ws->w - 154, top + 3, ws->w - 82, top + RATA_SB_H - 3 };

    bool hz = PtInRect(&ws->r_sb_zoom,  mpt);
    bool ht = PtInRect(&ws->r_sb_theme, mpt);
    if (hz) rata_fill_round_rect(s, ws->r_sb_zoom,  4.0f, th->accent_soft, th->accent, 0.4f);
    if (ht) rata_fill_round_rect(s, ws->r_sb_theme, 4.0f, th->bg_hover,    th->border, 0.5f);

    const wchar_t* ttxt = (cfg->theme == RATA_THEME_DARK) ? L"Dark" : L"Light";
    int ttxt_w = measure_text_w(s->hdc, ws->f_sm, ttxt);
    int icon_w = 12, gap = 5;
    int content_w = icon_w + gap + ttxt_w;
    int start_x = (ws->r_sb_theme.left + ws->r_sb_theme.right - content_w) / 2;

    rata_draw_svg_icon(s, (cfg->theme == RATA_THEME_DARK) ? RATA_ICON_MOON : RATA_ICON_SUN,
                       (RECT){ start_x, ws->r_sb_theme.top, start_x + icon_w, ws->r_sb_theme.bottom },
                       12.0f, ht ? th->accent_hi : th->text_muted, 1.0f);

    GdiFlush();

    wchar_t left_msg[140];
    if (ws->toast[0] && GetTickCount() < ws->toast_until) {
        wcsncpy(left_msg, ws->toast, 139);
        left_msg[139] = L'\0';
    } else {
        swprintf(left_msg, 140, L"Drag: pan map  \u00B7  Ctrl+Drag: select  \u00B7  Pin-drag: wire  \u00B7  Wheel: zoom  \u00B7  %u In / %u Out",
                 (unsigned)ws->app->devs.num_inputs, (unsigned)ws->app->devs.num_outputs);
    }

    RECT vp = get_canvas_vp(ws);
    float wx = 0.0f, wy = 0.0f;
    if (PtInRect(&vp, mpt)) {
        rata_canvas_screen_to_world(cfg, vp, (float)mpt.x, (float)mpt.y, &wx, &wy);
    } else {
        wx = cfg->pan_x;
        wy = cfg->pan_y;
    }

    wchar_t coords[64];
    swprintf(coords, 64, L"X %+.0f  Y %+.0f", wx, wy);
    wchar_t ztxt[24];
    swprintf(ztxt, 24, L"%d%%", (int)roundf(cfg->zoom * 100.0f));

    rata_draw_text(s->hdc, (RECT){ 12, top, ws->w - 300, ws->h }, left_msg,
                   (ws->toast[0] && GetTickCount() < ws->toast_until) ? th->accent_hi : th->text_muted,
                   ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ ws->w - 284, top, ws->w - 162, ws->h }, coords,
                   th->text_muted, ws->f_sm, DT_RIGHT | DT_VCENTER);
    rata_draw_text(s->hdc, (RECT){ start_x + icon_w + gap, ws->r_sb_theme.top, ws->r_sb_theme.right, ws->r_sb_theme.bottom },
                   ttxt, ht ? th->text : th->text_muted, ws->f_sm, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_sb_zoom, ztxt, th->accent_hi, ws->f_bold, DT_CENTER | DT_VCENTER);
    GdiFlush();
}

/* Where the number being typed stands in the inspector; false: it is not on screen (a dialog then) */
static bool modal_inline_rect(const RataWinState* ws, RECT* out) {
    if (ws->modal_mode != MODAL_DSP_VAL || ws->modal_node_idx != get_active_insp_node(ws)) return false;
    int id = ws->modal_param_id, i = id & 0xFF, hi = (id >> 8) & 0xFF;
    RECT r = { 0, 0, 0, 0 };
    if (id >= FX_MODAL_CURVE) {
        if (hi >= RATA_FX_MAX_CURVES || i > 5) return false;
        const RataEqUiBoxes* b = &ws->ih.fx_cv[hi];
        const RECT* bb[6] = { &b->ymax, &b->ymin, &b->xmin, &b->xmax, &b->pt_x, &b->pt_y };
        r = *bb[i];
    } else if (id >= FX_MODAL_PARAM) {
        if (i >= RATA_FX_MAX_PARAMS) return false;
        r = (hi == 0) ? ws->ih.fx_val[i] : (hi == 1) ? ws->ih.fx_min[i] : ws->ih.fx_max[i];
    } else if (ws->modal_ih >= 0) {
        r = ((const RECT*)&ws->ih)[ws->modal_ih];
    }
    if (IsRectEmpty(&r) || r.top < ws->r_insp_content.top || r.bottom > ws->r_insp_content.bottom) return false;
    int grow = 96 - (r.right - r.left);
    if (grow > 0) { r.left -= grow / 2; r.right += grow - grow / 2; }
    int l = ws->r_insp_panel.left + 6, rr = ws->r_insp_panel.right - 8;
    if (r.left < l)   OffsetRect(&r, l - r.left, 0);
    if (r.right > rr) OffsetRect(&r, rr - r.right, 0);
    InflateRect(&r, 0, 1);
    *out = r;
    return true;
}

static void render_modal_inline(RataWinState* ws, const RataTheme* th, RECT r) {
    ws->modal_inline  = true;
    ws->r_modal_box   = r;
    ws->r_modal_input = r;
    SetRectEmpty(&ws->r_modal_ok);
    SetRectEmpty(&ws->r_modal_cancel);
    rata_fill_round_rect(&ws->surf, r, 4.0f, th->bg_input, th->accent, 1.0f);
    char unit[24];
    wchar_t suffix[32];
    modal_unit(ws, unit, sizeof(unit));
    swprintf(suffix, 32, (unit[0] && unit[0] != '\xC2' && unit[0] != ':') ? L" %ls" : L"%ls", wtxt(unit));
    RataTeStyle ts = { 0 };
    ts.font      = ws->f_sm;
    ts.text      = th->text;
    ts.sel_bg    = th->accent;
    ts.sel_alpha = 0.38f;
    ts.caret     = th->accent_hi;
    ts.center    = true;
    ts.focused   = true;
    ts.suffix    = suffix;
    rata_te_draw_line(&ws->modal_te, &ws->surf, r, &ts);
}

static void render_modal(RataWinState* ws, const RataTheme* th) {
    if (ws->modal_mode == MODAL_NONE) return;
    if (ws->modal_mode == MODAL_NOTE) { render_note_editor(ws, th); return; }
    RECT ir;
    if (modal_inline_rect(ws, &ir)) { render_modal_inline(ws, th, ir); return; }
    ws->modal_inline = false;
    RataSurface* s = &ws->surf;
    POINT mpt = { ws->mouse_x, ws->mouse_y };
    float sh_alpha = (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.50f : 0.22f;

    rata_fill_rect(s, (RECT){ 0, RATA_TB_H, ws->w, ws->h - RATA_SB_H }, RGB(0, 0, 0),
                   (ws->app->cfg.theme == RATA_THEME_DARK) ? 0.45f : 0.25f);

    bool ask = ws->modal_mode == MODAL_CONFIRM_CLOSE;
    int mw = (modal_is_wide(ws) || ask) ? 460 : 296, mh = 142;
    int mx = (ws->w - mw) / 2;
    int my = (ws->h - mh) / 2;
    ws->r_modal_box    = (RECT){ mx, my, mx + mw, my + mh };
    ws->r_modal_input  = (RECT){ mx + 18, my + 48, mx + mw - 18, my + 82 };
    ws->r_modal_cancel = (RECT){ mx + 18, my + 96, mx + 142, my + 124 };
    ws->r_modal_ok     = (RECT){ mx + 154, my + 96, mx + mw - 18, my + 124 };

    rata_draw_soft_shadow(s, ws->r_modal_box, 10.0f, 18.0f, 6.0f, sh_alpha);
    rata_fill_round_rect(s, ws->r_modal_box,   10.0f, th->bg_surface, th->border, 0.95f);
    if (!ask) rata_fill_round_rect(s, ws->r_modal_input,  6.0f, th->bg_input,   th->accent, 0.90f);

    bool hc = PtInRect(&ws->r_modal_cancel, mpt);
    bool ho = PtInRect(&ws->r_modal_ok,     mpt);
    rata_fill_round_rect(s, ws->r_modal_cancel, 6.0f, hc ? th->bg_hover : th->bg_chrome, th->border, 0.8f);
    rata_fill_round_rect(s, ws->r_modal_ok,     6.0f, ho ? th->accent_hi : th->accent, th->accent, 0.0f);

    wchar_t wtitle[72] = L"Scale map (20% \u2013 200%)";
    const wchar_t* title = wtitle;
    const wchar_t* ok_lbl = L"Apply";
    if (ws->modal_mode == MODAL_NEW_BUS) {
        title  = L"New ASIO Bus";
        ok_lbl = L"Create";
    } else if (ws->modal_mode == MODAL_RENAME_BUS) {
        title  = L"Rename ASIO Bus";
        ok_lbl = L"Save";
    } else if (ws->modal_mode == MODAL_NEW_LAYOUT) {
        title  = L"New Video Layout";
        ok_lbl = L"Create";
    } else if (ws->modal_mode == MODAL_RENAME_LAYOUT) {
        title  = L"Rename Video Layout";
        ok_lbl = L"Save";
    } else if (ws->modal_mode == MODAL_BG_OPACITY) {
        title  = L"Background Opacity (0% \u2013 100%)";
        ok_lbl = L"Apply";
    } else if (ws->modal_mode == MODAL_PRESET_NAME) {
        title  = L"New Preset";
        ok_lbl = L"Save";
    } else if (ws->modal_mode == MODAL_PRESET_RENAME) {
        title  = L"Rename Preset";
        ok_lbl = L"Rename";
    } else if (ws->modal_mode == MODAL_SHARE_NAME) {
        title  = L"Name of the Workspace";
        ok_lbl = L"Next";
    } else if (ws->modal_mode == MODAL_SHARE_USER) {
        title  = L"Your Name, for the Others";
        ok_lbl = ws->modal_bus_idx == 0 || ws->join.locked ? L"Next" : L"Join";
    } else if (ws->modal_mode == MODAL_SHARE_PASS) {
        title  = ws->modal_bus_idx == 0 ? L"Password (empty: anyone in the network)" : L"Password of the Workspace";
        ok_lbl = ws->modal_bus_idx == 0 ? L"Share" : L"Join";
    } else if (ws->modal_mode == MODAL_RENAME_NODE) {
        title  = L"Rename Node";
        ok_lbl = L"Rename";
    } else if (ws->modal_mode == MODAL_RENAME_VARIANT) {
        title  = L"Rename Variant";
        ok_lbl = L"Rename";
    } else if (ws->modal_mode == MODAL_RENAME_POSITION) {
        title  = L"Rename Position (empty: its number)";
        ok_lbl = L"Rename";
    } else if (ws->modal_mode == MODAL_DSP_VAL || ws->modal_mode == MODAL_EXPORT_NAME || modal_is_wide(ws)) {
        MultiByteToWideChar(CP_UTF8, 0, ws->modal_title, -1, wtitle, 70);
        ok_lbl = (ws->modal_mode == MODAL_DSP_VAL) ? L"Apply" : L"Save";
    } else if (ask) {
        title  = L"RATA is recording or live";
        ok_lbl = L"Stop and close";
    }

    static wchar_t masked[256];
    bool secret = ws->modal_te.secret;
    if (secret) {
        int n = rata_te_len(&ws->modal_te);   /* masked: the key is never shown */
        for (int i = 0; i < n && i < 255; ++i) masked[i] = L'\x2022';
        masked[n < 255 ? n : 255] = L'\0';
    }

    GdiFlush();
    rata_draw_text(s->hdc, (RECT){ mx + 18, my + 14, mx + mw - 18, my + 38 }, title, th->text, ws->f_bold, DT_LEFT | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_cancel, L"Cancel", th->text_soft, ws->f_reg, DT_CENTER | DT_VCENTER);
    rata_draw_text(s->hdc, ws->r_modal_ok,     ok_lbl,    th->accent_text, ws->f_bold, DT_CENTER | DT_VCENTER);
    if (ask) {
        SetRectEmpty(&ws->r_modal_input);
        rata_draw_text(s->hdc, (RECT){ mx + 18, my + 48, mx + mw - 18, my + 82 },
                       L"Closing ends the stream and finishes the files being recorded.", th->text_soft, ws->f_reg, DT_LEFT | DT_VCENTER);
        return;
    }

    RataTeStyle ts = { 0 };
    ts.font      = ws->f_bold;
    ts.text      = th->text;
    ts.sel_bg    = th->accent;
    ts.sel_alpha = 0.38f;
    ts.caret     = th->accent_hi;
    ts.center    = true;
    ts.focused   = true;
    ts.shown     = secret ? masked : NULL;
    ts.suffix    = (ws->modal_mode == MODAL_ZOOM || ws->modal_mode == MODAL_BG_OPACITY) ? L"%" : NULL;
    rata_te_draw_line(&ws->modal_te, s, ws->r_modal_input, &ts);
}

/* Save / restore the picture behind the inspector panel (see paint_anim): slot 0 of the surface. */
static void insp_bg_save(RataWinState* ws) {
    int px = ws->w - insp_width(ws);
    ws->insp_bg_valid = px >= 0 && rata_surface_keep(&ws->surf, 0, (RECT){ px, RATA_TB_H, ws->w, ws->h - RATA_SB_H });
}
static void insp_bg_load(RataWinState* ws) {
    if (ws->insp_bg_valid) rata_surface_restore(&ws->surf, 0);
}
/* The library panel occupies the left strip; it never changes while only animation is driving
   repaints, so it is saved once (slot 1) and copied back instead of being redrawn. */
static void lib_cache_store(RataWinState* ws) {
    ws->lib_cache_valid = rata_surface_keep(&ws->surf, 1, (RECT){ 0, RATA_TB_H, RATA_LEFT_W, ws->h - RATA_SB_H });
}
static void lib_cache_blit(RataWinState* ws) {
    if (ws->lib_cache_valid) rata_surface_restore(&ws->surf, 1);
}

/* Only the inspector changed. A repaint of the whole window already asked for stays one. */
static void repaint_insp(HWND hwnd, RataWinState* ws) {
    if (ws->anim_was || !GetUpdateRect(hwnd, NULL, FALSE)) ws->paint_anim = true;
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The analyzers in view, on the map shown and on the main one behind an open variant, go to the present */
static void analyzers_frame(RataWinState* ws, RECT base, RECT vp, const RataTheme* th) {
    RataAppState* st = ws->app;
    bool shown[RATA_MAX_NODES];
    ws->an_live = ws->an_pics = false;
    for (int i = 0; i < rata_top.nodes; ++i) shown[i] = rata_canvas_an_visible(st, vp, i);
    if (st->map_scope) {
        float z = st->cfg.zoom, px = st->cfg.pan_x, py = st->cfg.pan_y;
        st->cfg.zoom = st->main_zoom; st->cfg.pan_x = st->main_pan_x; st->cfg.pan_y = st->main_pan_y;
        rata_canvas_set_scope(0);
        for (int i = 0; i < rata_top.nodes; ++i) shown[i] |= rata_canvas_an_visible(st, base, i);
        rata_canvas_set_scope(st->map_scope);
        st->cfg.zoom = z; st->cfg.pan_x = px; st->cfg.pan_y = py;
    }
    for (int i = 0; i < rata_top.nodes; ++i) if (shown[i]) *(st->nodes[i].kind == RATA_NODE_VIDEO_PROC ? &ws->an_pics : &ws->an_live) = true;
    rata_analyzer_frame(st, ws->audio, shown);
    if (!ws->an_settle) return;
    ws->an_settle = false;
    RataSurface* s = &ws->surf;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used || shown[i] || nd->kind != RATA_NODE_AUDIO_PROC || !rata_node_is_analyzer(nd)) continue;
        rata_surface_set_clip(s, (RECT){ 0, 0, 0, 0 });
        rata_analyzer_draw(s, th, ws->f_sm, ws->f_title, ws->audio, nd, i, rata_canvas_an_box(nd), (POINT){ -10000, -10000 });
        rata_surface_clear_clip(s);
    }
}

/* The whole window on ws->surf, or only the inspector (insp_only, when nothing else can have changed:
   then it returns true). from_timer: the library may be taken from its copy. */
static bool draw_frame(HWND hwnd, RataWinState* ws, bool insp_only, bool from_timer) {
    RataTheme th = rata_get_theme(ws->app->cfg.theme);
    RataAppState* st = ws->app;
    variant_panel_layout(ws);
    RECT base = get_base_vp(ws);
    RECT vp = get_canvas_vp(ws);

    /* Animation-only frame: the map and library are unchanged, so skip re-rendering them and
       keep what the surface already holds; only the inspector (a meter / graph) is redrawn. */
    int anim_node = get_active_insp_node(ws);
    bool anim = insp_only && !st->map_scope && ws->insp_bg_valid && anim_node >= 0 && ws->w >= 500 &&
                !ws->menu.open && (ws->modal_mode == MODAL_NONE || (ws->modal_mode == MODAL_DSP_VAL && ws->modal_inline));

    RataCanvasOverlay ov;
    memset(&ov, 0, sizeof(ov));
    ov.sel_nodes      = ws->sel_nodes;
    ov.sel_wires      = ws->sel_wires;
    ov.hov_wire       = ws->hov_wire;
    ov.hov_pin_node   = ws->hov_pin_node;
    ov.hov_pin_in     = ws->hov_pin_in;
    ov.hov_pin_idx    = ws->hov_pin_idx;
    ov.wiring         = ws->wiring;
    ov.wire_src_node  = ws->wire_src_node;
    ov.wire_src_is_in = ws->wire_src_is_in;
    ov.wire_src_pin   = ws->wire_src_pin;
    ov.mouse_x        = ws->mouse_x;
    ov.mouse_y        = ws->mouse_y;
    ov.marquee        = ws->marquee;
    ov.marq_rc        = norm_rect(ws->marq_x0, ws->marq_y0, ws->marq_x1, ws->marq_y1);
    ov.sel_pwires     = ws->sel_pwires;
    ov.hov_pwire      = ws->hov_pwire;
    ov.hov_tab_node   = ws->hov_tab_node;
    ov.hov_tab        = ws->hov_tab;
    ov.audio          = ws->audio;
    ov.f_big          = ws->f_title;
    ov.hov_an         = ws->dragging_nodes || ws->wiring || ws->menu.open ? -1 : ws->hov_an;
    RataCanvasOverlay ov_main;   /* the main map behind an open variant: no selection, no hover */
    memset(&ov_main, 0, sizeof(ov_main));
    ov_main.hov_wire = ov_main.hov_pin_node = ov_main.hov_pwire = ov_main.hov_tab_node = ov_main.hov_an = -1;
    ov_main.audio = ov.audio;
    ov_main.f_big = ov.f_big;
        ov_main.sel_pwires = NULL;
    if (ws->bg_src_px) {
        int vw = base.right - base.left, vh = base.bottom - base.top;
        int k = ws->surf.scale > 1 ? ws->surf.scale : 1;
        ensure_bg_cover_cache(ws, vw * k, vh * k);
        ov.bg_px = ws->bg_scaled_px ? ws->bg_scaled_px : ws->bg_src_px;
        ov.bg_w  = ws->bg_scaled_px ? ws->bg_scaled_w  : ws->bg_src_w;
        ov.bg_h  = ws->bg_scaled_px ? ws->bg_scaled_h  : ws->bg_src_h;
        ov.bg_ver = ws->bg_ver;
        ov_main.bg_px = ov.bg_px; ov_main.bg_w = ov.bg_w; ov_main.bg_h = ov.bg_h; ov_main.bg_ver = ov.bg_ver;
        if (st->map_scope) ov.bg_px = NULL;   /* the picture covers the whole map area */
    }
    analyzers_frame(ws, base, vp, &th);

    RataNotesUi* nu = &ws->notes_ui;
    rata_notes_begin_frame(nu);
    nu->mouse     = (POINT){ ws->mouse_x, ws->mouse_y };
    nu->sel_notes = ws->sel_notes;
    nu->f_sm      = ws->f_sm;
    nu->f_bold    = ws->f_bold;
    nu->f_note       = ws->f_note;
    nu->f_note_title = ws->f_note_title;
    nu->f_note_link  = ws->f_note_link;
    ov.notes      = nu;

    int an = get_active_insp_node(ws);
    if (!anim) {
        if (st->map_scope) {
            /* The main map as it waits behind (its view, its scope), dimmed; then the inside in
               the panel. Only the inside's notes answer the mouse. */
            float z = st->cfg.zoom, px = st->cfg.pan_x, py = st->cfg.pan_y;
            st->cfg.zoom = st->main_zoom; st->cfg.pan_x = st->main_pan_x; st->cfg.pan_y = st->main_pan_y;
            rata_canvas_set_scope(0);
            int open_node = nu->open_node;
            nu->open_node = -1;
            ov_main.notes = nu;
            rata_canvas_render(&ws->surf, base, st, &th, &ov_main, ws->f_bold, ws->f_sm);
            nu->open_node = open_node;
            rata_canvas_set_scope(st->map_scope);
            st->cfg.zoom = z; st->cfg.pan_x = px; st->cfg.pan_y = py;
            rata_notes_begin_frame(nu);
            rata_varpanel_render_back(&ws->surf, &ws->vpanel, base, &th);
            rata_surface_set_clip(&ws->surf, vp);
            rata_canvas_render(&ws->surf, vp, st, &th, &ov, ws->f_bold, ws->f_sm);
            rata_surface_clear_clip(&ws->surf);
            int cap = (ws->vhk_cap >= 0 && ws->vhk_cap / RATA_VARIANT_MAX_POS == (int)st->map_scope - 1) ? ws->vhk_cap % RATA_VARIANT_MAX_POS : -1;
            rata_varpanel_render_chrome(&ws->surf, &ws->vpanel, &st->variants[st->map_scope - 1], &th,
                                        ws->f_bold, ws->f_sm, ws->f_reg, ws->vp_hov, cap);
        } else {
            rata_canvas_render(&ws->surf, vp, st, &th, &ov, ws->f_bold, ws->f_sm);
        }
        if (ws->share) {
            rata_surface_set_clip(&ws->surf, vp);
            rata_team_draw_holds(&ws->surf, ws->share, st, &th, ws->f_sm, vp);
            rata_surface_clear_clip(&ws->surf);
        }
        /* The library never changes during animation, so on a timer-driven repaint copy it back
           from the cache (over the freshly drawn canvas) instead of redrawing it. */
        if (from_timer && ws->lib_cache_valid && ws->left_open && !ws->lib.search_focus && !st->map_scope) {
            lib_cache_blit(ws);
        } else {
            render_library(ws, &th);
            if (ws->left_open && !st->map_scope) lib_cache_store(ws); else ws->lib_cache_valid = false;
        }
        /* Keep a copy of the canvas behind the inspector so an animation frame can repaint just
           the inspector without the translucent panel darkening the stale pixels each time. */
        if (an >= 0 && ws->w >= 500) insp_bg_save(ws);
    } else {
        insp_bg_load(ws);
    }

    /* The inspector's setting labels are collected as note anchors while it is drawn */
    nu->anchor_node = an;
    nu->n_anchors   = 0;
    nu->insp_left   = ws->w - insp_width(ws);
    if (an >= 0) {
        g_note_hook.ws    = ws;
        g_note_hook.soft  = th.text_soft;
        g_note_hook.muted = th.text_muted;
        g_note_hook.title = th.accent_hi;
        rata_text_hook     = note_text_hook;
        rata_text_hook_ctx = &g_note_hook;
    }
    ws->underlay = false;
    render_node_inspector(ws, &th);
    rata_text_hook     = NULL;
    rata_text_hook_ctx = NULL;
    nu->anchor_clip = ws->r_insp_content;
    if (an >= 0) rata_notes_draw_param(nu, &ws->surf, vp, ws->app, &th);
    for (int p = 0; an >= 0 && ws->share && p < RATA_SHARE_PEOPLE; ++p) {      /* who has which of its settings */
        const RataHold* h;
        if (p == rata_share_me(ws->share) || !rata_share_person(ws->share, p)) continue;
        for (int k = 0, n = rata_share_holds(ws->share, p, &h); k < n; ++k) {
            if (h[k].node != an || !h[k].mark) continue;
            for (int a = 0; a < nu->n_anchors; ++a) {
                if (rata_share_key(nu->anchors[a].key) != h[k].mark) continue;
                const RECT r = nu->anchors[a].r;
                if (r.top >= ws->r_insp_content.top && r.bottom <= ws->r_insp_content.bottom) rata_team_tag(&ws->surf, ws->share, p, ws->f_sm, ws->w - 14, r.top - 2);
                break;
            }
        }
    }
    if (!anim) {
        /* Title bar, status bar, drag ghost, menu and modal do not change while only a meter
           animates, so an animation frame leaves them as the surface already holds them. */
        render_titlebar(ws, hwnd, &th);
        render_statusbar(ws, &th);
        render_drag_ghost(ws, &th);
        if (ws->share) {
            const RataTeamFonts tf = { ws->f_bold, ws->f_reg, ws->f_sm };
            rata_team_draw(&ws->team, &ws->surf, ws->share, &th, &tf, team_area(ws), (POINT){ ws->mouse_x, ws->mouse_y });
            rata_team_draw_alert(&ws->team, &ws->surf, &th, ws->f_sm, (RECT){ 4, RATA_TB_H, ws->w - 4, ws->h - RATA_SB_H });
        }
        rata_menu_render(&ws->menu, &ws->surf, ws->app, &th, ws->f_reg);
        render_modal(ws, &th);
    }
    if (anim && ws->modal_mode == MODAL_DSP_VAL) render_modal(ws, &th);   /* the number being typed in it */
    return anim;
}

/* ms from one picture of what moves by itself to the next. Auto: at most a third of the time goes on whole ones. */
static uint32_t anim_every(const RataWinState* ws, bool whole) {
    const uint8_t fps = ws->app->cfg.perf_fps;
    if (fps) return fps >= 60u ? 15u : 1000u / fps - 3u;       /* the timer adds up to 16 */
    return whole && ws->paint_ms > 10.0f ? (uint32_t)(3.0f * ws->paint_ms) : 30u;
}

static void paint_window(HWND hwnd, RataWinState* ws) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    bool insp_only = ws->paint_anim;   /* for this paint alone: the next one is full unless asked again */
    ws->paint_anim = false;
    RECT cr;
    GetClientRect(hwnd, &cr);
    ws->w = cr.right - cr.left;
    ws->h = cr.bottom - cr.top;
    if (ws->w <= 0 || ws->h <= 0) { EndPaint(hwnd, &ps); return; }
    rata_audio_focus(ws->audio, ws->sel_nodes, get_active_insp_node(ws));

    rata_surface_resize(&ws->surf, hdc, ws->w, ws->h);
    if (!ws->surf.px) { EndPaint(hwnd, &ps); return; }
    bool holds = rata_surface_begin(&ws->surf, hwnd);   /* the last frame is still there */
    if (!holds) { ws->insp_bg_valid = false; ws->lib_cache_valid = false; }
    bool from_timer = ws->paint_from_timer; ws->paint_from_timer = false;

    RataTheme th = rata_get_theme(ws->app->cfg.theme);
    if (holds && ps.rcPaint.top >= ws->h - RATA_SB_H && ws->modal_mode == MODAL_NONE && !ws->menu.open) {
        /* The mouse moved over the plain map: only its coordinates changed */
        render_statusbar(ws, &th);
        rata_surface_show(&ws->surf, hwnd, hdc, (RECT){ 0, ws->h - RATA_SB_H, ws->w, ws->h });
        EndPaint(hwnd, &ps);
        return;
    }
    LARGE_INTEGER t0, t1, fq;
    QueryPerformanceCounter(&t0);
    const bool part = draw_frame(hwnd, ws, insp_only, from_timer);
    if (part) {
        /* Only the inspector changed: copy just its column to the window. */
        int bx = ws->w - insp_width(ws), bw = insp_width(ws), by = RATA_TB_H, bh = ws->h - RATA_SB_H - by;
        if (bx < 0) { bx = 0; bw = ws->w; }
        rata_surface_show(&ws->surf, hwnd, hdc, (RECT){ bx, by, bx + bw, by + bh });
    } else {
        rata_surface_show(&ws->surf, hwnd, hdc, (RECT){ 0, 0, ws->w, ws->h });
        QueryPerformanceCounter(&t1);
        QueryPerformanceFrequency(&fq);
        const float ms = (float)((double)(t1.QuadPart - t0.QuadPart) * 1e3 / (double)fq.QuadPart);
        ws->paint_ms += 0.2f * (ms - ws->paint_ms);
    }
    EndPaint(hwnd, &ps);
}

/* ---- Screenshots ----
   Drawn again for the picture, with up to 4 x 4 pixels for each one of the screen, not copied from it. */
#define SHOT_SCALE   4
#define SHOT_PIXELS  76e6       /* 300 MB, as much again to write it as WebP */
#define SHOT_SIDE    16384.0
#define SHOT_MARGIN  64.0f

static bool shot_open(RataSurface* s, int w, int h, double most, double side) {
    for (int k = SHOT_SCALE; k > 0; --k) {
        double pw = (double)w * k, ph = (double)h * k;
        if (k > 1 && (pw * ph > most || pw > side || ph > side)) continue;
        if (rata_surface_open_fine(s, w, h, k)) return true;
    }
    return false;
}

/* The map in view (the inside of the open variant, if there is one) from end to end at 100%, whatever part of it is on the screen; nothing selected */
static bool shot_map(RataWinState* ws, RataSurface* s, double most, double side) {
    RataAppState*  st   = ws->app;
    RataViewConfig view = st->cfg;
    RECT  vp = get_canvas_vp(ws);
    int   w = vp.right - vp.left, h = vp.bottom - vp.top;
    float x0, y0, x1, y1;
    if (map_bounds(ws, false, &x0, &y0, &x1, &y1)) {
        double mw = (double)(x1 - x0) + 2.0 * SHOT_MARGIN, mh = (double)(y1 - y0) + 2.0 * SHOT_MARGIN;
        double z  = fmin(1.0, fmin(fmin((side - 1) / mw, (side - 1) / mh), sqrt(most / (mw * mh))));
        w = (int)ceil(mw * z);
        h = (int)ceil(mh * z);
        st->cfg.zoom  = (float)z;
        st->cfg.pan_x = 0.5f * (x0 + x1);
        st->cfg.pan_y = 0.5f * (y0 + y1);
    }
    bool ok = shot_open(s, w, h, most, side);
    if (ok) {
        static const bool none[RATA_MAX_NOTES];
        RataTheme         th = rata_get_theme(st->cfg.theme);
        RataNotesUi*      nu = &ws->notes_ui;
        RataCanvasOverlay ov;
        memset(&ov, 0, sizeof(ov));
        ov.hov_wire = ov.hov_pin_node = ov.hov_pwire = ov.hov_tab_node = -1;
        ov.hov_an   = -1;
        ov.audio    = ws->audio;
        ov.f_big    = ws->f_title;
        ov.mouse_x  = ov.mouse_y = -10000;
        ov.notes    = nu;
        if (ws->bg_src_px && !st->map_scope) {          /* a variant's inside has no picture behind, as on the screen */
            ensure_bg_cover_cache(ws, w * s->scale, h * s->scale);
            ov.bg_px  = ws->bg_scaled_px ? ws->bg_scaled_px : ws->bg_src_px;
            ov.bg_w   = ws->bg_scaled_px ? ws->bg_scaled_w  : ws->bg_src_w;
            ov.bg_h   = ws->bg_scaled_px ? ws->bg_scaled_h  : ws->bg_src_h;
            ov.bg_ver = ws->bg_ver;
        }
        int open_node = nu->open_node;
        rata_notes_begin_frame(nu);
        nu->mouse     = (POINT){ -10000, -10000 };
        nu->sel_notes = none;
        nu->open_node = -1;
        rata_canvas_render(s, (RECT){ 0, 0, w, h }, st, &th, &ov, ws->f_bold, ws->f_sm);
        nu->open_node = open_node;
        nu->sel_notes = ws->sel_notes;
    }
    st->cfg = view;
    return ok;
}

/* The window as it is, without the menu this was asked from */
static bool shot_app(HWND hwnd, RataWinState* ws, RataSurface* s, double most, double side) {
    if (!shot_open(s, ws->w, ws->h, most, side)) return false;
    RataSurface live = ws->surf;
    bool menu = ws->menu.open;
    int  mx = ws->mouse_x, my = ws->mouse_y;
    ws->surf      = *s;
    ws->menu.open = false;
    ws->mouse_x   = ws->ctx_menu_x;      /* over the map, not over a button the menu was covering */
    ws->mouse_y   = ws->ctx_menu_y;
    draw_frame(hwnd, ws, false, false);
    *s = ws->surf;
    ws->surf      = live;
    ws->menu.open = menu;
    ws->mouse_x   = mx;
    ws->mouse_y   = my;
    ws->insp_bg_valid = ws->lib_cache_valid = false;
    return true;
}

static void take_screenshot(HWND hwnd, RataWinState* ws, bool app, RataImageFormat fmt) {
    const bool   lean = fmt == RATA_IMAGE_PNG || fmt == RATA_IMAGE_JPEG || fmt == RATA_IMAGE_WEBP || fmt == RATA_IMAGE_BMP;      /* the others take several times the picture */
    const double most = lean ? SHOT_PIXELS : SHOT_PIXELS / 2, side = fmt == RATA_IMAGE_AV2 ? RATA_AV2_SIDE : SHOT_SIDE;
    InvalidateRect(hwnd, NULL, FALSE);
    if (ws->shot) { set_toast(ws, L"The last screenshot is still being saved", 1800); return; }
    wchar_t dir[MAX_PATH], path[MAX_PATH + 64];
    if (FAILED(SHGetFolderPathW(NULL, CSIDL_MYPICTURES | CSIDL_FLAG_CREATE, NULL, SHGFP_TYPE_CURRENT, dir)) || wcslen(dir) > MAX_PATH - 64) {
        set_toast(ws, L"There is no Pictures folder to save the screenshot in", 2600);
        return;
    }
    wcscat(dir, L"\\RATA");
    CreateDirectoryW(dir, NULL);
    SYSTEMTIME t;
    GetLocalTime(&t);
    for (int i = 1; i < 100; ++i) {
        wchar_t more[8] = L"";
        if (i > 1) swprintf(more, 8, L" (%d)", i);
        swprintf(path, MAX_PATH + 64, L"%ls\\RATA %ls %04d-%02d-%02d %02d.%02d.%02d%ls.%ls", dir, app ? L"App" : L"Map",
                 t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond, more, rata_image_ext(fmt));
        if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) break;
    }
    HCURSOR     cur = SetCursor(LoadCursorW(NULL, IDC_WAIT));
    RataSurface s;
    bool        ok = app ? shot_app(hwnd, ws, &s, most, side) : shot_map(ws, &s, most, side);
    if (ok) {
        swprintf(ws->shot_msg, 96, L"Screenshot saved in Pictures\\RATA \u00B7 %d \u00D7 %d", s.w * s.scale, s.h * s.scale);
        ws->shot = rata_shot_save(&s, fmt, path, hwnd, RATA_MSG_SHOT_DONE);
    }
    SetCursor(cur);
    if (ws->shot) set_toast(ws, L"Saving the screenshot\u2026", 20000);
    else          set_toast(ws, ok ? L"The screenshot could not be saved" : L"Not enough memory for the screenshot", 2600);
}

/* The nodes as they are, to see afterwards what a step changed. One copy, good until the next call;
   the whole table is only reserved, the part in use is what takes memory. */
static const RataNode* nodes_before(const RataAppState* st) {
    static RataNode g_before[RATA_MAX_NODES];
    memcpy(g_before, st->nodes, (size_t)rata_top.nodes * sizeof(RataNode));
    return g_before;
}

/* ---- Undo / redo ----
   rata_undo records every change by comparing states; here the engine is brought in line
   after a step is put back. A step that would take away something live outside RATA (a
   registered ASIO bus or camera) or touch a running recording is put back as it was. */
static bool undo_busy(HWND hwnd, const RataWinState* ws) {
    return GetCapture() == hwnd || (GetKeyState(VK_LBUTTON) & 0x8000) ||
           ws->modal_mode != MODAL_NONE || ws->hk_cap_wire >= 0 || ws->vhk_cap >= 0 || ws->mk_cap >= 0;
}

/* open: the map of an opened project takes the place of this one, as a step that can be undone */
static bool undo_step_ex(HWND hwnd, RataWinState* ws, bool redo, const RataAppState* open) {
    RataAppState* st = ws->app;
    static bool     rec[RATA_MAX_NODES];
    uint32_t reg_bus[RATA_MAX_BUSES];
    RataBus  bus0[RATA_MAX_BUSES];
    memcpy(bus0, st->buses, sizeof(bus0));
    const RataNode* before = nodes_before(st);
    for (int i = 0; i < rata_top.nodes; ++i) rec[i] = node_is_recording(st, i);
    for (int b = 0; b < rata_top.buses; ++b) reg_bus[b] = (st->buses[b].used && st->buses[b].registered) ? st->buses[b].id : 0;

    bool ok = open ? rata_undo_load(&ws->undo, st, open) : redo ? rata_undo_redo(&ws->undo, st) : rata_undo_undo(&ws->undo, st);
    if (!ok) {
        set_toast(ws, open ? L"Not enough memory to open it" : redo ? L"Nothing to redo" : L"Nothing to undo", 1400);
        InvalidateRect(hwnd, NULL, FALSE);
        return false;
    }

    const wchar_t* why = NULL;
    for (int b = 0; b < rata_top.buses && !why; ++b) {
        if (!reg_bus[b]) continue;
        bool kept = false;
        for (int k = 0; k < rata_top.buses; ++k) if (st->buses[k].used && st->buses[k].id == reg_bus[b] &&
                                                         (!open || strcmp(st->buses[k].name, bus0[b].name) == 0)) kept = true;
        if (!kept) why = L"a registered ASIO bus would be removed: unregister it first";
    }
    for (int i = 0; i < rata_top.nodes && !why; ++i) {
        if (!before[i].used) continue;
        const RataNode* now = &st->nodes[i];
        bool gone = !now->used || now->kind != before[i].kind;
        if ((gone || (open && now->str_cam_id != before[i].str_cam_id)) && before[i].kind == RATA_NODE_STREAM && before[i].str_cam_reg != RATA_VCAM_UNREGISTERED) {
            why = L"a registered Stream camera would be removed: delete its node instead";
        } else if (rec[i]) {
            RataNode a = before[i];
            a.x = now->x;   /* moving a node is fine while it records */
            a.y = now->y;
            if (gone || memcmp(&a, now, sizeof(RataNode)) != 0) why = L"it changes a node that is recording or live";
        }
    }
    if (why) {
        if (redo || open) rata_undo_undo(&ws->undo, st); else rata_undo_redo(&ws->undo, st);
        /* What is live outside the steps was lost with what had gone */
        for (int b = 0; b < rata_top.buses; ++b) st->buses[b].registered = bus0[b].registered;
        for (int i = 0; i < rata_top.nodes; ++i) {
            st->nodes[i].str_cam_reg   = before[i].str_cam_reg;
            st->nodes[i].lay_solo_wire = before[i].lay_solo_wire;
        }
        wchar_t msg[160];
        swprintf(msg, 160, L"Can't %ls: %ls", open ? L"open it" : redo ? L"redo" : L"undo", why);
        set_toast(ws, msg, 3000);
        InvalidateRect(hwnd, NULL, FALSE);
        return false;
    }

    rata_variant_rebuild(st);   /* the derived wires follow the port wires put back */
    ws->var_sig   = rata_variant_signature(st);
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    ws->hov_pwire = -1;
    /* The open variant is gone: back to the main map */
    if (st->map_scope && !st->variants[st->map_scope - 1].used) variant_panel_close(hwnd, ws);

    /* Nodes that left or changed kind stop what they were running */
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!before[i].used || (st->nodes[i].used && st->nodes[i].kind == before[i].kind)) continue;
        if (before[i].kind == RATA_NODE_EXPORT) rata_export_stop(i);
        if (before[i].kind == RATA_NODE_STREAM) rata_stream_stop(i);
    }
    for (int i = 0; i < rata_top.nodes; ++i) if (!st->nodes[i].used) ws->sel_nodes[i] = false;
    for (int w = 0; w < rata_top.wires; ++w) if (!st->wires[w].used) ws->sel_wires[w] = false;
    for (int n = 0; n < rata_top.notes; ++n) if (!st->notes[n].used) ws->sel_notes[n] = false;
    if (ws->insp_node_idx >= 0 && !st->nodes[ws->insp_node_idx].used) {
        ws->insp_node_idx = -1;
        rata_screen_preview_sync(-1, NULL);
    }
    if (ws->notes_ui.open_node >= 0       && !st->nodes[ws->notes_ui.open_node].used)       ws->notes_ui.open_node = -1;
    if (ws->notes_ui.open_param_node >= 0 && !st->nodes[ws->notes_ui.open_param_node].used) ws->notes_ui.open_param_node = -1;
    ws->hov_wire     = -1;
    ws->hov_pin_node = -1;
    ws->replace_node = -1;
    ws->note_drag    = -1;
    if (ws->menu.open) rata_menu_close(&ws->menu);

    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        if (nd->kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    if (get_active_insp_node(ws) >= 0) rata_screen_preview_sync(get_active_insp_node(ws), st);   /* the one previewed */
    rata_stream_sync_cameras(st);
    rata_asio_sync_registry(st, rata_share_mine);
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    rata_undo_rebase(&ws->undo, st);   /* the resync above is part of this step */
    set_toast(ws, redo ? L"Redone" : L"Undone", 1100);
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

static void undo_step(HWND hwnd, RataWinState* ws, bool redo) { undo_step_ex(hwnd, ws, redo, NULL); }

/* ---- Projects ---- the whole map in a file of its own (the same format as rata.ini). The map in
   use goes on being saved by itself; opening a project leaves the theme, the background and the rest
   of the program's settings as they are. */
static bool project_open_file(HWND hwnd, RataWinState* ws, const wchar_t* path) {
    RataAppState* in = (RataAppState*)calloc(1, sizeof(RataAppState));   /* several hundred KB */
    bool ok = in && rata_config_open(in, path);
    if (ok) rata_make_room(in);
    if (!ok) {
        set_toast(ws, L"That file is not a project RATA can open", 3000);
    } else {
        if (ws->app->map_scope) variant_panel_close(hwnd, ws);
        ok = undo_step_ex(hwnd, ws, false, in);
        if (ok) {
            clear_selection(ws);
            rata_analyzer_freeze(false);
            ws->insp_node_idx = -1;
            rata_screen_preview_sync(-1, NULL);
            map_fit(hwnd, ws, false);
            set_toast(ws, L"Project opened (Ctrl+Z brings the last map back)", 3000);
        }
    }
    free(in);
    InvalidateRect(hwnd, NULL, FALSE);
    return ok;
}

static bool project_save_file(HWND hwnd, RataWinState* ws, const wchar_t* path) {
    bool ok = rata_config_save_as(ws->app, path);
    set_toast(ws, ok ? L"Project saved" : L"The project can't be saved there", ok ? 1600 : 3000);
    InvalidateRect(hwnd, NULL, FALSE);
    return ok;
}

static void project_dialog(HWND hwnd, RataWinState* ws, bool save) {
    wchar_t path[260] = L"";
    OPENFILENAMEW ofn;
    memset(&ofn, 0, sizeof(ofn));
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner   = hwnd;
    ofn.lpstrFilter = L"RATA projects (*.rata)\0*.rata\0All Files (*.*)\0*.*\0";
    ofn.lpstrDefExt = L"rata";
    ofn.lpstrFile   = path;
    ofn.nMaxFile    = 260;
    ofn.Flags       = OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR | (save ? OFN_OVERWRITEPROMPT | OFN_HIDEREADONLY : OFN_FILEMUSTEXIST);
    if (save ? GetSaveFileNameW(&ofn) : GetOpenFileNameW(&ofn)) {
        if (save) project_save_file(hwnd, ws, path); else project_open_file(hwnd, ws, path);
    }
}

/* Ctrl+A on the map: every node, wire and map note */
static void map_select_all(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    /* What the map in view shows: the main map, or the inside of the open variant */
    for (int i = 0; i < rata_top.nodes; ++i) ws->sel_nodes[i] = rata_canvas_node_shown(st, i);
    for (int w = 0; w < rata_top.wires; ++w) {
        const RataWire* wr = &st->wires[w];
        ws->sel_wires[w] = wr->used && !wr->derived && rata_canvas_node_shown(st, wr->src_node) && rata_canvas_node_shown(st, wr->dst_node);
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        const RataNote* nt = &st->notes[n];
        ws->sel_notes[n] = nt->used && nt->kind == RATA_NOTE_MAP && nt->variant == rata_canvas_scope();
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        int sn, sp, dn, dp;
        ws->sel_pwires[i] = st->pwires[i].used && !st->pwires[i].parked && rata_variant_pwire_ends(st, i, &sn, &sp, &dn, &dp) &&
                            rata_canvas_node_shown(st, sn) && rata_canvas_node_shown(st, dn);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

static bool handle_kbd_midi_key(HWND hwnd, RataWinState* ws, WPARAM wp, LPARAM lp, bool down) {
    if (!ws || !ws->app || !ws->audio) return false;
    int semi = rata_piano_semitone(wp, lp);
    if (semi < 0) return false;
    if (down && (GetKeyState(VK_CONTROL) & 0x8000)) return false;

    bool handled = false;
    bool was_repeat = down && ((lp & (1 << 30)) != 0);
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (!rata_node_plays_keyboard(nd)) continue;
        handled = true;
        if (!was_repeat) {
            int midi = 48 + nd->at_kbd_oct * 12 + semi;
            if (midi >= 0 && midi <= 127) {
                rata_audio_set_kbd_note(ws->audio, i, midi, down);
            }
        }
    }
    if (handled && !was_repeat) {
        int sni = get_active_insp_node(ws);
        if (sni >= 0 && ws->app->nodes[sni].at_mode == RATA_AT_KEYBOARD) {
            InvalidateRect(hwnd, NULL, FALSE);
        }
    }
    return handled;
}

/* ---- Layout view hotkeys ---------------------------------------------------------------
   Each view (wire into a Layout) can own a global hotkey (vid_hotkey: low byte virtual key,
   high byte MOD_ALT / MOD_CONTROL / MOD_SHIFT). Pressing it brings that view to the front
   over the whole canvas; pressing it again returns to the layout. */
#define RATA_HOTKEY_BASE 0x0100      /* a program's hotkey ids end at 0xBFFF */

static bool wire_is_layout_view(const RataAppState* st, int w) {
    if (w < 0 || w >= RATA_MAX_WIRES || !st->wires[w].used) return false;
    const RataWire* wr = &st->wires[w];
    return wr->dst_pin == 0 && wr->dst_node >= 0 && wr->dst_node < RATA_MAX_NODES &&
           st->nodes[wr->dst_node].used && st->nodes[wr->dst_node].kind == RATA_NODE_LAYOUT;
}

/* Registers the hotkeys of every Layout view when they changed (none while one is being typed,
   so the keys reach the window) */
static void hotkeys_sync(HWND hwnd, RataWinState* ws) {
    bool capturing = ws->hk_cap_wire >= 0 || ws->mk_cap >= 0;
    uint32_t sig = 2166136261u;
    for (int w = 0; w < rata_top.wires && !capturing; ++w) {
        if (!ws->app->wires[w].vid_hotkey || !wire_is_layout_view(ws->app, w)) continue;
        sig = (sig ^ ((uint32_t)w * 65536u + ws->app->wires[w].vid_hotkey)) * 16777619u;
    }
    if (capturing) sig = 0;
    if (sig == ws->hk_sig) return;
    ws->hk_sig = sig;
    for (int w = 0; w < rata_top.wires; ++w) {
        if (ws->hk_reg[w]) { UnregisterHotKey(hwnd, RATA_HOTKEY_BASE + w); ws->hk_reg[w] = false; }
    }
    if (capturing) return;
    wchar_t taken[48] = L"";
    for (int w = 0; w < rata_top.wires; ++w) {
        uint16_t hk = ws->app->wires[w].vid_hotkey;
        if (!hk || !wire_is_layout_view(ws->app, w)) continue;
        if (RegisterHotKey(hwnd, RATA_HOTKEY_BASE + w, (UINT)(hk >> 8) | MOD_NOREPEAT, hk & 0xFFu)) {
            ws->hk_reg[w] = true;
        } else if (!taken[0]) {
            rata_hotkey_name(hk, taken, 48);
        }
    }
    if (taken[0]) {
        wchar_t msg[96];
        swprintf(msg, 96, L"%ls is already used by another program", taken);
        set_toast(ws, msg, 3000);
    }
}

static void hotkeys_unregister_all(HWND hwnd, RataWinState* ws) {
    for (int w = 0; w < rata_top.wires; ++w) {
        if (ws->hk_reg[w]) { UnregisterHotKey(hwnd, RATA_HOTKEY_BASE + w); ws->hk_reg[w] = false; }
    }
    ws->hk_sig = 0;
}

/* Brings a view to the front of its Layout (whole canvas), or back into the layout */
static void layout_solo_toggle(HWND hwnd, RataWinState* ws, int wi) {
    if (!wire_is_layout_view(ws->app, wi)) return;
    RataNode* lay = &ws->app->nodes[ws->app->wires[wi].dst_node];
    lay->lay_solo_wire = (lay->lay_solo_wire == wi) ? -1 : wi;
    int a = get_active_insp_node(ws);
    if (a >= 0) rata_screen_preview_sync(a, ws->app);
    rata_export_update_live(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Layout view opacity slider (1 % steps) */
static void lay_opacity_drag(RataWinState* ws, int sni, POINT pt) {
    int wi = ws->lay_op_wire;
    if (wi < 0 || wi >= RATA_MAX_WIRES || !ws->app->wires[wi].used) return;
    for (int k = 0; k < ws->lay_ui_cnt; ++k) {
        if (ws->lay_ui[k].wire_idx != wi) continue;
        RECT tr = ws->lay_ui[k].sld_opacity;
        int tw = tr.right - tr.left;
        float t = (tw > 1) ? (float)(pt.x - tr.left) / (float)tw : 1.0f;
        if (t < 0.0f) t = 0.0f;
        if (t > 1.0f) t = 1.0f;
        float tr_ = 1.0f - roundf(t * 100.0f) / 100.0f;
        if (fabsf(tr_ - ws->app->wires[wi].vid_transp) < 0.0001f) return;
        ws->app->wires[wi].vid_transp = tr_;
        refresh_video_node(ws->app, sni);
        return;
    }
}

/* Layout fullscreen switch slider: 0 (cut) .. 1000 ms in 50 ms steps */
static void lay_fade_drag(RataWinState* ws, int sni, POINT pt) {
    RECT tr = ws->ih.r_insp_lay_fade;
    int tw = tr.right - tr.left;
    float t = (tw > 1) ? (float)(pt.x - tr.left) / (float)tw : 0.0f;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    RataNode* nd = &ws->app->nodes[sni];
    nd->lay_fade_ms = (uint16_t)(lroundf(t * 20.0f) * 50);
    refresh_video_node(ws->app, sni);
}
/* A key typed while a view's hotkey is being set */
static void hotkey_capture_key(HWND hwnd, RataWinState* ws, WPARAM vk) {
    int wi = ws->hk_cap_wire;
    if (!wire_is_layout_view(ws->app, wi)) { ws->hk_cap_wire = -1; return; }
    if (rata_hotkey_is_modifier(vk)) return;   /* wait for the key */
    UINT mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;
    if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
    RataWire* wr = &ws->app->wires[wi];
    if (vk == VK_ESCAPE && !mods) {
        /* cancelled */
    } else if ((vk == VK_BACK || vk == VK_DELETE) && !mods) {
        wr->vid_hotkey = 0;
        rata_config_save(ws->app);
    } else {
        bool bare_ok = (vk >= VK_F1 && vk <= VK_F24 && vk != VK_F12) || (vk >= VK_NUMPAD0 && vk <= VK_DIVIDE) ||
                       vk == VK_PAUSE || vk == VK_SCROLL || vk == VK_INSERT || vk == VK_HOME || vk == VK_END ||
                       vk == VK_PRIOR || vk == VK_NEXT;
        if (!mods && !bare_ok) {
            set_toast(ws, vk == VK_F12 ? L"F12 is reserved by Windows: add Ctrl, Alt or Shift"
                                       : L"Add Ctrl, Alt or Shift: a bare key would stop typing in every app", 2600);
            InvalidateRect(hwnd, NULL, FALSE);
            return;   /* still waiting */
        }
        uint16_t hk = (uint16_t)((vk & 0xFFu) | (mods << 8));
        wchar_t name[48], msg[200];
        rata_hotkey_name(hk, name, 48);
        /* One key, one job: a key some other view, position or the piano holds is refused */
        RataHotkeyOwner self = { RATA_HKO_VIEW, wi, 0 };
        if (wr->derived && wr->pw_owner >= 0) { self.a = wr->pw_owner; self.b = 1; }
        char owner[160];
        if (rata_hotkey_owner(ws->app, hk, &self, NULL, owner, (int)sizeof(owner))) {
            wchar_t wo[160];
            MultiByteToWideChar(CP_UTF8, 0, owner, -1, wo, 160);
            swprintf(msg, 200, L"%ls is already used by %ls: press another key", name, wo);
            set_toast(ws, msg, 3200);
            InvalidateRect(hwnd, NULL, FALSE);
            return;   /* still waiting */
        }
        swprintf(msg, 200, L"%ls brings this view to the front (again: back to the layout)", name);
        wr->vid_hotkey = hk;
        if (wr->derived) rata_variant_writeback(ws->app);   /* kept on its port wire */
        rata_config_save(ws->app);
        set_toast(ws, msg, 2600);
    }
    ws->hk_cap_wire = -1;
    hotkeys_sync(hwnd, ws);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* ---- Variants ------------------------------------------------------------------------------
   The inside of a variant opens in a floating panel (rata_varpanel): the same map, scoped to
   the variant (rata_canvas_set_scope), with its own view. While it is open cfg zoom / pan are
   the inside's view and the main map's wait in app->main_*. */
static void variant_panel_layout(RataWinState* ws) {
    RataAppState* st = ws->app;
    if (!st->map_scope || !ws->surf.hdc) return;
    /* Between the library and the inspector, when they are open */
    RECT room = get_base_vp(ws);
    if (ws->left_open) room.left += RATA_LEFT_W;
    if (get_active_insp_node(ws) >= 0) room.right -= insp_width(ws);
    if (room.right - room.left < 360) room = get_base_vp(ws);
    rata_varpanel_layout(&ws->vpanel, room, &st->variants[st->map_scope - 1], ws->surf.hdc, ws->f_bold, ws->f_reg);
}

/* ---- What flips the mute of a source --------------------------------------------------------
   A key, button, pedal or pad (rata_trigger), each press or while it is down. It is something that
   happens, not a step: Ctrl+Z does not open a microphone. */
static void mute_changed(HWND hwnd, RataWinState* ws, int ni) {
    if (ws->app->nodes[ni].kind == RATA_NODE_SCREEN) sync_screen_node_preview_and_layouts(ws->app, ni);
    else rata_audio_sync(ws->audio);
    rata_config_save(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
}

static void mute_set(HWND hwnd, RataWinState* ws, int ni, bool muted, bool held) {
    static RataNode was;
    RataNode* nd = &ws->app->nodes[ni];
    if (nd->muted == muted && (nd->mute_held != 0u) == held) return;
    was = *nd;
    nd->muted     = muted;
    nd->mute_held = held ? 1u : 0u;
    rata_undo_merge(&ws->undo, RATA_T_NODES, ni, &was, nd);
    mute_changed(hwnd, ws, ni);
}

/* As it is without what is held down */
static void mute_let_go(HWND hwnd, RataWinState* ws, int ni) {
    const RataNode* nd = &ws->app->nodes[ni];
    if (nd->mute_held) mute_set(hwnd, ws, ni, !nd->muted, false);
}

static void mute_keys_sync(HWND hwnd, RataWinState* ws) {
    static RataTrigger want[256];
    const RataAppState* st = ws->app;
    int      n = 0;
    if (ws->mk_cap >= 0 && (!st->nodes[ws->mk_cap].used || ws->mk_cap != get_active_insp_node(ws))) ws->mk_cap = -1;
    uint32_t sig = ws->mk_cap >= 0 ? 1u : 2166136261u;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (nd->mute_held && (nd->used || nd->parked) && (!ws->share || rata_share_is_host(ws->share)) && rata_share_owner(ws->share, nd->mute_own) < 0) mute_let_go(hwnd, ws, i);      /* who held it left */
        if (!nd->used || !nd->mute_by.kind || !rata_node_is_source(nd->kind) || !rata_share_mine(nd->mute_own) || n >= 256) continue;
        int k = 0;
        while (k < n && !rata_trigger_same(&want[k], &nd->mute_by)) k++;
        if (k < n) continue;
        want[n++] = nd->mute_by;
        sig = (sig ^ nd->mute_by.dev) * 16777619u;
        sig = (sig ^ ((uint32_t)nd->mute_by.code << 16 | (uint32_t)nd->mute_by.mods << 8 | nd->mute_by.kind)) * 16777619u;
    }
    if (sig == ws->mk_sig) return;
    ws->mk_sig = sig;
    rata_trigger_want(want, n, ws->mk_cap >= 0);
}

static bool typing_here(const RataWinState* ws) {
    return ws->modal_mode != MODAL_NONE || (ws->lib.search_focus && ws->left_open) || ws->team.focus;
}

/* What was pressed while the key of a source is being set */
static void mute_key_learn(HWND hwnd, RataWinState* ws, const RataTrigger* t) {
    RataNode* nd = &ws->app->nodes[ws->mk_cap];
    const bool key = t->kind == RATA_TRIG_KEY;
    ws->mk_eat = key ? t->code : 0;
    if (key && t->code == VK_ESCAPE && !t->mods) {
        set_toast(ws, L"Key not changed", 1200);
    } else if (key && (t->code == VK_BACK || t->code == VK_DELETE) && !t->mods) {
        mute_let_go(hwnd, ws, ws->mk_cap);
        memset(&nd->mute_by, 0, sizeof(nd->mute_by));
        set_toast(ws, L"Key cleared", 1200);
    } else {
        wchar_t name[120], msg[300], wo[160];
        char    owner[160];
        RataHotkeyOwner self = { RATA_HKO_MUTE, ws->mk_cap, 0 };
        rata_trigger_name(t, name, 120);
        if (key && rata_hotkey_owner(ws->app, (uint16_t)(t->code | t->mods << 8), &self, NULL, owner, (int)sizeof(owner))) {
            MultiByteToWideChar(CP_UTF8, 0, owner, -1, wo, 160);
            swprintf(msg, 300, L"%ls is already used by %ls: press another one", name, wo);
            set_toast(ws, msg, 3200);
            ws->mk_sig = 0u;                                   /* still waiting: ask again */
            InvalidateRect(hwnd, NULL, FALSE);
            return;
        }
        static const RataOwner kHere = { 1u, 0u };             /* the host, whoever looks at it */
        mute_let_go(hwnd, ws, ws->mk_cap);
        nd->mute_by  = *t;
        nd->mute_own = ws->share && !rata_share_is_host(ws->share) ? rata_share_my_owner() : kHere;
        const bool types = key && !rata_hotkey_global_ok((uint16_t)(t->code | t->mods << 8)) && !(t->code >= VK_LSHIFT && t->code <= VK_RMENU);
        swprintf(msg, 300, types ? L"%ls mutes or unmutes %ls. It does so too when you type it in another program" : L"%ls mutes or unmutes %ls, also from other programs", name, wtxt(nd->name));
        set_toast(ws, msg, types ? 5000 : 2800);
    }
    ws->mk_cap = -1;
    rata_config_save(ws->app);
    InvalidateRect(hwnd, NULL, FALSE);
}

static void mute_keys_pump(HWND hwnd, RataWinState* ws) {
    RataTriggerEvent e;
    while (rata_trigger_next(&e)) {
        if (ws->mk_cap >= 0) { if (e.down) mute_key_learn(hwnd, ws, &e.what); continue; }
        const bool types = e.what.kind == RATA_TRIG_KEY && !(e.what.mods & (MOD_CONTROL | MOD_ALT)) && GetForegroundWindow() == hwnd && typing_here(ws);
        for (int i = 0; i < rata_top.nodes; ++i) {
            const RataNode* nd = &ws->app->nodes[i];
            if ((!nd->used && !nd->parked) || !rata_node_is_source(nd->kind) || !rata_trigger_same(&nd->mute_by, &e.what) || !rata_share_mine(nd->mute_own)) continue;
            if (!e.down)                             mute_let_go(hwnd, ws, i);
            else if (!nd->used || types)             continue;
            else if (!nd->mute_while)                mute_set(hwnd, ws, i, !nd->muted, false);
            else if (!nd->mute_held)                 mute_set(hwnd, ws, i, !nd->muted, true);
        }
    }
    mute_keys_sync(hwnd, ws);
}

/* A key typed in RATA that flips a mute does nothing else here */
static bool mute_key_takes(RataWinState* ws, WPARAM vk) {
    if (typing_here(ws)) return false;
    const unsigned mods = (key_down(VK_CONTROL) ? (unsigned)MOD_CONTROL : 0u) | (key_down(VK_MENU) ? (unsigned)MOD_ALT : 0u) | (key_down(VK_SHIFT) ? (unsigned)MOD_SHIFT : 0u);
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (nd->used && nd->mute_by.kind == RATA_TRIG_KEY && nd->mute_by.code == vk && nd->mute_by.mods == mods && rata_node_is_source(nd->kind) && rata_share_mine(nd->mute_own)) return true;
    }
    return false;
}

static bool mute_key_click(HWND hwnd, RataWinState* ws, int ni, POINT pt, int was_cap) {
    RataNode* nd = &ws->app->nodes[ni];
    if (!rata_node_is_source(nd->kind)) return false;
    if (PtInRect(&ws->ih.r_insp_mk, pt)) {
        if (was_cap != ni) ws->mk_cap = ni;
        mute_keys_sync(hwnd, ws);
    } else if (PtInRect(&ws->ih.r_insp_mk_while, pt)) {
        mute_let_go(hwnd, ws, ni);
        nd->mute_while = !nd->mute_while;
        rata_config_save(ws->app);
    } else if (PtInRect(&ws->ih.r_insp_mk_off, pt)) {
        mute_let_go(hwnd, ws, ni);
        memset(&nd->mute_by, 0, sizeof(nd->mute_by));
        rata_config_save(ws->app);
    } else return false;
    InvalidateRect(hwnd, NULL, FALSE);
    return true;
}

/* Mute / Unmute the selected nodes, wires and port wires: all muted when any was not */
static void mute_selection(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    bool any = false, any_unmuted = false;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || !ws->sel_nodes[i]) continue;
        any = true;
        if (!st->nodes[i].muted) any_unmuted = true;
    }
    for (int w = 0; w < rata_top.wires; ++w) {
        if (!st->wires[w].used || !ws->sel_wires[w]) continue;
        any = true;
        if (!st->wires[w].muted) any_unmuted = true;
    }
    for (int i = 0; i < rata_top.pwires; ++i) {
        if (!st->pwires[i].used || !ws->sel_pwires[i]) continue;
        any = true;
        if (!st->pwires[i].props.muted) any_unmuted = true;
    }
    if (!any) return;
    for (int i = 0; i < rata_top.nodes; ++i)       if (st->nodes[i].used && ws->sel_nodes[i]) { st->nodes[i].muted = any_unmuted; st->nodes[i].mute_held = 0u; }
    for (int w = 0; w < rata_top.wires; ++w)       if (st->wires[w].used && ws->sel_wires[w]) st->wires[w].muted = any_unmuted;
    for (int i = 0; i < rata_top.pwires; ++i)  if (st->pwires[i].used && ws->sel_pwires[i]) st->pwires[i].props.muted = any_unmuted;
    /* Port wires and Variant nodes mute through the wires derived from them */
    rata_variant_rebuild(st);
    variant_resync(hwnd, ws, NULL);
    rata_audio_sync(ws->audio);
    rata_config_save(st);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Only Variant Input / Output are selected: nothing Delete can take away */
static bool fixed_only_selected(const RataWinState* ws) {
    int fixed = 0;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &ws->app->nodes[i];
        if (!nd->used || !ws->sel_nodes[i]) continue;
        if (nd->kind != RATA_NODE_VAR_IN && nd->kind != RATA_NODE_VAR_OUT) return false;
        fixed++;
    }
    for (int w = 0; w < rata_top.wires; ++w) if (ws->app->wires[w].used && ws->sel_wires[w]) return false;
    for (int n = 0; n < rata_top.notes; ++n) if (ws->app->notes[n].used && ws->sel_notes[n]) return false;
    for (int i = 0; i < rata_top.pwires; ++i) if (ws->sel_pwires[i]) return false;
    return fixed > 0;
}

static void clear_selection(RataWinState* ws) {
    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
    memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    ws->hov_pwire    = -1;
    ws->hov_wire     = -1;
    ws->hov_pin_node = -1;
    ws->hov_tab_node = -1;
    ws->notes_ui.open_node = -1;
    if (ws->insp_node_idx >= 0) {
        ws->insp_node_idx = -1;
        rata_screen_preview_sync(-1, NULL);
    }
}

/* The view that shows all the shown position holds */
static void variant_panel_fit(RataWinState* ws) {
    RataAppState* st = ws->app;
    float x0 = 1e30f, y0 = 1e30f, x1 = -1e30f, y1 = -1e30f;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!rata_canvas_node_shown(st, i)) continue;
        if (nd->x < x0) x0 = nd->x;
        if (nd->y < y0) y0 = nd->y;
        if (nd->x + nd->w > x1) x1 = nd->x + nd->w;
        if (nd->y + nd->h > y1) y1 = nd->y + nd->h;
    }
    for (int n = 0; n < rata_top.notes; ++n) {
        const RataNote* nt = &st->notes[n];
        if (!nt->used || nt->kind != RATA_NOTE_MAP || nt->variant != st->map_scope) continue;
        if (nt->x < x0) x0 = nt->x;
        if (nt->y < y0) y0 = nt->y;
        if (nt->x + nt->w > x1) x1 = nt->x + nt->w;
        if (nt->y + nt->h > y1) y1 = nt->y + nt->h;
    }
    if (x1 < x0) { x0 = -100.0f; x1 = 100.0f; y0 = -100.0f; y1 = 100.0f; }
    RECT m = ws->vpanel.map;
    float mw = (float)(m.right - m.left) - 120.0f, mh = (float)(m.bottom - m.top) - 100.0f;
    if (mw < 100.0f) mw = 100.0f;
    if (mh < 100.0f) mh = 100.0f;
    float zx = mw / (x1 - x0 + 1.0f), zy = mh / (y1 - y0 + 1.0f);
    float z = (zx < zy) ? zx : zy;
    if (z < 0.35f) z = 0.35f;
    if (z > 1.10f) z = 1.10f;
    st->cfg.zoom  = z;
    st->cfg.pan_x = 0.5f * (x0 + x1);
    st->cfg.pan_y = 0.5f * (y0 + y1);
}

static void variant_panel_close(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    if (!st->map_scope) return;
    int v = (int)st->map_scope - 1;
    if (v < RATA_MAX_VARIANTS && st->variants[v].used) {
        st->variants[v].view_zoom  = st->cfg.zoom;
        st->variants[v].view_pan_x = st->cfg.pan_x;
        st->variants[v].view_pan_y = st->cfg.pan_y;
    }
    ws->anim.active = false;
    st->cfg.zoom  = st->main_zoom;
    st->cfg.pan_x = st->main_pan_x;
    st->cfg.pan_y = st->main_pan_y;
    st->map_scope = 0;
    rata_canvas_set_scope(0);
    if (ws->vhk_cap >= 0) { ws->vhk_cap = -1; vhotkeys_sync(hwnd, ws); }
    clear_selection(ws);
    memset(&ws->vpanel, 0, sizeof(ws->vpanel));
    ws->vp_hov.part = RATA_VP_NONE;
    rata_config_save(st);
    InvalidateRect(hwnd, NULL, FALSE);
}

static void variant_panel_open(HWND hwnd, RataWinState* ws, int v) {
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || st->map_scope == (uint8_t)(v + 1)) return;
    if (st->map_scope) variant_panel_close(hwnd, ws);
    ws->anim.active = false;
    st->main_zoom  = st->cfg.zoom;
    st->main_pan_x = st->cfg.pan_x;
    st->main_pan_y = st->cfg.pan_y;
    st->map_scope  = (uint8_t)(v + 1);
    rata_canvas_set_scope(st->map_scope);
    clear_selection(ws);
    variant_panel_layout(ws);
    const RataVariant* va = &st->variants[v];
    if (va->view_zoom > 0.0f) {
        st->cfg.zoom  = va->view_zoom;
        st->cfg.pan_x = va->view_pan_x;
        st->cfg.pan_y = va->view_pan_y;
    } else {
        variant_panel_fit(ws);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The variant module changes the state; here the engines follow. `before` is the node array
   from before the change (NULL: the nodes did not change, only wiring). */
static void variant_resync(HWND hwnd, RataWinState* ws, const RataNode* before) {
    RataAppState* st = ws->app;
    /* The open variant is gone (dissolved, undone): back to the main map */
    if (st->map_scope && !st->variants[st->map_scope - 1].used) variant_panel_close(hwnd, ws);
    for (int i = 0; before && i < rata_top.nodes; ++i) {
        if (!before[i].used || (st->nodes[i].used && st->nodes[i].kind == before[i].kind)) continue;
        if (before[i].kind == RATA_NODE_EXPORT) rata_export_stop(i);
        if (before[i].kind == RATA_NODE_STREAM) rata_stream_stop(i);
    }
    for (int i = 0; i < rata_top.nodes; ++i) if (!st->nodes[i].used) ws->sel_nodes[i] = false;
    for (int w = 0; w < rata_top.wires; ++w) if (!st->wires[w].used || st->wires[w].derived) ws->sel_wires[w] = false;
    for (int i = 0; i < rata_top.pwires; ++i) if (!st->pwires[i].used || st->pwires[i].parked) ws->sel_pwires[i] = false;
    if (ws->insp_node_idx >= 0 && !st->nodes[ws->insp_node_idx].used) {
        ws->insp_node_idx = -1;
        rata_screen_preview_sync(-1, NULL);
    }
    if (ws->notes_ui.open_node >= 0       && !st->nodes[ws->notes_ui.open_node].used)       ws->notes_ui.open_node = -1;
    if (ws->notes_ui.open_param_node >= 0 && !st->nodes[ws->notes_ui.open_param_node].used) ws->notes_ui.open_param_node = -1;
    ws->hov_wire     = -1;
    ws->hov_pin_node = -1;
    ws->hov_pwire    = -1;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used) continue;
        if (nd->kind == RATA_NODE_EXPORT) rata_export_sync_sections(st, i);
    }
    if (get_active_insp_node(ws) >= 0) rata_screen_preview_sync(get_active_insp_node(ws), st);
    rata_audio_sync(ws->audio);
    rata_export_update_live(st);
    rata_config_save(st);
    ws->var_sig = rata_variant_signature(st);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* Something the variants depend on changed (a node or wire deleted, undo...): make the
   derived wires again */
static void variant_poll(HWND hwnd, RataWinState* ws) {
    uint32_t sig = rata_variant_signature(ws->app);
    if (sig == ws->var_sig) return;
    rata_variant_rebuild(ws->app);
    variant_resync(hwnd, ws, NULL);
}

static void toast_utf8(RataWinState* ws, const char* msg, DWORD ms) {
    wchar_t w[200];
    MultiByteToWideChar(CP_UTF8, 0, msg, -1, w, 200);
    set_toast(ws, w, ms);
}

static void variant_switch_ui(HWND hwnd, RataWinState* ws, int v, int pos) {
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || pos < 0 || pos >= st->variants[v].n_pos) return;
    if (st->variants[v].active == pos) return;
    const RataNode* before = nodes_before(st);
    rata_variant_switch(st, v, pos);
    variant_resync(hwnd, ws, before);
    wchar_t msg[96], nm[48];
    MultiByteToWideChar(CP_UTF8, 0, st->variants[v].name, -1, nm, 48);
    swprintf(msg, 96, L"%ls · position %d", nm, pos + 1);
    set_toast(ws, msg, 1200);
}

/* The next key typed becomes position p's key (see vhotkey_capture_key) */
static void variant_key_capture(HWND hwnd, RataWinState* ws, int v, int p) {
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || p < 0 || p >= st->variants[v].n_pos) return;
    ws->vhk_cap = v * RATA_VARIANT_MAX_POS + p;
    vhotkeys_sync(hwnd, ws);   /* none registered while one is typed, so every key reaches RATA */
    char lbl[RATA_VARIANT_POS_NAME];
    wchar_t wl[RATA_VARIANT_POS_NAME], msg[128];
    rata_variant_pos_label(&st->variants[v], p, lbl, (int)sizeof(lbl));
    MultiByteToWideChar(CP_UTF8, 0, lbl, -1, wl, RATA_VARIANT_POS_NAME);
    swprintf(msg, 128, L"Press the key for %ls%ls (Esc: cancel, Delete: none)", st->variants[v].pos_name[p][0] ? L"" : L"position ", wl);
    set_toast(ws, msg, 8000);
    InvalidateRect(hwnd, NULL, FALSE);
}

static void variant_add_pos_ui(HWND hwnd, RataWinState* ws, int v) {
    const char* err = NULL;
    const RataNode* before = nodes_before(ws->app);
    if (!rata_variant_add_position(ws->app, v, &err)) {
        if (err) toast_utf8(ws, err, 2600);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    variant_resync(hwnd, ws, before);
    wchar_t msg[96];
    swprintf(msg, 96, L"Position %d: changes made now stay in it", ws->app->variants[v].active + 1);
    set_toast(ws, msg, 2400);
}

static void variant_delete_pos_ui(HWND hwnd, RataWinState* ws, int v, int pos) {
    const RataNode* before = nodes_before(ws->app);
    if (!rata_variant_delete_position(ws->app, v, pos)) return;
    variant_resync(hwnd, ws, before);
    set_toast(ws, L"Position deleted", 1400);
}

static void variant_dissolve_ui(HWND hwnd, RataWinState* ws, int v) {
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used) return;
    int n_pos = st->variants[v].n_pos;
    const RataNode* before = nodes_before(st);
    rata_variant_dissolve(st, v);
    variant_resync(hwnd, ws, before);
    set_toast(ws, n_pos > 1 ? L"Variant removed: the shown position stays as plain nodes (Ctrl+Z brings it back)"
                            : L"Variant removed: its nodes stay, wired as before", 3200);
}

static void variant_create_ui(HWND hwnd, RataWinState* ws) {
    const char* err = NULL;
    int v = rata_variant_create(ws->app, ws->sel_nodes, ws->sel_notes, &err);
    if (v < 0) {
        if (err) toast_utf8(ws, err, 3000);
        InvalidateRect(hwnd, NULL, FALSE);
        return;
    }
    variant_resync(hwnd, ws, NULL);
    set_toast(ws, L"Variant created · double-click it to edit its positions", 2400);
}

/* Position keys: with Ctrl / Alt / Shift, F-keys or the numpad they are global (registered
   with Windows); a bare letter or digit works while RATA has the focus */
#define RATA_VHOTKEY_BASE (RATA_HOTKEY_BASE + RATA_MAX_WIRES)   /* right after the Layout views' */

static void vhotkeys_sync(HWND hwnd, RataWinState* ws) {
    bool capturing = ws->vhk_cap >= 0 || ws->hk_cap_wire >= 0 || ws->mk_cap >= 0;
    uint32_t sig = 2166136261u;
    for (int v = 0; v < rata_top.variants && !capturing; ++v) {
        const RataVariant* va = &ws->app->variants[v];
        if (!va->used) continue;
        for (int p = 0; p < va->n_pos; ++p) {
            if (va->hotkey[p] && rata_hotkey_global_ok(va->hotkey[p])) sig = (sig ^ ((uint32_t)(v * 16 + p) * 65536u + va->hotkey[p])) * 16777619u;
        }
    }
    if (capturing) sig = 0;
    if (sig == ws->vhk_sig) return;
    ws->vhk_sig = sig;
    for (int k = 0; k < rata_top.variants * RATA_VARIANT_MAX_POS; ++k) {
        if (ws->vhk_reg[k]) { UnregisterHotKey(hwnd, RATA_VHOTKEY_BASE + k); ws->vhk_reg[k] = false; }
    }
    if (capturing) return;
    for (int v = 0; v < rata_top.variants; ++v) {
        const RataVariant* va = &ws->app->variants[v];
        if (!va->used) continue;
        for (int p = 0; p < va->n_pos; ++p) {
            uint16_t hk = va->hotkey[p];
            if (!hk || !rata_hotkey_global_ok(hk)) continue;
            int k = v * RATA_VARIANT_MAX_POS + p;
            if (RegisterHotKey(hwnd, RATA_VHOTKEY_BASE + k, (UINT)(hk >> 8) | MOD_NOREPEAT, hk & 0xFFu)) ws->vhk_reg[k] = true;
        }
    }
}

static void vhotkeys_unregister_all(HWND hwnd, RataWinState* ws) {
    for (int k = 0; k < rata_top.variants * RATA_VARIANT_MAX_POS; ++k) {
        if (ws->vhk_reg[k]) { UnregisterHotKey(hwnd, RATA_VHOTKEY_BASE + k); ws->vhk_reg[k] = false; }
    }
    ws->vhk_sig = 0;
}

/* A key typed while a position's key is being set */
static void vhotkey_capture_key(HWND hwnd, RataWinState* ws, WPARAM vk) {
    int v = ws->vhk_cap / RATA_VARIANT_MAX_POS, p = ws->vhk_cap % RATA_VARIANT_MAX_POS;
    RataAppState* st = ws->app;
    if (v < 0 || v >= RATA_MAX_VARIANTS || !st->variants[v].used || p >= st->variants[v].n_pos) { ws->vhk_cap = -1; return; }
    if (rata_hotkey_is_modifier(vk)) return;   /* wait for the key */
    UINT mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;
    if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
    if (vk == VK_ESCAPE && !mods) {
        set_toast(ws, L"Key not changed", 1200);
    } else if ((vk == VK_BACK || vk == VK_DELETE) && !mods) {
        st->variants[v].hotkey[p] = 0;
        rata_config_save(st);
        set_toast(ws, L"Key cleared", 1200);
    } else if (vk == VK_F12 && !mods) {
        set_toast(ws, L"F12 is reserved by Windows: add Ctrl, Alt or Shift", 2400);
        return;   /* still waiting */
    } else {
        uint16_t hk = (uint16_t)((vk & 0xFFu) | (mods << 8));
        wchar_t name[48], msg[200];
        rata_hotkey_name(hk, name, 48);
        /* One key, one job: a key another position (of any variant), a Layout view or the
           piano holds is refused */
        RataHotkeyOwner self = { RATA_HKO_POSITION, v, p };
        char owner[160];
        if (rata_hotkey_owner(st, hk, &self, NULL, owner, (int)sizeof(owner))) {
            wchar_t wo[160];
            MultiByteToWideChar(CP_UTF8, 0, owner, -1, wo, 160);
            swprintf(msg, 200, L"%ls is already used by %ls: press another key", name, wo);
            set_toast(ws, msg, 3200);
            InvalidateRect(hwnd, NULL, FALSE);
            return;   /* still waiting */
        }
        st->variants[v].hotkey[p] = hk;
        rata_config_save(st);
        char lbl[RATA_VARIANT_POS_NAME];
        wchar_t wl[RATA_VARIANT_POS_NAME];
        rata_variant_pos_label(&st->variants[v], p, lbl, (int)sizeof(lbl));
        MultiByteToWideChar(CP_UTF8, 0, lbl, -1, wl, RATA_VARIANT_POS_NAME);
        if (rata_hotkey_global_ok(hk)) swprintf(msg, 200, L"%ls switches to %ls, also from other apps", name, wl);
        else swprintf(msg, 200, L"%ls switches to %ls while RATA has the focus", name, wl);
        set_toast(ws, msg, 2800);
    }
    ws->vhk_cap = -1;
    vhotkeys_sync(hwnd, ws);
    hotkeys_sync(hwnd, ws);
    InvalidateRect(hwnd, NULL, FALSE);
}

/* A key pressed in RATA that switches a position (keys Windows does not deliver as hotkeys) */
static bool vhotkey_local(HWND hwnd, RataWinState* ws, WPARAM vk) {
    UINT mods = 0;
    if (GetKeyState(VK_CONTROL) & 0x8000) mods |= MOD_CONTROL;
    if (GetKeyState(VK_MENU) & 0x8000)    mods |= MOD_ALT;
    if (GetKeyState(VK_SHIFT) & 0x8000)   mods |= MOD_SHIFT;
    uint16_t hk = (uint16_t)((vk & 0xFFu) | (mods << 8));
    for (int v = 0; v < rata_top.variants; ++v) {
        const RataVariant* va = &ws->app->variants[v];
        if (!va->used) continue;
        for (int p = 0; p < va->n_pos; ++p) {
            if (va->hotkey[p] != hk || ws->vhk_reg[v * RATA_VARIANT_MAX_POS + p]) continue;
            variant_switch_ui(hwnd, ws, v, p);
            return true;
        }
    }
    return false;
}

/* The mouse was taken away in the middle of a drag (another window, Alt+Tab, a Windows prompt),
   or Esc was pressed (revert: back to how the drag began). Without this the drag would go on
   with no button held. */
static void end_drags(HWND hwnd, RataWinState* ws, bool revert) {
    RataAppState* st = ws->app;
    bool insp = ws->insp_drag_slider != 0 || ws->eq_drag_pt >= 0 || ws->scr_crop_drag_mode >= 0 || ws->lay_drag_wire >= 0;
    bool map  = ws->dragging_nodes || ws->note_drag >= 0;
    bool any  = insp || map || ws->panel_drag_pending || ws->wiring || ws->marquee || ws->panning;
    ws->note_title_te.mouse_sel = false;
    ws->note_mouse_sel          = false;
    ws->modal_te.mouse_sel      = false;
    ws->lib.search_te.mouse_sel = false;
    if (!any) return;
    if (revert && insp) {
        int n = ws->drag0_node;
        if (n >= 0 && st->nodes[n].used && st->nodes[n].kind == ws->drag0_nd.kind) st->nodes[n] = ws->drag0_nd;
        for (int w = 0; w < rata_top.wires; ++w) {
            RataWire* a = &st->wires[w];
            const RataWire* b = &ws->drag0_wires[w];
            if (a->used && b->used && a->src_node == b->src_node && a->dst_node == b->dst_node) *a = *b;
        }
    }
    if (revert && ws->dragging_nodes) {
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (st->nodes[i].used && ws->sel_nodes[i]) { st->nodes[i].x = ws->drag_start_x[i]; st->nodes[i].y = ws->drag_start_y[i]; }
        }
    }
    if (revert && map) {
        for (int n = 0; n < rata_top.notes; ++n) {
            if (st->notes[n].used && ws->sel_notes[n] && !ws->note_resizing) { st->notes[n].x = ws->note_start_x[n]; st->notes[n].y = ws->note_start_y[n]; }
        }
        if (ws->note_resizing && ws->note_drag >= 0) { st->notes[ws->note_drag].w = ws->note_drag_w0; st->notes[ws->note_drag].h = ws->note_drag_h0; }
    }
    ws->insp_drag_slider   = 0;
    ws->eq_drag_pt         = -1;
    ws->scr_crop_drag_mode = -1;
    ws->lay_drag_wire      = -1;
    ws->panel_drag_pending = false;
    ws->panel_dragging     = false;
    ws->wiring             = false;
    ws->hov_pin_node       = -1;
    ws->note_drag          = -1;
    ws->note_resizing      = false;
    ws->dragging_nodes     = false;
    ws->panning            = false;
    ws->marquee            = false;
    if (GetCapture() == hwnd) release_mouse(ws);
    if (insp) {
        int sni = get_active_insp_node(ws);
        if (sni >= 0 && st->nodes[sni].kind == RATA_NODE_SCREEN)          sync_screen_node_preview_and_layouts(st, sni);
        else if (sni >= 0 && st->nodes[sni].kind == RATA_NODE_VIDEO_PROC) refresh_video_node(st, sni);
        else if (sni >= 0 && st->nodes[sni].kind == RATA_NODE_LAYOUT)     rata_screen_preview_sync(sni, st);
        rata_export_update_live(st);
        rata_audio_sync(ws->audio);
    }
    rata_config_save(st);
    SetCursor(LoadCursor(NULL, IDC_ARROW));
    InvalidateRect(hwnd, NULL, FALSE);
}

/* 0 nothing is being recorded or sent, 1 sound only, 2 with video (the display has to stay on) */
static int recording_or_live(const RataWinState* ws) {
    const RataAppState* st = ws->app;
    int act = 0;
    for (int k = 0; k < rata_top.nodes; ++k) {
        if (!st->nodes[k].used || !rata_share_mine(st->nodes[k].owner)) continue;
        bool on = false;
        if (st->nodes[k].kind == RATA_NODE_EXPORT) {
            RataExportStatus es;
            rata_export_get_status(k, &es);
            on = es.recording || es.finishing;
        } else if (st->nodes[k].kind == RATA_NODE_STREAM) {
            on = rata_stream_is_live(k);
        }
        if (!on) continue;
        if (act < 1) act = 1;
        for (int w = 0; w < rata_top.wires; ++w) {
            const RataWire* wr = &st->wires[w];
            if (wr->used && wr->dst_node == k && wr->src_node >= 0 && st->nodes[wr->src_node].kind == RATA_NODE_VIDEO_ENC) act = 2;
        }
    }
    return act;
}

/* A recording or a stream that fails says so at once, whatever the inspector is showing */
static bool tell_failures(RataWinState* ws) {
    static bool told[RATA_MAX_NODES];
    const RataAppState* st = ws->app;
    bool said = false;
    for (int k = 0; k < rata_top.nodes; ++k) {
        const RataNode* nd = &st->nodes[k];
        bool err = false;
        char why[160] = "";
        if (nd->used && nd->kind == RATA_NODE_EXPORT) {
            RataExportStatus es;
            rata_export_get_status(k, &es);
            err = es.has_error;
            snprintf(why, sizeof(why), "%s", es.status_text);
        } else if (nd->used && nd->kind == RATA_NODE_STREAM) {
            RataStreamStatus ss;
            rata_stream_get_status(k, &ss);
            err = ss.has_error;
            snprintf(why, sizeof(why), "%s", ss.status_text);
        }
        if (err && !told[k] && get_active_insp_node(ws) != k) {
            char    line[240];
            wchar_t wl[128];
            snprintf(line, sizeof(line), "%.60s: %.60s", nd->name, why[0] ? why : "failed");
            if (MultiByteToWideChar(CP_UTF8, 0, line, -1, wl, 128) > 0) { set_toast(ws, wl, 10000); said = true; }
        }
        told[k] = err;
    }
    return said;
}

/* Windows must not go to sleep in the middle of a recording nobody is touching */
static void keep_awake(RataWinState* ws, int act) {
    if (act == ws->awake) return;
    ws->awake = act;
    SetThreadExecutionState(ES_CONTINUOUS | (act >= 1 ? ES_SYSTEM_REQUIRED : 0u) | (act >= 2 ? ES_DISPLAY_REQUIRED : 0u));
}

/* The control panel of the ASIO driver of a bus: that bus, with its settings */
static void show_bus(HWND hwnd, RataWinState* ws, uint32_t bus_id) {
    RataAppState* st = ws->app;
    ShowWindow(hwnd, IsIconic(hwnd) ? SW_RESTORE : SW_SHOW);
    SetForegroundWindow(hwnd);
    if (ws->modal_mode != MODAL_NONE || GetCapture() == hwnd) return;
    if (ws->menu.open) rata_menu_close(&ws->menu);
    int n = -1;
    for (int i = 0; i < rata_top.nodes && n < 0; ++i) {
        if (st->nodes[i].kind == RATA_NODE_BUS && st->nodes[i].bus_id == bus_id && rata_canvas_node_shown(st, i)) n = i;
    }
    if (n < 0) {
        set_toast(ws, L"The bus of that program is not on this map: add it from Buses", 3000);
    } else {
        clear_selection(ws);
        ws->sel_nodes[n]  = true;
        ws->insp_node_idx = n;
        ws->insp_scroll   = 0;
        map_fit(hwnd, ws, true);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* ---- Shared workspace ----
   rata_share finds by itself what changed here and tells it; this keeps it from doing so in the middle of a drag, says
   what is being held, brings the engines in line with what others did, and draws them (rata_team). As a guest the own
   map waits in ws->own, and in its file, which is not written meanwhile. */

static RECT team_area(const RataWinState* ws) {
    RECT r = get_base_vp(ws);
    if (ws->left_open && !IsRectEmpty(&ws->r_bus_panel)) r.left = ws->r_bus_panel.right;
    if (get_active_insp_node(ws) >= 0 && !IsRectEmpty(&ws->r_insp_panel)) r.right = ws->r_insp_panel.left;
    return r;
}

/* Where on the map the others may be seen, and this mouse told */
static RECT team_visible(const RataWinState* ws) {
    RECT a = team_area(ws), vp = get_canvas_vp(ws), r;
    if (!IntersectRect(&r, &a, &vp)) SetRectEmpty(&r);
    return r;
}

static void team_name(const RataWinState* ws, int no, char* out, size_t cap) {
    const RataPerson* p = rata_share_person(ws->share, no);
    snprintf(out, cap, "%s", p ? p->name : "Someone else");
}

/* What is being dragged or typed here */
static int share_holds(const RataWinState* ws, RataHold* h) {
    int n = 0;
    if (ws->dragging_nodes) {
        for (int i = 0; i < rata_top.nodes; ++i) if (ws->sel_nodes[i] && ws->app->nodes[i].used) h[n++] = (RataHold){ (uint16_t)i, 0, 0u, 0u };
    }
    if (ws->dragging_nodes || ws->note_drag >= 0) {
        for (int i = 0; i < rata_top.notes; ++i)
            if ((ws->sel_notes[i] || i == ws->note_drag) && ws->app->notes[i].used) h[n++] = (RataHold){ (uint16_t)(i | 0x8000), 0, 0u, 0u };
    }
    int      node = get_active_insp_node(ws);
    uint32_t key  = 0u;
    const int d = ws->insp_drag_slider, id = ws->modal_param_id;
    if (d >= FX_DRAG_VALUE)                 key = 0x10000u | (uint32_t)(100 + d - FX_DRAG_VALUE);
    else if (d == 29)                       key = 0x50000u | (uint32_t)ws->lay_op_wire;
    else if (d && d != 33)                  key = 0x10000u | (uint32_t)d;
    else if (ws->eq_drag_pt >= 0)           key = 0x20000u | (uint32_t)ws->eq_drag_kind;
    else if (ws->scr_crop_drag_mode >= 0)   key = 0x30000u;
    else if (ws->lay_drag_wire >= 0)        key = 0x40000u | (uint32_t)ws->lay_drag_wire;
    switch (ws->modal_mode) {
    case MODAL_DSP_VAL:
        node = ws->modal_node_idx;
        key  = id >= FX_MODAL_CURVE ? 0x20000u | (uint32_t)((id >> 8) & 0xFF) : id >= FX_MODAL_PARAM ? 0x10000u | (uint32_t)(100 + (id & 0xFF)) : 0x60000u | (uint32_t)id;
        break;
    case MODAL_RENAME_NODE:   node = ws->modal_bus_idx;  key = 0x70000u; break;
    case MODAL_STREAM_SERVER:
    case MODAL_STREAM_KEY:
    case MODAL_SRC_TEXT:
    case MODAL_EXPORT_DIR:
    case MODAL_EXPORT_NAME:   node = ws->modal_node_idx; key = 0x70000u | (uint32_t)ws->modal_mode; break;
    case MODAL_NOTE:
        if (ws->note_edit >= 0) h[n++] = (RataHold){ (uint16_t)(ws->note_edit | 0x8000), 0, 0u, 0u };
        break;
    default: break;
    }
    if (key && node >= 0) h[n++] = (RataHold){ (uint16_t)node, 0, key, 0u };
    return n;
}

/* The label of the control the mouse is on: its row, or the last one above it */
static uint32_t share_mark(const RataWinState* ws) {
    const RataNoteAnchor* best = NULL;
    for (int i = 0; i < ws->notes_ui.n_anchors; ++i) {
        const RataNoteAnchor* a = &ws->notes_ui.anchors[i];
        if (a->r.top > ws->mouse_y || (a->r.bottom >= ws->mouse_y && a->r.left > ws->mouse_x)) continue;
        if (!best || a->r.top > best->r.top + 4 || (a->r.top > best->r.top - 4 && a->r.left > best->r.left)) best = a;
    }
    return best ? rata_share_key(best->key) : 0u;
}

static void share_let_go(HWND hwnd, RataWinState* ws, int who) {
    char name[RATA_LAN_NAME], s[120];
    team_name(ws, who, name, sizeof(name));
    if (ws->modal_mode != MODAL_NONE) { ws->modal_mode = MODAL_NONE; ws->note_edit = -1; ws->replace_node = -1; }
    end_drags(hwnd, ws, true);
    snprintf(s, sizeof(s), "%s is changing that right now", name);
    rata_team_alert(&ws->team, who, s, (POINT){ ws->mouse_x, ws->mouse_y });
    InvalidateRect(hwnd, NULL, FALSE);
}

static void share_before(void* ctx) { RataWinState* ws = (RataWinState*)ctx; ws->share_was = nodes_before(ws->app); }

/* Host: what a guest can't change, because of what it is doing here */
static bool share_allow(void* ctx, int t, int slot, const void* was, const void* now) {
    RataWinState* ws = (RataWinState*)ctx;
    if (t == RATA_T_NODES && was) {
        const RataNode* a = (const RataNode*)was;
        if (!now && a->kind == RATA_NODE_STREAM && rata_share_mine(ws->app->nodes[slot].owner) && ws->app->nodes[slot].str_cam_reg != RATA_VCAM_UNREGISTERED) return false;
        if (!node_is_recording(ws->app, slot)) return true;
        if (!now) return false;
        static RataNode b;
        b = *(const RataNode*)now;
        b.x = a->x; b.y = a->y;
        return memcmp(a, &b, sizeof(b)) == 0;
    }
    if (t == RATA_T_BUSES && was) {
        const RataBus *a = (const RataBus*)was, *b = (const RataBus*)now;
        if (ws->app->buses[slot].registered && rata_share_mine(ws->app->buses[slot].owner) && (!b || b->id != a->id || strcmp(a->name, b->name) != 0)) return false;
    }
    return true;
}

/* Something of the map changed in other hands */
static void share_map_changed(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    /* What was being dragged or typed may be gone */
    if (ws->wiring && !st->nodes[ws->wire_src_node].used) end_drags(hwnd, ws, false);
    if (ws->note_edit >= 0 && !st->notes[ws->note_edit].used) { ws->note_edit = -1; ws->modal_mode = MODAL_NONE; }
    const bool node_modal = ws->modal_mode == MODAL_DSP_VAL || ws->modal_mode == MODAL_STREAM_SERVER || ws->modal_mode == MODAL_STREAM_KEY || ws->modal_mode == MODAL_SRC_TEXT || ws->modal_mode == MODAL_EXPORT_NAME || ws->modal_mode == MODAL_EXPORT_DIR;
    if (node_modal && ws->modal_node_idx >= 0 && !st->nodes[ws->modal_node_idx].used) ws->modal_mode = MODAL_NONE;
    if (ws->insp_node_idx >= 0 && !st->nodes[ws->insp_node_idx].used && (ws->insp_drag_slider || ws->eq_drag_pt >= 0 || ws->scr_crop_drag_mode >= 0 || ws->lay_drag_wire >= 0)) end_drags(hwnd, ws, false);
    for (int n = 0; n < rata_top.notes; ++n) if (!st->notes[n].used) ws->sel_notes[n] = false;
    if (ws->note_drag >= 0 && !st->notes[ws->note_drag].used) end_drags(hwnd, ws, false);
    if (ws->replace_node >= 0 && !st->nodes[ws->replace_node].used) ws->replace_node = -1;
    if (ws->menu.open && ws->menu.root_group != RATA_GRP_ROOT && ws->menu.root_group != RATA_GRP_PERSON && ws->share_was) {
        /* It may be about something that is not there any more */
        for (int i = 0; i < rata_top.nodes; ++i) if (ws->share_was[i].used && !st->nodes[i].used) { rata_menu_close(&ws->menu); break; }
    }
    rata_asio_sync_registry(st, rata_share_mine);
    rata_stream_sync_cameras(st);
    variant_resync(hwnd, ws, ws->share_was);
    ws->share_told = rata_config_edits();
}

/* The map of the window is another one from here on */
static void share_other_map(HWND hwnd, RataWinState* ws, const RataNode* before) {
    RataAppState* st = ws->app;
    rata_canvas_set_scope(st->map_scope);
    ws->anim.active = false;
    clear_selection(ws);
    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
    ws->notes_ui.open_node = ws->notes_ui.open_param_node = -1;
    ws->insp_node_idx = -1;
    ws->drag0_node = -1;
    ws->replace_node = -1;
    ws->note_edit = ws->note_drag = -1;
    ws->hk_cap_wire = ws->vhk_cap = ws->mk_cap = -1;
    memset(ws->cv_sel, 0, sizeof(ws->cv_sel));
    rata_analyzer_freeze(false);
    rata_screen_preview_sync(-1, NULL);
    variant_resync(hwnd, ws, before);
}

static void share_leave(HWND hwnd, RataWinState* ws) {
    RataAppState* st = ws->app;
    if (!ws->share) return;
    simplify_stop(ws);
    end_drags(hwnd, ws, false);
    if (ws->menu.open) rata_menu_close(&ws->menu);
    ws->modal_mode = MODAL_NONE;
    const bool guest = !rata_share_is_host(ws->share);
    if (!guest) rata_share_tell(ws->share);
    if (guest) {
        for (int i = 0; i < rata_top.nodes; ++i) {
            if (!st->nodes[i].used) continue;
            if (st->nodes[i].kind == RATA_NODE_EXPORT) rata_export_stop(i);
            if (st->nodes[i].kind == RATA_NODE_STREAM) rata_stream_stop(i);
        }
        if (st->map_scope) variant_panel_close(hwnd, ws);
    }
    rata_netvid_sync(NULL);
    rata_files_end();
    free(s_med_far);
    s_med_far = NULL;
    rata_export_far(-1, NULL);
    rata_stream_far(-1, NULL);
    memset(ws->share_sum, 0, sizeof(ws->share_sum));
    rata_share_close(ws->share);
    ws->share = NULL;
    rata_remote_stop();
    memset(ws->share_port, 0, sizeof(ws->share_port));
    memset(ws->share_port_told, 0, sizeof(ws->share_port_told));
    rata_team_end(&ws->team);
    ws->n_hold = 0;
    if (guest && ws->own) {
        const RataNode* before = nodes_before(st);
        const RataViewConfig cfg = st->cfg;
        memcpy(&ws->own->devs, &st->devs, sizeof(st->devs));
        memcpy(st, ws->own, sizeof(*st));
        st->cfg = cfg;                       /* the theme, the size of the window...: of the program, not of the map */
        st->cfg.zoom = ws->own->cfg.zoom; st->cfg.pan_x = ws->own->cfg.pan_x; st->cfg.pan_y = ws->own->cfg.pan_y;
        rata_undo_free(&ws->undo);
        ws->undo = ws->own_undo;
        memset(&ws->own_undo, 0, sizeof(ws->own_undo));
        free(ws->own);
        ws->own = NULL;
        rata_config_hold(false);
        rata_variant_rebuild(st);
        share_other_map(hwnd, ws, before);
        rata_undo_rebase(&ws->undo, st);
    } else {
        variant_resync(hwnd, ws, NULL);
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* What records or is live here, told to everyone: they see it as if it were theirs. And what others said goes when they do */
typedef struct MediaSaid { uint32_t node, pad; RataMediaInfo info; RataMediaNow now; } MediaSaid;

static void share_states(RataWinState* ws, bool again) {
    const RataAppState* st = ws->app;
    if (again) memset(ws->share_sum, 0, sizeof(ws->share_sum));
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        const bool ex = nd->kind == RATA_NODE_EXPORT;
        int who;
        if (nd->used && rata_node_is_media(nd)) {
            if (rata_canvas_node_elsewhere(st, nd, &who)) { if (who < 0 && s_med_far) s_med_far[i].known = false; continue; }
            MediaSaid m;
            memset(&m, 0, sizeof(m));
            m.node = (uint32_t)i;
            if (!rata_media_peek(nd->dev_id + 4, &m.info) || !rata_media_now(nd->dev_id + 4, &m.now)) continue;
            const double pos = m.now.pos;
            m.now.pos = 0.0;
            uint32_t h = 2166136261u ^ nd->med.seek_n;
            for (uint32_t k = 0u; k < sizeof(m); ++k) h = (h ^ ((const uint8_t*)&m)[k]) * 16777619u;
            if (h == ws->share_sum[i]) continue;
            ws->share_sum[i] = h;
            m.now.pos = pos;
            rata_share_send(ws->share, -1, SHARE_M_MEDIA, &m, sizeof(m), false);
            continue;
        }
        if (!nd->used || (!ex && nd->kind != RATA_NODE_STREAM)) { if (ws->share_sum[i]) { ws->share_sum[i] = 0u; } rata_export_far(i, NULL); rata_stream_far(i, NULL); continue; }
        if (rata_canvas_node_elsewhere(st, nd, &who)) { if (who < 0) { rata_export_far(i, NULL); rata_stream_far(i, NULL); } continue; }
        struct { uint32_t node, pad; union { RataExportStatus e; RataStreamStatus s; } u; } m;
        memset(&m, 0, sizeof(m));
        m.node = (uint32_t)i;
        if (ex) rata_export_get_status(i, &m.u.e); else rata_stream_get_status(i, &m.u.s);
        const uint32_t len = 8u + (uint32_t)(ex ? sizeof(m.u.e) : sizeof(m.u.s));
        uint32_t h = 2166136261u;
        for (uint32_t k = 0u; k < len; ++k) h = (h ^ ((const uint8_t*)&m)[k]) * 16777619u;
        if (h == ws->share_sum[i]) continue;
        ws->share_sum[i] = h;
        rata_share_send(ws->share, -1, ex ? SHARE_M_REC : SHARE_M_LIVE, &m, len, false);
    }
}

/* Where the sound and the pictures of everyone go: each tells the port it has */

static void share_ports(RataWinState* ws) {
    const uint16_t port = rata_remote_port();
    for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) {
        const RataPerson* p = rata_share_person(ws->share, i);
        if (!p) { ws->share_port[i] = 0; ws->share_port_told[i] = false; }
        else if (i != rata_share_me(ws->share) && !ws->share_port_told[i] && port) {
            rata_share_send(ws->share, i, SHARE_M_PORT, &port, sizeof(port), false);
            ws->share_port_told[i] = true;
        }
        rata_remote_key(rata_share_media(ws->share));
        rata_remote_peer(i, !p ? 0u : i == 0 && !rata_share_is_host(ws->share) ? ws->join.ip : p->ip, ws->share_port[i]);
    }
}

static void share_other(void* ctx, int from, uint8_t type, const uint8_t* data, uint32_t len) {
    RataWinState* ws = (RataWinState*)ctx;
    if (from < 0 || from >= RATA_SHARE_PEOPLE) return;
    RataAppState* st = ws->app;
    if (type == SHARE_M_PORT && len == sizeof(uint16_t)) { memcpy(&ws->share_port[from], data, len); ws->share_people = true; return; }
    if (type >= RATA_FILES_MSG) { if (rata_files_msg(ws->share, st, from, type, data, len)) ws->share_file = true; return; }
    if (type == SHARE_M_SAID && len > 0u && len < 400u) {
        char s[400];
        memcpy(s, data, len);
        s[len] = '\0';
        toast_utf8(ws, s, 2600);
        return;
    }
    uint32_t node = 0u;
    if (len < 4u) return;
    memcpy(&node, data, type == SHARE_M_REC || type == SHARE_M_LIVE || type == SHARE_M_MEDIA ? 4u : 2u);
    if (node >= RATA_MAX_NODES || !st->nodes[node].used) return;
    const bool mine = rata_share_mine(st->nodes[node].owner);
    if (type == SHARE_M_MEDIA && len == sizeof(MediaSaid) && !mine && rata_share_owner(ws->share, st->nodes[node].owner) == from) {
        MediaSaid m;
        memcpy(&m, data, sizeof(m));
        m.info.acodec[sizeof(m.info.acodec) - 1] = m.info.vcodec[sizeof(m.info.vcodec) - 1] = '\0';
        const bool sane = m.info.dur >= 0.0 && m.info.dur < 1e7 && m.now.pos >= 0.0 && m.now.pos < 1e7 && m.now.from >= 0.0 && m.now.from <= m.now.to && m.now.to < 1e7;
        if (!s_med_far) s_med_far = (MediaFar*)calloc(RATA_MAX_NODES, sizeof(MediaFar));
        if (s_med_far && sane) s_med_far[node] = (MediaFar){ m.info, m.now, GetTickCount(), true };
        ws->share_drawn = true;
    } else if ((type == SHARE_M_REC || type == SHARE_M_LIVE) && !mine && rata_share_owner(ws->share, st->nodes[node].owner) == from) {
        if (type == SHARE_M_REC && len == 8u + sizeof(RataExportStatus) && st->nodes[node].kind == RATA_NODE_EXPORT) {
            RataExportStatus e;
            memcpy(&e, data + 8, sizeof(e));
            e.enc_text[sizeof(e.enc_text) - 1] = e.status_text[sizeof(e.status_text) - 1] = '\0';
            rata_export_far((int)node, &e);
        } else if (type == SHARE_M_LIVE && len == 8u + sizeof(RataStreamStatus) && st->nodes[node].kind == RATA_NODE_STREAM) {
            RataStreamStatus s;
            memcpy(&s, data + 8, sizeof(s));
            s.enc_text[sizeof(s.enc_text) - 1] = s.status_text[sizeof(s.status_text) - 1] = '\0';
            rata_stream_far((int)node, &s);
        }
        ws->share_drawn = true;
    } else if (type == SHARE_M_DO && len == sizeof(ShareDo) && mine) {
        ShareDo d;
        char    said[200], line[300], name[RATA_LAN_NAME];
        memcpy(&d, data, sizeof(d));
        node_do_here(ws, d, said, sizeof(said));
        if (said[0]) {
            rata_share_send(ws->share, from, SHARE_M_SAID, said, (uint32_t)strlen(said), false);
            team_name(ws, from, name, sizeof(name));
            snprintf(line, sizeof(line), "%s: %s", name, said);
            toast_utf8(ws, line, 2600);
        }
        share_states(ws, false);
        ws->share_drawn = true;
    } else if (type == SHARE_M_KEY_ASK && len == sizeof(ShareDo) && rata_share_is_host(ws->share) && st->nodes[node].kind == RATA_NODE_STREAM &&
               rata_share_owner(ws->share, st->nodes[node].owner) == from) {        /* only to the computer that streams it */
        uint8_t m[4 + 256];
        memset(m, 0, sizeof(m));
        memcpy(m, data, 4u);
        memcpy(m + 4, st->nodes[node].str_key, 255u);
        rata_share_send(ws->share, from, SHARE_M_KEY, m, sizeof(m), false);
        SecureZeroMemory(m, sizeof(m));
    } else if (type == SHARE_M_KEY && len == 4u + 256u && from == 0 && mine) {
        char msg[160] = "";
        char k[256];
        memcpy(k, data + 4, 256u);
        k[255] = '\0';
        rata_stream_key((int)node, k);
        const bool ok = rata_stream_start((int)node, st, msg, sizeof(msg));
        rata_stream_key(-1, NULL);
        SecureZeroMemory(k, sizeof(k));
        toast_utf8(ws, ok ? "Live" : msg[0] ? msg : "Cannot go live", ok ? 1800 : 2600);
        share_states(ws, false);
        ws->share_drawn = true;
    }
}

static RataShareHooks share_hooks(RataWinState* ws) {
    RataShareHooks h = { 0 };
    h.ctx = ws; h.allow = share_allow; h.before = share_before; h.other = share_other;
    return h;
}

static void share_begin(HWND hwnd, RataWinState* ws, bool host, const char* password) {
    RataAppState* st = ws->app;
    const RataTeamPrefs* p = rata_team_prefs();
    if (ws->share) return;
    simplify_stop(ws);
    rata_undo_poll(&ws->undo, st, false, GetTickCount(), true);
    const RataShareHooks hk = share_hooks(ws);
    const RataNode* before = nodes_before(st);
    if (host) {
        ws->share = rata_share_host(hwnd, RATA_MSG_SHARE, st, &ws->undo, p->space, p->user, password, p->ban, p->n_ban, &hk);
        if (!ws->share) { set_toast(ws, L"Windows does not let RATA listen on the network", 4000); return; }
        rata_team_start(&ws->team);
        variant_resync(hwnd, ws, before);
        set_toast(ws, L"Shared: others in this network can join it from their map's menu", 4500);
    } else {
        if (recording_or_live(ws)) { set_toast(ws, L"Stop what is recording or live before joining", 3000); return; }
        if (st->map_scope) variant_panel_close(hwnd, ws);
        ws->own = (RataAppState*)malloc(sizeof(RataAppState));
        if (!ws->own) { set_toast(ws, L"Not enough memory", 2600); return; }
        rata_config_flush(st, true);
        memcpy(ws->own, st, sizeof(*st));
        ws->own_undo = ws->undo;
        memset(&ws->undo, 0, sizeof(ws->undo));
        rata_config_hold(true);
        ws->share = rata_share_join(hwnd, RATA_MSG_SHARE, st, &ws->undo, ws->join.ip, ws->join.port, ws->join.name, p->user, password, &hk);
        if (!ws->share) {
            memcpy(st, ws->own, sizeof(*st));
            ws->undo = ws->own_undo;
            memset(&ws->own_undo, 0, sizeof(ws->own_undo));
            free(ws->own);
            ws->own = NULL;
            rata_config_hold(false);
            set_toast(ws, L"That workspace can't be reached", 3000);
            return;
        }
        rata_undo_init(&ws->undo, st);
        rata_team_start(&ws->team);
        share_other_map(hwnd, ws, before);
        set_toast(ws, L"Joining…", 8000);
    }
    rata_netvid_grade(p->pics);
    rata_remote_start(hwnd, RATA_MSG_REMOTE);
    ws->share_told = rata_config_edits();
    InvalidateRect(hwnd, NULL, FALSE);
}

static void share_mouse(HWND hwnd, RataWinState* ws) {
    const RECT  v  = team_visible(ws);
    const POINT pt = { ws->mouse_x, ws->mouse_y };
    float x = 0.0f, y = 0.0f;
    bool on = PtInRect(&v, pt) && !PtInRect(&ws->team.r_box, pt) && !ws->menu.open && ws->modal_mode == MODAL_NONE;
    if (on && GetTickCount() - ws->share_moved > 1500u) {    /* gone from the window without a word */
        POINT c;
        RECT  wr;
        if (GetCursorPos(&c) && GetWindowRect(hwnd, &wr) && !PtInRect(&wr, c)) on = false;
    }
    if (on) rata_canvas_screen_to_world(&ws->app->cfg, get_canvas_vp(ws), (float)pt.x, (float)pt.y, &x, &y);
    rata_share_mouse(ws->share, on, ws->app->map_scope, x, y);
}

static void share_mice(HWND hwnd, RataWinState* ws) {
    rata_team_mice(&ws->team, hwnd, ws->share, ws->app, get_canvas_vp(ws), team_visible(ws), ws->f_sm, ws->modal_mode != MODAL_NONE && !ws->modal_inline);
}

/* The network has something */
static void share_in(HWND hwnd, RataWinState* ws) {
    const bool busy = undo_busy(hwnd, ws);
    rata_share_busy(ws->share, busy);
    if (!busy && ws->share_told != rata_config_edits()) { rata_share_tell(ws->share); ws->share_told = rata_config_edits(); }
    ws->share_was = NULL;
    const uint32_t f = rata_share_pump(ws->share);
    if (f & RATA_SHARE_OVER) {
        char why[140];
        snprintf(why, sizeof(why), "%s", rata_share_why(ws->share));
        share_leave(hwnd, ws);
        toast_utf8(ws, why, 5000);
        return;
    }
    if ((f & (RATA_SHARE_PEOPLE_ | RATA_SHARE_IN)) || ws->share_people) {
        ws->share_people = false;
        share_ports(ws);
        share_states(ws, true);
        rata_audio_sync(ws->audio);
    }
    if (ws->share_file) {                    /* what could not be read before */
        ws->share_file = false;
        ws->share_drawn = true;
        rata_audio_sync(ws->audio);
        rata_export_update_live(ws->app);
        rata_screen_preview_sync(get_active_insp_node(ws), ws->app);
    }
    if (ws->share_drawn) { ws->share_drawn = false; InvalidateRect(hwnd, NULL, FALSE); }
    if (f & RATA_SHARE_MAP) { share_map_changed(hwnd, ws); rata_netvid_sync(ws->app); }
    if (f & RATA_SHARE_IN) {
        char s[140];
        snprintf(s, sizeof(s), "You are in %s. Your own map comes back when you leave", rata_share_name(ws->share));
        toast_utf8(ws, s, 4500);
        map_fit(hwnd, ws, false);
        rata_team_wake(&ws->team);
    }
    if (f & RATA_SHARE_DENIED) {
        ws->n_hold = 0;
        ws->share_no = rata_share_denied(ws->share);
        share_let_go(hwnd, ws, ws->share_no);
    }
    if (f & RATA_SHARE_BACK) set_toast(ws, L"Not all of that could be done: someone else was changing it", 2600);
    if (f & RATA_SHARE_CHAT) rata_team_wake(&ws->team);
    if (f & (RATA_SHARE_CHAT | RATA_SHARE_PEOPLE_ | RATA_SHARE_IN | RATA_SHARE_BACK)) InvalidateRect(hwnd, NULL, FALSE);
    if (f & (RATA_SHARE_MOUSE | RATA_SHARE_PEOPLE_)) share_mice(hwnd, ws);
}

/* Who is being heard now, a bit each */
static uint32_t share_talks(const RataWinState* ws) {
    const RataAppState* st = ws->app;
    uint32_t r = 0u;
    for (int i = 0; i < rata_top.nodes; ++i) {
        if (!st->nodes[i].used || st->nodes[i].kind != RATA_NODE_VOICE) continue;
        const int who = rata_share_owner(ws->share, st->nodes[i].owner);
        float pk[2];
        if (who >= 0 && !st->nodes[i].muted && rata_audio_node_level(ws->audio, i, false, pk, NULL) && (pk[0] > 0.006f || pk[1] > 0.006f)) r |= 1u << who;
    }
    return r;
}

/* After every message: what was done here goes out, what is being done is held */
static void share_after(HWND hwnd, RataWinState* ws, UINT msg) {
    static RataHold h[RATA_MAX_NODES + RATA_MAX_NOTES + 2];
    if (msg == WM_PAINT || msg == WM_NCHITTEST || msg == WM_SETCURSOR || msg == RATA_MSG_SHARE) return;
    int n = share_holds(ws, h);
    const bool busy = undo_busy(hwnd, ws);
    rata_share_busy(ws->share, busy);
    const DWORD now = GetTickCount();
    if (!busy && (ws->share_told != rata_config_edits() || (msg == WM_TIMER && now - ws->share_told_ms > 400u))) {
        ws->share_told    = rata_config_edits();
        ws->share_told_ms = now;
        rata_share_tell(ws->share);
        rata_netvid_sync(ws->app);
        rata_files_sync(ws->share, ws->app);
        share_states(ws, false);
    }
    if (n != ws->n_hold || (n && memcmp(h, ws->hold0, (size_t)(n < 4 ? n : 4) * sizeof(RataHold)) != 0)) {
        memcpy(ws->hold0, h, (size_t)(n < 4 ? n : 4) * sizeof(RataHold));
        ws->n_hold = n;
        int who = -1;
        for (int i = 0; i < n && who < 0; ++i) who = rata_share_held(ws->share, h[i].node, h[i].key, false);
        if (who >= 0) { share_let_go(hwnd, ws, who); n = ws->n_hold = 0; }
        if (n && h[n - 1].key) h[n - 1].mark = share_mark(ws);
        rata_share_hold(ws->share, h, n);
    }
    if (msg == WM_MOUSEMOVE) ws->share_moved = now;
    if (msg == WM_MOUSEMOVE || msg == WM_TIMER) share_mouse(hwnd, ws);
    if (msg == WM_TIMER) {
        bool draw = rata_team_tick(&ws->team);
        const uint32_t talks = share_talks(ws);
        if (talks != ws->team.talks) { ws->team.talks = talks; draw = true; }
        if (ws->team.focus && now / 500u != ws->share_blink) { ws->share_blink = now / 500u; draw = true; }
        if (draw) InvalidateRect(hwnd, NULL, FALSE);
    }
    if (msg != WM_MOUSEMOVE || ws->panning) share_mice(hwnd, ws);
}

/* What the chat and the people take; true: nobody else gets it */
static bool share_takes(HWND hwnd, RataWinState* ws, UINT msg, WPARAM wp, LPARAM lp) {
    RataTeam* t = &ws->team;
    const bool free_ui = ws->modal_mode == MODAL_NONE && !ws->menu.open;
    POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
    switch (msg) {
    case RATA_MSG_SHARE: share_in(hwnd, ws); return true;
    case RATA_MSG_REMOTE: rata_audio_sync(ws->audio); rata_netvid_sync(ws->app); return true;
    case WM_ENDSESSION:  if (wp) share_leave(hwnd, ws); return false;
    case WM_DESTROY:     share_leave(hwnd, ws); return false;
    case WM_MOUSEMOVE: {
        if (t->te.mouse_sel) { rata_te_mouse_move(&t->te, ws->surf.hdc, pt.x); InvalidateRect(hwnd, NULL, FALSE); return true; }
        const bool over = free_ui && GetCapture() != hwnd && PtInRect(&t->r_box, pt);
        int who = -1;
        for (int i = 0; over && i < RATA_SHARE_PEOPLE; ++i) if (PtInRect(&t->r_who[i], pt)) who = i;
        if (over != t->over || who != t->hov_who) { t->over = over; InvalidateRect(hwnd, NULL, FALSE); }
        if (!over) return false;
        ws->mouse_x = pt.x; ws->mouse_y = pt.y;
        return true;
    }
    case WM_LBUTTONDOWN:
    case WM_LBUTTONDBLCLK: {
        if (!free_ui || !PtInRect(&t->r_box, pt)) {
            if (t->focus) { t->focus = false; InvalidateRect(hwnd, NULL, FALSE); }
            return false;
        }
        ws->mouse_x = pt.x; ws->mouse_y = pt.y;
        ws->lib.search_focus = false;
        for (int i = 0; i < RATA_SHARE_PEOPLE; ++i) {
            if (!PtInRect(&t->r_who[i], pt)) continue;
            rata_menu_open_ctx(&ws->menu, RATA_GRP_PERSON, i, pt.x, pt.y + 6, ws->w, ws->h - RATA_SB_H, ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return true;
        }
        t->focus = true;
        if (PtInRect(&t->r_input, pt) && t->buf[0]) {
            rata_te_mouse_down(&t->te, ws->surf.hdc, pt.x, key_down(VK_SHIFT), msg == WM_LBUTTONDBLCLK);
            SetCapture(hwnd);
        }
        rata_team_wake(t);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    }
    case WM_LBUTTONUP:
        if (!t->te.mouse_sel) return false;
        rata_te_mouse_up(&t->te);
        release_mouse(ws);
        return true;
    case WM_RBUTTONDOWN:
        if (ws->modal_mode != MODAL_NONE || !PtInRect(&t->r_box, pt)) return false;
        for (int i = 0; i < RATA_SHARE_PEOPLE; ++i)
            if (PtInRect(&t->r_who[i], pt)) rata_menu_open_ctx(&ws->menu, RATA_GRP_PERSON, i, pt.x, pt.y, ws->w, ws->h - RATA_SB_H, ws->app);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    case WM_MOUSEWHEEL:
        ScreenToClient(hwnd, &pt);
        if (!free_ui || !PtInRect(&t->r_box, pt)) return false;
        t->scroll += GET_WHEEL_DELTA_WPARAM(wp) > 0 ? 3 : -3;
        rata_team_wake(t);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    case WM_SETCURSOR:
        if (LOWORD(lp) != HTCLIENT || !free_ui) return false;
        pt.x = ws->mouse_x; pt.y = ws->mouse_y;
        if (!PtInRect(&t->r_box, pt)) return false;
        SetCursor(LoadCursor(NULL, PtInRect(&t->r_input, pt) ? IDC_IBEAM : t->hov_who >= 0 ? IDC_HAND : IDC_ARROW));
        return true;
    case WM_KEYDOWN:
        if (!free_ui || ws->hk_cap_wire >= 0 || ws->vhk_cap >= 0 || ws->mk_cap >= 0) return false;
        if (!t->focus) {
            if (wp != VK_RETURN || ws->lib.search_focus || GetCapture() == hwnd) return false;
            t->focus = true;
        } else if (wp == VK_RETURN) {
            char s[RATA_SHARE_TEXT * 2];
            if (t->buf[0] && WideCharToMultiByte(CP_UTF8, 0, t->buf, -1, s, (int)sizeof(s), NULL, NULL) > 0) {
                rata_share_say(ws->share, s);
                t->buf[0] = L'\0';
                t->scroll = 0;
                rata_te_reset(&t->te, false);
            } else t->focus = false;
        } else if (wp == VK_ESCAPE) t->focus = false;
        else if (wp == VK_PRIOR)    t->scroll += t->room > 1 ? t->room - 1 : 1;
        else if (wp == VK_NEXT)     t->scroll -= t->room > 1 ? t->room - 1 : 1;
        else {
            bool changed = false;
            rata_te_key(&t->te, hwnd, (UINT)wp, NULL, &changed);
        }
        rata_team_wake(t);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    case WM_CHAR:
        if (!t->focus || !free_ui) return false;
        if (wp != L'\r') rata_te_char(&t->te, (wchar_t)wp, NULL);
        rata_team_wake(t);
        InvalidateRect(hwnd, NULL, FALSE);
        return true;
    default: return false;
    }
}

static void share_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int who) {
    RataTeamPrefs* p = rata_team_prefs();
    RataAppState* st = ws->app;
    switch (res.action) {
    case RATA_ACT_SHARE_START: {
        char name[RATA_LAN_NAME + 16];
        snprintf(name, sizeof(name), "%s", p->space);
        if (!name[0]) snprintf(name, sizeof(name), "%.24s's map", p->user[0] ? p->user : "My");
        open_modal(ws, MODAL_SHARE_NAME, -1, name);
        break;
    }
    case RATA_ACT_SHARE_JOIN: {
        RataLanSpace sp[32];
        const int n = rata_lan_spaces(sp, 32);
        int k = -1;
        for (int i = 0; i < n; ++i) if ((int32_t)(uint32_t)sp[i].id == res.param) k = i;
        if (k < 0) { set_toast(ws, L"That workspace is not being shared any more", 2600); break; }
        ws->join = sp[k];
        open_modal(ws, MODAL_SHARE_USER, 1, p->user);
        break;
    }
    case RATA_ACT_SHARE_STOP: {
        const bool host = rata_share_is_host(ws->share);
        share_leave(hwnd, ws);
        set_toast(ws, host ? L"This map is only yours again" : L"You left. This is your own map", 2600);
        break;
    }
    case RATA_ACT_SHARE_VOICE:
        for (int i = 0; i < rata_top.nodes; ++i) {
            RataNode* nd = &st->nodes[i];
            if (!nd->used || nd->kind != RATA_NODE_VOICE || !rata_share_mine(nd->owner)) continue;
            nd->hidden = !nd->hidden;
            ws->sel_nodes[i] = false;
            if (nd->hidden && ws->insp_node_idx == i) ws->insp_node_idx = -1;
            if (!nd->hidden) { clear_selection(ws); ws->sel_nodes[i] = true; map_fit(hwnd, ws, true); }
            rata_config_save(st);
        }
        break;
    case RATA_ACT_SHARE_GO: {
        float x, y;
        const RataPerson* q = rata_share_person(ws->share, who);
        if (q && q->scope != st->map_scope) {
            if (q->scope && st->variants[q->scope - 1].used) variant_panel_open(hwnd, ws, q->scope - 1); else variant_panel_close(hwnd, ws);
        }
        if (!rata_team_mouse_at(q, st, &x, &y)) { set_toast(ws, L"Their mouse is not on the map now", 2000); break; }
        rata_canvas_animate_to(&st->cfg, &ws->anim, st->cfg.zoom, x, y);
        break;
    }
    case RATA_ACT_SHARE_OUT:
    case RATA_ACT_SHARE_BAN: {
        const RataPerson* q = rata_share_person(ws->share, who);
        if (!q || who <= 0) break;
        const bool ban = res.action == RATA_ACT_SHARE_BAN;
        if (ban) {
            rata_team_ban(q->ip, q->name);
            rata_share_set_bans(ws->share, p->ban, p->n_ban);
            const uint32_t ip = q->ip;
            for (int i = 1; i < RATA_SHARE_PEOPLE; ++i) {       /* everyone at that computer */
                const RataPerson* o = rata_share_person(ws->share, i);
                if (o && o->ip == ip) rata_share_expel(ws->share, i, true);
            }
        } else rata_share_expel(ws->share, who, false);
        rata_team_wake(&ws->team);
        share_mice(hwnd, ws);
        break;
    }
    case RATA_ACT_SHARE_PICS:
        p->pics = res.param;
        rata_team_prefs_save();
        rata_netvid_grade(p->pics);
        if (ws->share) rata_netvid_sync(st);
        break;
    case RATA_ACT_SHARE_UNBAN:
        rata_team_unban(res.param);
        rata_share_set_bans(ws->share, p->ban, p->n_ban);
        set_toast(ws, L"That computer can join again", 2200);
        break;
    default: break;
    }
    InvalidateRect(hwnd, NULL, FALSE);
}

/* The names, one after the other; false: the dialog stays */
static bool share_commit_modal(HWND hwnd, RataWinState* ws) {
    RataTeamPrefs* p = rata_team_prefs();
    char s[RATA_LAN_NAME];
    const char* a = ws->modal_buf;
    while (*a == ' ') a++;
    copy_trunc(s, sizeof(s), a);
    for (size_t n = strlen(s); n > 0 && s[n - 1] == ' ';) s[--n] = '\0';
    if (ws->modal_mode == MODAL_SHARE_PASS) {
        char pass[RATA_LAN_PASS];
        const bool host = ws->modal_bus_idx == 0;
        copy_trunc(pass, sizeof(pass), ws->modal_buf);
        if (!host && !pass[0]) return false;
        if (host) memcpy(ws->share_pass, pass, sizeof(pass));
        ws->modal_mode = MODAL_NONE;
        share_begin(hwnd, ws, host, pass);
        SecureZeroMemory(pass, sizeof(pass));
        if (!host) { SecureZeroMemory(ws->modal_buf, sizeof(ws->modal_buf)); SecureZeroMemory(ws->modal_w, sizeof(ws->modal_w)); }
        return true;
    }
    if (!s[0]) return false;
    if (ws->modal_mode == MODAL_SHARE_NAME) {
        memcpy(p->space, s, sizeof(s));
        open_modal(ws, MODAL_SHARE_USER, 0, p->user);
        return false;
    }
    memcpy(p->user, s, sizeof(s));
    rata_team_prefs_save();
    if (ws->modal_bus_idx == 0) { open_modal(ws, MODAL_SHARE_PASS, 0, ws->share_pass); return false; }
    if (ws->join.locked)        { open_modal(ws, MODAL_SHARE_PASS, 1, ""); return false; }
    ws->modal_mode = MODAL_NONE;
    share_begin(hwnd, ws, false, "");
    return true;
}

/* Only looks for workspaces while the list is in sight */
static void share_look(HWND hwnd, RataWinState* ws) {
    const bool want = !ws->share && ws->menu.open && ws->menu.root_group == RATA_GRP_ROOT && ws->menu.open_sub[0] == RATA_GRP_SHARE;
    if (want == ws->share_looking) return;
    ws->share_looking = want;
    rata_lan_look(hwnd, RATA_MSG_SPACES, want);
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp);

static LRESULT CALLBACK rata_wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    RataWinState* ws = (RataWinState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    LRESULT r = msg == WM_SETCURSOR;
    if (ws && msg == RATA_MSG_SPACES) {
        if (ws->menu.open) { rata_menu_relayout(&ws->menu, ws->app); InvalidateRect(hwnd, NULL, FALSE); }
        return 0;
    }
    if (!ws || !ws->share || !share_takes(hwnd, ws, msg, wp, lp)) r = window_proc(hwnd, msg, wp, lp);
    ws = (RataWinState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);    /* it may have gone */
    if (ws && ws->share) share_after(hwnd, ws, msg);
    if (ws && (msg == WM_MOUSEMOVE || msg == WM_TIMER || msg == WM_LBUTTONDOWN)) share_look(hwnd, ws);
    return r;
}

static LRESULT CALLBACK window_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    RataWinState* ws = (RataWinState*)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    static UINT s_panel;
    if (!s_panel) s_panel = RegisterWindowMessageW(RATA_SHM_PANEL_MSG);
    if (ws && s_panel && msg == s_panel) {
        show_bus(hwnd, ws, (uint32_t)wp);
        return 0;
    }

    /* Any message other than the animation tick and the paint it triggers is a real change, so it
       cancels the animation-only repaint: the next WM_PAINT redraws the whole window. */
    if (ws && msg == WM_MOUSEMOVE) ws->anim_was = ws->paint_anim && GetUpdateRect(hwnd, NULL, FALSE);
    if (ws && msg != WM_TIMER && msg != WM_PAINT) { ws->paint_anim = false; ws->paint_from_timer = false; }

    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
            ws = (RataWinState*)cs->lpCreateParams;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)ws);
            ws->left_open          = true;
            rata_library_init(&ws->lib);
            rata_preset_install();
            rata_preset_refresh();
            ws->notes_ui.open_node       = -1;
            ws->notes_ui.open_param_node = -1;
            ws->notes_ui.anchor_node     = -1;
            ws->note_edit          = -1;
            ws->note_drag          = -1;
            ws->param_note_node    = -1;
            ws->insp_node_idx      = -1;
            ws->replace_node       = -1;
            ws->hov_wire      = -1;
            ws->hov_pin_node  = -1;
            ws->hov_an        = -1;
            ws->eq_drag_pt         = -1;
            ws->lay_drag_wire      = -1;
            ws->hk_cap_wire        = -1;
            memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
            ws->hov_pwire          = -1;
            ws->hov_tab_node       = -1;
            ws->hov_tab            = -1;
            ws->vhk_cap            = -1;
            ws->mk_cap             = -1;
            rata_trigger_start(hwnd, RATA_MSG_TRIGGER);
            ws->lay_op_wire        = -1;
            ws->scr_crop_drag_mode = -1;
            ws->f_title = CreateFontW(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_bold  = CreateFontW(14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_reg   = CreateFontW(14, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_sm    = CreateFontW(13, 0, 0, 0, FW_NORMAL,   FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_xs    = CreateFontW(12, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Segoe UI");
            ws->f_note       = CreateFontW(14, 0, 0, 0, FW_NORMAL, TRUE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
            ws->f_note_title = CreateFontW(16, 0, 0, 0, FW_BOLD,   TRUE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
            ws->f_note_link  = CreateFontW(14, 0, 0, 0, FW_NORMAL, TRUE, TRUE,  FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe UI");
            ws->watcher = rata_devices_watch_start(hwnd, RATA_MSG_DEV_CHANGE);
            rata_screen_init_all();
            rata_enhance_start(ws->app);
            ws->audio   = rata_audio_start(ws->app);
            start_async_dev_enum(hwnd, ws, RATA_ENUM_ALL);
            if (ws->app->cfg.bg_image_path[0]) {
                load_bg_image_file(ws, ws->app->cfg.bg_image_path);
            }
            if (rata_make_room(ws->app)) rata_config_save(ws->app);   /* saved when the analyzers were cards */
            rata_undo_init(&ws->undo, ws->app);
            rata_diagnosis_map(ws->app);
    rata_match_view_map(ws->app);
            ws->drag0_node = -1;
            switch (rata_config_load_notice()) {
            case RATA_CFG_FROM_BACKUP: set_toast(ws, L"The last save was damaged: its backup was opened", 8000); break;
            case RATA_CFG_DAMAGED:     set_toast(ws, L"The last save was damaged: opened what was left (copy kept as rata.ini.damaged)", 8000); break;
            case RATA_CFG_NEWER:       set_toast(ws, L"Saved by a newer RATA: some settings may be missing (a copy was kept)", 8000); break;
            default: break;
            }
            SetTimer(hwnd, RATA_TIMER_ANIM, 16, NULL);
            DragAcceptFiles(hwnd, TRUE);
            return 0;
        }
        case WM_NCCALCSIZE: {
            if (wp == TRUE) {
                NCCALCSIZE_PARAMS* np = (NCCALCSIZE_PARAMS*)lp;
                if (IsZoomed(hwnd)) {
                    HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
                    MONITORINFO mi;
                    memset(&mi, 0, sizeof(mi));
                    mi.cbSize = sizeof(mi);
                    if (GetMonitorInfoW(hm, &mi)) {
                        np->rgrc[0] = mi.rcWork;
                    }
                }
                return 0;
            }
            break;
        }
        case RATA_MSG_DEV_CHANGE:
        case WM_DEVICECHANGE: {
            if (ws) {
                /* Debounce burst notifications from Windows audio/USB/BT drivers */
                SetTimer(hwnd, RATA_TIMER_DEV_REFRESH, 250, NULL);
            }
            return TRUE;
        }
        case WM_DROPFILES: {                  /* files dropped on the map: each one a source */
            HDROP  d = (HDROP)wp;
            POINT  at;
            const UINT n = ws ? DragQueryFileW(d, 0xFFFFFFFFu, NULL, 0) : 0u;
            RECT   vp;
            DragQueryPoint(d, &at);
            if (n) vp = get_canvas_vp(ws);
            if (n && PtInRect(&vp, at) && ws->modal_mode == MODAL_NONE) {
                const int step = (int)(84.0f * ws->app->cfg.zoom);
                int got = 0;
                ws->replace_node = -1;
                for (UINT i = 0; i < n && i < 32u; ++i) {
                    wchar_t path[260];
                    RataMediaInfo in;
                    if (!DragQueryFileW(d, i, path, 260) || wcslen(path) > 250u) continue;
                    const int y = at.y + got * step;
                    RataNode t;
                    uint32_t w = 0u, h = 0u;
                    memset(&t, 0, sizeof(t));
                    t.kind = RATA_NODE_SCREEN;
                    swprintf(t.dev_id, 256, L"IMG:%.250ls", path);
                    if (rata_screen_drawn_size(&t, &w, &h)) {
                        char base[44], nm[64];
                        media_name(path, base);
                        unique_node_name(ws->app, base, nm, 48);
                        got += add_node_at_screen_ex(ws, RATA_NODE_SCREEN, 0, nm, t.dev_id, 0, at.x, y) >= 0;
                    } else if (rata_media_info(path, &in)) {
                        if (in.video) media_add_both(ws, path, &in, at.x, y);
                        else          media_add(ws, path, &in, false, at.x, y);
                        got++;
                    }
                }
                if (!got) set_toast(ws, L"Windows cannot read that as an image, a sound or a video", 2800);
                SetForegroundWindow(hwnd);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            DragFinish(d);
            return 0;
        }
        case RATA_MSG_SHOT_DONE:
            if (ws && ws->shot) {
                bool ok = rata_shot_finish(ws->shot);
                ws->shot = NULL;
                set_toast(ws, ok ? ws->shot_msg : L"The screenshot could not be saved", 4500);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        case RATA_MSG_DEV_READY: {
            RataDeviceList* dl = (RataDeviceList*)lp;
            if (ws) {
                InterlockedExchange(&ws->dev_enum_busy, 0);
                bool audio_devs = wp == RATA_ENUM_ALL;
                if (dl && !audio_devs) {
                    /* Sources only: the audio devices stay as they are */
                    const RataDeviceList* d = ws->devs_pending ? ws->devs_pending : &ws->app->devs;
                    memcpy(dl->inputs, d->inputs, sizeof(dl->inputs));
                    memcpy(dl->outputs, d->outputs, sizeof(dl->outputs));
                    dl->num_inputs  = d->num_inputs;
                    dl->num_outputs = d->num_outputs;
                }
                if (dl && ws->menu.open && (uint32_t)(GetTickCount() - ws->menu_open_ms) > 400u) {
                    /* An open menu keeps the rows being pointed at; the list waits for it to close */
                    free(ws->devs_pending);
                    ws->devs_pending = dl;
                    dl = NULL;
                }
                if (dl) {
                    bool changed = take_device_list(ws, dl);
                    if (audio_devs) rata_audio_sync(ws->audio);
                    if (changed && ws->menu.open) rata_menu_relayout(&ws->menu, ws->app);
                    if (changed) InvalidateRect(hwnd, NULL, FALSE);
                }
                if (ws->dev_enum_again) {
                    LONG what = ws->dev_enum_again;
                    ws->dev_enum_again = 0;
                    start_async_dev_enum(hwnd, ws, what);
                }
            }
            free(dl);
            return 0;
        }
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mmi = (MINMAXINFO*)lp;
            mmi->ptMinTrackSize.x = 760;
            mmi->ptMinTrackSize.y = 620;
            HMONITOR hm = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
            MONITORINFO mi;
            memset(&mi, 0, sizeof(mi));
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(hm, &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top  - mi.rcMonitor.top;
                mmi->ptMaxSize.x     = mi.rcWork.right  - mi.rcWork.left;
                mmi->ptMaxSize.y     = mi.rcWork.bottom - mi.rcWork.top;
            }
            return 0;
        }
        case WM_NCACTIVATE:
            return TRUE;
        case WM_NCHITTEST: {
            if (!ws) break;
            POINT spt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            RECT wr;
            GetWindowRect(hwnd, &wr);

            if (!IsZoomed(hwnd)) {
                const int bw = 7;
                bool L = spt.x < wr.left + bw, R = spt.x >= wr.right - bw;
                bool T = spt.y < wr.top  + bw, B = spt.y >= wr.bottom - bw;
                if (T && L) return HTTOPLEFT;
                if (T && R) return HTTOPRIGHT;
                if (B && L) return HTBOTTOMLEFT;
                if (B && R) return HTBOTTOMRIGHT;
                if (L) return HTLEFT;
                if (R) return HTRIGHT;
                if (T) return HTTOP;
                if (B) return HTBOTTOM;
            }

            POINT cpt = spt;
            ScreenToClient(hwnd, &cpt);
            if (cpt.y >= 0 && cpt.y < RATA_TB_H) {
                if (!PtInRect(&ws->r_tb_library, cpt) &&
                    !PtInRect(&ws->r_tb_freeze,  cpt) &&
                    !PtInRect(&ws->r_tb_min,     cpt) &&
                    !PtInRect(&ws->r_tb_max,     cpt) &&
                    !PtInRect(&ws->r_tb_close,   cpt)) {
                    return HTCAPTION;
                }
            }
            return HTCLIENT;
        }
        case WM_NCLBUTTONDBLCLK:
            if (wp == HTCAPTION) {
                ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                return 0;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_PAINT:
            if (ws) paint_window(hwnd, ws);
            return 0;
        case WM_SIZE:
            if (ws) InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        case WM_TIMER:
            if (ws && wp == RATA_TIMER_DEV_REFRESH) {
                KillTimer(hwnd, RATA_TIMER_DEV_REFRESH);
                start_async_dev_enum(hwnd, ws, RATA_ENUM_ALL);
                return 0;
            }
            if (ws && wp == RATA_TIMER_ANIM) {
                if (ws->simplify) simplify_poll(hwnd, ws);
                if (!undo_busy(hwnd, ws)) variant_poll(hwnd, ws);   /* before the undo poll: one step */
                rata_media_sync(ws->app);
                hotkeys_sync(hwnd, ws);
                vhotkeys_sync(hwnd, ws);
                mute_keys_sync(hwnd, ws);
                bool redraw = rata_canvas_tick_anim(&ws->app->cfg, &ws->anim);
                if (!undo_busy(hwnd, ws) && rata_make_room(ws->app)) {   /* an analyzer was added or shows more: part of that step */
                    rata_config_save(ws->app);
                    redraw = true;
                }
                if ((ws->an_live || ws->an_pics) && !rata_analyzer_frozen() && GetTickCount() - ws->last_anim_paint >= anim_every(ws, true) &&
                    ((ws->an_pics && rata_screen_analysis_new()) || ws->an_live)) {
                    ws->last_anim_paint = GetTickCount();
                    redraw = true;
                }
                if (ws->devs_pending && !ws->menu.open) {
                    if (take_device_list(ws, ws->devs_pending)) { rata_audio_sync(ws->audio); redraw = true; }
                    free(ws->devs_pending);
                    ws->devs_pending = NULL;
                }
                if (rata_config_flush(ws->app, false)) {
                    ws->save_fail_told = false;
                } else if (!ws->save_fail_told) {
                    ws->save_fail_told = true;
                    set_toast(ws, L"RATA can't save its settings file (disk full or in use?). It keeps trying.", 8000);
                    redraw = true;
                }
                bool redraw_insp = false;   /* only an inspector meter/graph animates */
                if (ws->toast[0] && GetTickCount() >= ws->toast_until) {
                    ws->toast[0] = L'\0';
                    redraw = true;
                }
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && (ws->underlay || rata_node_is_media(&ws->app->nodes[sni]) ||
                                 rata_node_is_wasapi(ws->app->nodes[sni].kind) || ws->app->nodes[sni].kind == RATA_NODE_BUS || ws->app->nodes[sni].kind == RATA_NODE_VOICE ||
                                 (dyn_is_graph_node(&ws->app->nodes[sni]) && ws->app->nodes[sni].fx.on) ||
                                 (rata_node_has_notes(&ws->app->nodes[sni]) && ws->app->nodes[sni].fx.on))) {
                    redraw_insp = true;
                }
                DWORD now_ms = GetTickCount();
                if (now_ms - ws->undo_poll_ms >= 50u) {
                    ws->undo_poll_ms = now_ms;
                    /* A drag or a dialog that just ended closes its step at once, so two quick
                       drags stay two steps; other changes (keys, wheel) wait to settle */
                    bool busy = undo_busy(hwnd, ws);
                    rata_undo_poll(&ws->undo, ws->app, busy, now_ms, ws->undo_was_busy && !busy);
                    ws->undo_was_busy = busy;
                }
                if (lib_poll_sources(hwnd, ws, false)) redraw = true;
                {
                    /* Caret blink of the focused text field */
                    static DWORD last_blink = 0;
                    DWORD blink = now_ms / 500u;
                    if ((ws->lib.search_focus || ws->modal_mode != MODAL_NONE) && blink != last_blink) redraw = true;
                    last_blink = blink;
                }
                uint32_t pv_seq = rata_screen_preview_seq();
                if (pv_seq != ws->last_scr_pv_seq) {
                    redraw_insp = true;   /* the picture is in the inspector: taken as seen when painted */
                }
                static DWORD last_rec_ui_ms = 0;
                if ((uint32_t)(now_ms - last_rec_ui_ms) >= 200u) {
                    last_rec_ui_ms = now_ms;
                    rata_enhance_sync(ws->app);
                    int act = recording_or_live(ws);
                    keep_awake(ws, act);
                    if (tell_failures(ws) || act) redraw = true;
                }
                if (redraw) {
                    ws->last_scr_pv_seq = pv_seq;
                    ws->paint_anim = false;
                    ws->paint_from_timer = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                } else if (redraw_insp && (uint32_t)(now_ms - ws->last_anim_paint) >= anim_every(ws, false)) {
                    /* Inspector-only animation: ~33 fps, and paint_window keeps the map/library */
                    ws->last_anim_paint = now_ms;
                    ws->last_scr_pv_seq = pv_seq;
                    ws->paint_anim = !GetUpdateRect(hwnd, NULL, FALSE) || ws->paint_anim;
                    ws->paint_from_timer = true;
                    InvalidateRect(hwnd, NULL, FALSE);
                }
            }
            return 0;
        case WM_SETCURSOR:
            if (ws && LOWORD(lp) == HTCLIENT) {
                POINT pt = { ws->mouse_x, ws->mouse_y };
                if ((ws->modal_mode != MODAL_NONE && PtInRect(&ws->r_modal_input, pt)) ||
                    (ws->modal_mode == MODAL_NONE && ws->left_open && PtInRect(&ws->lib.r_search, pt))) {
                    SetCursor(LoadCursor(NULL, IDC_IBEAM));
                } else if (ws->insp_drag_slider == 33 || (ws->modal_mode == MODAL_NONE && !ws->menu.open && GetCapture() != hwnd &&
                           PtInRect(&ws->r_insp_panel, pt) && pt.x < ws->r_insp_panel.left + 5)) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEWE));
                } else if (ws->insp_drag_slider >= FX_DRAG_VALUE || (ws->modal_mode == MODAL_NONE && GetCapture() != hwnd && fx_over_number(ws, pt))) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEWE));   /* numbers can be dragged */
                } else if (ws->modal_mode == MODAL_NOTE &&
                           (PtInRect(&ws->r_note_title, pt) || PtInRect(&ws->r_modal_input, pt))) {
                    SetCursor(LoadCursor(NULL, IDC_IBEAM));
                } else if (ws->modal_mode == MODAL_NONE && !ws->dragging_nodes && !ws->panning &&
                           note_hit_type_at(ws, pt) == RATA_NH_LINK) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                } else if (ws->note_resizing || (ws->modal_mode == MODAL_NONE && !ws->dragging_nodes && !ws->panning &&
                           note_hit_type_at(ws, pt) == RATA_NH_MAP_RESIZE)) {
                    SetCursor(LoadCursor(NULL, IDC_SIZENWSE));
                } else if (ws->panning || ws->dragging_nodes || ws->panel_dragging) {
                    SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                } else if (ws->wiring || ws->hov_pin_node >= 0) {
                    SetCursor(LoadCursor(NULL, IDC_CROSS));
                } else if (ws->modal_mode == MODAL_NONE && (ws->hov_tab_node >= 0 ||
                           (ws->app->map_scope && (ws->vp_hov.part == RATA_VP_CHIP || ws->vp_hov.part == RATA_VP_KEY ||
                                                   ws->vp_hov.part == RATA_VP_ADD || ws->vp_hov.part == RATA_VP_CLOSE)))) {
                    SetCursor(LoadCursor(NULL, IDC_HAND));
                } else {
                    SetCursor(LoadCursor(NULL, IDC_ARROW));
                }
                return TRUE;
            }
            break;
        case WM_MOUSEMOVE: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            ws->mouse_x = x;
            ws->mouse_y = y;

            if (text_fields_drag(ws, x, y)) {
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->insp_drag_slider != 0 || ws->eq_drag_pt >= 0) vdrag_move(ws, x, y);
            if (ws->insp_drag_slider != 0) {
                int sni = get_active_insp_node(ws);
                if (ws->insp_drag_slider == 33) {   /* the inspector's left edge */
                    int iw = ws->w - x;
                    ws->app->cfg.insp_w = iw < RATA_RIGHT_MIN_W ? RATA_RIGHT_MIN_W : (iw > RATA_RIGHT_MAX_W ? RATA_RIGHT_MAX_W : iw);
                    ws->insp_bg_valid = false;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (ws->insp_drag_slider == 34) {
                    if (sni >= 0) tuner_ref_drag(ws, &ws->app->nodes[sni]);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider >= 35 && ws->insp_drag_slider <= 37) {
                    media_drag(ws, sni, x, false);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 32) {
                    rvb_room_drag(ws, &ws->app->nodes[sni], false);
                    fx_notify(ws, sni);
                    repaint_insp(hwnd, ws);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 31) {
                    dyn_graph_drag(ws, &ws->app->nodes[sni], false);
                    fx_notify(ws, sni);
                    repaint_insp(hwnd, ws);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 30) {
                    lay_fade_drag(ws, sni, (POINT){ x, y });
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 29) {
                    lay_opacity_drag(ws, sni, (POINT){ x, y });
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider == 28) {
                    scr_rot_drag(ws, sni, (POINT){ x, y });
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (sni >= 0 && ws->insp_drag_slider >= 100) {
                    fx_insp_drag_slider(ws, &ws->app->nodes[sni]);
                    fx_notify(ws, sni);
                    repaint_insp(hwnd, ws);
                } else if (sni >= 0) {
                    RataNode* nd = &ws->app->nodes[sni];
                    RECT tr;
                    switch (ws->insp_drag_slider) {
                        case 1: tr = ws->ih.r_insp_gain_slider; break;
                        case 2: tr = ws->ih.r_insp_norm_slider; break;
                        case 5: tr = ws->ih.r_insp_comp_thresh_slider; break;
                        case 6: tr = ws->ih.r_insp_comp_ratio_slider; break;
                        case 7: tr = ws->ih.r_insp_comp_makeup_slider; break;
                        case 8: tr = ws->ih.r_insp_lim_ceil_slider; break;
                        case 16: tr = ws->ih.r_insp_at_trig_slider; break;
                        case 17: tr = ws->ih.r_insp_at_wait_slider; break;
                        case 18: tr = ws->ih.r_insp_vib_rate_slider; break;
                        case 19: tr = ws->ih.r_insp_vib_trig_slider; break;
                        case 20: tr = ws->ih.r_insp_vib_wait_slider; break;
                        case 21: tr = ws->ih.r_insp_vib_delay_slider; break;
                        case 24: tr = ws->ih.r_insp_vp_hue_slider; break;
                        case 25: tr = ws->ih.r_insp_vp_sat_slider; break;
                        case 26: tr = ws->ih.r_insp_vp_light_slider; break;
                        case 27: tr = ws->ih.r_insp_venc_q; break;
                        case 40: tr = ws->ih.r_insp_venc_speed; break;
                        case 41: tr = ws->ih.r_insp_aenc_off; break;
                        default: insp_mix_rects(ws, ws->insp_drag_slider - 9, &tr, NULL); break;
                    }
                    int tw = tr.right - tr.left;
                    vdrag_keep_in(ws, tr);
                    float t = (tw > 1) ? ((ws->vd_x - (float)tr.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    switch (ws->insp_drag_slider) {
                        case 1:
                            nd->gain_on  = true;
                            nd->gain_db = nd->gain_min_db + t * (nd->gain_max_db - nd->gain_min_db);
                            if (!(wp & MK_SHIFT) && fabsf(nd->gain_db) < 0.02f * (nd->gain_max_db - nd->gain_min_db)) nd->gain_db = 0.0f;
                            break;
                        case 2:
                            nd->norm_target_db = nd->norm_min_db + t * (nd->norm_max_db - nd->norm_min_db);
                            if (nd->norm_target_db > 0.0f) nd->norm_target_db = 0.0f;
                            break;
                        case 5:
                            nd->comp_thresh_db = -60.0f + t * 60.0f;
                            break;
                        case 6:
                            nd->comp_ratio = 1.0f + t * 19.0f;
                            break;
                        case 7:
                            nd->comp_makeup_db = -12.0f + t * 36.0f;
                            break;
                        case 8:
                            nd->lim_ceiling_db = -24.0f + t * 24.0f;
                            break;
                        case 16:
                            nd->at_midi_trig_db = -60.0f + t * 60.0f;
                            break;
                        case 17:
                            nd->at_midi_wait_s = 0.05f + t * 4.95f;
                            break;
                        case 18:
                            /* logarithmic: equal travel per octave of rate */
                            if (nd->vib_rate_unit == RATA_VIB_BPM) {
                                nd->vib_rate_bpm = roundf(20.0f * powf(300.0f / 20.0f, t));
                            } else {
                                nd->vib_rate_ms = roundf(20.0f * powf(5000.0f / 20.0f, t));
                            }
                            break;
                        case 19:
                            nd->vib_trig_db = -60.0f + t * 60.0f;
                            break;
                        case 20:
                            nd->vib_wait_s = 0.05f + t * 4.95f;
                            break;
                        case 21:
                            nd->vib_delay_ms = roundf(0.5f * powf(40.0f, t) * 100.0f) / 100.0f;      /* to 20 ms; more by typing it */
                            break;
                        case 24:
                            nd->vp_hsl_on = true;
                            nd->vp_hue = -180.0f + t * 360.0f;
                            break;
                        case 25:
                            nd->vp_hsl_on = true;
                            nd->vp_sat = -100.0f + t * 200.0f;
                            break;
                        case 26:
                            nd->vp_hsl_on = true;
                            nd->vp_light = -100.0f + t * 200.0f;
                            break;
                        case 27:
                        case 40:
                        case 41:
                            enc_slider_set(nd, ws->insp_drag_slider, t, (wp & MK_SHIFT) != 0);
                            break;
                        default: {
                            float* mp = insp_mix_ptr(nd, ws->insp_drag_slider - 9);
                            if (mp) *mp = t;
                            break;
                        }
                    }
                    if (ws->insp_drag_slider >= 24 && ws->insp_drag_slider <= 26) {
                        refresh_video_node(ws->app, sni);
                    } else {
                        rata_audio_sync(ws->audio);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            if (ws->eq_drag_pt >= 0) {
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && ws->eq_drag_kind >= 10) {
                    fx_insp_drag_point(ws, &ws->app->nodes[sni]);
                    fx_notify(ws, sni);
                    InvalidateRect(hwnd, NULL, FALSE);
                } else if (sni >= 0) {
                    RataNode* nd = &ws->app->nodes[sni];
                    int ek = ws->eq_drag_kind;
                    RataEqCurve* ec = (ek == 2) ? &nd->vp_curve : &nd->eq;
                    int k = ws->eq_drag_pt;
                    if (k >= 0 && k < ec->num_pts) {
                        RECT pr = (ek == 2) ? ws->ih.r_insp_vp_cv_plot : ws->ih.eq_box.plot;
                        int pw = pr.right - pr.left - 1;
                        int ph = pr.bottom - pr.top - 1;
                        if (k > 0 && k < ec->num_pts - 1 && pw > 1) {
                            float xn = (float)(x - pr.left) / (float)pw;
                            float lo = ec->pts[k - 1].x_norm + 0.008f;
                            float hi = ec->pts[k + 1].x_norm - 0.008f;
                            if (xn < lo) xn = lo;
                            if (xn > hi) xn = hi;
                            ec->pts[k].x_norm = xn;
                        }
                        if (ph > 1) {
                            float yn = (float)(pr.bottom - 1 - y) / (float)ph;
                            if (yn < 0.0f) yn = 0.0f;
                            if (yn > 1.0f) yn = 1.0f;
                            ec->pts[k].y_db = ec->y_min + yn * (ec->y_max - ec->y_min);
                        }
                        if (ek == 2) {
                            refresh_video_node(ws->app, sni);
                        } else {
                            rata_audio_sync(ws->audio);
                        }
                        InvalidateRect(hwnd, NULL, FALSE);
                    }
                }
                return 0;
            }

            if (ws->scr_crop_drag_mode >= 0) {
                int sni = get_active_insp_node(ws);
                int fw = ws->scr_crop_frame.right  - ws->scr_crop_frame.left;
                int fh = ws->scr_crop_frame.bottom - ws->scr_crop_frame.top;
                if (sni >= 0 && ws->app->nodes[sni].kind == RATA_NODE_SCREEN && fw > 1 && fh > 1) {
                    RataNode* nd = &ws->app->nodes[sni];
                    float dx = (float)(x - ws->scr_crop_mx) / (float)fw;
                    float dy = (float)(y - ws->scr_crop_my) / (float)fh;
                    float nx = ws->scr_crop_dx, ny = ws->scr_crop_dy;
                    float nw = ws->scr_crop_dw, nh = ws->scr_crop_dh;
                    const float min_sz = 0.05f;
                    bool lock_ar = nd->scr_crop_lock_ar || (nd->scr_crop_aspect != RATA_ASP_FREE);
                    if (ws->scr_crop_drag_mode == 0) {
                        nx += dx;
                        ny += dy;
                        if (nx < 0.0f) nx = 0.0f;
                        if (ny < 0.0f) ny = 0.0f;
                        if (nx + nw > 1.0f) nx = 1.0f - nw;
                        if (ny + nh > 1.0f) ny = 1.0f - nh;
                    } else if (lock_ar) {
                        float ar = get_screen_crop_norm_ar(nd);
                        if (ar <= 0.01f) ar = (ws->scr_crop_dh > 0.01f) ? (ws->scr_crop_dw / ws->scr_crop_dh) : 1.0f;
                        if (ar < 0.05f) ar = 0.05f;
                        float sx = (ws->scr_crop_drag_mode == 1 || ws->scr_crop_drag_mode == 3) ? -dx : dx;
                        float sy = (ws->scr_crop_drag_mode == 1 || ws->scr_crop_drag_mode == 2) ? -dy : dy;
                        if (fabsf(sx) >= fabsf(sy) * ar) { nw = ws->scr_crop_dw + sx; nh = nw / ar; }
                        else                             { nh = ws->scr_crop_dh + sy; nw = nh * ar; }
                        float rx = ws->scr_crop_dx + ws->scr_crop_dw;
                        float by = ws->scr_crop_dy + ws->scr_crop_dh;
                        float max_w = (ws->scr_crop_drag_mode == 1 || ws->scr_crop_drag_mode == 3) ? rx : (1.0f - ws->scr_crop_dx);
                        float max_h = (ws->scr_crop_drag_mode == 1 || ws->scr_crop_drag_mode == 2) ? by : (1.0f - ws->scr_crop_dy);
                        if (nw > max_w) { nw = max_w; nh = nw / ar; }
                        if (nh > max_h) { nh = max_h; nw = nh * ar; }
                        if (nw < min_sz) { nw = min_sz; nh = nw / ar; }
                        if (nh < min_sz) { nh = min_sz; nw = nh * ar; }
                        if (ws->scr_crop_drag_mode == 1)      { nx = rx - nw; ny = by - nh; }
                        else if (ws->scr_crop_drag_mode == 2) { ny = by - nh; }
                        else if (ws->scr_crop_drag_mode == 3) { nx = rx - nw; }
                    } else if (ws->scr_crop_drag_mode == 1) {
                        float rx = ws->scr_crop_dx + ws->scr_crop_dw;
                        float by = ws->scr_crop_dy + ws->scr_crop_dh;
                        nx = ws->scr_crop_dx + dx; if (nx < 0.0f) nx = 0.0f; if (rx - nx < min_sz) nx = rx - min_sz;
                        ny = ws->scr_crop_dy + dy; if (ny < 0.0f) ny = 0.0f; if (by - ny < min_sz) ny = by - min_sz;
                        nw = rx - nx; nh = by - ny;
                    } else if (ws->scr_crop_drag_mode == 2) {
                        float by = ws->scr_crop_dy + ws->scr_crop_dh;
                        nw = ws->scr_crop_dw + dx; if (nw < min_sz) nw = min_sz; if (ws->scr_crop_dx + nw > 1.0f) nw = 1.0f - ws->scr_crop_dx;
                        ny = ws->scr_crop_dy + dy; if (ny < 0.0f) ny = 0.0f; if (by - ny < min_sz) ny = by - min_sz;
                        nh = by - ny;
                    } else if (ws->scr_crop_drag_mode == 3) {
                        float rx = ws->scr_crop_dx + ws->scr_crop_dw;
                        nx = ws->scr_crop_dx + dx; if (nx < 0.0f) nx = 0.0f; if (rx - nx < min_sz) nx = rx - min_sz;
                        nw = rx - nx;
                        nh = ws->scr_crop_dh + dy; if (nh < min_sz) nh = min_sz; if (ws->scr_crop_dy + nh > 1.0f) nh = 1.0f - ws->scr_crop_dy;
                    } else if (ws->scr_crop_drag_mode == 4) {
                        nw = ws->scr_crop_dw + dx; if (nw < min_sz) nw = min_sz; if (ws->scr_crop_dx + nw > 1.0f) nw = 1.0f - ws->scr_crop_dx;
                        nh = ws->scr_crop_dh + dy; if (nh < min_sz) nh = min_sz; if (ws->scr_crop_dy + nh > 1.0f) nh = 1.0f - ws->scr_crop_dy;
                    }
                    nd->scr_crop_x = nx;
                    nd->scr_crop_y = ny;
                    nd->scr_crop_w = nw;
                    nd->scr_crop_h = nh;
                    sync_screen_node_preview_and_layouts(ws->app, sni);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            if (ws->lay_drag_wire >= 0 && ws->lay_drag_wire < RATA_MAX_WIRES &&
                ws->app->wires[ws->lay_drag_wire].used) {
                RataWire* wr = &ws->app->wires[ws->lay_drag_wire];
                int fw = ws->lay_drag_frame.right  - ws->lay_drag_frame.left;
                int fh = ws->lay_drag_frame.bottom - ws->lay_drag_frame.top;
                if (fw > 1 && fh > 1 && !wr->vid_lock_pos) {
                    float dx = (float)(x - ws->lay_drag_mx) / (float)fw;
                    float dy = (float)(y - ws->lay_drag_my) / (float)fh;
                    float nx = ws->lay_drag_vx, ny = ws->lay_drag_vy;
                    float nw = ws->lay_drag_vw, nh = ws->lay_drag_vh;
                    const float min_sz = 0.08f;
                    bool lock_ar = wr->vid_lock_ar || (wr->vid_aspect != RATA_ASP_FREE);
                    if (ws->lay_drag_mode == 0) {
                        nx += dx;
                        ny += dy;
                    } else if (lock_ar) {
                        float ar = (ws->lay_drag_vh > 0.01f) ? (ws->lay_drag_vw / ws->lay_drag_vh) : 1.0f;
                        if (wr->vid_aspect != RATA_ASP_FREE && wr->src_node >= 0 && wr->dst_node >= 0) {
                            uint32_t rw = 1920u, rh = 1080u;
                            rata_screen_resolve_dims(&ws->app->nodes[wr->dst_node], &rw, &rh);
                            float tar = rata_screen_get_aspect_float(&ws->app->nodes[wr->src_node], wr->vid_aspect);
                            if (tar > 0.05f && rw > 1u && rh > 1u) ar = tar * ((float)rh / (float)rw);
                        }
                        if (ar < 0.05f) ar = 0.05f;
                        float sx = (ws->lay_drag_mode == 1 || ws->lay_drag_mode == 3) ? -dx : dx;
                        float sy = (ws->lay_drag_mode == 1 || ws->lay_drag_mode == 2) ? -dy : dy;
                        if (fabsf(sx) >= fabsf(sy) * ar) {
                            nw = ws->lay_drag_vw + sx;
                            nh = nw / ar;
                        } else {
                            nh = ws->lay_drag_vh + sy;
                            nw = nh * ar;
                        }
                        if (nw < min_sz) { nw = min_sz; nh = nw / ar; }
                        if (nh < min_sz) { nh = min_sz; nw = nh * ar; }
                        float rx = ws->lay_drag_vx + ws->lay_drag_vw;
                        float by = ws->lay_drag_vy + ws->lay_drag_vh;
                        if (ws->lay_drag_mode == 1)      { nx = rx - nw; ny = by - nh; }
                        else if (ws->lay_drag_mode == 2) { ny = by - nh; }
                        else if (ws->lay_drag_mode == 3) { nx = rx - nw; }
                    } else if (ws->lay_drag_mode == 1) {
                        float rx = ws->lay_drag_vx + ws->lay_drag_vw;
                        float by = ws->lay_drag_vy + ws->lay_drag_vh;
                        nx = ws->lay_drag_vx + dx;
                        ny = ws->lay_drag_vy + dy;
                        if (rx - nx < min_sz) nx = rx - min_sz;
                        if (by - ny < min_sz) ny = by - min_sz;
                        nw = rx - nx;
                        nh = by - ny;
                    } else if (ws->lay_drag_mode == 2) {
                        float by = ws->lay_drag_vy + ws->lay_drag_vh;
                        nw = ws->lay_drag_vw + dx;
                        if (nw < min_sz) nw = min_sz;
                        ny = ws->lay_drag_vy + dy;
                        if (by - ny < min_sz) ny = by - min_sz;
                        nh = by - ny;
                    } else if (ws->lay_drag_mode == 3) {
                        float rx = ws->lay_drag_vx + ws->lay_drag_vw;
                        nx = ws->lay_drag_vx + dx;
                        if (rx - nx < min_sz) nx = rx - min_sz;
                        nw = rx - nx;
                        nh = ws->lay_drag_vh + dy;
                        if (nh < min_sz) nh = min_sz;
                    } else if (ws->lay_drag_mode == 4) {
                        nw = ws->lay_drag_vw + dx;
                        nh = ws->lay_drag_vh + dy;
                        if (nw < min_sz) nw = min_sz;
                        if (nh < min_sz) nh = min_sz;
                    }
                    if (nx < -1.5f) nx = -1.5f;
                    if (nx >  1.5f) nx =  1.5f;
                    if (ny < -1.5f) ny = -1.5f;
                    if (ny >  1.5f) ny =  1.5f;
                    if (nw >  2.5f) nw =  2.5f;
                    if (nh >  2.5f) nh =  2.5f;
                    wr->vid_x = nx;
                    wr->vid_y = ny;
                    wr->vid_w = nw;
                    wr->vid_h = nh;
                    int sni = get_active_insp_node(ws);
                    if (sni >= 0) rata_export_update_live(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            if (ws->note_drag >= 0 && ws->note_resizing) {
                RataNote* n = &ws->app->notes[ws->note_drag];
                RECT vp = get_canvas_vp(ws);
                float wx = 0.0f, wy = 0.0f;
                rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &wx, &wy);
                float nw = ws->note_drag_w0 + (wx - ws->drag_origin_wx);
                float nh = ws->note_drag_h0 + (wy - ws->drag_origin_wy);
                n->w = (nw < 120.0f) ? 120.0f : (nw > 900.0f ? 900.0f : nw);
                n->h = (nh < 60.0f) ? 60.0f : (nh > 900.0f ? 900.0f : nh);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panel_drag_pending) {
                if (!ws->panel_dragging &&
                    (abs(x - ws->panel_drag_start_x) >= 5 || abs(y - ws->panel_drag_start_y) >= 5)) {
                    ws->panel_dragging = true;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panning) {
                float dx = (float)(x - ws->pan_last_x);
                float dy = (float)(y - ws->pan_last_y);
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                rata_canvas_pan_by_pixels(&ws->app->cfg, &ws->anim, dx, dy);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->dragging_nodes) {
                RECT vp = get_canvas_vp(ws);
                float wx = 0.0f, wy = 0.0f;
                rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &wx, &wy);
                float ddx = wx - ws->drag_origin_wx;
                float ddy = wy - ws->drag_origin_wy;
                if (GetKeyState(VK_SHIFT) < 0) {
                    /* Shift: straight moves along 0, 15, 30 ... 345 degrees */
                    const float step = 3.14159265f / 12.0f;
                    float ang  = roundf(atan2f(ddy, ddx) / step) * step;
                    float proj = ddx * cosf(ang) + ddy * sinf(ang);
                    ddx = proj * cosf(ang);
                    ddy = proj * sinf(ang);
                }
                for (int i = 0; i < rata_top.nodes; ++i) {
                    if (ws->app->nodes[i].used && ws->sel_nodes[i]) {
                        ws->app->nodes[i].x = ws->drag_start_x[i] + ddx;
                        ws->app->nodes[i].y = ws->drag_start_y[i] + ddy;
                    }
                }
                for (int n = 0; n < rata_top.notes; ++n) {
                    RataNote* nt = &ws->app->notes[n];
                    if (nt->used && nt->kind == RATA_NOTE_MAP && ws->sel_notes[n]) {
                        nt->x = ws->note_start_x[n] + ddx;
                        nt->y = ws->note_start_y[n] + ddy;
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->marquee) {
                ws->marq_x1 = x;
                ws->marq_y1 = y;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->menu.open) {
                if (rata_menu_on_move(&ws->menu, x, y, ws->app)) {
                    InvalidateRect(hwnd, NULL, FALSE);
                }
                return 0;
            }

            RECT vp = get_canvas_vp(ws);
            int o_pin = ws->hov_pin_node, o_wire = ws->hov_wire, o_pw = ws->hov_pwire, o_tab = ws->hov_tab_node, o_zone = ws->hov_zone, o_an = ws->hov_an;
            ws->hov_zone = 0;
            ws->hov_an   = -1;
            if (ws->modal_mode == MODAL_NONE && PtInRect(&vp, (POINT){ x, y }) &&
                !PtInRect(&ws->r_bus_panel, (POINT){ x, y }) &&
                !PtInRect(&ws->r_insp_panel, (POINT){ x, y })) {
                int pn = -1, pi = 0; bool pin_in = false;
                if (rata_canvas_hit_pin(ws->app, vp, x, y, &pn, &pin_in, &pi)) {
                    ws->hov_pin_node = pn;
                    ws->hov_pin_in   = pin_in;
                    ws->hov_pin_idx  = pi;
                    ws->hov_wire     = -1;
                } else {
                    ws->hov_pin_node = -1;
                    ws->hov_wire     = ws->wiring ? -1 : rata_canvas_hit_wire(ws->app, vp, x, y);
                }
                ws->hov_pwire = (ws->wiring || ws->hov_pin_node >= 0 || ws->hov_wire >= 0) ? -1 : rata_canvas_hit_pwire(ws->app, vp, x, y);
                if (ws->wiring || !rata_canvas_hit_var_tab(ws->app, vp, x, y, &ws->hov_tab_node, &ws->hov_tab)) ws->hov_tab_node = -1;
                int an = rata_canvas_hit_node(ws->app, vp, x, y);
                if (an >= 0 && ws->hov_pin_node < 0 && rata_canvas_an_visible(ws->app, vp, an)) ws->hov_an = an;
            } else {
                ws->hov_pin_node = -1;
                ws->hov_wire     = -1;
                ws->hov_pwire    = -1;
                ws->hov_tab_node = -1;
            }
            ws->vp_hov.part = RATA_VP_NONE;
            if (ws->app->map_scope && ws->modal_mode == MODAL_NONE) ws->vp_hov = rata_varpanel_hit(&ws->vpanel, (POINT){ x, y });

            /* Repaint what the move can have changed */
            POINT mp = { x, y };
            if (ws->modal_mode == MODAL_NONE && !ws->app->map_scope && !ws->wiring && GetCapture() != hwnd) {
                if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, mp)) {
                    ws->hov_zone = PtInRect(&ws->r_insp_content, mp) ? 2 : 0;
                } else if (PtInRect(&vp, mp) && !(ws->left_open && PtInRect(&ws->r_bus_panel, mp)) && y < ws->h - RATA_SB_H && y >= RATA_TB_H) {
                    bool hov = ws->hov_pin_node >= 0 || ws->hov_wire >= 0 || ws->hov_pwire >= 0 || ws->hov_tab_node >= 0 || ws->hov_an >= 0 || rata_notes_hit(&ws->notes_ui, mp, 0);
                    ws->hov_zone = hov ? 0 : 1;
                }
            }
            bool calm = o_an < 0 && o_pin < 0 && o_wire < 0 && o_pw < 0 && o_tab < 0 && ws->hov_zone == o_zone;
            if (calm && ws->hov_zone == 1) {
                RECT sb = { 0, ws->h - RATA_SB_H, ws->w, ws->h };
                if (ws->anim_was) ws->paint_anim = true;   /* a meter waiting to be painted stays just that */
                InvalidateRect(hwnd, &sb, FALSE);
            } else if (calm && ws->hov_zone == 2) {
                repaint_insp(hwnd, ws);
            } else {
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_LBUTTONDBLCLK: {
            if (!ws) break;
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ws->mouse_x = pt.x;
            ws->mouse_y = pt.y;
            if (ws->modal_mode == MODAL_NOTE) {
                note_editor_click(hwnd, ws, pt, true);
                return 0;
            }
            if (ws->modal_mode == MODAL_DSP_VAL && ws->modal_inline && ws->modal_param_id == DSP_PARAM_TUNER_REF &&
                PtInRect(&ws->ih.r_insp_tuner_ref, pt) && strcmp(ws->modal_buf, ws->modal_init) == 0) {
                /* the first click opened the number: the second one puts 440 back */
                ws->modal_mode = MODAL_NONE;
                tuner_ref_set(ws, &ws->app->nodes[ws->modal_node_idx], 440.0f);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode != MODAL_NONE && PtInRect(&ws->r_modal_input, pt)) {
                rata_te_mouse_down(&ws->modal_te, ws->surf.hdc, pt.x, false, true);   /* the word */
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && !ws->menu.open && ws->left_open && PtInRect(&ws->lib.r_search, pt) &&
                !PtInRect(&ws->lib.r_search_clear, pt)) {
                ws->lib.search_focus = true;
                rata_te_mouse_down(&ws->lib.search_te, ws->surf.hdc, pt.x, false, true);   /* the word */
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && !ws->menu.open && ws->left_open && PtInRect(&ws->lib.r_panel, pt)) {
                /* Double-click on an entry: added in the middle of the visible map */
                const RataLibItem* it = rata_library_item_at(&ws->lib, pt);
                if (it && !it->action_row) {
                    RataLibItem item = *it;
                    int cx, cy;
                    visible_map_center(ws, &cx, &cy);
                    lib_add_item(hwnd, ws, &item, cx, cy);
                    return 0;
                }
                if (rata_library_header_at(&ws->lib, pt) >= 0) return 0;
                goto handle_lbuttondown;
            }
            if (ws->modal_mode == MODAL_NONE && !ws->menu.open && rata_notes_hit(&ws->notes_ui, pt, 1)) return 0;
            if (ws->modal_mode == MODAL_NONE && !ws->menu.open && !PtInRect(&ws->r_insp_panel, pt)) {
                /* Variants: the panel's name renames the variant, a position chip (or a tab on a
                   Variant node) its position; a Variant node opens its inside */
                RataAppState* st = ws->app;
                RECT vp = get_canvas_vp(ws);
                int sv = (int)st->map_scope - 1;
                RataVarPanelHit vh = { RATA_VP_MAP, -1 };
                if (sv >= 0) vh = rata_varpanel_hit(&ws->vpanel, pt);
                if (vh.part == RATA_VP_NAME) {
                    open_modal(ws, MODAL_RENAME_VARIANT, sv, st->variants[sv].name);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (vh.part == RATA_VP_CHIP) {
                    open_modal(ws, MODAL_RENAME_POSITION, sv * RATA_VARIANT_MAX_POS + vh.pos, st->variants[sv].pos_name[vh.pos]);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (vh.part != RATA_VP_MAP) return 0;   /* the rest of the panel and the dimmed map */
                int tn = -1, tp = 0;
                if (PtInRect(&vp, pt) && rata_canvas_hit_var_tab(st, vp, pt.x, pt.y, &tn, &tp)) {
                    int v = (int)st->nodes[tn].var_ref - 1;
                    open_modal(ws, MODAL_RENAME_POSITION, v * RATA_VARIANT_MAX_POS + tp, st->variants[v].pos_name[tp]);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                int hn = PtInRect(&vp, pt) ? rata_canvas_hit_node(st, vp, pt.x, pt.y) : -1;
                if (hn >= 0 && st->nodes[hn].kind == RATA_NODE_VARIANT) {
                    variant_panel_open(hwnd, ws, (int)st->nodes[hn].var_ref - 1);
                    return 0;
                }
                if (hn >= 0 && rata_variant_is_special(st->nodes[hn].kind)) return 0;   /* Variant In / Out: nothing to set */
            }
            if (!ws->menu.open) {
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt) && PtInRect(&ws->r_insp_content, pt)) {
                    RataNode* nd = &ws->app->nodes[sni];
                    if (rata_node_fx_def(nd)) {
                        bool did = ws->modal_mode == MODAL_NONE && (notes_dblclk(hwnd, ws, nd, pt) || fx_insp_dblclk(hwnd, ws, nd, pt));
                        if (did || nd->kind != RATA_NODE_SCREEN) return 0;   /* a Screen has buttons of its own, clicked fast */
                    }
                    if (nd->kind == RATA_NODE_VIDEO_PROC) {
                        bool sc_chg = false;
                        if (PtInRect(&ws->ih.r_insp_vp_hue_slider, pt))        { nd->vp_hue   = 0.0f; sc_chg = true; }
                        else if (PtInRect(&ws->ih.r_insp_vp_sat_slider, pt))   { nd->vp_sat   = 0.0f; sc_chg = true; }
                        else if (PtInRect(&ws->ih.r_insp_vp_light_slider, pt)) { nd->vp_light = 0.0f; sc_chg = true; }
                        else if (PtInRect(&ws->ih.r_insp_vp_cv_plot, pt)) {
                            RECT pr = ws->ih.r_insp_vp_cv_plot;
                            RataEqCurve* ec = &nd->vp_curve;
                            for (int k = 0; k < ec->num_pts; ++k) {
                                int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                                int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                                int dx = pt.x - px_k, dy = pt.y - py_k;
                                if (dx * dx + dy * dy <= 81) {
                                    ec->pts[k].y_db = ec->pts[k].x_norm * 255.0f;
                                    sc_chg = true;
                                    break;
                                }
                            }
                        }
                        if (sc_chg) {
                            refresh_video_node(ws->app, sni);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_gain_slider, pt)) {
                        nd->gain_db = 0.0f;
                        if (nd->gain_min_db > 0.0f) nd->gain_min_db = 0.0f;
                        if (nd->gain_max_db < 0.0f) nd->gain_max_db = 0.0f;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_norm_slider, pt)) {
                        nd->norm_target_db = -6.0f;
                        if (nd->norm_min_db > -6.0f) nd->norm_min_db = -6.0f;
                        if (nd->norm_max_db < -6.0f) nd->norm_max_db = -6.0f;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_rate_slider, pt)) {
                        if (nd->vib_rate_unit == RATA_VIB_BPM) nd->vib_rate_bpm = 120.0f;
                        else                                   nd->vib_rate_ms  = 200.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_trig_slider, pt)) {
                        nd->vib_trig_db = -40.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_wait_slider, pt)) {
                        nd->vib_wait_s = 1.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_delay_slider, pt)) {
                        nd->vib_delay_ms = 3.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_comp_thresh_slider, pt)) {
                        nd->comp_thresh_db = -18.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_comp_ratio_slider, pt)) {
                        nd->comp_ratio = 4.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_comp_makeup_slider, pt)) {
                        nd->comp_makeup_db = 0.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_lim_ceil_slider, pt)) {
                        nd->lim_ceiling_db = -1.0f;
                        rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    for (int m = 0; m < RATA_INSP_MIX_N; ++m) {
                        RECT msl;
                        insp_mix_rects(ws, m, &msl, NULL);
                        if (PtInRect(&msl, pt)) {
                            float* mp = insp_mix_ptr(nd, m);
                            if (mp) *mp = 1.0f;
                            rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                    if (PtInRect(&ws->ih.eq_box.plot, pt)) {
                        RECT pr = ws->ih.eq_box.plot;
                        RataEqCurve* ec = &nd->eq;
                        for (int k = 0; k < ec->num_pts; ++k) {
                            int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                            int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                            int dx = pt.x - px_k, dy = pt.y - py_k;
                            if (dx * dx + dy * dy <= 81) {
                                ec->pts[k].y_db = 0.0f;
                                rata_audio_sync(ws->audio);
                                rata_config_save(ws->app);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                }
                if (ws->modal_mode == MODAL_NONE &&
                    !(ws->left_open && PtInRect(&ws->r_bus_panel, pt)) &&
                    !(sni >= 0 && PtInRect(&ws->r_insp_panel, pt))) {
                    RECT vp = get_canvas_vp(ws);
                    if (PtInRect(&vp, pt)) {
                        int pn = -1, pIdx = 0; bool pin_in = false;
                        if (!rata_canvas_hit_pin(ws->app, vp, pt.x, pt.y, &pn, &pin_in, &pIdx)) {
                            int hit_n = rata_canvas_hit_node(ws->app, vp, pt.x, pt.y);
                            if (hit_n >= 0) {
                                if (ws->insp_node_idx != hit_n) ws->insp_scroll = 0;
                                ws->insp_node_idx = hit_n;
                                memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                                memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                                ws->sel_nodes[hit_n] = true;
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                            const RataNoteHit* nh = rata_notes_hit(&ws->notes_ui, pt, 0);
                            if (nh && (nh->type == RATA_NH_MAP || nh->type == RATA_NH_MAP_RESIZE)) {
                                note_editor_open(ws, nh->note, false);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                            if (nh) return 0;   /* note tabs and cards: the first click did it */
                            if (rata_canvas_hit_wire(ws->app, vp, pt.x, pt.y) < 0) {
                                /* Double-click on the empty map: same as Organize > Locate > Center */
                                RataMenuResult loc = { RATA_ACT_LOCATE_CENTER, 0 };
                                apply_menu_action(hwnd, ws, loc, -1);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                }
            }
            /* Rapid second clicks on buttons/toggles/keys/tabs without double-click actions
             * must execute as normal single clicks immediately instead of waiting for double-click timeout. */
            goto handle_lbuttondown;
        }
        case WM_LBUTTONDOWN: {
        handle_lbuttondown:
            if (!ws) break;
            rata_undo_poll(&ws->undo, ws->app, false, GetTickCount(), true);   /* a new action starts a new step */
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            ws->mouse_x = x;
            ws->mouse_y = y;
            vdrag_begin(ws, (float)x, (float)y);
            ws->press_insp = false;
            if (!PtInRect(&ws->r_modal_input, pt)) modal_leave_inline(hwnd, ws);   /* and the click goes on */
            if (ws->vhk_cap >= 0) { ws->vhk_cap = -1; set_toast(ws, L"Key not changed", 1200); InvalidateRect(hwnd, NULL, FALSE); }
            const int mk_was_cap = ws->mk_cap;
            ws->mk_cap = -1;
            int hk_was_cap = ws->hk_cap_wire;
            if (hk_was_cap >= 0) { ws->hk_cap_wire = -1; InvalidateRect(hwnd, NULL, FALSE); }
            ws->drag0_node = get_active_insp_node(ws);
            if (ws->drag0_node >= 0) {
                ws->drag0_nd = ws->app->nodes[ws->drag0_node];
                memcpy(ws->drag0_wires, ws->app->wires, sizeof(ws->drag0_wires));
            }

            if (ws->modal_mode == MODAL_NOTE) {
                note_editor_click(hwnd, ws, pt, false);
                return 0;
            }
            if (ws->modal_mode != MODAL_NONE) {
                if (PtInRect(&ws->r_modal_ok, pt)) {
                    commit_modal(hwnd, ws);
                } else if (PtInRect(&ws->r_modal_input, pt)) {
                    rata_te_mouse_down(&ws->modal_te, ws->surf.hdc, pt.x, (GetKeyState(VK_SHIFT) & 0x8000) != 0, false);
                    SetCapture(hwnd);
                } else if (PtInRect(&ws->r_modal_cancel, pt) || !PtInRect(&ws->r_modal_box, pt)) {
                    ws->modal_mode = MODAL_NONE; ws->replace_node = -1;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (!ws->menu.open) ws->loose = false;
            if (ws->menu.open) {
                int target_idx = ws->menu.target_idx;
                /* An Add action picked from a selection menu is a Replace of its node */
                int repl = (ws->menu.root_group == RATA_GRP_SEL_CTX) ? ws->menu.replace_node : -1;
                bool consumed = false;
                RataMenuResult res = rata_menu_on_click(&ws->menu, x, y, ws->app, &consumed);
                if (res.action != RATA_ACT_NONE) {
                    ws->replace_node = repl;
                    apply_menu_action(hwnd, ws, res, target_idx);
                    if (ws->modal_mode == MODAL_NONE) ws->replace_node = -1; /* New... keeps it until the modal closes */
                    return 0;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                if (consumed) return 0;
            }

            if (PtInRect(&ws->r_tb_close, pt)) { PostMessageW(hwnd, WM_CLOSE, 0, 0); return 0; }
            if (PtInRect(&ws->r_tb_min,   pt)) { ShowWindow(hwnd, SW_MINIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_max,   pt)) { ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE); return 0; }
            if (PtInRect(&ws->r_tb_freeze, pt)) { toggle_freeze(hwnd, ws); return 0; }
            if (PtInRect(&ws->r_tb_library, pt)) {
                ws->left_open = !ws->left_open;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_sb_theme, pt)) {
                ws->app->cfg.theme = (ws->app->cfg.theme == RATA_THEME_DARK) ? RATA_THEME_LIGHT : RATA_THEME_DARK;
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (PtInRect(&ws->r_sb_zoom, pt)) {
                char init[16];
                snprintf(init, sizeof(init), "%d", (int)roundf(ws->app->cfg.zoom * 100.0f));
                open_modal(ws, MODAL_ZOOM, -1, init);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            /* Notes beside the inspector (tabs, unfolded cards) sit over everything but menus */
            {
                const RataNoteHit* nh = rata_notes_hit(&ws->notes_ui, pt, 1);
                if (nh) { notes_click(hwnd, ws, nh); return 0; }
            }

            /* Library: search, sections, groups, drag-and-drop */
            if (lib_lbutton(hwnd, ws, pt)) return 0;

            /* Docked right sticky node DSP inspector interactions */
            int sni = get_active_insp_node(ws);
            if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                RataNode* nd = &ws->app->nodes[sni];
                if (pt.x < ws->r_insp_panel.left + 5) {
                    ws->insp_drag_slider = 33;
                    SetCapture(hwnd);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_close, pt)) {
                    ws->insp_node_idx = -1;
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_mute, pt)) {
                    nd->muted     = !nd->muted;
                    nd->mute_held = 0u;                        /* this is how it stays, whatever is held */
                    mute_changed(hwnd, ws, sni);
                    return 0;
                }
                if (!PtInRect(&ws->r_insp_content, pt)) return 0;
                ws->press_insp = true;

                if (mute_key_click(hwnd, ws, sni, pt, mk_was_cap)) return 0;
                if (media_click(hwnd, ws, sni, pt)) { InvalidateRect(hwnd, NULL, FALSE); return 0; }
                if (nd->kind == RATA_NODE_SCREEN) {
                    if (PtInRect(&ws->ih.r_insp_src_font, pt)) {
                        src_font_pick(hwnd, ws, sni);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_src, pt)) {
                        if (wcsncmp(nd->dev_id, L"TXT:", 4) == 0) {
                            src_text_edit(ws, sni);
                        } else if (src_image_pick(hwnd, ws, nd->dev_id)) {
                            sync_screen_node_preview_and_layouts(ws->app, sni);
                            rata_config_save(ws->app);
                        }
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_cursor, pt)) {
                        nd->scr_cursor = !nd->scr_cursor;
                        sync_screen_node_preview_and_layouts(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_rot_dial, pt)) {
                        ws->insp_drag_slider = 28;
                        SetCapture(hwnd);
                        scr_rot_drag(ws, sni, pt);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    {
                        static const float kPre[4] = { -90.0f, 0.0f, 90.0f, 180.0f };
                        bool hit = false;
                        for (int b = 0; b < 4; ++b) {
                            if (PtInRect(&ws->ih.r_insp_scr_rot_pre[b], pt)) { nd->scr_rotate = kPre[b]; hit = true; }
                        }
                        if (PtInRect(&ws->ih.r_insp_scr_flip_h, pt)) { nd->scr_flip_h = !nd->scr_flip_h; hit = true; }
                        if (PtInRect(&ws->ih.r_insp_scr_flip_v, pt)) { nd->scr_flip_v = !nd->scr_flip_v; hit = true; }
                        if (PtInRect(&ws->ih.r_insp_scr_orient_reset, pt)) {
                            nd->scr_rotate = 0.0f; nd->scr_flip_h = false; nd->scr_flip_v = false; hit = true;
                        }
                        if (hit) {
                            sync_screen_node_preview_and_layouts(ws->app, sni);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE); return 0;
                        }
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_aspect, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_CROP_ASPECT, sni, ws->ih.r_insp_scr_crop_aspect, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_lock_ar, pt)) {
                        nd->scr_crop_lock_ar = !nd->scr_crop_lock_ar;
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_center, pt) || PtInRect(&ws->ih.r_insp_scr_crop_left, pt) ||
                        PtInRect(&ws->ih.r_insp_scr_crop_right, pt)  || PtInRect(&ws->ih.r_insp_scr_crop_top, pt)  ||
                        PtInRect(&ws->ih.r_insp_scr_crop_bottom, pt)) {
                        if (PtInRect(&ws->ih.r_insp_scr_crop_center, pt)) {
                            nd->scr_crop_x = (1.0f - nd->scr_crop_w) * 0.5f;
                            nd->scr_crop_y = (1.0f - nd->scr_crop_h) * 0.5f;
                        } else if (PtInRect(&ws->ih.r_insp_scr_crop_left, pt)) {
                            nd->scr_crop_x = 0.0f;
                        } else if (PtInRect(&ws->ih.r_insp_scr_crop_right, pt)) {
                            nd->scr_crop_x = 1.0f - nd->scr_crop_w;
                        } else if (PtInRect(&ws->ih.r_insp_scr_crop_top, pt)) {
                            nd->scr_crop_y = 0.0f;
                        } else if (PtInRect(&ws->ih.r_insp_scr_crop_bottom, pt)) {
                            nd->scr_crop_y = 1.0f - nd->scr_crop_h;
                        }
                        sync_screen_node_preview_and_layouts(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_reset, pt)) {
                        nd->scr_crop_x = 0.0f; nd->scr_crop_y = 0.0f;
                        nd->scr_crop_w = 1.0f; nd->scr_crop_h = 1.0f;
                        apply_screen_crop_aspect(nd);
                        sync_screen_node_preview_and_layouts(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_crop_mm, pt)) {
                        int dmode = -1;
                        if (PtInRect(&ws->ih.r_insp_scr_crop_tl, pt))      dmode = 1;
                        else if (PtInRect(&ws->ih.r_insp_scr_crop_tr, pt)) dmode = 2;
                        else if (PtInRect(&ws->ih.r_insp_scr_crop_bl, pt)) dmode = 3;
                        else if (PtInRect(&ws->ih.r_insp_scr_crop_br, pt)) dmode = 4;
                        else if (PtInRect(&ws->ih.r_insp_scr_crop_box, pt)) dmode = 0;
                        if (dmode >= 0) {
                            ws->scr_crop_drag_mode = dmode;
                            ws->scr_crop_dx        = nd->scr_crop_x;
                            ws->scr_crop_dy        = nd->scr_crop_y;
                            ws->scr_crop_dw        = nd->scr_crop_w;
                            ws->scr_crop_dh        = nd->scr_crop_h;
                            ws->scr_crop_mx        = x;
                            ws->scr_crop_my        = y;
                            ws->scr_crop_frame     = ws->ih.r_insp_scr_crop_frame;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                    if (rata_node_fx_def(nd)) fx_insp_lbutton(hwnd, ws, sni, nd, pt);
                    return 0;
                }

                if (nd->kind == RATA_NODE_VIDEO_PROC) {
                    if (PtInRect(&ws->ih.r_insp_vc_lut_clr, pt)) {
                        nd->vc_lut_path[0] = 0;
                        rata_export_update_live(ws->app);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vc_lut, pt)) {
                        wchar_t fbuf[260];
                        wcscpy(fbuf, nd->vc_lut_path);
                        OPENFILENAMEW ofn;
                        memset(&ofn, 0, sizeof(ofn));
                        ofn.lStructSize = sizeof(ofn);
                        ofn.hwndOwner   = hwnd;
                        ofn.lpstrFilter = L"LUT files (*.cube)\0*.cube\0All Files (*.*)\0*.*\0";
                        ofn.lpstrFile   = fbuf;
                        ofn.nMaxFile    = 260;
                        ofn.Flags       = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
                        if (GetOpenFileNameW(&ofn)) {
                            rata_lut_refresh(fbuf);      /* it may have been edited since it was loaded */
                            if (rata_lut_load(fbuf)) {
                                wcscpy(nd->vc_lut_path, fbuf);
                                rata_export_update_live(ws->app);
                                rata_config_save(ws->app);
                            } else {
                                set_toast(ws, L"Not a readable .cube file", 2200);
                            }
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_type, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_VPROC_TYPE, sni, ws->ih.r_insp_vp_type, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (rata_node_fx_def(nd)) {
                        fx_insp_lbutton(hwnd, ws, sni, nd, pt);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_hsl_btn, pt)) {
                        nd->vp_hsl_on = !nd->vp_hsl_on;
                        refresh_video_node(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_hsl_reset, pt)) {
                        nd->vp_hue = 0.0f; nd->vp_sat = 0.0f; nd->vp_light = 0.0f;
                        refresh_video_node(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_hue_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VP_HUE, "Hue Shift (-180..+180 deg)", nd->vp_hue, 0);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_sat_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VP_SAT, "Saturation (-100..+100 %)", nd->vp_sat, 0);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_light_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VP_LIGHT, "Lightness (-100..+100 %)", nd->vp_light, 0);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    {
                        RECT*  scr_sls[3] = { &ws->ih.r_insp_vp_hue_slider, &ws->ih.r_insp_vp_sat_slider, &ws->ih.r_insp_vp_light_slider };
                        for (int si = 0; si < 3; ++si) {
                            if (PtInRect(scr_sls[si], pt)) {
                                int tw = scr_sls[si]->right - scr_sls[si]->left;
                                float t = (tw > 1) ? ((float)(x - scr_sls[si]->left) / (float)tw) : 0.0f;
                                if (t < 0.0f) t = 0.0f;
                                if (t > 1.0f) t = 1.0f;
                                nd->vp_hsl_on = true;
                                switch (si) {
                                    case 0: nd->vp_hue   = -180.0f + t * 360.0f; break;
                                    case 1: nd->vp_sat   = -100.0f + t * 200.0f; break;
                                    case 2: nd->vp_light = -100.0f + t * 200.0f; break;
                                }
                                ws->insp_drag_slider = 24 + si;
                                SetCapture(hwnd);
                                refresh_video_node(ws->app, sni);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_cv_btn, pt)) {
                        nd->vp_curve.enabled = !nd->vp_curve.enabled;
                        refresh_video_node(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_cv_reset, pt)) {
                        bool was_en = nd->vp_curve.enabled;
                        rata_light_curve_init_default(&nd->vp_curve);
                        nd->vp_curve.enabled = was_en;
                        refresh_video_node(ws->app, sni);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vp_cv_plot, pt)) {
                        RECT pr = ws->ih.r_insp_vp_cv_plot;
                        RataEqCurve* ec = &nd->vp_curve;
                        ec->enabled = true;
                        int hit_k = -1, best_d2 = 100;
                        for (int k = 0; k < ec->num_pts; ++k) {
                            int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                            int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                            int d2 = (x - px_k) * (x - px_k) + (y - py_k) * (y - py_k);
                            if (d2 <= best_d2) { best_d2 = d2; hit_k = k; }
                        }
                        if (hit_k < 0 && ec->num_pts < RATA_EQ_MAX_PTS) {
                            int pw = pr.right - pr.left - 1;
                            int ph = pr.bottom - pr.top - 1;
                            float xn = (pw > 1) ? ((float)(x - pr.left) / (float)pw) : 0.5f;
                            float yn = (ph > 1) ? ((float)(pr.bottom - 1 - y) / (float)ph) : 0.5f;
                            if (xn < 0.01f) xn = 0.01f;
                            if (xn > 0.99f) xn = 0.99f;
                            if (yn < 0.0f)  yn = 0.0f;
                            if (yn > 1.0f)  yn = 1.0f;
                            float yv = ec->y_min + yn * (ec->y_max - ec->y_min);
                            int ins = 1;
                            while (ins < ec->num_pts && ec->pts[ins].x_norm < xn) ins++;
                            for (int m = ec->num_pts; m > ins; --m) ec->pts[m] = ec->pts[m - 1];
                            ec->pts[ins] = (RataEqPoint){ xn, yv };
                            ec->num_pts++;
                            hit_k = ins;
                            refresh_video_node(ws->app, sni);
                        }
                        if (hit_k >= 0) {
                            ws->eq_drag_kind = 2;
                            ws->eq_drag_pt   = hit_k;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                    return 0;
                }

                /* Sample rate: per node on WASAPI nodes, engine rate on a Bus */
                if (PtInRect(&ws->ih.r_insp_sr, pt)) {
                    rata_menu_open_node_dropdown(&ws->menu, nd->kind == RATA_NODE_BUS ? RATA_GRP_SR : RATA_GRP_NODE_SR,
                                                 sni, ws->ih.r_insp_sr, ws->w, ws->h, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                for (int i = 0; i < 2; ++i) {
                    if (!PtInRect(&ws->ih.r_insp_level[i], pt)) continue;
                    rata_audio_node_level(ws->audio, sni, i == 1, NULL, &s_clip_seen[sni][i]);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                for (int i = 0; nd->kind == RATA_NODE_VOICE && i < ws->ih.bus_ui_cnt; ++i) {
                    if (!PtInRect(&ws->ih.bus_ui[i].r, pt)) continue;
                    rata_audio_voice_off(ws->audio, ws->ih.bus_ui[i].val, !rata_audio_voice_is_off(ws->audio, ws->ih.bus_ui[i].val));
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                for (int i = 0; nd->kind == RATA_NODE_BUS && i < ws->ih.bus_ui_cnt; ++i) {
                    if (!PtInRect(&ws->ih.bus_ui[i].r, pt)) continue;
                    bus_set(hwnd, ws, nd, ws->ih.bus_ui[i].what, ws->ih.bus_ui[i].val);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nd->kind == RATA_NODE_AUDIO_PROC && PtInRect(&ws->ih.r_insp_proc_type, pt)) {
                    rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_APROC_TYPE, sni, ws->ih.r_insp_proc_type, ws->w, ws->h, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (rata_node_fx_def(nd)) {
                    if (!notes_lbutton(hwnd, ws, sni, nd, pt)) fx_insp_lbutton(hwnd, ws, sni, nd, pt);
                    return 0;
                }
                if (rata_node_is_encoder(nd->kind) && handle_encoder_click(hwnd, ws, sni, pt)) return 0;
                if (nd->kind == RATA_NODE_AUDIO_ENC) {
                    struct { RECT* r; int grp; } dd[6] = {
                        { &ws->ih.r_insp_aenc_codec, RATA_GRP_AENC_CODEC }, { &ws->ih.r_insp_aenc_sr, RATA_GRP_AENC_SR },
                        { &ws->ih.r_insp_aenc_br, RATA_GRP_AENC_BITRATE },  { &ws->ih.r_insp_aenc_bits, RATA_GRP_AENC_BITS },
                        { &ws->ih.r_insp_aenc_dither, RATA_GRP_AENC_DITHER }, { &ws->ih.r_insp_aenc_flac, RATA_GRP_AENC_FLAC }
                    };
                    for (int k = 0; k < 6; ++k) {
                        if (!PtInRect(dd[k].r, pt)) continue;
                        if (node_is_recording(ws->app, sni)) set_toast(ws, L"Stop recording before changing the format", 1800);
                        else rata_menu_open_node_dropdown(&ws->menu, dd[k].grp, sni, *dd[k].r, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    return 0;
                }
                if (nd->kind == RATA_NODE_EXPORT) {
                    handle_export_click(hwnd, ws, sni, pt);
                    return 0;
                }
                if (nd->kind == RATA_NODE_STREAM) {
                    handle_stream_click(hwnd, ws, sni, pt);
                    return 0;
                }
                if (nd->kind == RATA_NODE_LAYOUT || rata_node_is_venc(nd->kind)) {
                    bool locked = node_is_recording(ws->app, sni);
                    if (PtInRect(&ws->ih.r_insp_venc_codec, pt)) {
                        if (locked) set_toast(ws, L"Stop recording before changing the codec", 1800);
                        else rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_VENC_CODEC, sni, ws->ih.r_insp_venc_codec, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (rata_node_is_venc(nd->kind) && PtInRect(&ws->ih.r_insp_venc_sub, pt)) {
                        if (locked) set_toast(ws, L"Stop recording before changing the codec", 1800);
                        else if (nd->kind == RATA_NODE_VIDEO_ENC && nd->venc_codec == RATA_VCODEC_GIF) {
                            nd->venc_gif_once = !nd->venc_gif_once;
                            rata_config_save(ws->app);
                        }
                        else rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_VENC_JPEG_SUB, sni, ws->ih.r_insp_venc_sub, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }

                    if (PtInRect(&ws->ih.r_insp_scr_res, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_RES, sni, ws->ih.r_insp_scr_res, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_w, pt) || PtInRect(&ws->ih.r_insp_scr_h, pt)) {
                        bool is_w = PtInRect(&ws->ih.r_insp_scr_w, pt);
                        if (locked) {
                            set_toast(ws, L"Stop recording before changing the size", 1800);
                        } else {
                            uint32_t rw = 1920u, rh = 1080u;
                            rata_venc_size(ws->app, sni, &rw, &rh);
                            if (is_w) open_dsp_modal(ws, sni, DSP_PARAM_SCR_W, "Width (px)", (float)rw, 0);
                            else      open_dsp_modal(ws, sni, DSP_PARAM_SCR_H, "Height (px)", (float)rh, 0);
                        }
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_aspect, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_ASPECT, sni, ws->ih.r_insp_scr_aspect, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_fit, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_FIT, sni, ws->ih.r_insp_scr_fit, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_filter, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_FILTER, sni, ws->ih.r_insp_scr_filter, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_lay_trans, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_LAY_TRANS, sni, ws->ih.r_insp_lay_trans, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_lay_trans_var, pt)) {
                        nd->lay_trans_variant = !nd->lay_trans_variant;
                        rata_export_update_live(ws->app);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_fps, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_FPS, sni, ws->ih.r_insp_scr_fps, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_fps_lock, pt)) {
                        nd->scr_fps_lock = !nd->scr_fps_lock;
                        rata_export_update_live(ws->app); /* applies live while recording */
                        rata_config_save(ws->app);
                        set_toast(ws, nd->scr_fps_lock ? L"FPS Lock on: always records at the set FPS"
                                                       : L"FPS Lock off: follows the fastest view, up to the set FPS", 2200);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_scr_bitrate, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_SCR_BITRATE, sni, ws->ih.r_insp_scr_bitrate, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (nd->kind == RATA_NODE_LAYOUT && ws->ih.r_insp_lay_fade.right > ws->ih.r_insp_lay_fade.left) {
                        RECT ft = ws->ih.r_insp_lay_fade;
                        InflateRect(&ft, 4, 6);
                        if (PtInRect(&ft, pt)) {
                            ws->insp_drag_slider = 30;
                            SetCapture(hwnd);
                            lay_fade_drag(ws, sni, pt);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                    }
                    for (int li = 0; li < ws->lay_ui_cnt; ++li) {
                        RataLayUiSlot* sl = &ws->lay_ui[li];
                        int wi = sl->wire_idx;
                        if (wi < 0 || wi >= RATA_MAX_WIRES || !ws->app->wires[wi].used) continue;
                        RataWire* wr = &ws->app->wires[wi];
                        {
                            RECT ot = sl->sld_opacity;
                            InflateRect(&ot, 4, 6);
                            if (ot.right > ot.left && PtInRect(&ot, pt)) {
                                ws->lay_op_wire = wi;
                                ws->insp_drag_slider = 29;
                                SetCapture(hwnd);
                                lay_opacity_drag(ws, sni, pt);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                        if (PtInRect(&sl->btn_solo, pt)) {
                            layout_solo_toggle(hwnd, ws, wi);
                            return 0;
                        }
                        if (wr->vid_hotkey && PtInRect(&sl->btn_key_clr, pt)) {
                            wr->vid_hotkey = 0;
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_key, pt)) {
                            ws->hk_cap_wire = (hk_was_cap == wi) ? -1 : wi;
                            hotkeys_sync(hwnd, ws);
                            SetFocus(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_black, pt)) {
                            wr->vid_black = !wr->vid_black;
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_hide, pt)) {
                            wr->vid_hidden = !wr->vid_hidden;
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_up, pt) && li > 0) {
                            for (int k = 0; k < ws->lay_ui_cnt; ++k) {
                                int kw = ws->lay_ui[k].wire_idx;
                                if (kw >= 0 && kw < RATA_MAX_WIRES && ws->app->wires[kw].used) {
                                    ws->app->wires[kw].vid_z = k;
                                }
                            }
                            int pw = ws->lay_ui[li - 1].wire_idx;
                            int tmp = wr->vid_z;
                            wr->vid_z = ws->app->wires[pw].vid_z;
                            ws->app->wires[pw].vid_z = tmp;
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_dn, pt) && li + 1 < ws->lay_ui_cnt) {
                            for (int k = 0; k < ws->lay_ui_cnt; ++k) {
                                int kw = ws->lay_ui[k].wire_idx;
                                if (kw >= 0 && kw < RATA_MAX_WIRES && ws->app->wires[kw].used) {
                                    ws->app->wires[kw].vid_z = k;
                                }
                            }
                            int nw = ws->lay_ui[li + 1].wire_idx;
                            int tmp = wr->vid_z;
                            wr->vid_z = ws->app->wires[nw].vid_z;
                            ws->app->wires[nw].vid_z = tmp;
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_aspect, pt)) {
                            rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_LAYER_ASPECT, wi, sl->btn_aspect, ws->w, ws->h, ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_fit, pt)) {
                            rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_LAYER_FIT, wi, sl->btn_fit, ws->w, ws->h, ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_blend, pt) || PtInRect(&sl->btn_filter, pt)) {
                            bool bm = PtInRect(&sl->btn_blend, pt);
                            rata_menu_open_node_dropdown(&ws->menu, bm ? RATA_GRP_LAYER_BLEND : RATA_GRP_LAYER_FILTER, wi,
                                                         bm ? sl->btn_blend : sl->btn_filter, ws->w, ws->h, ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_lock_pos, pt)) {
                            wr->vid_lock_pos = !wr->vid_lock_pos;
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_lock_ar, pt)) {
                            wr->vid_lock_ar = !wr->vid_lock_ar;
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_center, pt) || PtInRect(&sl->btn_left, pt) ||
                            PtInRect(&sl->btn_right, pt)  || PtInRect(&sl->btn_top, pt)  ||
                            PtInRect(&sl->btn_bottom, pt)) {
                            if (wr->vid_lock_pos) {
                                set_toast(ws, L"Position is locked", 1500);
                            } else {
                                if (PtInRect(&sl->btn_center, pt)) {
                                    wr->vid_x = (1.0f - wr->vid_w) * 0.5f;
                                    wr->vid_y = (1.0f - wr->vid_h) * 0.5f;
                                } else if (PtInRect(&sl->btn_left, pt)) {
                                    wr->vid_x = 0.0f;
                                } else if (PtInRect(&sl->btn_right, pt)) {
                                    wr->vid_x = 1.0f - wr->vid_w;
                                } else if (PtInRect(&sl->btn_top, pt)) {
                                    wr->vid_y = 0.0f;
                                } else if (PtInRect(&sl->btn_bottom, pt)) {
                                    wr->vid_y = 1.0f - wr->vid_h;
                                }
                                rata_export_update_live(ws->app);
                                rata_config_save(ws->app);
                            }
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->btn_reset, pt)) {
                            wr->vid_x = 0.0f;
                            wr->vid_y = 0.0f;
                            wr->vid_w = 1.0f;
                            wr->vid_h = 1.0f;
                            wr->vid_black  = false;
                            wr->vid_hidden = false;
                            apply_wire_container_aspect(ws->app, wi);
                            rata_export_update_live(ws->app);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        if (PtInRect(&sl->minimap, pt)) {
                            int dmode = -1;
                            if (PtInRect(&sl->corner_tl, pt))      dmode = 1;
                            else if (PtInRect(&sl->corner_tr, pt)) dmode = 2;
                            else if (PtInRect(&sl->corner_bl, pt)) dmode = 3;
                            else if (PtInRect(&sl->corner_br, pt)) dmode = 4;
                            else if (PtInRect(&sl->box_rc, pt))    dmode = 0;
                            if (dmode >= 0) {
                                if (wr->vid_lock_pos) {
                                    set_toast(ws, L"Position is locked", 1500);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    return 0;
                                }
                                ws->lay_drag_wire  = wi;
                                ws->lay_drag_mode  = dmode;
                                ws->lay_drag_vx    = wr->vid_x;
                                ws->lay_drag_vy    = wr->vid_y;
                                ws->lay_drag_vw    = wr->vid_w;
                                ws->lay_drag_vh    = wr->vid_h;
                                ws->lay_drag_mx    = x;
                                ws->lay_drag_my    = y;
                                ws->lay_drag_frame = sl->frame_rc;
                                SetCapture(hwnd);
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                } else if (nd->kind != RATA_NODE_BUS) {
                    if (PtInRect(&ws->ih.r_insp_nd_mode, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_NODE_MODE, sni, ws->ih.r_insp_nd_mode, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_nd_buf, pt)) {
                        rata_menu_open_node_dropdown(&ws->menu, RATA_GRP_NODE_BUF, sni, ws->ih.r_insp_nd_buf, ws->w, ws->h, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_enh, pt)) {
                        nd->enh_off = !nd->enh_off;
                        rata_enhance_sync(ws->app);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    for (int i = 0; i < 17; ++i) {
                        if (!PtInRect(&ws->ih.r_insp_ch_pair[i], pt)) continue;
                        nd->ch_pair = (uint8_t)i;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* Dry/Wet sliders and percentage boxes (EQ, Compressor, Limiter, Vibrato) */
                for (int m = 0; m < RATA_INSP_MIX_N; ++m) {
                    RECT msl, mval;
                    insp_mix_rects(ws, m, &msl, &mval);
                    float* mp = insp_mix_ptr(nd, m);
                    if (!mp) continue;
                    if (PtInRect(&mval, pt)) {
                        open_dsp_modal(ws, sni, (RataDspParamId)(DSP_PARAM_EQ_MIX + m), insp_mix_title(m), (*mp) * 100.0f, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&msl, pt)) {
                        int tw = msl.right - msl.left;
                        float t = (tw > 1) ? ((float)(x - msl.left) / (float)tw) : 1.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        *mp = t;
                        ws->insp_drag_slider = 9 + m;
                        SetCapture(hwnd);
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* 1) Tuner */
                if (PtInRect(&ws->ih.r_insp_tuner_ref, pt)) {
                    vdrag_begin(ws, (float)pt.x, (float)pt.y);
                    ws->fx_scrubbing     = false;
                    ws->insp_drag_slider = 34;
                    SetCapture(hwnd);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_tuner_btn, pt)) {
                    nd->tuner_on = !nd->tuner_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 3) Vibrato */
                if (PtInRect(&ws->ih.r_insp_vib_btn, pt)) {
                    nd->vib_on = !nd->vib_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_trig_btn, pt)) {
                    nd->vib_trig_on = !nd->vib_trig_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_unit, pt)) {
                    nd->vib_rate_unit = (nd->vib_rate_unit == RATA_VIB_BPM) ? RATA_VIB_MS : RATA_VIB_BPM;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_VIB_MIN, "Vibrato Min (st)", nd->vib_min_st, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_VIB_MAX, "Vibrato Max (st)", nd->vib_max_st, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_rate_val, pt)) {
                    if (nd->vib_rate_unit == RATA_VIB_BPM) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_RATE, "Vibrato Rate (BPM, 1/4)", nd->vib_rate_bpm, 0);
                    } else {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_RATE, "Vibrato Period (ms)", nd->vib_rate_ms, 0);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_rate_slider, pt)) {
                    int tw = ws->ih.r_insp_vib_rate_slider.right - ws->ih.r_insp_vib_rate_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_vib_rate_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    if (nd->vib_rate_unit == RATA_VIB_BPM) {
                        nd->vib_rate_bpm = roundf(20.0f * powf(300.0f / 20.0f, t));
                    } else {
                        nd->vib_rate_ms = roundf(20.0f * powf(5000.0f / 20.0f, t));
                    }
                    ws->insp_drag_slider = 18;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_delay_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_VIB_DELAY, "Vibrato Output Delay (ms)", nd->vib_delay_ms, 2);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_vib_delay_slider, pt)) {
                    const RECT r = ws->ih.r_insp_vib_delay_slider;
                    const float t = clampf_ui((float)(x - r.left) / (float)(r.right > r.left ? r.right - r.left : 1), 0.0f, 1.0f);
                    nd->vib_delay_ms = roundf(0.5f * powf(40.0f, t) * 100.0f) / 100.0f;
                    ws->insp_drag_slider = 21;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nd->vib_trig_on) {
                    if (PtInRect(&ws->ih.r_insp_vib_trig_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_TRIG, "Vibrato Trigger (dB)", nd->vib_trig_db, 0);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_trig_slider, pt)) {
                        int tw = ws->ih.r_insp_vib_trig_slider.right - ws->ih.r_insp_vib_trig_slider.left;
                        float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_vib_trig_slider.left) / (float)tw) : 0.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        nd->vib_trig_db = -60.0f + t * 60.0f;
                        ws->insp_drag_slider = 19;
                        SetCapture(hwnd);
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_wait_val, pt)) {
                        open_dsp_modal(ws, sni, DSP_PARAM_VIB_WAIT, "Vibrato Reset Wait (s)", nd->vib_wait_s, 2);
                        InvalidateRect(hwnd, NULL, FALSE); return 0;
                    }
                    if (PtInRect(&ws->ih.r_insp_vib_wait_slider, pt)) {
                        int tw = ws->ih.r_insp_vib_wait_slider.right - ws->ih.r_insp_vib_wait_slider.left;
                        float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_vib_wait_slider.left) / (float)tw) : 0.0f;
                        if (t < 0.0f) t = 0.0f;
                        if (t > 1.0f) t = 1.0f;
                        nd->vib_wait_s = 0.05f + t * 4.95f;
                        ws->insp_drag_slider = 20;
                        SetCapture(hwnd);
                        rata_audio_sync(ws->audio);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* EQ */
                {
                    RataEqUiBoxes* bx = &ws->ih.eq_box;
                    RataEqCurve* ec = &nd->eq;
                    RataDspParamId pbase = DSP_PARAM_EQ_YMAX;
                    const char* lbl = "EQ";
                    if (PtInRect(&bx->btn, pt)) {
                        ec->enabled = !ec->enabled;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->reset, pt)) {
                        bool was_en = ec->enabled;
                        rata_eq_init_default(ec);
                        ec->enabled = was_en;
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->ymax, pt)) {
                        char tbuf[48]; snprintf(tbuf, sizeof(tbuf), "%s Max Gain (dB)", lbl);
                        open_dsp_modal(ws, sni, pbase + 0, tbuf, ec->y_max, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->ymin, pt)) {
                        char tbuf[48]; snprintf(tbuf, sizeof(tbuf), "%s Min Gain (dB)", lbl);
                        open_dsp_modal(ws, sni, pbase + 1, tbuf, ec->y_min, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->xmin, pt)) {
                        char tbuf[48]; snprintf(tbuf, sizeof(tbuf), "%s Min Freq (Hz)", lbl);
                        open_dsp_modal(ws, sni, pbase + 2, tbuf, ec->x_min, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->xmax, pt)) {
                        char tbuf[48]; snprintf(tbuf, sizeof(tbuf), "%s Max Freq (Hz)", lbl);
                        open_dsp_modal(ws, sni, pbase + 3, tbuf, ec->x_max, 0);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (PtInRect(&bx->plot, pt)) {
                        RECT pr = bx->plot;
                        int hit_k = -1, best_d2 = 100;
                        for (int k = 0; k < ec->num_pts; ++k) {
                            int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                            int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                            int d2 = (x - px_k) * (x - px_k) + (y - py_k) * (y - py_k);
                            if (d2 <= best_d2) { best_d2 = d2; hit_k = k; }
                        }
                        if (hit_k < 0 && ec->num_pts < RATA_EQ_MAX_PTS) {
                            int pw = pr.right - pr.left - 1;
                            int ph = pr.bottom - pr.top - 1;
                            float xn = (pw > 1) ? ((float)(x - pr.left) / (float)pw) : 0.5f;
                            float yn = (ph > 1) ? ((float)(pr.bottom - 1 - y) / (float)ph) : 0.5f;
                            if (xn < 0.01f) xn = 0.01f;
                            if (xn > 0.99f) xn = 0.99f;
                            if (yn < 0.0f) yn = 0.0f;
                            if (yn > 1.0f) yn = 1.0f;
                            float ydb = ec->y_min + yn * (ec->y_max - ec->y_min);
                            int ins = 1;
                            while (ins < ec->num_pts && ec->pts[ins].x_norm < xn) ins++;
                            for (int m = ec->num_pts; m > ins; --m) ec->pts[m] = ec->pts[m - 1];
                            ec->pts[ins] = (RataEqPoint){ xn, ydb };
                            ec->num_pts++;
                            hit_k = ins;
                            rata_audio_sync(ws->audio);
                        }
                        if (hit_k >= 0) {
                            ws->eq_drag_kind = 0;
                            ws->eq_drag_pt   = hit_k;
                            SetCapture(hwnd);
                            InvalidateRect(hwnd, NULL, FALSE);
                        }
                        return 0;
                    }
                }

                /* 5) Compressor */
                if (PtInRect(&ws->ih.r_insp_comp_btn, pt)) {
                    nd->comp_on = !nd->comp_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_thresh_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_THRESH, "Comp Threshold (dB)", nd->comp_thresh_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_ratio_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_RATIO, "Comp Ratio (:1)", nd->comp_ratio, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_att_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_ATT, "Comp Attack (ms)", nd->comp_attack_ms, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_rel_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_REL, "Comp Release (ms)", nd->comp_release_ms, 0);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_makeup_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_COMP_MAKEUP, "Comp Makeup (dB)", nd->comp_makeup_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_comp_thresh_slider, pt) ||
                    PtInRect(&ws->ih.r_insp_comp_ratio_slider, pt) ||
                    PtInRect(&ws->ih.r_insp_comp_makeup_slider, pt)) {
                    RECT tr; int sid;
                    if (PtInRect(&ws->ih.r_insp_comp_thresh_slider, pt))      { tr = ws->ih.r_insp_comp_thresh_slider; sid = 5; }
                    else if (PtInRect(&ws->ih.r_insp_comp_ratio_slider, pt))  { tr = ws->ih.r_insp_comp_ratio_slider;  sid = 6; }
                    else                                                   { tr = ws->ih.r_insp_comp_makeup_slider; sid = 7; }
                    int tw = tr.right - tr.left;
                    float t = (tw > 1) ? ((float)(x - tr.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    if (sid == 5)      nd->comp_thresh_db = -60.0f + t * 60.0f;
                    else if (sid == 6) nd->comp_ratio     = 1.0f + t * 19.0f;
                    else               nd->comp_makeup_db = -12.0f + t * 36.0f;
                    ws->insp_drag_slider = sid;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 7) Limiter */
                if (PtInRect(&ws->ih.r_insp_lim_btn, pt)) {
                    nd->lim_on = !nd->lim_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_lim_ceil_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_LIM_CEIL, "Limiter Ceiling (dB)", nd->lim_ceiling_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_lim_rel_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_LIM_REL, "Limiter Release (ms)", nd->lim_release_ms, 0);
                    InvalidateRect(hwnd, NULL, FALSE); return 0;
                }
                if (PtInRect(&ws->ih.r_insp_lim_ceil_slider, pt)) {
                    int tw = ws->ih.r_insp_lim_ceil_slider.right - ws->ih.r_insp_lim_ceil_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_lim_ceil_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->lim_ceiling_db = -24.0f + t * 24.0f;
                    ws->insp_drag_slider = 8;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 8) Volume & Normalize */
                if (PtInRect(&ws->ih.r_insp_gain_btn, pt)) {
                    nd->gain_on = !nd->gain_on;
                    rata_audio_sync(ws->audio); rata_config_save(ws->app); InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_gain_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_VAL, "Volume (dB)", nd->gain_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_gain_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_MIN, "Volume Min Bound (dB)", nd->gain_min_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_gain_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_GAIN_MAX, "Volume Max Bound (dB)", nd->gain_max_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_gain_slider, pt)) {
                    int tw = ws->ih.r_insp_gain_slider.right - ws->ih.r_insp_gain_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_gain_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->gain_on  = true;
                    nd->gain_db = nd->gain_min_db + t * (nd->gain_max_db - nd->gain_min_db);
                    if (!(wp & MK_SHIFT) && fabsf(nd->gain_db) < 0.02f * (nd->gain_max_db - nd->gain_min_db)) nd->gain_db = 0.0f;
                    ws->insp_drag_slider = 1;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_btn, pt)) {
                    nd->norm_on = !nd->norm_on;
                    rata_audio_sync(ws->audio);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_val, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_VAL, "Normalize Target (dB)", nd->norm_target_db, 1);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_min, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_MIN, "Normalize Min Bound (dB)", nd->norm_min_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_max, pt)) {
                    open_dsp_modal(ws, sni, DSP_PARAM_NORM_MAX, "Normalize Max Bound (dB)", nd->norm_max_db, 0);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->ih.r_insp_norm_slider, pt)) {
                    int tw = ws->ih.r_insp_norm_slider.right - ws->ih.r_insp_norm_slider.left;
                    float t = (tw > 1) ? ((float)(x - ws->ih.r_insp_norm_slider.left) / (float)tw) : 0.0f;
                    if (t < 0.0f) t = 0.0f;
                    if (t > 1.0f) t = 1.0f;
                    nd->norm_target_db = nd->norm_min_db + t * (nd->norm_max_db - nd->norm_min_db);
                    if (nd->norm_target_db > 0.0f) nd->norm_target_db = 0.0f;
                    ws->insp_drag_slider = 2;
                    SetCapture(hwnd);
                    rata_audio_sync(ws->audio);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                return 0;
            }

            if (ws->app->map_scope) {
                /* The open variant's panel: around it closes it, its bar switches and sets keys */
                int sv = (int)ws->app->map_scope - 1;
                RataVarPanelHit vh = rata_varpanel_hit(&ws->vpanel, pt);
                switch (vh.part) {
                case RATA_VP_OUTSIDE:
                case RATA_VP_CLOSE: variant_panel_close(hwnd, ws); return 0;
                case RATA_VP_CHIP:  variant_switch_ui(hwnd, ws, sv, vh.pos); return 0;
                case RATA_VP_KEY:   variant_key_capture(hwnd, ws, sv, vh.pos); return 0;
                case RATA_VP_ADD:   variant_add_pos_ui(hwnd, ws, sv); return 0;
                case RATA_VP_MAP:   break;
                default:            return 0;
                }
            }

            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                /* 0) Note tabs and unfolded note cards lie on top of the map */
                const RataNoteHit* nh = rata_notes_hit(&ws->notes_ui, pt, 0);
                if (nh && nh->type == RATA_NH_LINK && nh->node < 0 && rata_canvas_hit_node(ws->app, vp, x, y) >= 0) {
                    nh = NULL;   /* a link of a map note under a node: the node is on top */
                }
                if (nh && nh->type != RATA_NH_MAP && nh->type != RATA_NH_MAP_RESIZE) {
                    notes_click(hwnd, ws, nh);
                    return 0;
                }

                /* 1) Pin hit -> ALWAYS start wiring first so panning/nodes never interfere */
                int pn = -1, pi = 0; bool pin_in = false;
                if (rata_canvas_hit_pin(ws->app, vp, x, y, &pn, &pin_in, &pi)) {
                    ws->wiring         = true;
                    ws->wire_src_node  = pn;
                    ws->wire_src_is_in = pin_in;
                    ws->wire_src_pin   = pi;
                    SetCapture(hwnd);
                    SetCursor(LoadCursor(NULL, IDC_CROSS));
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                bool ctrl  = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                bool shift = (GetKeyState(VK_SHIFT)   & 0x8000) != 0;

                /* 1c) A position tab on a Variant node switches to it */
                int tab_node = -1, tab_pos = 0;
                if (!ctrl && !shift && rata_canvas_hit_var_tab(ws->app, vp, x, y, &tab_node, &tab_pos)) {
                    variant_switch_ui(hwnd, ws, (int)ws->app->nodes[tab_node].var_ref - 1, tab_pos);
                    return 0;
                }

                /* 2) Ctrl + Left-drag -> marquee box selection of nodes & wires (Ctrl+Click toggles single item) */
                if (ctrl) {
                    if (!shift) {
                        /* Only preserve existing selection if clicking directly on an item to toggle it */
                        int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                        int hit_w = (hit_n < 0) ? rata_canvas_hit_wire(ws->app, vp, x, y) : -1;
                        int hit_p = (hit_n < 0 && hit_w < 0) ? rata_canvas_hit_pwire(ws->app, vp, x, y) : -1;
                        if (hit_n < 0 && hit_w < 0 && hit_p < 0 && !nh) {
                            memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                            memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                            memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                            memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        }
                    }
                    ws->marquee = true;
                    ws->marq_x0 = ws->marq_x1 = x;
                    ws->marq_y0 = ws->marq_y1 = y;
                    SetCapture(hwnd);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 3) Node hit -> select & drag node(s) */
                int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                if (hit_n >= 0) {
                    if (!shift && analyzer_lbutton(hwnd, ws, vp, hit_n, x, y)) return 0;
                    if (shift) {
                        ws->sel_nodes[hit_n] = !ws->sel_nodes[hit_n];
                    } else if (!ws->sel_nodes[hit_n]) {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        ws->sel_nodes[hit_n] = true;
                    }
                    if (ws->sel_nodes[hit_n]) {
                        ws->dragging_nodes = true;
                        rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &ws->drag_origin_wx, &ws->drag_origin_wy);
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            ws->drag_start_x[i] = ws->app->nodes[i].x;
                            ws->drag_start_y[i] = ws->app->nodes[i].y;
                        }
                        for (int n = 0; n < rata_top.notes; ++n) {
                            ws->note_start_x[n] = ws->app->notes[n].x;
                            ws->note_start_y[n] = ws->app->notes[n].y;
                        }
                        SetCapture(hwnd);
                        SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 3b) Map note -> select & drag (with the selection), or resize from its corner */
                if (nh) {
                    int ni = nh->note;
                    rata_canvas_screen_to_world(&ws->app->cfg, vp, (float)x, (float)y, &ws->drag_origin_wx, &ws->drag_origin_wy);
                    if (nh->type == RATA_NH_MAP_RESIZE) {
                        ws->note_drag     = ni;
                        ws->note_resizing = true;
                        ws->note_drag_w0  = ws->app->notes[ni].w;
                        ws->note_drag_h0  = ws->app->notes[ni].h;
                        SetCapture(hwnd);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (shift) {
                        ws->sel_notes[ni] = !ws->sel_notes[ni];
                    } else if (!ws->sel_notes[ni]) {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        ws->sel_notes[ni] = true;
                    }
                    if (ws->sel_notes[ni]) {
                        ws->dragging_nodes = true;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            ws->drag_start_x[i] = ws->app->nodes[i].x;
                            ws->drag_start_y[i] = ws->app->nodes[i].y;
                        }
                        for (int n = 0; n < rata_top.notes; ++n) {
                            ws->note_start_x[n] = ws->app->notes[n].x;
                            ws->note_start_y[n] = ws->app->notes[n].y;
                        }
                        SetCapture(hwnd);
                        SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 4) Port wire hit -> select it, like a wire (Shift adds / removes it) */
                int hit_pw = rata_canvas_hit_pwire(ws->app, vp, x, y);
                if (hit_pw >= 0) {
                    if (shift) {
                        ws->sel_pwires[hit_pw] = !ws->sel_pwires[hit_pw];
                    } else {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        ws->sel_pwires[hit_pw] = true;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 4b) Wire hit -> select wire */
                int hit_w = rata_canvas_hit_wire(ws->app, vp, x, y);
                if (hit_w >= 0) {
                    if (shift) {
                        ws->sel_wires[hit_w] = !ws->sel_wires[hit_w];
                    } else {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        ws->sel_wires[hit_w] = true;
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                /* 5) Empty canvas simple drag -> clear selection, fold open note lists & pan map */
                if (!shift) {
                    memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                    memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                    memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                    memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                }
                ws->notes_ui.open_node       = -1;
                ws->notes_ui.open_param_node = -1;
                ws->panning    = true;
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                SetCapture(hwnd);
                SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MBUTTONDOWN: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            if (ws->menu.open) rata_menu_close(&ws->menu);
            RECT vp = get_canvas_vp(ws);
            if (ws->modal_mode == MODAL_NONE && PtInRect(&vp, pt) && !PtInRect(&ws->r_bus_panel, pt)) {
                ws->panning    = true;
                ws->pan_last_x = x;
                ws->pan_last_y = y;
                SetCapture(hwnd);
                SetCursor(LoadCursor(NULL, IDC_SIZEALL));
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_CAPTURECHANGED:
            if (ws && (HWND)lp != hwnd && !ws->releasing_mouse) end_drags(hwnd, ws, false);
            return 0;
        case WM_LBUTTONUP: {
            if (!ws) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            if (text_fields_release(hwnd, ws)) return 0;

            if (ws->scr_crop_drag_mode >= 0) {
                ws->scr_crop_drag_mode = -1;
                release_mouse(ws);
                int sni = get_active_insp_node(ws);
                if (sni >= 0) sync_screen_node_preview_and_layouts(ws->app, sni);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->lay_drag_wire >= 0) {
                ws->lay_drag_wire = -1;
                release_mouse(ws);
                int sni = get_active_insp_node(ws);
                if (sni >= 0) rata_export_update_live(ws->app);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->insp_drag_slider == 34 && !ws->fx_scrubbing) {
                int sni = get_active_insp_node(ws);
                ws->insp_drag_slider = 0;
                release_mouse(ws);
                if (sni >= 0) open_dsp_modal(ws, sni, DSP_PARAM_TUNER_REF, "Reference A4 (Hz)", ws->app->nodes[sni].tuner_ref, 2);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->insp_drag_slider >= FX_DRAG_VALUE && !ws->fx_scrubbing) {   /* pressed and let go: typed */
                int i = ws->insp_drag_slider - FX_DRAG_VALUE, sni = get_active_insp_node(ws);
                ws->insp_drag_slider = 0;
                release_mouse(ws);
                if (sni >= 0 && rata_node_fx_def(&ws->app->nodes[sni])) fx_open_value(hwnd, ws, sni, &ws->app->nodes[sni], i, 0);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->insp_drag_slider != 0 || ws->eq_drag_pt >= 0) {
                ws->insp_drag_slider = 0;
                ws->eq_drag_pt       = -1;
                release_mouse(ws);
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && ws->app->nodes[sni].kind == RATA_NODE_SCREEN) {
                    sync_screen_node_preview_and_layouts(ws->app, sni);
                } else {
                    rata_audio_sync(ws->audio);
                }
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panel_drag_pending) {
                bool drop = ws->panel_dragging;
                ws->panel_drag_pending = false;
                ws->panel_dragging     = false;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                RECT vp = get_canvas_vp(ws);
                POINT pt = { x, y };
                if (drop && PtInRect(&vp, pt) && !PtInRect(&ws->r_bus_panel, pt)) {
                    RataLibItem item = ws->panel_drag_item;
                    lib_add_item(hwnd, ws, &item, x, y);
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->wiring) {
                RECT vp = get_canvas_vp(ws);
                int pn = -1, pi = 0; bool pin_in = false;
                if (rata_canvas_hit_pin(ws->app, vp, x, y, &pn, &pin_in, &pi) &&
                    pn != ws->wire_src_node && pin_in != ws->wire_src_is_in) {
                    int snode = (!ws->wire_src_is_in && pin_in) ? ws->wire_src_node : pn;
                    int spin  = (!ws->wire_src_is_in && pin_in) ? ws->wire_src_pin  : pi;
                    int dnode = (!ws->wire_src_is_in && pin_in) ? pn                : ws->wire_src_node;
                    int dpin  = (!ws->wire_src_is_in && pin_in) ? pi                : ws->wire_src_pin;
                    if ((GetKeyState(VK_SHIFT) & 0x8000) && wire_rest(ws, snode, spin, dnode, dpin, (GetKeyState(VK_CONTROL) & 0x8000) != 0)) {
                        /* done */
                    } else if (rata_variant_is_special(ws->app->nodes[snode].kind) || rata_variant_is_special(ws->app->nodes[dnode].kind)) {
                        /* A variant's pins: the wire becomes a port wire of that variant */
                        const char* err = NULL;
                        if (rata_variant_connect_pins(ws->app, snode, spin, dnode, dpin, &err)) variant_resync(hwnd, ws, NULL);
                        else if (err) toast_utf8(ws, err, 2400);
                    } else if (rata_canvas_add_wire(ws->app, snode, spin, dnode, dpin)) {
                        if (ws->app->nodes[dnode].kind == RATA_NODE_EXPORT) rata_export_sync_sections(ws->app, dnode);
                        /* A live Stream re-reads its encoders on the next frame (see rata_stream.c) */
                        rata_export_update_live(ws->app);
                        rata_audio_sync(ws->audio);
                        rata_config_save(ws->app);
                    } else {
                        RataMedia sm = rata_graph_pin_media(ws->app, snode, false, spin);
                        RataMedia dm = rata_graph_pin_media(ws->app, dnode, true, dpin);
                        const RataNode* dn = &ws->app->nodes[dnode];
                        if (sm != dm)                            set_toast(ws, L"Audio and video pins cannot be connected", 2200);
                        else if (rata_node_is_export(dn->kind))  set_toast(ws, L"Exports accept only encoders: video on the left pin, audio L/R on the right pins", 2600);
                        else if (rata_node_is_encoder(ws->app->nodes[snode].kind)) set_toast(ws, L"Encoders connect only to a File or Stream export", 2200);
                        else                                     set_toast(ws, L"This connection is not allowed", 1800);
                    }
                }
                ws->wiring       = false;
                ws->hov_pin_node = -1;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                {
                    /* Let go over the empty map: what can be added at its end */
                    POINT pt = { x, y };
                    float px = 0.0f, py = 0.0f;
                    rata_canvas_get_pin_pos(ws->app, vp, ws->wire_src_node, ws->wire_src_is_in, ws->wire_src_pin, &px, &py);
                    const RataNode* sn = &ws->app->nodes[ws->wire_src_node];
                    RataMedia md = rata_graph_pin_media(ws->app, ws->wire_src_node, ws->wire_src_is_in, ws->wire_src_pin);
                    if (pn < 0 && md != RATA_MEDIA_NONE && PtInRect(&vp, pt) && !(ws->left_open && PtInRect(&ws->r_bus_panel, pt)) &&
                        !(get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt)) &&
                        rata_canvas_hit_node(ws->app, vp, x, y) < 0 && hypotf((float)x - px, (float)y - py) > 40.0f) {
                        int off = (int)(40.0f * ws->app->cfg.zoom);
                        ws->ctx_menu_x   = x;
                        ws->ctx_menu_y   = ws->wire_src_is_in ? y - off : y + off;   /* its pins near the wire's end */
                        ws->replace_node = -1;
                        int grp = (md == RATA_MEDIA_AUDIO) ? RATA_GRP_ADD_AUDIO : RATA_GRP_ADD_VIDEO;
                        bool to_export = !ws->wire_src_is_in && rata_node_is_encoder(sn->kind), enc = ws->wire_src_is_in && rata_node_is_export(sn->kind);
                        if (enc) {   /* an export takes encoders only */
                            RataMenuResult add = { md == RATA_MEDIA_AUDIO ? RATA_ACT_ADD_AUDIO_ENC : RATA_ACT_ADD_VIDEO_ENC, 0 };
                            ws->loose = true;
                            apply_menu_action(hwnd, ws, add, -1);
                            ws->loose = false;
                        } else {
                            ws->loose = true;
                            rata_menu_open_ctx(&ws->menu, to_export ? RATA_GRP_ADD_EXPORT : grp, -1, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                            ws->menu.wire_from = ws->wire_src_is_in ? 2 : 1;
                            rata_menu_relayout(&ws->menu, ws->app);
                            ws->menu_open_ms = GetTickCount();
                        }
                    }
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->note_drag >= 0) {
                ws->note_drag     = -1;
                ws->note_resizing = false;
                release_mouse(ws);
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->dragging_nodes) {
                ws->dragging_nodes = false;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->panning) {
                ws->panning = false;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }

            if (ws->marquee) {
                RECT mr = norm_rect(ws->marq_x0, ws->marq_y0, x, y);
                RECT vp = get_canvas_vp(ws);
                if (mr.right - mr.left > 3 || mr.bottom - mr.top > 3) {
                    for (int i = 0; i < rata_top.nodes; ++i) {
                        if (rata_canvas_node_hits_rect(ws->app, vp, i, mr)) ws->sel_nodes[i] = true;
                    }
                    for (int w = 0; w < rata_top.wires; ++w) {
                        if (rata_canvas_wire_hits_rect(ws->app, vp, w, mr)) ws->sel_wires[w] = true;
                    }
                    for (int i = 0; i < rata_top.pwires; ++i) {
                        if (rata_canvas_pwire_hits_rect(ws->app, vp, i, mr)) ws->sel_pwires[i] = true;
                    }
                    for (int n = 0; n < rata_top.notes; ++n) {
                        if (rata_note_map_hits_rect(ws->app, vp, &ws->app->notes[n], mr)) ws->sel_notes[n] = true;
                    }
                } else {
                    /* Ctrl+Click without drag toggles single node, map note or wire */
                    int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                    const RataNoteHit* nh = (hit_n < 0) ? rata_notes_hit(&ws->notes_ui, (POINT){ x, y }, 0) : NULL;
                    if (hit_n >= 0) {
                        ws->sel_nodes[hit_n] = !ws->sel_nodes[hit_n];
                    } else if (nh && (nh->type == RATA_NH_MAP || nh->type == RATA_NH_MAP_RESIZE)) {
                        ws->sel_notes[nh->note] = !ws->sel_notes[nh->note];
                    } else {
                        int hit_w = rata_canvas_hit_wire(ws->app, vp, x, y);
                        int hit_p = (hit_w < 0) ? rata_canvas_hit_pwire(ws->app, vp, x, y) : -1;
                        if (hit_w >= 0)      ws->sel_wires[hit_w]  = !ws->sel_wires[hit_w];
                        else if (hit_p >= 0) ws->sel_pwires[hit_p] = !ws->sel_pwires[hit_p];
                    }
                }
                ws->marquee = false;
                release_mouse(ws);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_MBUTTONUP: {
            if (!ws) break;
            if (ws->panning) {
                ws->panning = false;
                release_mouse(ws);
                SetCursor(LoadCursor(NULL, IDC_ARROW));
                rata_config_save(ws->app);
            }
            return 0;
        }
        case WM_RBUTTONDOWN: {
            if (ws) modal_leave_inline(hwnd, ws);
            if (!ws || ws->modal_mode != MODAL_NONE || ws->panning || ws->dragging_nodes || ws->wiring || ws->marquee) break;
            int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
            POINT pt = { x, y };
            ws->menu_open_ms = GetTickCount();
            ws->ctx_menu_x = x;
            ws->ctx_menu_y = y;

            /* 1) Notes beside the inspector, the library (bus / layout / preset menus), the inspector
                  (setting label: Add Note; minimap reset / EQ delete point) */
            {
                const RataNoteHit* nh = rata_notes_hit(&ws->notes_ui, pt, 1);
                if (nh) {
                    if (nh->type == RATA_NH_CARD || nh->type == RATA_NH_CARD_DEL) {
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_NOTE_CTX, nh->note, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    }
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            if (lib_rbutton(hwnd, ws, pt)) return 0;
            int sni = get_active_insp_node(ws);
            if (sni >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                const RataNoteAnchor* na = PtInRect(&ws->r_insp_content, pt) ? rata_notes_anchor_at(&ws->notes_ui, pt) : NULL;
                if (na) {
                    ws->param_note_node = sni;
                    snprintf(ws->param_note_key, sizeof(ws->param_note_key), "%s", na->key);
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_PARAM_CTX, sni, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (PtInRect(&ws->r_insp_content, pt)) {
                    RataNode* nd = &ws->app->nodes[sni];
                    if (nd->kind == RATA_NODE_SCREEN) {
                        if (PtInRect(&ws->ih.r_insp_scr_crop_mm, pt)) {
                            nd->scr_crop_x = 0.0f; nd->scr_crop_y = 0.0f;
                            nd->scr_crop_w = 1.0f; nd->scr_crop_h = 1.0f;
                            apply_screen_crop_aspect(nd);
                            sync_screen_node_preview_and_layouts(ws->app, sni);
                            rata_config_save(ws->app);
                            InvalidateRect(hwnd, NULL, FALSE);
                            return 0;
                        }
                        return 0;
                    }
                    if (rata_node_fx_def(nd)) {
                        fx_insp_rbutton(hwnd, ws, nd, pt);
                        return 0;
                    }
                    if (nd->kind == RATA_NODE_VIDEO_PROC) {
                        RECT pr = ws->ih.r_insp_vp_cv_plot;
                        RataEqCurve* ec = &nd->vp_curve;
                        if (PtInRect(&pr, pt) && ec->num_pts > 2) {
                            for (int k = 1; k < ec->num_pts - 1; ++k) {
                                int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                                int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                                int d2 = (x - px_k) * (x - px_k) + (y - py_k) * (y - py_k);
                                if (d2 <= 100) {
                                    for (int m = k; m + 1 < ec->num_pts; ++m) ec->pts[m] = ec->pts[m + 1];
                                    ec->num_pts--;
                                    refresh_video_node(ws->app, sni);
                                    rata_config_save(ws->app);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    return 0;
                                }
                            }
                        }
                        return 0;
                    }
                    if (nd->kind == RATA_NODE_LAYOUT) {
                        for (int li = 0; li < ws->lay_ui_cnt; ++li) {
                            RataLayUiSlot* sl = &ws->lay_ui[li];
                            int wi = sl->wire_idx;
                            if (wi >= 0 && wi < RATA_MAX_WIRES && ws->app->wires[wi].used &&
                                PtInRect(&sl->minimap, pt)) {
                                RataWire* wr = &ws->app->wires[wi];
                                if (wr->vid_lock_pos) {
                                    set_toast(ws, L"Position is locked", 1500);
                                } else {
                                    wr->vid_x = 0.0f;
                                    wr->vid_y = 0.0f;
                                    wr->vid_w = 1.0f;
                                    wr->vid_h = 1.0f;
                                    wr->vid_black  = false;
                                    wr->vid_hidden = false;
                                    apply_wire_container_aspect(ws->app, wi);
                                    rata_export_update_live(ws->app);
                                    rata_config_save(ws->app);
                                }
                                InvalidateRect(hwnd, NULL, FALSE);
                                return 0;
                            }
                        }
                    }
                    {
                        RECT pr = ws->ih.eq_box.plot;
                        RataEqCurve* ec = &nd->eq;
                        if (PtInRect(&pr, pt) && ec->num_pts > 2) {
                            for (int k = 1; k < ec->num_pts - 1; ++k) {
                                int px_k = eq_x_to_px(pr, ec->pts[k].x_norm);
                                int py_k = eq_y_to_py(pr, ec, ec->pts[k].y_db);
                                int d2 = (x - px_k) * (x - px_k) + (y - py_k) * (y - py_k);
                                if (d2 <= 100) {
                                    for (int m = k; m + 1 < ec->num_pts; ++m) ec->pts[m] = ec->pts[m + 1];
                                    ec->num_pts--;
                                    rata_audio_sync(ws->audio);
                                    rata_config_save(ws->app);
                                    InvalidateRect(hwnd, NULL, FALSE);
                                    return 0;
                                }
                            }
                        }
                    }
                }
                return 0;
            }

            /* The open variant's panel: its name and position chips have their menus */
            if (ws->app->map_scope) {
                int sv = (int)ws->app->map_scope - 1;
                RataVarPanelHit vh = rata_varpanel_hit(&ws->vpanel, pt);
                if (vh.part == RATA_VP_CHIP || vh.part == RATA_VP_KEY) {
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_VTAB_CTX, sv * RATA_VARIANT_MAX_POS + vh.pos, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (vh.part == RATA_VP_NAME) {
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_VAR_CTX, sv, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (vh.part != RATA_VP_MAP) return 0;
            }

            /* 2) Right-click on Node, Wire, or Canvas background (preserve multi-selection!) */
            RECT vp = get_canvas_vp(ws);
            if (PtInRect(&vp, pt)) {
                const RataNoteHit* nh0 = rata_notes_hit(&ws->notes_ui, pt, 0);
                if (nh0 && (nh0->type == RATA_NH_CARD || nh0->type == RATA_NH_CARD_DEL)) {
                    rata_menu_open_ctx(&ws->menu, RATA_GRP_NOTE_CTX, nh0->note, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (nh0 && nh0->type == RATA_NH_NODE_TAB) return 0;
                int hit_n = rata_canvas_hit_node(ws->app, vp, x, y);
                int hit_m = (hit_n < 0 && nh0) ? nh0->note : -1;   /* map note */
                int hit_w = (hit_n < 0 && hit_m < 0) ? rata_canvas_hit_wire(ws->app, vp, x, y) : -1;

                /* A position tab on a Variant node has its own menu; the node itself gets the
                   selection menu like any node (with the variant's actions when it is alone) */
                {
                    int tab_node = -1, tab_pos = 0;
                    if (hit_n >= 0 && rata_canvas_hit_var_tab(ws->app, vp, x, y, &tab_node, &tab_pos)) {
                        int tv = (int)ws->app->nodes[tab_node].var_ref - 1;
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_VTAB_CTX, tv * RATA_VARIANT_MAX_POS + tab_pos, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }

                /* A port wire is selected like a wire */
                int hit_pw = (hit_n < 0 && hit_m < 0 && hit_w < 0) ? rata_canvas_hit_pwire(ws->app, vp, x, y) : -1;

                if (hit_n >= 0 || hit_w >= 0 || hit_m >= 0 || hit_pw >= 0) {
                    bool clicked_selected = (hit_n >= 0 && ws->sel_nodes[hit_n]) ||
                                            (hit_w >= 0 && ws->sel_wires[hit_w]) ||
                                            (hit_m >= 0 && ws->sel_notes[hit_m]) ||
                                            (hit_pw >= 0 && ws->sel_pwires[hit_pw]);
                    if (!clicked_selected) {
                        memset(ws->sel_nodes, 0, sizeof(ws->sel_nodes));
                        memset(ws->sel_wires, 0, sizeof(ws->sel_wires));
                        memset(ws->sel_notes, 0, sizeof(ws->sel_notes));
                        memset(ws->sel_pwires, 0, sizeof(ws->sel_pwires));
                        if (hit_n >= 0)      ws->sel_nodes[hit_n] = true;
                        else if (hit_m >= 0) ws->sel_notes[hit_m] = true;
                        else if (hit_w >= 0) ws->sel_wires[hit_w] = true;
                        else                 ws->sel_pwires[hit_pw] = true;
                    }

                    int sel_n_cnt = 0, sel_w_cnt = 0, single_w = -1, sel_pw_cnt = 0, single_pw = -1;
                    bool any_unmuted = false;
                    for (int i = 0; i < rata_top.pwires; ++i) {
                        if (!ws->app->pwires[i].used || !ws->sel_pwires[i]) continue;
                        sel_pw_cnt++;
                        single_pw = i;
                        if (!ws->app->pwires[i].props.muted) any_unmuted = true;
                    }
                    for (int i = 0; i < rata_top.nodes; ++i) {
                        if (ws->app->nodes[i].used && ws->sel_nodes[i]) {
                            sel_n_cnt++;
                            if (!ws->app->nodes[i].muted) any_unmuted = true;
                        }
                    }
                    for (int w = 0; w < rata_top.wires; ++w) {
                        if (ws->app->wires[w].used && ws->sel_wires[w]) {
                            sel_w_cnt++;
                            single_w = w;
                            if (!ws->app->wires[w].muted) any_unmuted = true;
                        }
                    }

                    /* Replace: the selected nodes all become the one picked, when one node can stand for them */
                    int single_n = -1;
                    bool repl_mixed = false;
                    if (sel_n_cnt >= 1) {
                        int g0 = -2;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            if (!ws->app->nodes[i].used || !ws->sel_nodes[i]) continue;
                            int g = rata_menu_replace_group(ws->app, i);
                            if (single_n < 0) { single_n = i; g0 = g; }
                            else if (g != g0) repl_mixed = true;
                        }
                        /* Replace lists devices: refresh them like the Add menu does */
                        RataNodeKind k = ws->app->nodes[single_n].kind;
                        if (!repl_mixed && (rata_node_is_wasapi(k) || k == RATA_NODE_SCREEN)) start_async_dev_enum(hwnd, ws, RATA_ENUM_ALL);
                    }
                    int ins_media = sel_insert_media(ws);
                    int sel_m_cnt = notes_selected_count(ws);
                    if (sel_n_cnt == 0 && sel_w_cnt == 0 && sel_pw_cnt == 0 && sel_m_cnt == 1 && hit_m >= 0) {
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_NOTE_CTX, hit_m, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (sel_n_cnt == 0 && sel_w_cnt == 0 && sel_pw_cnt == 1 && sel_m_cnt == 0 && single_pw >= 0) {
                        /* One port wire: its own menu, like one wire */
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_PWIRE_CTX, single_pw, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                        ws->menu.ins_media = ins_media;
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (sel_n_cnt == 0 && sel_w_cnt == 1 && sel_pw_cnt == 0 && sel_m_cnt == 0 && single_w >= 0) {
                        rata_menu_open_ctx(&ws->menu, RATA_GRP_WIRE_CTX, single_w, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    } else {
                        rata_menu_open_sel_ctx(&ws->menu, sel_n_cnt > 0, any_unmuted, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                    }
                    ws->menu.sel_node_cnt = sel_n_cnt;
                    ws->menu.sel_note_cnt = sel_m_cnt;
                    ws->menu.sel_chain    = sel_is_chain(ws);
                    ws->menu.ins_media    = ins_media;
                    ws->menu.ins_several  = ins_media == RATA_MEDIA_AUDIO && insert_several(ws);   /* video: one input, one wire */
                    ws->menu.ins_loops    = ws->menu.ins_several && insert_one_loops(ws);
                    {
                        /* Variant nodes in the selection */
                        int n_fixed = 0;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            const RataNode* sn = &ws->app->nodes[i];
                            if (!sn->used || !ws->sel_nodes[i] || !rata_variant_is_special(sn->kind)) continue;
                            ws->menu.sel_special = true;
                            if (sn->kind != RATA_NODE_VARIANT) n_fixed++;
                        }
                        ws->menu.sel_fixed_only = n_fixed > 0 && n_fixed == sel_n_cnt && sel_w_cnt == 0 && sel_m_cnt == 0;
                        if (sel_n_cnt == 1 && single_n >= 0 && ws->app->nodes[single_n].kind == RATA_NODE_VARIANT) {
                            ws->menu.sel_variant = (int)ws->app->nodes[single_n].var_ref - 1;
                            ws->menu.target_idx  = ws->menu.sel_variant;   /* for Open / Rename / Add Position */
                        }
                    }
                    {
                        /* Bypass is offered while a processor is selected; Remove Bypass once all are bypassed */
                        int can = 0, on = 0;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            const RataNode* sn = &ws->app->nodes[i];
                            if (!sn->used || !ws->sel_nodes[i] || !rata_node_can_bypass(sn)) continue;
                            can++;
                            if (sn->bypass) on++;
                        }
                        ws->menu.sel_bypass = (can == 0) ? -1 : (on == can ? 1 : 0);
                        /* Register Camera while a selected Stream node's camera is not; Unregister once all are */
                        int ns = 0, reg = 0;
                        for (int i = 0; i < rata_top.nodes; ++i) {
                            const RataNode* sn = &ws->app->nodes[i];
                            if (!sn->used || !ws->sel_nodes[i] || sn->kind != RATA_NODE_STREAM) continue;
                            ns++;
                            if (sn->str_cam_reg == RATA_VCAM_REGISTERED) reg++;
                        }
                        ws->menu.sel_cam = (ns == 0 || !rata_stream_vcam_supported(NULL, 0)) ? -1 : (reg == ns ? 1 : 0);
                    }
                    ws->menu.sel_parallel  = parallel_any(ws);
                    ws->menu.sel_joins     = selection_joins(ws);
                    ws->menu.can_copy_set  = sel_n_cnt == 1 && single_n >= 0 && settings_kind(&ws->app->nodes[single_n]);
                    for (int i = 0; i < rata_top.nodes && !ws->menu.can_paste_set; ++i) ws->menu.can_paste_set = ws->sel_nodes[i] && settings_fit(ws, i);
                    ws->menu.replace_node  = single_n;
                    ws->menu.replace_mixed = repl_mixed;
                    {
                        int sa = -1, sb = -1;
                        ws->menu.sel_swap = sel_n_cnt == 2 && selected_pair(ws, &sa, &sb) && nodes_swappable(ws->app, sa, sb);
                    }
                    rata_menu_relayout(&ws->menu, ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }

                start_async_dev_enum(hwnd, ws, RATA_ENUM_ALL);   /* usually changes nothing: drivers tell when they do */
                ws->loose = false;
                rata_menu_open(&ws->menu, x, y, ws->w, ws->h - RATA_SB_H, ws->app);
                ws->menu.can_paste = IsClipboardFormatAvailable(clip_format()) != 0;
                if (ws->menu.can_paste) rata_menu_relayout(&ws->menu, ws->app);
                InvalidateRect(hwnd, NULL, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            if (ws) modal_leave_inline(hwnd, ws);
            if (!ws || ws->modal_mode != MODAL_NONE) break;

            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            short delta = GET_WHEEL_DELTA_WPARAM(wp);
            if (ws->menu.open) {
                if (rata_menu_on_wheel(&ws->menu, pt.x, pt.y, delta > 0 ? -2 : 2, ws->app)) { InvalidateRect(hwnd, NULL, FALSE); return 0; }
                rata_menu_close(&ws->menu);
            }
            if (ws->left_open && PtInRect(&ws->r_bus_panel, pt)) {
                ws->wheel_rest += (float)delta * 64.0f / (float)WHEEL_DELTA;
                int px = (int)ws->wheel_rest;
                ws->wheel_rest -= (float)px;
                rata_library_scroll(&ws->lib, -px);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            {
                int sni = get_active_insp_node(ws);
                if (sni >= 0 && ws->app->nodes[sni].kind == RATA_NODE_SCREEN && PtInRect(&ws->ih.r_insp_scr_rot_dial, pt)) {
                    RataNode* nd = &ws->app->nodes[sni];
                    float st = (GetKeyState(VK_SHIFT) & 0x8000) ? 0.1f : 1.0f;
                    float r = nd->scr_rotate + ((delta > 0) ? st : -st);
                    r = roundf(r / st) * st;
                    if (r > 180.0f) r -= 360.0f;
                    if (r < -180.0f) r += 360.0f;
                    nd->scr_rotate = r;
                    sync_screen_node_preview_and_layouts(ws->app, sni);
                    rata_config_save(ws->app);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
            }
            if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_content, pt) && GetCapture() != hwnd) {
                int sni = get_active_insp_node(ws);
                RataNode* nd = &ws->app->nodes[sni];
                float notches = (float)delta / (float)WHEEL_DELTA;
                if (delta != 0 && PtInRect(&ws->ih.r_insp_tuner_ref, pt)) {
                    tuner_ref_set(ws, nd, roundf((nd->tuner_ref + notches * (key_down(VK_SHIFT) ? 0.1f : 1.0f)) * 100.0f) / 100.0f);
                    InvalidateRect(hwnd, NULL, FALSE);
                    return 0;
                }
                if (delta != 0 && rata_node_fx_def(nd)) {
                    if (key_down(VK_CONTROL) && fx_wheel_at(hwnd, ws, nd, pt, notches, key_down(VK_SHIFT))) return 0;
                    if (eq_band_wheel(hwnd, ws, nd, pt, notches, key_down(VK_SHIFT))) return 0;
                }
            }
            if (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt)) {
                ws->wheel_rest += (float)delta * 42.0f / (float)WHEEL_DELTA;
                int px = (int)ws->wheel_rest;
                ws->wheel_rest -= (float)px;
                ws->insp_scroll -= px;
                if (ws->insp_scroll < 0) ws->insp_scroll = 0;
                if (ws->insp_scroll > ws->insp_max_scroll) ws->insp_scroll = ws->insp_max_scroll;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            RECT vp = get_canvas_vp(ws);
            if (!PtInRect(&vp, pt)) {
                pt.x = (vp.left + vp.right) / 2;
                pt.y = (vp.top  + vp.bottom) / 2;
            }

            /* The same proportion at every zoom, as far as the wheel (or the touchpad) turned */
            float n = (float)delta / (float)WHEEL_DELTA, old_z = ws->app->cfg.zoom;
            float new_z = old_z * powf((GetKeyState(VK_SHIFT) & 0x8000) ? 1.03f : 1.1f, n);
            if (delta % WHEEL_DELTA == 0) {
                new_z = roundf(new_z * 100.0f) / 100.0f;
                if (fabsf(new_z - old_z) < 0.005f) new_z = old_z + (n > 0.0f ? 0.01f : -0.01f);       /* far away 10 % of it is less than 1 % */
                if ((old_z < 1.0f && new_z > 1.0f) || (old_z > 1.0f && new_z < 1.0f)) new_z = 1.0f;   /* never past 100 % */
            }
            rata_canvas_zoom_at_screen(&ws->app->cfg, &ws->anim, vp, (float)pt.x, (float)pt.y, new_z);
            rata_config_save(ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return 0;
        }
        case WM_MOUSEHWHEEL: {
            if (!ws || ws->modal_mode != MODAL_NONE || GetCapture() == hwnd) break;
            POINT pt = { GET_X_LPARAM(lp), GET_Y_LPARAM(lp) };
            ScreenToClient(hwnd, &pt);
            RECT vp = get_canvas_vp(ws);
            if (!PtInRect(&vp, pt) || (ws->left_open && PtInRect(&ws->r_bus_panel, pt)) ||
                (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, pt))) break;
            if (ws->menu.open) rata_menu_close(&ws->menu);
            rata_canvas_pan_by_pixels(&ws->app->cfg, &ws->anim, -(float)GET_WHEEL_DELTA_WPARAM(wp) * 60.0f / (float)WHEEL_DELTA, 0.0f);
            rata_config_save(ws->app);
            InvalidateRect(hwnd, NULL, FALSE);
            return TRUE;
        }
        case WM_HOTKEY:
            if (ws && wp >= RATA_HOTKEY_BASE && wp < (WPARAM)(RATA_HOTKEY_BASE + RATA_MAX_WIRES)) {
                layout_solo_toggle(hwnd, ws, (int)wp - RATA_HOTKEY_BASE);
                return 0;
            }
            if (ws && wp >= RATA_VHOTKEY_BASE && wp < (WPARAM)(RATA_VHOTKEY_BASE + RATA_MAX_VARIANTS * RATA_VARIANT_MAX_POS)) {
                int k = (int)wp - RATA_VHOTKEY_BASE;
                variant_switch_ui(hwnd, ws, k / RATA_VARIANT_MAX_POS, k % RATA_VARIANT_MAX_POS);
                return 0;
            }
            break;
        case RATA_MSG_TRIGGER:
            if (ws) mute_keys_pump(hwnd, ws);
            return 0;
        case WM_SYSKEYDOWN:
            if (ws && (ws->mk_cap >= 0 || mute_key_takes(ws, wp))) return 0;
            if (ws && ws->hk_cap_wire >= 0) { hotkey_capture_key(hwnd, ws, wp); return 0; }
            if (ws && ws->vhk_cap >= 0)     { vhotkey_capture_key(hwnd, ws, wp); return 0; }
            break;
        case WM_KEYDOWN: {
            if (!ws) break;
            if (ws->mk_cap >= 0 || (ws->mk_eat && ws->mk_eat == wp)) return 0;
            if (ws->hk_cap_wire >= 0) { hotkey_capture_key(hwnd, ws, wp); return 0; }
            if (ws->vhk_cap >= 0)     { vhotkey_capture_key(hwnd, ws, wp); return 0; }
            if (ws->modal_mode == MODAL_NOTE) {
                note_editor_key(hwnd, ws, wp);
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && ws->lib.search_focus && ws->left_open) {
                /* Typing goes to the library search; keys never reach the map meanwhile */
                if (wp == VK_ESCAPE) {
                    if (ws->lib.search[0]) { ws->lib.search[0] = L'\0'; rata_te_reset(&ws->lib.search_te, false); }
                    else                   ws->lib.search_focus = false;
                    ws->lib.scroll[RATA_LIB_SECTION_COUNT] = 0;
                } else {
                    bool changed = false;
                    rata_te_key(&ws->lib.search_te, hwnd, (UINT)wp, NULL, &changed);
                    if (changed) ws->lib.scroll[RATA_LIB_SECTION_COUNT] = 0;
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && (GetKeyState(VK_CONTROL) & 0x8000) && wp == 'F') {
                ws->left_open = true;
                ws->lib.search_focus = true;
                lib_poll_sources(hwnd, ws, true);
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode != MODAL_NONE) {
                if (wp == VK_ESCAPE) {
                    ws->modal_mode = MODAL_NONE; ws->replace_node = -1;
                    ws->modal_te.mouse_sel = false;
                } else if (ws->modal_mode == MODAL_DSP_VAL && wp == VK_TAB) {
                    modal_tab(hwnd, ws, key_down(VK_SHIFT) ? -1 : 1);
                } else if (ws->modal_mode == MODAL_DSP_VAL && (wp == VK_UP || wp == VK_DOWN)) {
                    modal_nudge(ws, wp == VK_UP ? 1 : -1);
                } else {
                    modal_field_key(hwnd, ws, (UINT)wp);
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            } else {
                if (mute_key_takes(ws, wp)) return 0;
                if (!(lp & (1 << 30))) rata_undo_poll(&ws->undo, ws->app, false, GetTickCount(), true);   /* not on auto-repeat */
                if (GetKeyState(VK_CONTROL) & 0x8000) {
                    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    if (wp == 'Z' || wp == 'Y') {
                        if (!ws->dragging_nodes && !ws->wiring && !ws->marquee && !ws->panning && GetCapture() != hwnd) {
                            undo_step(hwnd, ws, wp == 'Y' || shift);
                        }
                        return 0;
                    }
                    if (wp == 'A') { map_select_all(hwnd, ws); return 0; }
                    if (wp == 'O' || wp == 'S') {
                        if (GetCapture() != hwnd && !(lp & (1 << 30))) {
                            if (ws->menu.open) rata_menu_close(&ws->menu);
                            project_dialog(hwnd, ws, wp == 'S');
                        }
                        return 0;
                    }
                    bool edit = GetCapture() != hwnd && !(lp & (1 << 30));
                    if (wp == 'C' || wp == 'V' || wp == 'X' || wp == 'D') {
                        if (!edit) return 0;
                        if (ws->menu.open) rata_menu_close(&ws->menu);
                        if (wp == 'C' && shift)      settings_copy(hwnd, ws);
                        else if (wp == 'V' && shift) settings_paste(hwnd, ws);
                        else if (wp == 'C')          sel_copy(hwnd, ws);
                        else if (wp == 'D' && shift) sel_parallel(hwnd, ws);
                        else if (wp == 'D')          sel_duplicate(hwnd, ws);
                        else if (wp == 'X') {
                            RataMenuResult cut = { RATA_ACT_SEL_CUT, 0 };
                            apply_menu_action(hwnd, ws, cut, -1);
                        } else {
                            /* at the mouse when it is over the map */
                            RECT vp = get_canvas_vp(ws);
                            POINT mp = { ws->mouse_x, ws->mouse_y };
                            int cx = mp.x, cy = mp.y;
                            if (!PtInRect(&vp, mp) || (ws->left_open && PtInRect(&ws->r_bus_panel, mp)) ||
                                (get_active_insp_node(ws) >= 0 && PtInRect(&ws->r_insp_panel, mp))) visible_map_center(ws, &cx, &cy);
                            sel_paste(hwnd, ws, cx, cy);
                        }
                        return 0;
                    }
                    if (wp == 'M') {
                        if (!edit) return 0;
                        if (ws->menu.open) rata_menu_close(&ws->menu);
                        simplify_start(hwnd, ws);
                        return 0;
                    }
                    if (wp == 'L') {
                        if (!edit) return 0;
                        if (ws->menu.open) rata_menu_close(&ws->menu);
                        map_arrange(hwnd, ws, !shift);   /* the selection; with Shift, or without one, everything */
                        return 0;
                    }
                    if (wp == '0' || wp == VK_NUMPAD0) {
                        RataMenuResult z = { RATA_ACT_ZOOM_PCT, 100 };
                        apply_menu_action(hwnd, ws, z, -1);
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                }
                if (wp == VK_F2 && GetCapture() != hwnd && !ws->menu.open) { node_rename_open(hwnd, ws); return 0; }
                if (wp == VK_HOME && GetCapture() != hwnd) { map_fit(hwnd, ws, key_down(VK_SHIFT)); return 0; }
                if (wp >= VK_LEFT && wp <= VK_DOWN && GetCapture() != hwnd && !ws->menu.open) {
                    float st = key_down(VK_SHIFT) ? 1.0f : 8.0f;
                    if (sel_nudge(hwnd, ws, wp == VK_LEFT ? -st : wp == VK_RIGHT ? st : 0.0f, wp == VK_UP ? -st : wp == VK_DOWN ? st : 0.0f)) return 0;
                }
                if (!(lp & (1 << 30)) && vhotkey_local(hwnd, ws, wp)) return 0;   /* a position key */
                if (handle_kbd_midi_key(hwnd, ws, wp, lp, true)) {
                    return 0;
                }
                if (wp == VK_TAB && !ws->menu.open && GetCapture() != hwnd && get_active_insp_node(ws) >= 0) {
                    modal_tab(hwnd, ws, key_down(VK_SHIFT) ? -1 : 1);
                    return 0;
                }
                if (wp == VK_DELETE) {
                    if (!release_cameras(hwnd, ws, -1)) {
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    bool changed = false;
                    for (int i = 0; i < rata_top.pwires && !changed; ++i) changed = ws->app->pwires[i].used && ws->sel_pwires[i];
                    for (int w = 0; w < rata_top.wires && !changed; ++w) changed = ws->app->wires[w].used && ws->sel_wires[w];
                    for (int i = 0; i < rata_top.nodes && !changed; ++i) changed = ws->app->nodes[i].used && ws->sel_nodes[i];
                    for (int n = 0; n < rata_top.notes && !changed; ++n) changed = ws->app->notes[n].used && ws->sel_notes[n];
                    if (changed) {
                        if (fixed_only_selected(ws)) set_toast(ws, L"Variant Input and Output stay as long as their variant", 2200);
                        delete_selection(ws, (GetKeyState(VK_SHIFT) & 0x8000) == 0);   /* Shift: its wires go too */
                        variant_resync(hwnd, ws, NULL);
                    }
                    return 0;
                }
                if (wp == VK_SPACE && GetCapture() != hwnd && !ws->menu.open && map_has_analyzers(ws->app)) {
                    if (!(lp & (1 << 30))) toggle_freeze(hwnd, ws);
                    return 0;
                }
                if (wp == 'M') {
                    mute_selection(hwnd, ws);
                    return 0;
                }
                if (wp == VK_ESCAPE) {
                    if (GetCapture() == hwnd) { end_drags(hwnd, ws, true); return 0; }   /* as if the drag never was */
                    if (ws->menu.open) { rata_menu_close(&ws->menu); InvalidateRect(hwnd, NULL, FALSE); return 0; }
                    if (ws->notes_ui.open_node >= 0 || ws->notes_ui.open_param_node >= 0) {
                        ws->notes_ui.open_node       = -1;
                        ws->notes_ui.open_param_node = -1;
                        InvalidateRect(hwnd, NULL, FALSE);
                        return 0;
                    }
                    if (ws->app->map_scope && !ws->dragging_nodes && !ws->panning) { variant_panel_close(hwnd, ws); return 0; }
                }
            }
            break;
        }
        case WM_KEYUP: {
            if (ws) ws->mk_eat = 0;
            if (ws) {   /* with a dialog open too: the key may have been held when it opened */
                if (handle_kbd_midi_key(hwnd, ws, wp, lp, false)) {
                    return 0;
                }
            }
            break;
        }
        case WM_KILLFOCUS:
            if (ws && ws->audio) {
                rata_audio_clear_kbd_notes(ws->audio);
            }
            break;
        case WM_CHAR: {
            if (!ws) break;
            wchar_t ch = (wchar_t)wp;
            if (ws->modal_mode == MODAL_NOTE) {
                if (ch != 1 && ch != 22) note_editor_char(hwnd, ws, ch);   /* Ctrl+A / Ctrl+V come as keys */
                return 0;
            }
            if (ws->modal_mode == MODAL_NONE && ws->lib.search_focus && ws->left_open) {
                if (rata_te_char(&ws->lib.search_te, ch, NULL)) ws->lib.scroll[RATA_LIB_SECTION_COUNT] = 0;
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws->modal_mode != MODAL_NONE) {
                if (ch == L'\r') {
                    commit_modal(hwnd, ws);
                } else {
                    modal_field_char(ws, ch);   /* control characters were keys */
                }
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            return 0;
        }
        case WM_CLOSE:
            if (ws && !ws->close_ok && recording_or_live(ws)) {
                if (IsIconic(hwnd)) ShowWindow(hwnd, SW_RESTORE);
                end_drags(hwnd, ws, false);
                if (ws->menu.open) rata_menu_close(&ws->menu);
                open_modal(ws, MODAL_CONFIRM_CLOSE, -1, "");
                InvalidateRect(hwnd, NULL, FALSE);
                return 0;
            }
            if (ws) save_window_placement(hwnd, ws->app);
            DestroyWindow(hwnd);
            return 0;
        case WM_QUERYENDSESSION:
            /* Shutting down or signing out: everything is finished in WM_ENDSESSION. The reason is
               what Windows shows if that takes longer than it likes to wait. */
            if (ws && recording_or_live(ws)) ShutdownBlockReasonCreate(hwnd, L"RATA is finishing a recording");
            return TRUE;
        case WM_ENDSESSION:
            if (ws && wp) {
                save_window_placement(hwnd, ws->app);
                rata_config_flush(ws->app, true);
                rata_stream_shutdown_all();
                rata_export_shutdown_all();
                rata_enhance_stop();
            }
            ShutdownBlockReasonDestroy(hwnd);
            return 0;
        case WM_DESTROY:
            if (ws) {
                KillTimer(hwnd, RATA_TIMER_ANIM);
                KillTimer(hwnd, RATA_TIMER_DEV_REFRESH);
                hotkeys_unregister_all(hwnd, ws);
                vhotkeys_unregister_all(hwnd, ws);
                rata_trigger_stop();
                MSG dm;
                while (PeekMessageW(&dm, hwnd, RATA_MSG_DEV_READY, RATA_MSG_DEV_READY, PM_REMOVE)) {
                    free((void*)dm.lParam);
                }
                free(ws->devs_pending);
                keep_awake(ws, 0);
                rata_config_flush(ws->app, true);   /* before anything below can hang or fail */
                rata_stream_shutdown_all();
                rata_export_shutdown_all();
                rata_screen_shutdown_all();
                if (ws->audio)   { rata_audio_stop(ws->audio);         ws->audio   = NULL; }
                rata_enhance_stop();
                if (ws->watcher) { rata_devices_watch_stop(ws->watcher); ws->watcher = NULL; }
                rata_config_save(ws->app);
                free_bg_images(ws);
                if (ws->shot) { rata_shot_finish(ws->shot); ws->shot = NULL; }
                rata_surface_free(&ws->surf);
                rata_canvas_free_fonts();
                if (ws->f_title) DeleteObject(ws->f_title);
                if (ws->f_bold)  DeleteObject(ws->f_bold);
                if (ws->f_reg)   DeleteObject(ws->f_reg);
                if (ws->f_sm)    DeleteObject(ws->f_sm);
                if (ws->f_xs)    DeleteObject(ws->f_xs);
                if (ws->f_note)       DeleteObject(ws->f_note);
                if (ws->f_note_title) DeleteObject(ws->f_note_title);
                if (ws->f_note_link)  DeleteObject(ws->f_note_link);
                simplify_stop(ws);
                rata_undo_free(&ws->undo);
                free(ws);
                SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

int rata_run_app(RataAppState* state, HINSTANCE hinst, int nCmdShow) {
    WNDCLASSEXW wc;
    memset(&wc, 0, sizeof(wc));
    wc.cbSize        = sizeof(wc);
    wc.style         = CS_DBLCLKS;
    wc.lpfnWndProc   = rata_wnd_proc;
    wc.hInstance     = hinst;
    wc.hIcon         = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    wc.hIconSm       = LoadIconW(hinst, MAKEINTRESOURCEW(101));
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"RataMainWndClass";
    if (!RegisterClassExW(&wc)) return 1;

    RataWinState* ws = (RataWinState*)calloc(1, sizeof(RataWinState));
    if (!ws) return 1;
    ws->app = state;

    int x = state->cfg.win_pos_valid ? state->cfg.win_x : CW_USEDEFAULT;
    int y = state->cfg.win_pos_valid ? state->cfg.win_y : CW_USEDEFAULT;
    int w = state->cfg.win_w;
    int h = state->cfg.win_h;

    if (state->cfg.win_pos_valid) {
        RECT r = { x, y, x + w, y + h };
        HMONITOR hm = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi;
        memset(&mi, 0, sizeof(mi));
        mi.cbSize = sizeof(mi);
        if (GetMonitorInfoW(hm, &mi)) {
            if (x > mi.rcWork.right - 120) x = mi.rcWork.left + 80;
            if (y > mi.rcWork.bottom - 80) y = mi.rcWork.top  + 60;
            if (x + w < mi.rcWork.left + 120) x = mi.rcWork.left + 80;
            if (y + h < mi.rcWork.top  + 80)  y = mi.rcWork.top  + 60;
        }
    }

    HWND hwnd = CreateWindowExW(
        0,
        L"RataMainWndClass",
        L"RATA",
        WS_OVERLAPPEDWINDOW,
        x, y, w, h,
        NULL, NULL, hinst, ws
    );
    if (!hwnd) {
        free(ws);
        return 1;
    }

    if (state->cfg.win_max) {
        ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    } else {
        ShowWindow(hwnd, (nCmdShow == SW_HIDE) ? SW_SHOW : nCmdShow);
    }
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return (int)msg.wParam;
}
