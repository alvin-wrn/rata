#ifndef RATA_WIN_H
#define RATA_WIN_H

/* The main window's own types and state, and what its files share (rata_window.c and rata_win_*.c). Nothing
   outside the window includes it. */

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

/* Device lists are always read on a worker: a slow driver never stops the window */
#define RATA_ENUM_SOURCES 1   /* open apps, windows, screens, cameras */

/* Modal ids of the table-driven processors (above every DSP_PARAM_* id) */
#define FX_MODAL_PARAM 0x10000   /* | (which << 8) | parameter; which: 0 = value, 1 = min, 2 = max */
#define FX_MODAL_CURVE 0x20000   /* | (curve << 8) | which; which: 0 = y max, 1 = y min, 2 = x min, 3 = x max,
                                    4 / 5 = x / y of the selected point */

/* What the file of a node is and does; of another computer, as it told */
typedef struct MediaFar { RataMediaInfo info; RataMediaNow now; DWORD at; bool known; } MediaFar;

/* Inspector labels become note anchors while the inspector is drawn */
typedef struct NoteHookCtx {
    RataWinState* ws;
    COLORREF      soft, muted, title;
} NoteHookCtx;

/* Settings of a bus in the inspector: every box there says what it sets */
enum { BUS_SET_TO = 1, BUS_SET_FROM, BUS_SET_EXCLUSIVE, BUS_SET_FORMAT, BUS_SET_BUFFER, BUS_SET_RATE, BUS_SET_NAMES, BUS_SET_REGISTER };

/* ---- Recording and going live, here or on the computer of the node ----
   What is wanted is said, not "the other way round": two people pressing Record at once start it once */
enum { SHARE_M_PORT = 64, SHARE_M_DO, SHARE_M_SAID, SHARE_M_REC, SHARE_M_LIVE, SHARE_M_KEY_ASK, SHARE_M_KEY, SHARE_M_MEDIA };
typedef struct ShareDo { uint16_t node; uint8_t what, on; } ShareDo;

/* ---- Layout view hotkeys ---------------------------------------------------------------
   Each view (wire into a Layout) can own a global hotkey (vid_hotkey: low byte virtual key,
   high byte MOD_ALT / MOD_CONTROL / MOD_SHIFT). Pressing it brings that view to the front
   over the whole canvas; pressing it again returns to the layout. */
#define RATA_HOTKEY_BASE 0x0100      /* a program's hotkey ids end at 0xBFFF */

/* Position keys: with Ctrl / Alt / Shift, F-keys or the numpad they are global (registered
   with Windows); a bare letter or digit works while RATA has the focus */
#define RATA_VHOTKEY_BASE (RATA_HOTKEY_BASE + RATA_MAX_WIRES)   /* right after the Layout views' */

/* ---- Shared between the files of the window ---- */

extern MediaFar* s_med_far;
extern NoteHookCtx g_note_hook;
extern bool        g_note_right;
extern uint32_t s_clip_seen[RATA_MAX_NODES][2];

float clampf_ui(float v, float lo, float hi);
int insp_width(const RataWinState* ws);
void release_mouse(RataWinState* ws);
float* insp_mix_ptr(RataNode* nd, int idx);
const wchar_t* wtxt(const char* s);
void free_bg_images(RataWinState* ws);
bool load_bg_image_file(RataWinState* ws, const wchar_t* path);
void start_async_dev_enum(HWND hwnd, RataWinState* ws, LONG what);
void set_toast(RataWinState* ws, const wchar_t* msg, DWORD ms);
int get_active_insp_node(const RataWinState* ws);
RECT get_base_vp(const RataWinState* ws);
RECT get_canvas_vp(const RataWinState* ws);
void delete_node_and_wires(RataWinState* ws, int node_idx);
bool is_sidechain_pin(const RataAppState* st, int node, int in_pin);
void bridge_node(RataAppState* st, int b);
void drop_sidechain(RataWinState* ws, int node);
void delete_selection(RataWinState* ws, bool join);
bool release_cameras(HWND hwnd, RataWinState* ws, int single);
bool pick_folder_dialog(HWND owner, wchar_t* out, size_t cap);
int prune_bus_wires(RataAppState* st, const RataBus* b);
void apply_screen_crop_aspect(RataNode* nd);
void apply_wire_container_aspect(RataAppState* st, int wire_idx);
void sync_screen_node_preview_and_layouts(RataAppState* st, int screen_node_idx);
bool node_is_recording(const RataAppState* st, int node_idx);
void refresh_video_node(RataAppState* st, int node_idx);
void unique_node_name(const RataAppState* st, const char* base, char* out, size_t cap);
int add_wire_copy(RataAppState* st, const RataWire* w);
int sel_insert_media(const RataWinState* ws);
bool selected_pair(const RataWinState* ws, int* a, int* b);
bool nodes_swappable(const RataAppState* st, int a, int b);
void swap_nodes(RataWinState* ws, int a, int b);
int add_node_at_screen_ex(RataWinState* ws, RataNodeKind kind, int proc_type, const char* name, const wchar_t* dev_id, uint32_t bus_id, int sx, int sy);
void add_node_at_screen(RataWinState* ws, RataNodeKind kind, const char* name, const wchar_t* dev_id, uint32_t bus_id, int sx, int sy);
bool wire_rest(RataWinState* ws, int sn, int sp, int dn, int dp, bool single);
bool insert_several(const RataWinState* ws);
bool insert_one_loops(const RataWinState* ws);
void insert_processors(RataWinState* ws, bool audio, int ptype, bool one);
void apply_chain(HWND hwnd, RataWinState* ws, int node, const RataRepairStep* step, int n);
bool sel_is_chain(const RataWinState* ws);
void simplify_stop(RataWinState* ws);
void simplify_start(HWND hwnd, RataWinState* ws);
void simplify_poll(HWND hwnd, RataWinState* ws);
void align_selected(RataWinState* ws, bool horizontal);
void modal_sync_buf(RataWinState* ws);
void open_modal(RataWinState* ws, RataModalMode mode, int bus_idx, const char* init_txt);
void copy_trunc(char* dst, size_t cap, const char* src);
bool modal_is_wide(const RataWinState* ws);
bool modal_field_key(HWND hwnd, RataWinState* ws, UINT vk);
void modal_field_char(RataWinState* ws, wchar_t ch);
double round_half_up_val(double v, int decimals);
void num_text(double v, int decimals, char* out, size_t cap);
void open_dsp_modal(RataWinState* ws, int node_idx, int param_id, const char* title, float init_val, int decimals);
const wchar_t* src_text(const RataNode* nd);
void src_text_font(const RataNode* nd, wchar_t out[LF_FACESIZE]);
void src_text_edit(RataWinState* ws, int ni);
void src_font_pick(HWND hwnd, RataWinState* ws, int ni);
bool src_image_pick(HWND hwnd, RataWinState* ws, wchar_t id[256]);
void media_name(const wchar_t* path, char out[44]);
bool media_pick(HWND hwnd, RataWinState* ws, bool video, wchar_t path[260], RataMediaInfo* in);
int media_add(RataWinState* ws, const wchar_t* path, const RataMediaInfo* in, bool video, int sx, int sy);
void media_add_both(RataWinState* ws, const wchar_t* path, const RataMediaInfo* in, int sx, int sy);
bool media_state(const RataNode* nd, RataMediaInfo* in, RataMediaNow* now);
void media_time(double s, wchar_t out[24]);
void media_drag(RataWinState* ws, int ni, int x, bool done);
bool media_click(HWND hwnd, RataWinState* ws, int ni, POINT pt);
void modal_unit(const RataWinState* ws, char* out, size_t cap);
void commit_modal(HWND hwnd, RataWinState* ws);
void visible_map_center(const RataWinState* ws, int* out_x, int* out_y);
void render_library(RataWinState* ws, const RataTheme* th);
bool lib_poll_sources(HWND hwnd, RataWinState* ws, bool now);
void lib_add_item(HWND hwnd, RataWinState* ws, const RataLibItem* it, int sx, int sy);
bool lib_lbutton(HWND hwnd, RataWinState* ws, POINT pt);
bool lib_rbutton(HWND hwnd, RataWinState* ws, POINT pt);
void render_drag_ghost(RataWinState* ws, const RataTheme* th);
int notes_selected_count(const RataWinState* ws);
void note_editor_open(RataWinState* ws, int note, bool is_new);
void note_add(RataWinState* ws, int kind, int node, const char* key, int sx, int sy);
void note_delete(RataWinState* ws, int note);
void render_note_editor(RataWinState* ws, const RataTheme* th);
bool note_editor_key(HWND hwnd, RataWinState* ws, WPARAM vk);
void note_editor_char(HWND hwnd, RataWinState* ws, wchar_t ch);
void note_editor_click(HWND hwnd, RataWinState* ws, POINT pt, bool dbl);
bool text_fields_drag(RataWinState* ws, int x, int y);
bool text_fields_release(HWND hwnd, RataWinState* ws);
void note_text_hook(void* ctx, HDC hdc, RECT r, const wchar_t* txt, COLORREF col, HFONT f, UINT fmt);
void notes_click(HWND hwnd, RataWinState* ws, const RataNoteHit* h);
int note_hit_type_at(RataWinState* ws, POINT pt);
bool preset_insert(HWND hwnd, RataWinState* ws, RataPreset* p, const wchar_t* done, int sx, int sy, int* out_map);
void preset_apply(HWND hwnd, RataWinState* ws, int idx, int sx, int sy);
UINT clip_format(void);
bool sel_copy(HWND hwnd, RataWinState* ws);
void sel_paste(HWND hwnd, RataWinState* ws, int sx, int sy);
void sel_duplicate(HWND hwnd, RataWinState* ws);
bool parallel_any(const RataWinState* ws);
void sel_parallel(HWND hwnd, RataWinState* ws);
bool settings_kind(const RataNode* nd);
bool settings_fit(const RataWinState* ws, int i);
void settings_copy(HWND hwnd, RataWinState* ws);
void settings_paste(HWND hwnd, RataWinState* ws);
void node_rename_open(HWND hwnd, RataWinState* ws);
bool map_bounds(const RataWinState* ws, bool sel, float* bx0, float* by0, float* bx1, float* by1);
void map_fit(HWND hwnd, RataWinState* ws, bool sel);
void map_arrange(HWND hwnd, RataWinState* ws, bool sel);
bool sel_nudge(HWND hwnd, RataWinState* ws, float dx, float dy);
bool preset_save_to(RataWinState* ws, const wchar_t* path, const char* name, bool update);
bool preset_commit_modal(RataWinState* ws);
void preset_delete(RataWinState* ws, int idx);
void preset_default_name(const RataWinState* ws, char* out, size_t cap);
void bus_set(HWND hwnd, RataWinState* ws, const RataNode* nd, int what, int val);
void apply_menu_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int target_idx);
void enc_slider_set(RataNode* nd, int id, float t, bool fine);
bool handle_encoder_click(HWND hwnd, RataWinState* ws, int idx, POINT pt);
void node_do_here(RataWinState* ws, ShareDo d, char* said, size_t cap);
void handle_export_click(HWND hwnd, RataWinState* ws, int idx, POINT pt);
void handle_stream_click(HWND hwnd, RataWinState* ws, int idx, POINT pt);
int measure_text_w(HDC hdc, HFONT f, const wchar_t* s);
int eq_x_to_px(RECT pr, float x_norm);
float eq_y_to_pyf(RECT pr, const RataEqCurve* c, float y_db);
int eq_y_to_py(RECT pr, const RataEqCurve* c, float y_db);
void draw_insp_slider(RataWinState* ws, const RataTheme* th, RECT track, float val, float vmin, float vmax, COLORREF fill_col);
int render_eq_section(RataWinState* ws, const RataTheme* th, int px, int pw, int y, int kind, const wchar_t* title, const RataEqCurve* ec);
int render_insp_mix_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y, bool active, float mix, RECT* out_slider, RECT* out_val, POINT mpt);
int draw_at_piano(RataWinState* ws, const RataTheme* th, const RataNode* nd, int px, int pw, int y, int now, POINT mpt);
void draw_minimap_dot_grid(RataSurface* s, RECT mm, const RataTheme* th);
void draw_preview_widget(RataWinState* ws, const RataTheme* th, int px, int pw, int y, bool recording, uint32_t out_w, uint32_t out_h);
int draw_scr_slider_row(RataWinState* ws, const RataTheme* th, int px, int pw, int y, const wchar_t* label, float val, float vmin, float vmax, const wchar_t* val_txt, bool active, RECT* out_slider, RECT* out_val, POINT mpt);
void scr_rot_drag(RataWinState* ws, int sni, POINT pt);
void draw_insp_sep(RataSurface* s, const RataTheme* th, int px, int pw, int y);
void draw_insp_box(RataWinState* ws, const RataTheme* th, RECT r, const wchar_t* lbl, bool on, POINT mpt);
void fx_dial_pt(float cx, float cy, float r, float a_deg, float* x, float* y);
void fx_arc(RataSurface* s, float cx, float cy, float r, float a0, float a1, float thick, COLORREF col, float alpha);
bool key_down(int vk);
void vdrag_begin(RataWinState* ws, float x, float y);
void vdrag_move(RataWinState* ws, int x, int y);
void vdrag_keep_in(RataWinState* ws, RECT r);
bool dyn_is_graph_node(const RataNode* nd);
void dyn_graph_drag(RataWinState* ws, RataNode* nd, bool start);
void rvb_room_drag(RataWinState* ws, RataNode* nd, bool start);
bool notes_lbutton(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, POINT pt);
bool notes_dblclk(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt);
int render_fx_inspector(RataWinState* ws, const RataTheme* th, const RataNode* nd, int px, int pw, int y, POINT mpt);
void fx_set_curve_bound(RataEqCurve* c, int kind, int which, float v);
void fx_set_curve_point(RataEqCurve* c, int kind, int k, bool is_y, float v);
void fx_notify(RataWinState* ws, int ni);
void fx_set_checked(RataFxSettings* fx, const RataFxDef* def, int i, float v);
bool fx_wheel_at(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt, float notches, bool fine);
bool eq_band_wheel(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt, float notches, bool fine);
void fx_open_value(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, int i, int which);
bool analyzer_lbutton(HWND hwnd, RataWinState* ws, RECT vp, int node, int x, int y);
bool fx_insp_lbutton(HWND hwnd, RataWinState* ws, int sni, RataNode* nd, POINT pt);
void fx_insp_drag_slider(RataWinState* ws, RataNode* nd);
void fx_insp_drag_point(RataWinState* ws, RataNode* nd);
bool fx_insp_dblclk(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt);
bool fx_insp_rbutton(HWND hwnd, RataWinState* ws, RataNode* nd, POINT pt);
void modal_tab(HWND hwnd, RataWinState* ws, int dir);
void modal_nudge(RataWinState* ws, int dir);
void modal_leave_inline(HWND hwnd, RataWinState* ws);
void tuner_ref_set(RataWinState* ws, RataNode* nd, float hz);
void tuner_ref_drag(RataWinState* ws, RataNode* nd);
bool fx_over_number(const RataWinState* ws, POINT pt);
int render_audio_proc_inspector(RataWinState* ws, const RataTheme* th, int idx, const RataNode* nd, int px, int pw, int y, POINT mpt);
void render_node_inspector(RataWinState* ws, const RataTheme* th);
void take_screenshot(HWND hwnd, RataWinState* ws, bool app, RataImageFormat fmt);
const RataNode* nodes_before(const RataAppState* st);
bool undo_busy(HWND hwnd, const RataWinState* ws);
void project_dialog(HWND hwnd, RataWinState* ws, bool save);
bool handle_kbd_midi_key(HWND hwnd, RataWinState* ws, WPARAM wp, LPARAM lp, bool down);
void hotkeys_sync(HWND hwnd, RataWinState* ws);
void hotkeys_unregister_all(HWND hwnd, RataWinState* ws);
void layout_solo_toggle(HWND hwnd, RataWinState* ws, int wi);
void lay_opacity_drag(RataWinState* ws, int sni, POINT pt);
void lay_fade_drag(RataWinState* ws, int sni, POINT pt);
void hotkey_capture_key(HWND hwnd, RataWinState* ws, WPARAM vk);
void variant_panel_layout(RataWinState* ws);
void mute_changed(HWND hwnd, RataWinState* ws, int ni);
void mute_keys_sync(HWND hwnd, RataWinState* ws);
void mute_keys_pump(HWND hwnd, RataWinState* ws);
bool mute_key_takes(RataWinState* ws, WPARAM vk);
bool mute_key_click(HWND hwnd, RataWinState* ws, int ni, POINT pt, int was_cap);
void mute_selection(HWND hwnd, RataWinState* ws);
bool fixed_only_selected(const RataWinState* ws);
void clear_selection(RataWinState* ws);
void variant_panel_close(HWND hwnd, RataWinState* ws);
void variant_panel_open(HWND hwnd, RataWinState* ws, int v);
void variant_resync(HWND hwnd, RataWinState* ws, const RataNode* before);
void variant_poll(HWND hwnd, RataWinState* ws);
void toast_utf8(RataWinState* ws, const char* msg, DWORD ms);
void variant_switch_ui(HWND hwnd, RataWinState* ws, int v, int pos);
void variant_key_capture(HWND hwnd, RataWinState* ws, int v, int p);
void variant_add_pos_ui(HWND hwnd, RataWinState* ws, int v);
void variant_delete_pos_ui(HWND hwnd, RataWinState* ws, int v, int pos);
void variant_dissolve_ui(HWND hwnd, RataWinState* ws, int v);
void variant_create_ui(HWND hwnd, RataWinState* ws);
void vhotkeys_sync(HWND hwnd, RataWinState* ws);
void vhotkeys_unregister_all(HWND hwnd, RataWinState* ws);
void vhotkey_capture_key(HWND hwnd, RataWinState* ws, WPARAM vk);
bool vhotkey_local(HWND hwnd, RataWinState* ws, WPARAM vk);
void end_drags(HWND hwnd, RataWinState* ws, bool revert);
int recording_or_live(const RataWinState* ws);
RECT team_area(const RataWinState* ws);
void share_after(HWND hwnd, RataWinState* ws, UINT msg);
bool share_takes(HWND hwnd, RataWinState* ws, UINT msg, WPARAM wp, LPARAM lp);
void share_action(HWND hwnd, RataWinState* ws, RataMenuResult res, int who);
bool share_commit_modal(HWND hwnd, RataWinState* ws);
void share_look(HWND hwnd, RataWinState* ws);

#endif
