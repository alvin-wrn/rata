#ifndef RATA_TYPES_H
#define RATA_TYPES_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <wchar.h>

#define RATA_APP_NAME       "RATA"
/* Capacities. Big enough for a TV station's map: the memory of what is not used is never
   touched, and loops go up to rata_top instead (see below), so a small map costs the same. */
#define RATA_MAX_NODES      4096
#define RATA_MAX_WIRES      16384
#define RATA_MAX_BUSES      256
#define RATA_MAX_LAYOUTS    256
#define RATA_MAX_DEVICES    256
#define RATA_MAX_STR        128
#define RATA_ZOOM_MIN       0.01f
#define RATA_ZOOM_MAX       3.00f
#define RATA_GRID_STEP      28.0f
#define RATA_EQ_MAX_PTS     16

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

#define RATA_MAX_MIDI_IN 64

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

typedef enum RataLocateTarget {
    RATA_LOCATE_CENTER = 0,
    RATA_LOCATE_LEFT   = 1,
    RATA_LOCATE_RIGHT  = 2,
    RATA_LOCATE_TOP    = 3,
    RATA_LOCATE_BOTTOM = 4
} RataLocateTarget;

typedef enum RataNodeKind {
    RATA_NODE_INPUT       = 0,
    RATA_NODE_LOOPBACK    = 1,
    RATA_NODE_BUS         = 2,  /* Unified App node: top = inputs, bottom = outputs */
    RATA_NODE_OUTPUT      = 3,
    RATA_NODE_APP         = 4,  /* Per-application process-tree loopback input */
    RATA_NODE_SCREEN      = 5,  /* Monitor, camera or app window video source (1 video out) */
    RATA_NODE_LAYOUT      = 6,  /* Multi-view video composite (1 video in, 1 video out) */
    RATA_NODE_AUDIO_PROC  = 7,  /* One audio processor (RataAudioProcType): 2 in (L/R), 2 out */
    RATA_NODE_VIDEO_PROC  = 8,  /* One video processor (RataVideoProcType): 1 in, 1 out */
    RATA_NODE_AUDIO_ENC   = 9,  /* Audio encoding settings: 2 in (L/R), 2 out (to Export) */
    RATA_NODE_VIDEO_ENC   = 10, /* Video encoding settings: 1 in, 1 out (to Export) */
    RATA_NODE_EXPORT      = 11, /* File export: writes the connected encoders to files: video in + 2 audio in */
    RATA_NODE_STREAM      = 12, /* Stream export: virtual camera and/or RTMP(S) server, same pins as File */
    RATA_NODE_VARIANT     = 13, /* A variant on the map (var_ref): video + audio L/R in and out */
    RATA_NODE_VAR_IN      = 14, /* Inside a variant: what reaches the variant's inputs (3 out) */
    RATA_NODE_VAR_OUT     = 15, /* Inside a variant: what leaves by the variant's outputs (3 in) */
    RATA_NODE_VOICE       = 16, /* Shared workspace: what its owner says to the others (2 in) and hears from them (2 out) */
    RATA_NODE_IMAGE_ENC   = 17, /* Image encoding settings: 1 video in, 1 out (only to Export): the picture of one moment */
    RATA_NODE_KIND_COUNT  = 18
} RataNodeKind;

typedef enum RataAudioProcType {
    RATA_APROC_TUNER      = 0,
    RATA_APROC_AUTOTUNE   = 1,
    RATA_APROC_VIBRATO    = 2,
    RATA_APROC_PITCH_OLD  = 3,  /* the first Pitch: files that have it open as RATA_APROC_PITCH */
    RATA_APROC_EQ         = 4,
    RATA_APROC_COMPRESSOR = 5,
    RATA_APROC_LIMITER    = 6,
    RATA_APROC_NORMALIZE  = 7,
    RATA_APROC_GAIN       = 8,
    RATA_APROC_OVERDRIVE  = 9,
    RATA_APROC_DISTORTION = 10,
    RATA_APROC_FUZZ       = 11,
    RATA_APROC_DELAY      = 12,
    RATA_APROC_REVERB     = 13,
    RATA_APROC_MIC        = 14, /* Mic placement in front of a speaker */
    RATA_APROC_TRANSIENT  = 15, /* Transient shaper (attack / sustain) */
    /* Analyzers: the signal passes unchanged, the inspector shows it */
    RATA_APROC_WAVEFORM   = 16, /* Oscilloscope */
    RATA_APROC_SPECTRUM   = 17, /* Frequency analyzer (FFT) */
    RATA_APROC_STEREO     = 18, /* Goniometer, correlation, balance */
    RATA_APROC_LOUDNESS   = 19, /* Peak, RMS, LUFS momentary / short-term */
    RATA_APROC_TONALITY   = 20, /* Key / scale (chromagram): modes, harmonic minor, maqamat */
    /* Processors again (the numbers are saved in files: new types always go last) */
    RATA_APROC_GATE       = 21, /* Noise gate / downward expander */
    RATA_APROC_MODULATION = 22, /* Chorus, flanger, doubler, phaser, tremolo, auto-pan */
    RATA_APROC_FILTER     = 23, /* Resonant filter moved by an LFO and the playing (wah, wobble, bubble) */
    RATA_APROC_DENOISE    = 24, /* Noise reduction: spectral, fixed hum notches */
    RATA_APROC_PITCH      = 25, /* Spectral shifter, formants */
    RATA_APROC_DIAGNOSIS  = 26, /* Analyzer: what is wrong with the sound, and the chain that repairs it */
    RATA_APROC_MATCH      = 27, /* Analyzer: the chain that gives one sound the tone of another */
    RATA_APROC_VOCODER    = 28, /* An instrument with the mouth of a voice */
    RATA_APROC_HUM        = 29, /* Hum removal: the mains and its harmonics, followed (single-coil pickups) */
    RATA_APROC_COUNT      = 30
} RataAudioProcType;

typedef enum RataVideoProcType {
    RATA_VPROC_HSL        = 0, /* Hue / Saturation / Lightness */
    RATA_VPROC_CURVE      = 1, /* Light curve */
    RATA_VPROC_COLOR      = 2, /* Primary + secondary grading */
    RATA_VPROC_DETAIL     = 3, /* Denoise, blur, clarity, sharpen */
    RATA_VPROC_KEYER      = 4, /* Chroma / luma key with alpha */
    RATA_VPROC_STYLIZE    = 5, /* Vignette, glow, grain, aberration ... */
    RATA_VPROC_TRANSFORM  = 6, /* Flip, rotate, zoom, pan, skew */
    /* Analyzers: the picture passes unchanged, the inspector shows it */
    RATA_VPROC_HISTOGRAM  = 7,
    RATA_VPROC_WAVEFORM   = 8, /* Luma / RGB parade waveform monitor */
    RATA_VPROC_VECTORSCOPE= 9,
    RATA_VPROC_PALETTE    = 10, /* Color proportions and the harmony that fits them */
    RATA_VPROC_ATTENTION  = 11, /* Saliency map, predicted gaze path, composition */
    RATA_VPROC_ASSIST     = 12, /* Monitor: exposure, focus and framing overlays, probe */
    RATA_VPROC_COUNT      = 13
} RataVideoProcType;

typedef enum RataAudioCodec {
    RATA_ACODEC_AAC   = 0, /* .m4a (and the audio of .mp4 files) */
    RATA_ACODEC_MP3   = 1, /* .mp3 */
    RATA_ACODEC_FLAC  = 2, /* .flac (own encoder, lossless) */
    RATA_ACODEC_WAV   = 3, /* .wav (PCM / float, RF64 past 4 GB) */
    RATA_ACODEC_COUNT = 4
} RataAudioCodec;

typedef enum RataVideoCodec {
    RATA_VCODEC_H264  = 0,
    RATA_VCODEC_HEVC  = 1,
    RATA_VCODEC_MJPEG = 2, /* Motion JPEG in AVI (own encoder): every frame a key frame, edit-friendly */
    RATA_VCODEC_RAW   = 3, /* Uncompressed RGB in AVI: lossless, very large */
    RATA_VCODEC_GIF   = 4, /* Animated GIF (own encoder), without sound */
    RATA_VCODEC_AV1   = 5, /* In MP4, on the card or on our own encoder */
    RATA_VCODEC_AV2   = 6, /* In MP4, on our own encoder */
    RATA_VCODEC_COUNT = 7
} RataVideoCodec;

/* Rate control of H.264 / HEVC / AV1 files */
typedef enum RataVencRc {
    RATA_VENC_RC_VBR     = 0, /* Average bitrate (and a peak) */
    RATA_VENC_RC_CBR     = 1, /* Constant bitrate */
    RATA_VENC_RC_QUALITY = 2, /* Constant quality: the size follows the picture */
    RATA_VENC_RC_COUNT   = 3
} RataVencRc;

typedef enum RataExportMode {
    RATA_EXPORT_SPLIT  = 0, /* One file per connected encoder */
    RATA_EXPORT_SINGLE = 1, /* One file: the video plus all audio encoders mixed */
    RATA_EXPORT_BOTH   = 2, /* Split files and the single mixed file */
    RATA_EXPORT_MODE_COUNT = 3
} RataExportMode;

/* Audio Encoders in a single file with several of them */
typedef enum RataExportTracks {
    RATA_TRACKS_MIXED    = 0, /* One track with all of them */
    RATA_TRACKS_SEPARATE = 1, /* A track each, for editing */
    RATA_TRACKS_BOTH     = 2, /* The mix (what players use) and a track each */
    RATA_TRACKS_COUNT    = 3
} RataExportTracks;

typedef enum RataStreamService {
    RATA_STREAM_CUSTOM   = 0, /* Any rtmp:// or rtmps:// server */
    RATA_STREAM_TWITCH   = 1,
    RATA_STREAM_YOUTUBE  = 2,
    RATA_STREAM_FACEBOOK = 3,
    RATA_STREAM_SERVICE_COUNT = 4
} RataStreamService;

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

/* How a picture is resampled to its box. Auto: exact at 1:1, bicubic up, antialiased down */
typedef enum RataScaleFilter {
    RATA_SCALER_AUTO     = 0,
    RATA_SCALER_NEAREST  = 1,
    RATA_SCALER_BILINEAR = 2,
    RATA_SCALER_BICUBIC  = 3,
    RATA_SCALER_LANCZOS  = 4,
    RATA_SCALER_AREA     = 5,
    RATA_SCALER_COUNT    = 6
} RataScaleFilter;

/* How a Layout goes from one picture to the next (fullscreen switch, Variant change) */
typedef enum RataTransition {
    RATA_TRANS_FADE   = 0,
    RATA_TRANS_DIP    = 1, /* through black */
    RATA_TRANS_WIPE_H = 2, /* left to right */
    RATA_TRANS_WIPE_V = 3, /* top to bottom */
    RATA_TRANS_COUNT  = 4
} RataTransition;

/* How a Layout view mixes with the views below it */
typedef enum RataBlendMode {
    RATA_BLEND_NORMAL     = 0,
    RATA_BLEND_ADD        = 1,
    RATA_BLEND_SCREEN     = 2,
    RATA_BLEND_MULTIPLY   = 3,
    RATA_BLEND_OVERLAY    = 4,
    RATA_BLEND_SOFT       = 5,
    RATA_BLEND_LIGHTEN    = 6,
    RATA_BLEND_DARKEN     = 7,
    RATA_BLEND_DIFFERENCE = 8,
    RATA_BLEND_COUNT      = 9
} RataBlendMode;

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

/* The computer of a shared workspace whose devices, files and programs a node stands for, by its address
   in the network. All 0: the one the map belongs to. */
typedef struct RataOwner {
    uint32_t ip;
    uint32_t no;                /* which RATA of that computer: rata_config_instance */
} RataOwner;

typedef struct RataBus {
    bool           used;
    uint32_t       id;          /* >= 1, in creation order (0 = the old "RATA Default" of older configs) */
    char           name[48];
    uint16_t       ch_to;       /* channels RATA sends to the program, the pins on top: 1 .. RATA_BUS_CH */
    uint16_t       ch_from;     /* and takes from it, the pins below */
    uint16_t       buffer;      /* the only block its programs may use, 0 = any */
    uint8_t        format;      /* 0 Int32, 1 Float32, 2 Int24 */
    bool           exclusive;   /* one program at a time */
    bool           rate_lock;   /* only RATA's sample rate, nothing is converted */
    bool           names;       /* the program sees what is wired to each channel */
    bool           registered;  /* Live Windows ASIO registry state */
    RataOwner      owner;
    uint32_t       win_id;      /* Its id on the owner's computer, 0 = id */
} RataBus;

#define RATA_BUS_CH 128

static inline void rata_bus_init(RataBus* b) {
    memset(b, 0, sizeof(*b));
    b->used  = true;
    b->ch_to = b->ch_from = 2;
}

typedef struct RataLayout {
    bool     used;
    uint32_t id;                /* >= 1, in creation order */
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

/* Settings of the table-driven processors (Overdrive, Distortion, Fuzz, Delay, Reverb, Mic):
   every parameter has a value and its own editable range; see common/rata_fx.h */
#define RATA_FX_MAX_PARAMS 128
#define RATA_FX_MAX_CURVES 10

typedef struct RataFxSettings {
    bool        on;                         /* The processor's bypass switch (true = active) */
    float       val[RATA_FX_MAX_PARAMS];
    float       lo[RATA_FX_MAX_PARAMS];     /* Slider range, editable within the parameter's hard limits */
    float       hi[RATA_FX_MAX_PARAMS];
    RataEqCurve curve[RATA_FX_MAX_CURVES];  /* .enabled switches the EQ-type curves */
} RataFxSettings;

#define RATA_EXPORT_MAX_FILES 128
#define RATA_EXPORT_NAME      64

/* File settings of one encoder connected to an Export node. The texts are kept once for the
   whole program (common/rata_text.h), so a node can have many sections and stay small. */
typedef struct RataExportFile {
    int32_t  enc_node;      /* Encoder node this section belongs to (-1 = free) */
    uint32_t dir;           /* rata_text_w: own folder when !exp_same_dir (0 = Videos\\RATA) */
    uint32_t name;          /* rata_text: file name without extension, UTF-8 */
} RataExportFile;

/* What is pressed to do something: a key, a button, a pedal, a pad (common/rata_trigger.h) */
typedef enum RataTriggerKind { RATA_TRIG_NONE = 0, RATA_TRIG_KEY, RATA_TRIG_MOUSE, RATA_TRIG_BUTTON, RATA_TRIG_AXIS, RATA_TRIG_MIDI, RATA_TRIG_COUNT } RataTriggerKind;
typedef struct RataTrigger {
    uint8_t  kind;              /* RataTriggerKind */
    uint8_t  mods;              /* key and mouse: MOD_*; button and axis: HID usage page */
    uint16_t code;              /* key and mouse: virtual key; button: usage; axis: usage, where it rests << 8, which way << 10; MIDI: status, then note or control << 8 */
    uint32_t dev;               /* button and axis: vendor << 16 | product; MIDI: rata_trigger_midi_id */
} RataTrigger;

/* What a file that is a source is doing now: not a step that can be undone */
typedef struct RataMedLive {
    uint32_t stop;              /* 1: paused */
    uint32_t seek_n;            /* one more each time it is moved, to seek */
    float    seek;              /* seconds */
} RataMedLive;

typedef struct RataNode {
    bool         used;
    RataNodeKind kind;
    char         name[64];
    wchar_t      dev_id[256];
    uint32_t     bus_id;        /* Used when kind == RATA_NODE_BUS */
    uint32_t     layout_id;     /* Used when kind == RATA_NODE_LAYOUT */
    bool         muted;
    bool         bypass;        /* Processors: the signal passes through unprocessed, settings kept */
    bool         advised;       /* Put there by an analyzer: the proposal of another one right before it takes its place */
    float        x;
    float        y;
    float        w;
    float        h;

    /* WASAPI stream settings (Input/App/Loopback/Output) */
    RataAudioMode audio_mode;
    uint32_t      buf_samples;
    uint32_t      sample_rate;  /* 0 = Device default; else requested stream rate */

    /* Processor type: RataAudioProcType (AUDIO_PROC) or RataVideoProcType (VIDEO_PROC) */
    int32_t      proc_type;

    /* Audio Processor settings. Only the block of the node's proc_type is used;
       its *_on flag is the processor's bypass switch (true = active). */
    bool         tuner_on;
    float        tuner_ref;       /* A4 in Hz, 390..494 (default 440) */
    /* Auto-Tune and Vocoder: where their notes come from (the rest is in fx) */
    RataAtMode   at_mode;       /* set with rata_node_set_at_mode */
    int          at_key;        /* 0..11 (C..B) */
    RataAtScale  at_scale;      /* 0..RATA_SCALE_COUNT-1 */
    uint16_t     at_note_mask;  /* 12-bit mask of enabled pitch classes C..B (default 0x0FFFu) */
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
    float           vib_delay_ms;    /* 0.5f..40.0f: sound the reading head has to move in */
    RataEqCurve  eq;            /* eq.enabled is the EQ bypass switch */
    bool         comp_on;
    float        comp_thresh_db;
    float        comp_ratio;
    float        comp_attack_ms;
    float        comp_release_ms;
    float        comp_makeup_db;
    float        comp_mix;      /* 0.0f..1.0f */
    bool         lim_on;
    float        lim_ceiling_db;
    float        lim_release_ms;
    float        lim_mix;       /* 0.0f..1.0f */
    bool         gain_on;
    float        gain_db;
    float        gain_min_db;
    float        gain_max_db;
    bool         norm_on;
    float        norm_target_db;
    float        norm_min_db;
    float        norm_max_db;
    RataFxSettings fx;          /* Overdrive / Distortion / Fuzz / Delay / Reverb / Mic */

    /* Video frame settings.
       Screen: scr_cursor + Focus Area (scr_crop_*).
       Layout: canvas size (scr_res/scr_w/scr_h/scr_aspect).
       Video Encoder: output size (scr_res/scr_w/scr_h/scr_aspect/scr_fit), fps, quality. */
    RataScreenResPreset scr_res;
    uint32_t            scr_w;
    uint32_t            scr_h;
    RataScreenAspect    scr_aspect;
    RataScreenFit       scr_fit;
    uint32_t            scr_fps;
    bool                scr_fps_lock;     /* Video Encoder: true = constant scr_fps; false = source rate, capped at scr_fps */
    int                 scr_fps_den;      /* Video Encoder: 1 = scr_fps whole; 1001 = scr_fps*1000/1001 (23.976, 29.97, 59.94) */
    uint32_t            scr_bitrate_kbps; /* Video Encoder quality: 0 = Auto */
    bool                scr_cursor;
    float               scr_crop_x;       /* Focus Area normalized X (0.0 .. 1.0) */
    float               scr_crop_y;       /* Focus Area normalized Y (0.0 .. 1.0) */
    float               scr_crop_w;       /* Focus Area normalized W (0.05 .. 1.0) */
    float               scr_crop_h;       /* Focus Area normalized H (0.05 .. 1.0) */
    bool                scr_crop_lock_ar; /* Lock Focus Area aspect ratio */
    RataScreenAspect    scr_crop_aspect;  /* Helper ratio profile for Focus Area box */
    /* Screen orientation (how the source is mounted): applied right after capture, so the
       Focus Area, aspect and every layout see the turned picture. 90-degree steps swap width
       and height; the rest of the angle levels the picture (zoomed so no corner shows). */
    float               scr_rotate;       /* -180 .. 180 deg, clockwise */
    bool                scr_flip_h;       /* mirror left / right */
    bool                scr_flip_v;       /* mirror top / bottom */
    uint8_t             scr_filter;       /* Video Encoder: RataScaleFilter of a Screen that fills the frame */
    wchar_t             vc_lut_path[260]; /* Color: .cube file, empty = none */

    /* Layout: the view shown alone over the whole canvas (its wire), -1 = normal layout.
       Runtime only (hotkeys / Fullscreen buttons), not saved. */
    int32_t             lay_solo_wire;
    uint16_t            lay_fade_ms;        /* Fullscreen switch: 0 cut, else crossfade length */
    uint8_t             lay_trans;          /* RataTransition */
    bool                lay_trans_variant;  /* The transition also runs when the active Variant changes */

    /* Video Processor settings (the *_on flag is the bypass switch) */
    bool                vp_hsl_on;
    float               vp_hue;           /* -180.0f .. +180.0f deg */
    float               vp_sat;           /* -100.0f .. +100.0f % */
    float               vp_light;         /* -100.0f .. +100.0f % */
    RataEqCurve         vp_curve;         /* Light curve Input (x 0..1) vs Output (y_db 0..255); .enabled = bypass */

    /* Video Encoder */
    RataVideoCodec      venc_codec;
    uint8_t             venc_jpeg_q;       /* MJPEG quality 1..100 */
    uint8_t             venc_jpeg_sub;     /* MJPEG chroma: 0 = 4:2:0, 1 = 4:2:2, 2 = 4:4:4 */
    uint8_t             venc_gif_q;        /* GIF: 1..100, 100 = nothing is left out */
    uint8_t             venc_gif_dither;   /* RataGifDither */
    uint16_t            venc_gif_colors;   /* 2..256 in each picture */
    bool                venc_gif_once;     /* played once instead of forever */
    /* H.264 / HEVC / AV1 (what the encoder accepted is read back and shown) */
    uint8_t             venc_rc;           /* RataVencRc; servers always get a constant bitrate */
    uint8_t             venc_quality;      /* Constant quality: 1..100 */
    uint32_t            venc_max_kbps;     /* Variable bitrate: peak, 0 = the encoder's choice */
    uint16_t            venc_keyint_ds;    /* Keyframe interval in tenths of a second, 0 = the encoder's choice */
    uint8_t             venc_bframes;      /* 0 .. 3 */
    uint8_t             venc_profile;      /* H.264: 0 High, 1 Main, 2 Baseline */
    uint8_t             venc_color;        /* HEVC, AV1, AV2: RataVencColor (video/rata_screen.h) */
    uint8_t             img_fmt;           /* Image Encoder: RataImageFormat; quality and chroma of a JPEG: venc_jpeg_* */
    uint8_t             img_depth;         /* ...RataImageDepth, where the format has it: rata_image_depth */
    uint8_t             venc_speed;        /* 0 fastest .. 100 best picture for the same bitrate */
    char                venc_engine[96];   /* Encoder used: "" = Auto, "software", or the name of a hardware encoder */

    /* Audio Encoder */
    RataAudioCodec      aenc_codec;
    uint32_t            aenc_sample_rate;  /* Output sample rate: 44100 / 48000 / 96000 ... */
    uint32_t            aenc_bitrate_kbps; /* AAC / MP3 bitrate */
    uint8_t             aenc_fmt;          /* WAV / AVI sample format (RataPcmFormat): 16 / 24 / 32-bit int, 32 / 64-bit float; FLAC: 16 or 24 */
    uint8_t             aenc_dither;       /* RataDither: off, TPDF, noise-shaped TPDF (integer formats below 32 bits) */
    uint8_t             aenc_flac_level;   /* FLAC compression 0 (fastest) .. 8 (smallest) */
    int16_t             aenc_offset_ms;    /* Sync offset: + later, - earlier than the video (-1000 .. 1000) */

    /* Export: per-file settings live in the export's section for each encoder */
    RataExportMode      exp_mode;
    bool                exp_same_dir;      /* Save every file in exp_dir */
    wchar_t             exp_dir[260];      /* Shared folder (empty = Videos\\RATA) */
    char                exp_mix_name[64];  /* File name of the single mixed file */
    uint8_t             exp_tracks;        /* RataExportTracks */
    uint16_t            exp_split_min;     /* A new file every so many minutes, 0 = never */
    uint32_t            exp_split_mb;      /* A new file when one reaches this size (MB), 0 = never */
    RataExportFile      exp_files[RATA_EXPORT_MAX_FILES]; /* One section per connected encoder */

    /* Stream export */
    bool                str_vcam;          /* Feed the RATA virtual camera */
    bool                str_rtmp;          /* Send to a streaming server */
    RataStreamService   str_service;
    char                str_server[256];   /* Custom server: rtmp(s)://host[:port]/app */
    char                str_key[256];      /* Stream key (stored encrypted with DPAPI) */
    bool                str_dyn;           /* Lower the bitrate while the connection cannot keep up */
    uint32_t            str_min_kbps;      /* Lowest video bitrate it may fall to, 0 = a quarter of the set one */
    uint32_t            str_cam_id;        /* Virtual camera id (1..65535), its own CLSID */
    uint8_t             str_cam_reg;       /* RataVcamReg, read from the registry (not saved) */

    /* Variant membership (see RataVariant): variant slot + 1 (0 = none) and the position the
       node belongs to. A node of a position that is not the active one is parked: used is
       false (the engine and the map skip it) and parked keeps its slot taken. */
    uint8_t             variant;
    uint8_t             vpos;
    bool                parked;
    /* Variant, Variant In and Variant Out nodes: the variant they stand for (slot + 1) */
    uint8_t             var_ref;

    /* Input, Loopback and Output: device channels used as L and R. 0 = Auto (the first two; a
       loopback of a surround device folds all of them into stereo), n = channels 2n-1 and 2n */
    uint8_t             ch_pair;
    /* Input, Loopback, App and Output: the audio enhancements of Windows are off on their device while RATA is open */
    bool                enh_off;
    /* Auto-Tune and Vocoder, MIDI file and MIDI input: channel listened to, 0 = all (a file's drums left out) */
    uint8_t             at_midi_ch;
    /* Voice: not shown on the map of its owner */
    bool                hidden;
    /* Input and Screen: a file that plays (dev_id "MED:path"). Nodes of the same file have the same here */
    bool                med_once;         /* it stops at its end instead of starting again */
    float               med_in, med_out;  /* the part played, in seconds; out 0 = to its end */
    RataMedLive         med;
    /* Sources: what flips their mute, on which computer, and whether only while it is down */
    RataTrigger         mute_by;
    RataOwner           mute_own;
    uint32_t            mute_while;
    uint32_t            mute_held;        /* muted is flipped now, until it is let go. Not saved */
    /* Nodes that stand for something of a computer (rata_node_owned) */
    RataOwner           owner;
} RataNode;

typedef struct RataWire {
    bool             used;
    int32_t          src_node;
    int32_t          src_pin;
    int32_t          dst_node;
    int32_t          dst_pin;
    bool             muted;
    /* Video placement inside a Layout (wire into Layout pin 0) */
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
    /* Hotkey that shows this view alone over the whole Layout canvas (pressed again: back to
       the layout). Low byte: virtual key, high byte: MOD_ALT 1 / MOD_CONTROL 2 / MOD_SHIFT 4.
       0 = none. Global: works while another program has the focus. */
    uint16_t         vid_hotkey;
    float            vid_transp;      /* Layout view transparency 0 (opaque) .. 1 */
    uint8_t          vid_filter;      /* Layout view: RataScaleFilter */
    uint8_t          vid_blend;       /* Layout view: RataBlendMode */
    /* Variants: a wire between two nodes of one position belongs to it (parked with it).
       A derived wire is made by the variant from its port wires (src -> port -> dst): the
       engine plays it, the map draws the port wires instead; never saved. */
    uint8_t          variant;         /* slot + 1, 0 = none */
    uint8_t          vpos;
    bool             parked;
    bool             derived;
    int16_t          pw_owner;        /* derived: the port wire whose settings it carries */
} RataWire;

/* Variants: a group of nodes with positions, shown on the map as one Variant node. Switching
   the position swaps what is inside (other nodes, settings, wiring) while everything outside
   stays as it is. Its inside is a map of its own with two fixed nodes: Variant In (what the
   Variant node receives) and Variant Out (what it gives). Its pins: video and audio L/R, in
   and out. The wires that reach a pin from outside and the ones that leave it inside are
   port wires; the engine plays plain wires made from them. */
#define RATA_MAX_VARIANTS     255     /* slot + 1 is kept in a byte */
#define RATA_VARIANT_MAX_POS  64
#define RATA_MAX_PORT_WIRES   8192
#define RATA_VPORT_PINS       3       /* 0 video, 1 audio L, 2 audio R */
#define RATA_VARIANT_POS_NAME 24

typedef struct RataVariant {
    bool     used;
    uint32_t id;                      /* >= 1, in creation order */
    char     name[48];
    uint8_t  n_pos;                   /* >= 1 */
    uint8_t  active;                  /* 0 .. n_pos-1 */
    uint16_t hotkey[RATA_VARIANT_MAX_POS];  /* per position, vid_hotkey format, 0 = none */
    char     pos_name[RATA_VARIANT_MAX_POS][RATA_VARIANT_POS_NAME];  /* UTF-8, "" = its number */
    float    view_zoom;               /* how its inside map was last shown (zoom 0: not yet) */
    float    view_pan_x, view_pan_y;
} RataVariant;

typedef struct RataPortWire {
    bool     used;
    bool     parked;                  /* inner wire of a position that is not active */
    uint8_t  variant;                 /* slot */
    uint8_t  pos;                     /* inner wires: their position */
    uint8_t  side;                    /* 0: the variant's inputs, 1: its outputs */
    bool     inner;                   /* inside (Variant In / Out to a node of the variant), else on the map */
    uint8_t  port_pin;                /* 0 .. RATA_VPORT_PINS-1 */
    int32_t  node;                    /* the node at the other end; -1: Variant In straight to Variant Out pin node_pin */
    int32_t  node_pin;
    RataWire props;                   /* settings given to the engine wires it makes (mute, layout view) */
} RataPortWire;

/* Notes: written by the user to explain a setup.
   Map notes are sticky notes on the map (world rectangle).
   Node notes hang under a node and move with it.
   Param notes belong to one setting of a node's inspector (key = that setting's label). */
#define RATA_MAX_NOTES   2048
#define RATA_NOTE_TEXT   480
#define RATA_NOTE_KEY    48
#define RATA_NOTE_TITLE  64
#define RATA_NOTE_COLORS 5

typedef enum RataNoteKind {
    RATA_NOTE_MAP   = 0,
    RATA_NOTE_NODE  = 1,
    RATA_NOTE_PARAM = 2
} RataNoteKind;

typedef struct RataNote {
    bool     used;
    uint8_t  kind;                  /* RataNoteKind */
    uint8_t  color;                 /* 0 .. RATA_NOTE_COLORS-1 */
    int32_t  node;                  /* Node and param notes: the node they belong to */
    char     key[RATA_NOTE_KEY];    /* Param notes: the setting (inspector label) */
    float    x, y, w, h;            /* Map notes: world rectangle */
    char     title[RATA_NOTE_TITLE]; /* UTF-8, optional */
    char     text[RATA_NOTE_TEXT];  /* UTF-8, may hold line breaks */
    /* Map notes inside a variant belong to one position; parked (used = false) while another
       position is shown. Node and param notes follow their node. */
    uint8_t  variant;               /* slot + 1, 0 = none */
    uint8_t  vpos;
    bool     parked;
} RataNote;

typedef enum RataPerf {
    RATA_PERF_SHARE  = 1,    /* nodes of one device use one stream */
    RATA_PERF_SLEEP  = 2,    /* processors rest while nothing comes in and their tail is over */
    RATA_PERF_UNHEARD= 4,    /* processors that reach no output, bus, encoder or analyzer rest */
    RATA_PERF_MERGE  = 8,    /* processors that do the same to the same sound are worked out once */
    RATA_PERF_VSHARE = 16,   /* encoders with the same picture share one */
    RATA_PERF_COVERED= 32,   /* views covered by others are not drawn */
    RATA_PERF_LANES  = 64,   /* several processors of a type, whatever their settings and sound, are worked out at once */
    RATA_PERF_FOLD   = 128,  /* equal filters whose sound ends up in one mix are worked out once, on the sum */
    RATA_PERF_NEAR   = 256,  /* settings less than 1% apart count as equal, and echoes and reverbs are folded too */
    RATA_PERF_DEEP   = 512,  /* many ways of ordering the work are tried, and the cheapest is kept */
    RATA_PERF_O1     = RATA_PERF_SHARE | RATA_PERF_SLEEP | RATA_PERF_UNHEARD | RATA_PERF_VSHARE,
    RATA_PERF_O2     = RATA_PERF_O1 | RATA_PERF_MERGE | RATA_PERF_LANES | RATA_PERF_FOLD | RATA_PERF_COVERED,   /* the default: the same sound and pictures */
    RATA_PERF_ALL    = RATA_PERF_O2 | RATA_PERF_NEAR | RATA_PERF_DEEP
} RataPerf;

typedef enum RataMapDetail {
    RATA_DETAIL_AUTO = 0,    /* as much as can be seen at each distance */
    RATA_DETAIL_LOW  = 1,    /* less, sooner */
    RATA_DETAIL_FULL = 2,    /* everything at any distance */
    RATA_DETAIL_COUNT
} RataMapDetail;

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
    int32_t       insp_w;         /* Inspector width (340 .. 640) */

    /* Performance: what RATA does by itself so a map costs as little as it can (bits of RataPerf) */
    uint32_t      perf;
    uint8_t       perf_cores;     /* audio: most processors it may use, 0 = Auto (half of them) */
    uint8_t       perf_detail;    /* RataMapDetail */
    uint8_t       perf_fps;       /* map: pictures per second, 0 = Auto */

    /* HDR of the project, in nits (media/rata_hdr.h): where the white of ordinary pictures and graphics sits,
       and the peak (of an HLG screen, and what tone mapping brings down to that white) */
    uint16_t      hdr_white;      /* 203 (BT.2408) */
    uint16_t      hdr_peak;       /* 1000 */
} RataViewConfig;

typedef struct RataAppState {
    volatile uint32_t seq;
    RataViewConfig    cfg;
    RataBus           buses[RATA_MAX_BUSES];
    uint32_t          next_bus_id;
    RataLayout        layouts[RATA_MAX_LAYOUTS];
    uint32_t          next_layout_id;
    uint32_t          next_cam_id;       /* Next virtual camera id for a new Stream node */
    RataNode          nodes[RATA_MAX_NODES];
    RataWire          wires[RATA_MAX_WIRES];
    RataNote          notes[RATA_MAX_NOTES];
    RataVariant       variants[RATA_MAX_VARIANTS];
    uint32_t          next_variant_id;
    RataPortWire      pwires[RATA_MAX_PORT_WIRES];
    /* Runtime: the map shown (0 the main map, v + 1 the inside of variant v). While a variant's
       inside is shown, cfg zoom / pan are its view and the main map's wait here. */
    uint8_t           map_scope;
    float             main_zoom, main_pan_x, main_pan_y;
    RataDeviceList    devs;
} RataAppState;

/* One past the highest slot of each table any state ever used: what loops go up to. They only
   grow (by the slot finders of rata_variant.h and the loader), so a slot beyond them is empty
   in every state and in every table indexed by slot. Loops that fill a table with something
   else than zeros, and the ones that look for room, go over the whole capacity. */
typedef struct RataTop {
    volatile int nodes, wires, pwires, notes, buses, layouts, variants;
} RataTop;
extern RataTop rata_top;

#endif
