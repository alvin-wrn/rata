#ifndef RATA_NETVID_H
#define RATA_NETVID_H

/* The pictures of a shared workspace: what a Screen node of this computer shows, for those who need it on theirs.
   Each one that is asked for is captured as it is (what others do to it they do themselves), encoded as H.264 with
   as little delay as the encoder allows, and sent while somebody wants it. rata_h264 is the other end. */

#include "common/rata_types.h"
#include <stdbool.h>
#include <stdint.h>

/* How good they are: 0 light (slow Wi-Fi) .. 3 best. Used from the next one on */
#define RATA_NETVID_GRADES 4
void rata_netvid_grade(int grade);

/* UI thread: what is sent follows what is asked for and the map. st NULL: nothing any more */
void rata_netvid_sync(const RataAppState* st);

/* ---- H.264 decoder (Media Foundation; the calling thread has it started) ---- */

typedef struct RataH264 RataH264;

/* NV12, limited range BT.709. Good until the next call */
typedef struct RataH264Pic { const uint8_t *y, *uv; int stride, w, h; int64_t t; } RataH264Pic;

typedef void (*RataH264Out)(void* user, const RataH264Pic* p);

RataH264* rata_h264_open(uint32_t w, uint32_t h);
/* One whole frame, its NAL units with start codes. False: it can't go on from here (open another one) */
bool      rata_h264_decode(RataH264* d, const uint8_t* data, uint32_t size, int64_t t, RataH264Out out, void* user);
void      rata_h264_close(RataH264* d);

#endif