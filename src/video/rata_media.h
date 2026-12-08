#ifndef RATA_MEDIA_H
#define RATA_MEDIA_H

/* Sound and video files as sources. An Input node (the sound) or a Screen node (the picture) whose dev_id is
   "MED:path" plays that file; nodes of the same file play it together, as one thing.

   Each file has one clock: where it is at a given moment follows from when it was started and from where, so
   the sound and the picture need not talk to each other to be together. Each of them reads the file ahead on a
   thread of its own. WAV, RF64, BW64 and AIFF are read here, sample by sample; everything else with the
   decoders of Windows (Media Foundation), on the graphics card when it can. */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <wchar.h>
#include "common/rata_types.h"

static inline bool rata_is_media(const wchar_t* dev_id)   { return wcsncmp(dev_id, L"MED:", 4) == 0; }

typedef struct RataMediaInfo {
    bool     ok;
    bool     audio, video;
    double   dur;                          /* seconds */
    uint32_t sr, ch, bits;                 /* of the sound as it is in the file; bits 0: not known */
    bool     is_float;
    uint32_t w, h, fps_num, fps_den;
    int      turn;                         /* degrees it has to be turned to the right, as a phone recorded it */
    uint8_t  vbits;
    uint8_t  trans;                        /* 0 SDR, 1 PQ, 2 HLG */
    char     acodec[16], vcodec[16];
} RataMediaInfo;

/* Any thread; opens the file the first time, then knows it. False: it can't be played */
bool rata_media_info(const wchar_t* path, RataMediaInfo* out);
/* The same without waiting: false while it is not known yet */
bool rata_media_peek(const wchar_t* path, RataMediaInfo* out);

/* ---- where it is. The thread of the window ---- */

/* The nodes say what each file does (med_*): called often, and at once after changing them */
void rata_media_sync(const RataAppState* st);

typedef struct RataMediaNow { double pos, from, to; bool playing, ended, loop; } RataMediaNow;
bool   rata_media_now(const wchar_t* path, RataMediaNow* out);
double rata_media_later(const RataMediaNow* m, double s);       /* where it is s seconds after that */

/* ---- its sound. One per node ---- */

typedef struct RataMediaIn RataMediaIn;
RataMediaIn* rata_media_in_open(const wchar_t* path);      /* NULL: no sound in it, or it can't be read */
void         rata_media_in_close(RataMediaIn* m);
const RataMediaInfo* rata_media_in_info(const RataMediaIn* m);
/* Audio thread: the frames (of all its channels) that have happened since the last time, as if it were a device
   that works on its own; silence while it is not playing. t: when the first one did. Times: QPC in 100 ns */
uint32_t     rata_media_in_take(RataMediaIn* m, int64_t now, float* out, uint32_t cap, int64_t* t);

/* ---- its picture ---- */

typedef struct RataMediaVid RataMediaVid;
typedef struct RataMediaPic {
    const uint8_t *y, *uv;                 /* 4:2:0, the second plane with U and V in turns; 10 bits: 16-bit words, high bits first */
    int      stride, w, h;
    uint8_t  bits;                         /* 8 or 10 */
    uint8_t  trans, matrix, range, prim;   /* trans: RataMediaInfo; the rest as Media Foundation says it */
    int64_t  t;                            /* when it is (was) due */
} RataMediaPic;
RataMediaVid* rata_media_vid_open(const wchar_t* path);
void          rata_media_vid_close(RataMediaVid* v);
/* Waits for the next picture to be due; what it gives is good until the next call */
bool          rata_media_vid_next(RataMediaVid* v, RataMediaPic* out, DWORD wait_ms);

#endif
