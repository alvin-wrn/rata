#ifndef RATA_AV1_H
#define RATA_AV1_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Own AV1 encoder (AV1 Bitstream & Decoding Process Specification). Uses all the cores. */

typedef struct RataAv1Format {
    int  w, h;
    int  bits;                    /* 8 or 10 */
    bool half;                    /* colour at half the size both ways (4:2:0) instead of full (4:4:4) */
    int  prim, trc, matrix;       /* as in ISO/IEC 23091-2 */
    bool full;                    /* 0 to the top, instead of video levels */
} RataAv1Format;

/* One still picture. px: Y, Cb, Cr rows packed (Cb and Cr of (w + 1) / 2 x (h + 1) / 2 with half).
   q: 1 (best) to 255. *out: sequence header and frame, the caller frees it; *seq: the bytes the first takes */
bool rata_av1_still(const RataAv1Format* f, const uint16_t* const px[3], int q, uint8_t** out, size_t* n, size_t* seq);

/* seq_level_idx for a picture of that size at that rate */
int rata_av1_level(int w, int h, double fps);

/* ---------------------------------------------------------------- video */

typedef struct RataAv1VideoOpts {
    RataAv1Format f;              /* half: always */
    uint32_t fps_num, fps_den;
    uint32_t rc;                  /* 0 variable, 1 constant bitrate, 2 constant quality */
    uint32_t kbps;
    uint32_t max_kbps;            /* variable: about the most in any second; 0 without limit */
    int      quality;             /* 1 to 100 */
    uint32_t keyint_ms;           /* 0: every 4 s */
    int      speed;               /* 0 fastest to 100 best picture */
    int      threads;             /* 0: one for each core */
} RataAv1VideoOpts;

typedef struct RataAv1Video RataAv1Video;

RataAv1Video* rata_av1_open(const RataAv1VideoOpts* o);
/* One frame in (w x h NV12, or P010 with 10 bits, rows packed), the same one out: units (OBUs) without time marks, and the
   sequence header before a whole frame. Valid until the next call */
bool   rata_av1_frame(RataAv1Video* v, const void* px, bool key, const uint8_t** out, size_t* n, bool* was_key);
size_t rata_av1_sequence(const RataAv1Video* v, uint8_t* out);      /* the sequence header alone: 64 bytes at most */
void   rata_av1_set_kbps(RataAv1Video* v, uint32_t kbps);
int    rata_av1_q(const RataAv1Video* v);                            /* step index of the last frame, 1 to 255 */
void   rata_av1_close(RataAv1Video* v);

#endif
