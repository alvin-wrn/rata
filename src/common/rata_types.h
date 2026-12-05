#ifndef RATA_TYPES_H
#define RATA_TYPES_H

#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>

#define RATA_APP_NAME       "RATA"
#define RATA_MAX_NODES      64
#define RATA_MAX_WIRES      128
#define RATA_MAX_BUSES      16
#define RATA_MAX_LAYOUTS    16
#define RATA_MAX_DEVICES    32
#define RATA_MAX_STR        128
#define RATA_ZOOM_MIN       0.20f
#define RATA_ZOOM_MAX       2.00f
#define RATA_GRID_STEP      28.0f
#define RATA_EQ_MAX_PTS     16
#define RATA_EQ_BANDS       16

typedef enum RataThemeId {
    RATA_THEME_DARK  = 0,
    RATA_THEME_LIGHT = 1
} RataThemeId;

typedef enum RataAudioMode {
    RATA_MODE_SHARED    = 0,
    RATA_MODE_EXCLUSIVE = 1
} RataAudioMode;

typedef enum RataAtMode {
    RATA_AT_CHROMATIC  = 0,
    RATA_AT_SCALE      = 1,
    RATA_AT_MIDI_FILE  = 2,
    RATA_AT_MIDI_IN    = 3,
    RATA_AT_KEYBOARD   = 4,
    RATA_AT_MODE_COUNT = 5
} RataAtMode;

typedef enum RataVibRateUnit {
    RATA_VIB_MS  = 0,
    RATA_VIB_BPM = 1
} RataVibRateUnit;

#define RATA_MAX_MIDI_IN 16

typedef struct RataMidiInputInfo {
    int  id;
    char name[64];
} RataMidiInputInfo;

typedef enum RataAtScale {
    RATA_SCALE_IONIAN     = 0,
    RATA_SCALE_DORIAN     = 1,
    RATA_SCALE_PHRYGIAN   = 2,
    RATA_SCALE_LYDIAN     = 3,
    RATA_SCALE_MIXOLYDIAN = 4,
    RATA_SCALE_AEOLIAN    = 5,
    RATA_SCALE_LOCRIAN    = 6,
    RATA_SCALE_HARM_MINOR = 7,
    RATA_SCALE_MEL_MINOR  = 8,
    RATA_SCALE_MAJ_PENT   = 9,
    RATA_SCALE_MIN_PENT   = 10,
    RATA_SCALE_COUNT      = 11
} RataAtScale;

typedef enum RataBusRouting {
    RATA_ROUTING_STEREO = 0,
    RATA_ROUTING_MONO   = 1
} RataBusRouting;

typedef enum RataLocateTarget {
    RATA_LOCATE_CENTER = 0,
    RATA_LOCATE_LEFT   = 1,
    RATA_LOCATE_RIGHT  = 2,
    RATA_LOCATE_TOP    = 3,
    RATA_LOCATE_BOTTOM = 4
} RataLocateTarget;

typedef enum RataNodeKind {
    RATA_NODE_INPUT    = 0,
    RATA_NODE_LOOPBACK = 1,
    RATA_NODE_BUS      = 2, /* Unified App node: top = inputs, bottom = outputs */
    RATA_NODE_OUTPUT   = 3,
    RATA_NODE_APP      = 4, /* Per-application process-tree loopback input */
    RATA_NODE_SCREEN   = 5, /* Monitor or app window video source (1 video output pin) */
    RATA_NODE_LAYOUT   = 6  /* Multi-screen composite + audio recorder (1 video in + 2 audio in) */
} RataNodeKind;

typedef enum RataScreenSourceKind {
    RATA_SCR_MONITOR = 0,
    RATA_SCR_WINDOW  = 1,
    RATA_SCR_CAMERA  = 2
} RataScreenSourceKind;

typedef enum RataScreenResPreset {
    RATA_SCR_RES_NATIVE = 0,
    RATA_SCR_RES_480P   = 1,
    RATA_SCR_RES_720P   = 2,
    RATA_SCR_RES_1080P  = 3,
    RATA_SCR_RES_1440P  = 4,
    RATA_SCR_RES_2160P  = 5,
    RATA_SCR_RES_CUSTOM = 6,
    RATA_SCR_RES_COUNT  = 7
} RataScreenResPreset;

typedef enum RataScreenAspect {
    RATA_ASP_SOURCE = 0,
    RATA_ASP_16_9   = 1,
    RATA_ASP_16_10  = 2,
    RATA_ASP_4_3    = 3,
    RATA_ASP_21_9   = 4,
    RATA_ASP_9_16   = 5,
    RATA_ASP_1_1    = 6,
    RATA_ASP_FREE   = 7,
    RATA_ASP_COUNT  = 8
} RataScreenAspect;

typedef enum RataScreenFit {
    RATA_SCR_FIT     = 0, /* Letterbox/pillarbox preserving full source */
    RATA_SCR_CROP    = 1, /* Center-crop to fill output frame */
    RATA_SCR_STRETCH = 2, /* Stretch to fill output frame */
    RATA_SCR_FIT_CNT = 3
} RataScreenFit;

typedef struct RataScreenTarget {
    RataScreenSourceKind kind;
    wchar_t  id[256];      /* "MON:\\\\.\\DISPLAY1" or "WIN:exe|title" */
    wchar_t  exe[128];     /* Executable name when kind == RATA_SCR_WINDOW */
    char     name[RATA_MAX_STR];
    int32_t  w;
    int32_t  h;
    bool     is_primary;
} RataScreenTarget;

typedef struct RataOpenApp {
    uint32_t pid;
    wchar_t  exe[128];
    char     name[RATA_MAX_STR];
} RataOpenApp;

typedef struct RataAudioDevice {
    wchar_t  id[256];
    char     name[RATA_MAX_STR];
    bool     is_default;
    uint32_t sample_rate;
    uint32_t channels;
} RataAudioDevice;

typedef struct RataDeviceList {
    RataAudioDevice  inputs[RATA_MAX_DEVICES];
    uint32_t         num_inputs;
    RataAudioDevice  outputs[RATA_MAX_DEVICES];
    uint32_t         num_outputs;
    RataOpenApp      apps[RATA_MAX_DEVICES];
    uint32_t         num_apps;
    RataScreenTarget screens[RATA_MAX_DEVICES];
    uint32_t         num_screens;
} RataDeviceList;

typedef struct RataBus {
    bool           used;
    uint32_t       id;          /* 0 = RATA Default; >= 1 = user-created in creation order */
    char           name[48];
    RataBusRouting routing;     /* Stereo (default) or Mono */
    bool           registered;  /* Live Windows ASIO registry state */
} RataBus;

typedef struct RataLayout {
    bool     used;
    uint32_t id;                /* 0 = RATA Default (always present); >= 1 = user-created */
    char     name[48];
} RataLayout;

typedef struct RataEqPoint {
    float x_norm;
    float y_db;
} RataEqPoint;

typedef struct RataEqCurve {
    bool        enabled;
    float       mix;        /* 0.0f .. 1.0f (Dry/Wet, default: 1.0f) */
    float       x_min;
    float       x_max;
    float       y_min;
    float       y_max;
    int         num_pts;
    RataEqPoint pts[RATA_EQ_MAX_PTS];
} RataEqCurve;

typedef struct RataNode {
    bool         used;
    RataNodeKind kind;
    char         name[64];
    wchar_t      dev_id[256];
    uint32_t     bus_id;        /* Used when kind == RATA_NODE_BUS */
    uint32_t     layout_id;     /* Used when kind == RATA_NODE_LAYOUT */
    bool         muted;
    float        x;
    float        y;
    float        w;
    float        h;

    /* Per-node stream mode/buffer (shared/64 default for WASAPI Input/App/Loopback/Output) */
    RataAudioMode audio_mode;
    uint32_t      buf_samples;

    /* Per-node sequential DSP inspector settings (all stages default OFF, mixes default 100%) */
    bool         tuner_on;
    bool         at_on;
    RataAtMode   at_mode;
    int          at_key;        /* 0..11 (C..B) */
    RataAtScale  at_scale;      /* 0..RATA_SCALE_COUNT-1 */
    float        at_strictness; /* 0.0f..1.0f */
    uint16_t     at_note_mask;  /* 12-bit mask of enabled pitch classes C..B (default 0x0FFFu) */
    float        at_mix;        /* 0.0f..1.0f */
    wchar_t      at_midi_path[260];
    float        at_midi_trig_db; /* -60.0f..0.0f (default -40.0f) */
    float        at_midi_wait_s;  /* 0.05f..5.0f (default 1.0f) */
    char         at_midi_in_name[64];
    int          at_kbd_oct;      /* -2..+2 octave shift for QWERTY piano */
    bool            vib_on;
    float           vib_min_st;      /* -24.0f..+24.0f (default -1.0f) */
    float           vib_max_st;      /* -24.0f..+24.0f (default +1.0f) */
    RataVibRateUnit vib_rate_unit;   /* ms or BPM quarter-notes */
    float           vib_rate_ms;     /* 20.0f..5000.0f ms */
    float           vib_rate_bpm;    /* 20.0f..300.0f BPM */
    bool            vib_trig_on;     /* Audio-threshold trigger + wait reset */
    float           vib_trig_db;     /* -60.0f..0.0f dB (default -40.0f) */
    float           vib_wait_s;      /* 0.05f..5.0f s (default 1.0f) */
    float           vib_mix;         /* 0.0f..1.0f */
    bool         pitch_on;
    float        pitch_st;
    float        pitch_min_st;
    float        pitch_max_st;
    float        pitch_mix;     /* 0.0f..1.0f */
    RataEqCurve  eq;            /* Corrective EQ */
    bool         comp_on;
    float        comp_thresh_db;
    float        comp_ratio;
    float        comp_attack_ms;
    float        comp_release_ms;
    float        comp_makeup_db;
    float        comp_mix;      /* 0.0f..1.0f */
    RataEqCurve  tonal_eq;      /* Tonal EQ */
    bool         lim_on;
    float        lim_ceiling_db;
    float        lim_release_ms;
    float        lim_mix;       /* 0.0f..1.0f */
    bool         vol_on;
    float        gain_db;
    float        gain_min_db;
    float        gain_max_db;
    bool         norm_on;
    float        norm_target_db;
    float        norm_min_db;
    float        norm_max_db;

    /* Screen recorder / source settings */
    RataScreenResPreset scr_res;
    uint32_t            scr_w;
    uint32_t            scr_h;
    RataScreenAspect    scr_aspect;
    RataScreenFit       scr_fit;
    uint32_t            scr_fps;
    bool                scr_fps_lock;     /* Layout: true = always scr_fps; false = fastest view's rate, capped at scr_fps */
    uint32_t            scr_bitrate_kbps; /* 0 = Auto */
    bool                scr_cursor;
    wchar_t             scr_out_dir[260]; /* Empty = default Videos\\RATA */
    float               scr_crop_x;       /* Focus Area normalized X (0.0 .. 1.0) */
    float               scr_crop_y;       /* Focus Area normalized Y (0.0 .. 1.0) */
    float               scr_crop_w;       /* Focus Area normalized W (0.05 .. 1.0) */
    float               scr_crop_h;       /* Focus Area normalized H (0.05 .. 1.0) */
    bool                scr_crop_lock_ar; /* Lock Focus Area aspect ratio */
    RataScreenAspect    scr_crop_aspect;  /* Helper ratio profile for Focus Area box */
    bool                scr_outline_on;   /* Draw outline around captured Screen frame */
    uint32_t            scr_outline_px;   /* Outline width in px (1..24) */
    uint32_t            scr_outline_rgb;  /* Outline 0x00RRGGBB color */
    bool                scr_hsl_on;
    float               scr_hue;          /* -180.0f .. +180.0f deg */
    float               scr_sat;          /* -100.0f .. +100.0f % */
    float               scr_light;        /* -100.0f .. +100.0f % */
    RataEqCurve         scr_curve;        /* Light curve Input (x 0..1) vs Output (y_db 0..255) */
} RataNode;

typedef struct RataWire {
    bool             used;
    int32_t          src_node;
    int32_t          src_pin;
    int32_t          dst_node;
    int32_t          dst_pin;
    bool             muted;
    /* Video placement inside Layout (when connecting Screen -> Layout pin 0) */
    float            vid_x;
    float            vid_y;
    float            vid_w;
    float            vid_h;
    bool             vid_black;
    bool             vid_hidden;
    int32_t          vid_z;
    RataScreenAspect vid_aspect;
    RataScreenFit    vid_fit;
    bool             vid_lock_pos;
    bool             vid_lock_ar;
} RataWire;

typedef struct RataViewConfig {
    RataThemeId   theme;
    uint32_t      buffer_samples; /* 32, 64 (default), 128, 256, 512, 1024 */
    RataAudioMode audio_mode;     /* Shared (default) or Exclusive */
    uint32_t      sample_rate;    /* 0 = Auto (Follow Host, fallback 48000), or 44100/48000/88200/96000 */
    float         zoom;           /* 0.20 .. 2.00 */
    float         pan_x;          /* World X aligned with viewport center */
    float         pan_y;          /* World Y aligned with viewport center */
    bool          show_dots;      /* Background dot matrix (default: true) */
    bool          show_grid;      /* Background grid lines (default: false) */
    wchar_t       bg_image_path[260];
    float         bg_opacity;     /* 0.00 .. 1.00 (default: 0.10) */

    int32_t       win_x;
    int32_t       win_y;
    int32_t       win_w;
    int32_t       win_h;
    bool          win_max;
    bool          win_pos_valid;
} RataViewConfig;

typedef struct RataAppState {
    volatile uint32_t seq;
    RataViewConfig    cfg;
    RataBus           buses[RATA_MAX_BUSES];
    uint32_t          next_bus_id;
    RataLayout        layouts[RATA_MAX_LAYOUTS];
    uint32_t          next_layout_id;
    RataNode          nodes[RATA_MAX_NODES];
    RataWire          wires[RATA_MAX_WIRES];
    RataDeviceList    devs;
} RataAppState;

#endif
