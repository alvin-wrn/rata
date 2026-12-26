#ifndef RATA_NODE_H
#define RATA_NODE_H

/* Node defaults and per-kind helpers shared by the UI, the config loader and the engines. */

#include <wchar.h>
#include "rata_types.h"
#include "../audio/rata_eq.h"
#include "rata_fx.h"
#include "../media/rata_image.h"

static inline bool rata_node_is_wasapi(RataNodeKind k) {
    return k == RATA_NODE_INPUT || k == RATA_NODE_LOOPBACK || k == RATA_NODE_APP || k == RATA_NODE_OUTPUT;
}

static inline bool rata_node_is_audio_source(RataNodeKind k) {
    return k == RATA_NODE_INPUT || k == RATA_NODE_LOOPBACK || k == RATA_NODE_APP;
}

static inline bool rata_node_is_encoder(RataNodeKind k) {
    return k == RATA_NODE_AUDIO_ENC || k == RATA_NODE_VIDEO_ENC || k == RATA_NODE_IMAGE_ENC;
}
static inline bool rata_node_is_venc(RataNodeKind k) { return k == RATA_NODE_VIDEO_ENC || k == RATA_NODE_IMAGE_ENC; }

/* A sound or video file as a source (rata_media.h) */
static inline bool rata_node_is_media(const RataNode* nd) {
    return (nd->kind == RATA_NODE_INPUT || nd->kind == RATA_NODE_SCREEN) && wcsncmp(nd->dev_id, L"MED:", 4) == 0;
}

/* Nodes that stand for something of a computer: its devices, windows, programs, files. A Bus node takes it from its bus. */
static inline bool rata_node_owned(RataNodeKind k) {
    return rata_node_is_wasapi(k) || k == RATA_NODE_SCREEN || k == RATA_NODE_EXPORT || k == RATA_NODE_STREAM || k == RATA_NODE_VOICE;
}
/* Where something comes into the map: a key can flip its mute */
static inline bool rata_node_is_source(RataNodeKind k) {
    return k == RATA_NODE_INPUT || k == RATA_NODE_LOOPBACK || k == RATA_NODE_APP || k == RATA_NODE_BUS || k == RATA_NODE_SCREEN;
}
static inline bool rata_owner_same(RataOwner a, RataOwner b) { return a.ip == b.ip && a.no == b.no; }

/* Analyzers that propose a chain: once it is accepted it takes their place */
static inline bool rata_aproc_is_adviser(int t) { return t == RATA_APROC_DIAGNOSIS || t == RATA_APROC_MATCH; }

/* Analyzers: processors that only look at the signal (it passes unchanged) */
static inline bool rata_aproc_is_analyzer(int t) {
    return t == RATA_APROC_TUNER || (t >= RATA_APROC_WAVEFORM && t <= RATA_APROC_TONALITY) || rata_aproc_is_adviser(t);
}
static inline bool rata_vproc_is_analyzer(int t) {
    return t >= RATA_VPROC_HISTOGRAM && t <= RATA_VPROC_ASSIST;
}
static inline bool rata_node_is_analyzer(const RataNode* nd) {
    return (nd->kind == RATA_NODE_AUDIO_PROC && rata_aproc_is_analyzer(nd->proc_type)) ||
           (nd->kind == RATA_NODE_VIDEO_PROC && rata_vproc_is_analyzer(nd->proc_type));
}

/* Nodes that can be bypassed: their input is passed straight to their output (an analyzer
   changes nothing, there is nothing to bypass; one that gives advice stops listening). A Variant passes each of its input ports to
   the matching output port, skipping the active position's inside. */
static inline bool rata_node_can_bypass(const RataNode* nd) {
    if (nd->kind == RATA_NODE_VARIANT) return true;
    if (nd->kind == RATA_NODE_AUDIO_PROC && rata_aproc_is_adviser(nd->proc_type)) return true;
    return (nd->kind == RATA_NODE_AUDIO_PROC || nd->kind == RATA_NODE_VIDEO_PROC) && !rata_node_is_analyzer(nd);
}

/* Nodes with a Sidechain input (audio pin 2): what arrives there only steers them. In a Diagnosis it is
   the reference the sound is compared with, in a Match the second sound, in a Vocoder the instrument. */
static inline bool rata_node_has_sidechain(const RataNode* nd) {
    return nd->kind == RATA_NODE_AUDIO_PROC &&
           (nd->proc_type == RATA_APROC_COMPRESSOR || nd->proc_type == RATA_APROC_GATE || nd->proc_type == RATA_APROC_VOCODER ||
            rata_aproc_is_adviser(nd->proc_type));
}

/* Nodes that take notes (at_*): all, a scale, a MIDI file or device, the keyboard */
static inline bool rata_node_has_notes(const RataNode* nd) {
    return nd->kind == RATA_NODE_AUDIO_PROC && (nd->proc_type == RATA_APROC_AUTOTUNE || nd->proc_type == RATA_APROC_VOCODER);
}
static inline void rata_node_set_at_mode(RataNode* nd, RataAtMode m) {
    nd->at_mode = m;
    if (rata_node_has_notes(nd)) nd->fx.val[RATA_ATN_PLAYED] = m >= RATA_AT_MIDI_FILE ? 1.0f : 0.0f;
}
/* Its notes come from the computer's keyboard now */
static inline bool rata_node_plays_keyboard(const RataNode* nd) {
    return nd->used && rata_node_has_notes(nd) && nd->fx.on && nd->at_mode == RATA_AT_KEYBOARD;
}

/* File and Stream exports: the destinations encoders feed */
static inline bool rata_node_is_export(RataNodeKind k) {
    return k == RATA_NODE_EXPORT || k == RATA_NODE_STREAM;
}

static inline const char* rata_stream_service_name(int s) {
    static const char* const names[RATA_STREAM_SERVICE_COUNT] = { "Custom", "Twitch", "YouTube", "Facebook" };
    return (s >= 0 && s < RATA_STREAM_SERVICE_COUNT) ? names[s] : "Custom";
}

/* Ingest server of a service (RTMPS where the service offers it); NULL for Custom */
static inline const char* rata_stream_service_url(int s) {
    switch (s) {
    case RATA_STREAM_TWITCH:   return "rtmps://live.twitch.tv:443/app";
    case RATA_STREAM_YOUTUBE:  return "rtmps://a.rtmps.youtube.com:443/live2";
    case RATA_STREAM_FACEBOOK: return "rtmps://live-api-s.facebook.com:443/rtmp";
    default:                   return NULL;
    }
}

static inline const char* rata_audio_proc_name(int t) {
    static const char* const names[RATA_APROC_COUNT] = {
        "Tuner", "Auto-Tune", "Vibrato", "Pitch", "EQ", "Compressor", "Limiter", "Normalize", "Gain",
        "Overdrive", "Distortion", "Fuzz", "Delay", "Reverb", "Mic Placement", "Transient Shaper",
        "Waveform", "Spectrum", "Stereo", "Loudness", "Tonality",
        "Gate", "Modulation", "Filter", "Noise Reduction", "Pitch", "Diagnosis", "Match", "Vocoder", "Hum Removal"
    };
    return (t >= 0 && t < RATA_APROC_COUNT) ? names[t] : "Processor";
}

static inline const char* rata_video_proc_name(int t) {
    static const char* const names[RATA_VPROC_COUNT] = { "Hue / Saturation", "Light Curve", "Color", "Detail", "Keyer", "Stylize", "Transform",
                                                          "Histogram", "Waveform", "Vectorscope", "Palette", "Attention", "Monitor" };
    return (t >= 0 && t < RATA_VPROC_COUNT) ? names[t] : "Processor";
}

static inline const char* rata_audio_codec_name(int c) {
    static const char* const names[RATA_ACODEC_COUNT] = { "AAC", "MP3", "FLAC", "WAV" };
    return (c >= 0 && c < RATA_ACODEC_COUNT) ? names[c] : "AAC";
}

static inline const wchar_t* rata_audio_codec_ext(int c) {
    static const wchar_t* const ext[RATA_ACODEC_COUNT] = { L".m4a", L".mp3", L".flac", L".wav" };
    return (c >= 0 && c < RATA_ACODEC_COUNT) ? ext[c] : L".m4a";
}

static inline const char* rata_video_codec_name(int c) {
    static const char* const names[RATA_VCODEC_COUNT] = { "H.264", "HEVC", "Motion JPEG", "Uncompressed", "GIF", "AV1", "AV2" };
    return (c >= 0 && c < RATA_VCODEC_COUNT) ? names[c] : "H.264";
}

/* H.264 / HEVC / AV1 / AV2 go in MP4, Motion JPEG and uncompressed RGB in AVI (OpenDML), and GIF is a file of its own */
static inline bool rata_video_codec_is_avi(int c) { return c == RATA_VCODEC_MJPEG || c == RATA_VCODEC_RAW; }
static inline const wchar_t* rata_video_codec_ext(int c) { return rata_video_codec_is_avi(c) ? L".avi" : (c == RATA_VCODEC_GIF ? L".gif" : L".mp4"); }

/* WAV / AVI sample formats (RataPcmFormat order) */
static inline const char* rata_pcm_fmt_name(int f) {
    static const char* const names[5] = { "16-bit", "24-bit", "32-bit", "32-bit float", "64-bit float" };
    return (f >= 0 && f < 5) ? names[f] : "16-bit";
}
static inline const char* rata_dither_name(int d) {
    static const char* const names[3] = { "Off", "TPDF", "Shaped" };
    return (d >= 0 && d < 3) ? names[d] : "Off";
}
static inline const char* rata_jpeg_sub_name(int s) {
    static const char* const names[3] = { "4:2:0", "4:2:2", "4:4:4" };
    return (s >= 0 && s < 3) ? names[s] : "4:2:2";
}

static inline const char* rata_gif_dither_name(int d) {
    static const char* const names[3] = { "No dither", "Pattern", "Diffusion" };
    return (d >= 0 && d < 3) ? names[d] : "Diffusion";
}

static inline const char* rata_venc_rc_name(int r) {
    static const char* const names[RATA_VENC_RC_COUNT] = { "Variable", "Constant", "Quality" };
    return (r >= 0 && r < RATA_VENC_RC_COUNT) ? names[r] : "Variable";
}
static inline const char* rata_venc_profile_name(int p) {
    static const char* const names[3] = { "High", "Main", "Baseline" };
    return (p >= 0 && p < 3) ? names[p] : "High";
}
/* The slider of a Video or Image Encoder called Quality: each codec has its own */
static inline uint8_t* rata_venc_quality(RataNode* nd) {
    if (nd->kind == RATA_NODE_IMAGE_ENC) return &nd->venc_jpeg_q;
    return nd->venc_codec == RATA_VCODEC_MJPEG ? &nd->venc_jpeg_q : (nd->venc_codec == RATA_VCODEC_GIF ? &nd->venc_gif_q : &nd->venc_quality);
}
static inline const char* rata_venc_color_name(int c) {
    static const char* const names[4] = { "8-bit", "10-bit", "HDR10 (PQ)", "HLG" };
    return (c >= 0 && c < 4) ? names[c] : "8-bit";
}
/* Which list of encoders a Video Encoder chooses from (RataVideoList) */
static inline int rata_venc_list(const RataNode* nd) { return nd->venc_codec == RATA_VCODEC_AV2 ? 5 : nd->venc_codec == RATA_VCODEC_AV1 ? (nd->venc_color ? 4 : 3) : nd->venc_codec != RATA_VCODEC_HEVC ? 0 : nd->venc_color ? 2 : 1; }

static inline const char* rata_image_depth_name(int f, int d) {
    if ((f == RATA_IMAGE_AVIF || f == RATA_IMAGE_AV2) && d == RATA_IMAGE_16) return "10-bit";
    static const char* const names[RATA_IMAGE_DEPTH_COUNT] = { "8-bit", "16-bit", "HDR" };
    return (d >= 0 && d < RATA_IMAGE_DEPTH_COUNT) ? names[d] : "8-bit";
}
static inline const char* rata_image_format_name(int f) {
    static const char* const names[RATA_IMAGE_FORMAT_COUNT] = { "PNG", "JPEG", "WebP", "TIFF", "BMP", "EXR", "JPEG XL", "AVIF", "AV2" };
    return (f >= 0 && f < RATA_IMAGE_FORMAT_COUNT) ? names[f] : "PNG";
}
/* Depth of the image it writes: the one chosen, or the nearest the format has */
static inline RataImageDepth rata_image_depth(const RataNode* nd) {
    const unsigned has = rata_image_depths((RataImageFormat)(nd->img_fmt < RATA_IMAGE_FORMAT_COUNT ? nd->img_fmt : 0));
    for (int d = nd->img_depth; d >= 0; d--) if (has & 1u << d) return (RataImageDepth)d;
    return has & 1u ? RATA_IMAGE_8 : RATA_IMAGE_HDR;
}
/* Exact frame rate of a Video Encoder as a fraction (59.94 = 60000 / 1001) */
static inline void rata_node_fps(const RataNode* nd, uint32_t* num, uint32_t* den) {
    uint32_t f = nd->scr_fps < 5u ? 5u : (nd->scr_fps > 240u ? 240u : nd->scr_fps);
    if (nd->scr_fps_den == 1001) { *num = f * 1000u; *den = 1001u; }
    else                         { *num = f;         *den = 1u; }
}

static inline const char* rata_export_mode_name(int m) {
    static const char* const names[RATA_EXPORT_MODE_COUNT] = { "Split", "Single", "Both" };
    return (m >= 0 && m < RATA_EXPORT_MODE_COUNT) ? names[m] : "Split";
}

static inline const char* rata_export_tracks_name(int m) {
    static const char* const names[RATA_TRACKS_COUNT] = { "Mixed", "Separate", "Mix + separate" };
    return (m >= 0 && m < RATA_TRACKS_COUNT) ? names[m] : "Mixed";
}

/* Parameter table of a node's processor (Audio or Video Processor), NULL when it has none */
static inline const RataFxDef* rata_node_fx_def(const RataNode* nd) {
    if (!nd) return NULL;
    if (nd->kind == RATA_NODE_AUDIO_PROC) return rata_fx_def(nd->proc_type);
    if (nd->kind == RATA_NODE_VIDEO_PROC) return rata_fx_def_video(nd->proc_type);
    if (nd->kind == RATA_NODE_SCREEN)     return rata_fx_def_source(nd->dev_id);
    return NULL;
}

/* A Screen's source changed: its settings start at the defaults of the new kind. Call it whenever dev_id
   of a Screen is set to another kind of source. */
static inline void rata_node_source_defaults(RataNode* nd) {
    if (nd->kind != RATA_NODE_SCREEN) return;
    const RataFxDef* def = rata_node_fx_def(nd);
    if (def) rata_fx_init_defaults_def(&nd->fx, def);
    nd->fx.on = def != NULL;
}

/* Resets every setting of a node to its default. Kind (and proc_type for processors)
   must be set first: processors start active, layouts start at 1080p 16:9. */
static inline void rata_node_init_defaults(RataNode* nd) {
    if (!nd) return;
    bool proc = (nd->kind == RATA_NODE_AUDIO_PROC);
    bool vproc = (nd->kind == RATA_NODE_VIDEO_PROC);
    int  pt = nd->proc_type;

    nd->audio_mode      = RATA_MODE_SHARED;
    nd->buf_samples     = 64u;
    nd->sample_rate     = 0u;

    nd->tuner_on        = proc && pt == RATA_APROC_TUNER;
    nd->tuner_ref       = 440.0f;
    nd->at_mode         = RATA_AT_CHROMATIC;
    nd->at_key          = 0;
    nd->at_scale        = RATA_SCALE_IONIAN;
    nd->at_note_mask    = 0x0FFFu;
    nd->at_midi_path[0] = L'\0';
    nd->at_midi_trig_db = -40.0f;
    nd->at_midi_wait_s  = 1.0f;
    nd->at_midi_in_name[0] = '\0';
    nd->at_kbd_oct      = 0;
    nd->vib_on          = proc && pt == RATA_APROC_VIBRATO;
    nd->vib_min_st      = -1.0f;
    nd->vib_max_st      = 1.0f;
    nd->vib_rate_unit   = RATA_VIB_MS;
    nd->vib_rate_ms     = 200.0f;
    nd->vib_rate_bpm    = 120.0f;
    nd->vib_trig_on     = true;
    nd->vib_trig_db     = -40.0f;
    nd->vib_wait_s      = 1.0f;
    nd->vib_mix         = 1.0f;
    nd->vib_delay_ms    = 3.0f;
    rata_eq_init_default(&nd->eq);
    nd->eq.enabled      = proc && pt == RATA_APROC_EQ;
    nd->comp_on         = proc && pt == RATA_APROC_COMPRESSOR;
    nd->comp_thresh_db  = -18.0f;
    nd->comp_ratio      = 4.0f;
    nd->comp_attack_ms  = 10.0f;
    nd->comp_release_ms = 120.0f;
    nd->comp_makeup_db  = 0.0f;
    nd->comp_mix        = 1.0f;
    nd->lim_on          = proc && pt == RATA_APROC_LIMITER;
    nd->lim_ceiling_db  = -1.0f;
    nd->lim_release_ms  = 60.0f;
    nd->lim_mix         = 1.0f;
    nd->gain_on         = proc && pt == RATA_APROC_GAIN;
    nd->gain_db         = 0.0f;
    nd->gain_min_db     = -48.0f;
    nd->gain_max_db     = 24.0f;
    nd->norm_on         = proc && pt == RATA_APROC_NORMALIZE;
    nd->norm_target_db  = -6.0f;
    nd->norm_min_db     = -24.0f;
    nd->norm_max_db     = 0.0f;
    {
        const RataFxDef* fdef = (proc || vproc) ? rata_fx_def_for(vproc, pt) : NULL;
        rata_fx_init_defaults_def(&nd->fx, fdef);
        nd->fx.on = (fdef != NULL);
    }

    bool sized = (nd->kind == RATA_NODE_LAYOUT || nd->kind == RATA_NODE_VIDEO_ENC);
    nd->scr_res          = sized ? RATA_SCR_RES_1080P : RATA_SCR_RES_NATIVE;
    nd->scr_w            = 1920u;
    nd->scr_h            = 1080u;
    nd->scr_aspect       = sized ? RATA_ASP_16_9 : RATA_ASP_SOURCE;
    nd->scr_fit          = RATA_SCR_FIT;
    nd->scr_fps          = 60u;
    nd->scr_fps_lock     = true;
    nd->scr_fps_den      = 1;
    nd->scr_bitrate_kbps = 0u;
    nd->scr_cursor       = true;
    nd->scr_crop_x       = 0.0f;
    nd->scr_crop_y       = 0.0f;
    nd->scr_crop_w       = 1.0f;
    nd->scr_crop_h       = 1.0f;
    nd->scr_crop_lock_ar = false;
    nd->scr_crop_aspect  = RATA_ASP_FREE;
    nd->scr_rotate       = 0.0f;
    nd->scr_flip_h       = false;
    nd->scr_flip_v       = false;
    nd->lay_solo_wire    = -1;

    nd->vp_hsl_on        = vproc && pt == RATA_VPROC_HSL;
    nd->vp_hue           = 0.0f;
    nd->vp_sat           = 0.0f;
    nd->vp_light         = 0.0f;
    rata_light_curve_init_default(&nd->vp_curve);
    nd->vp_curve.enabled = vproc && pt == RATA_VPROC_CURVE;

    nd->venc_codec        = RATA_VCODEC_H264;
    nd->venc_jpeg_q       = 90u;
    nd->venc_jpeg_sub     = 1u;      /* 4:2:2 */
    nd->venc_gif_q        = 90u;
    nd->venc_gif_colors   = 256u;
    nd->venc_gif_dither   = 2u;      /* Diffusion */
    nd->venc_gif_once     = false;
    nd->venc_rc           = RATA_VENC_RC_VBR;
    nd->venc_quality      = 75u;
    nd->venc_max_kbps     = 0u;
    nd->venc_keyint_ds    = 20u;     /* 2 s */
    nd->venc_bframes      = 0u;
    nd->venc_profile      = 0u;      /* High */
    nd->venc_color        = 0u;
    nd->img_fmt           = RATA_IMAGE_PNG;
    nd->img_depth         = RATA_IMAGE_8;
    nd->venc_speed        = 50u;
    nd->venc_engine[0]    = '\0';
    nd->aenc_codec        = RATA_ACODEC_AAC;
    nd->aenc_sample_rate  = 48000u;
    nd->aenc_bitrate_kbps = 192u;
    nd->aenc_fmt          = 1u;      /* 24-bit */
    nd->aenc_dither       = 1u;      /* TPDF */
    nd->aenc_flac_level   = 5u;
    nd->aenc_offset_ms    = 0;

    nd->exp_mode          = RATA_EXPORT_SPLIT;
    nd->exp_same_dir      = true;
    nd->exp_dir[0]        = L'\0';
    nd->exp_mix_name[0]   = '\0';
    nd->exp_tracks        = RATA_TRACKS_MIXED;
    nd->exp_split_min     = 0u;
    nd->exp_split_mb      = 0u;
    for (int i = 0; i < RATA_EXPORT_MAX_FILES; ++i) {
        nd->exp_files[i].enc_node = -1;
        nd->exp_files[i].dir      = 0u;
        nd->exp_files[i].name     = 0u;
    }

    nd->str_vcam          = true;
    nd->str_rtmp          = false;
    nd->str_service       = RATA_STREAM_TWITCH;
    nd->str_server[0]     = '\0';
    nd->str_key[0]        = '\0';
    nd->str_dyn           = true;
    nd->str_min_kbps      = 0u;
}

#endif
