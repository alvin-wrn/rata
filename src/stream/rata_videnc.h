#ifndef RATA_VIDENC_H
#define RATA_VIDENC_H

/* H.264 / HEVC encoder for files and servers, on the Media Foundation transforms of Windows
   (software) and of the graphics drivers (hardware). Output is already in the shape MP4 and
   RTMP want: length-prefixed NAL units with an AVC / HEVC decoder configuration record.
   The calling thread must have COM and Media Foundation started. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct RataVideoEnc RataVideoEnc;

typedef struct RataVideoEncOpts {
    bool        hevc;
    bool        live;            /* for a server: as little delay as the encoder allows */
    uint32_t    w, h;
    uint32_t    fps_num, fps_den;
    uint32_t    rc;              /* RataVencRc: 0 variable, 1 constant bitrate, 2 constant quality */
    uint32_t    kbps;            /* average; also given with constant quality (encoders ask for one) */
    uint32_t    max_kbps;        /* variable: peak, 0 = the encoder's choice */
    uint32_t    quality;         /* 1 .. 100 */
    uint32_t    keyint_ms;       /* 0 = the encoder's choice */
    uint32_t    bframes;
    uint32_t    profile;         /* H.264: 0 High, 1 Main, 2 Baseline */
    uint32_t    speed;           /* 0 fastest .. 100 best picture */
    const char* engine;          /* NULL / "": hardware when there is one, else software; "software";
                                    or a name of rata_video_engines */
} RataVideoEncOpts;

/* What is in use; -1 where the encoder does not tell. Profile, level and CABAC are read from
   the stream itself, once the first keyframe came out. */
typedef struct RataVideoEncInfo {
    char engine[96];
    bool hardware;
    bool reorders;               /* frames come out in another order: B-frames in use */
    bool colour_added;           /* the encoder did not state BT.709 in the stream: we did */
    int  rc;                     /* Windows' numbers: 0 CBR, 1 peak constrained VBR, 2 VBR, 3 quality */
    int  quality, kbps, gop, bframes, speed;
    int  profile, level, cabac;
    long hr;                     /* last error */
} RataVideoEncInfo;

typedef struct RataVideoFrame {
    const uint8_t* data;         /* NAL units of one frame, each after its 4-byte length */
    size_t         len;
    int64_t        pts;          /* 100 ns units, as given to rata_video_encode */
    int64_t        dts;          /* decoding order: always grows; can be before 0 with B-frames */
    bool           keyframe;
    bool           new_config;   /* rata_video_config changed with this keyframe */
} RataVideoFrame;

typedef void (*RataVideoOut)(void* user, const RataVideoFrame* f);

#define RATA_VIDEO_ENGINE_NAME 96
/* Display adapters with a working encoder for the codec (names for RataVideoEncOpts.engine).
   Starts each one to see: takes some tenths of a second. */
int rata_video_engines(bool hevc, char names[][RATA_VIDEO_ENGINE_NAME], int max);
/* The same for menus, from any thread: looked up once, in the background, from the first call
   on; waits for it wait_ms at most. -1: not known yet. */
int rata_video_engine_list(bool hevc, int wait_ms, char names[][RATA_VIDEO_ENGINE_NAME], int max);

RataVideoEnc* rata_video_open(const RataVideoEncOpts* opts, char* err, size_t err_cap);

/* Encodes one frame: `mf_buffer` is an IMFMediaBuffer* with w x h NV12, rows packed (kept by
   reference until used), taken at `pts` (100 ns). Finished frames go to `out`, possibly later
   than their input; rata_video_pump hands over the ones that became ready meanwhile and
   rata_video_finish everything still inside. False: the encoder failed. */
bool rata_video_encode(RataVideoEnc* e, void* mf_buffer, int64_t pts, bool force_key, RataVideoOut out, void* user);
bool rata_video_pump(RataVideoEnc* e, RataVideoOut out, void* user);
bool rata_video_finish(RataVideoEnc* e, RataVideoOut out, void* user);

/* Changes the bitrate while encoding; false when the encoder refuses */
bool rata_video_set_kbps(RataVideoEnc* e, uint32_t kbps);

void rata_video_info(const RataVideoEnc* e, RataVideoEncInfo* out);
/* "NVIDIA ...: H.264 High 4.2, 12000 kbps VBR, keyframe every 120" */
void rata_video_describe(const RataVideoEncInfo* i, bool hevc, char* out, size_t cap);

/* AVC / HEVC decoder configuration record, available once the first keyframe came out */
bool rata_video_config(const RataVideoEnc* e, uint8_t* out, size_t cap, size_t* len);
void rata_video_close(RataVideoEnc* e);

#endif
