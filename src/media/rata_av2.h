#ifndef RATA_AV2_H
#define RATA_AV2_H

/* AV2, version 1.0.0 of the norm: still pictures and video in real time, 4:2:0 with 8 or 10 bits. Written from the
   specification, nothing linked. Each frame comes out in the same call; frames come as the obus of a temporal unit, each
   with its length before it. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "media/rata_av1.h"                        /* the format of the pixels and the options are the same */

typedef struct RataAv2 RataAv2;

/* px: NV12, or P010 with 10 bits, without padding between rows. o->rc 2 and the quality for a picture on its own */
RataAv2* rata_av2_open(const RataAv1VideoOpts* o, bool still);
bool     rata_av2_frame(RataAv2* v, const void* px, bool key, const uint8_t** out, size_t* n, bool* was_key);
/* The sequence header, and what the colours mean, with their lengths. out: 160 bytes */
size_t   rata_av2_sequence(const RataAv2* v, uint8_t* out);
void     rata_av2_set_kbps(RataAv2* v, uint32_t kbps);
int      rata_av2_level(int w, int h, double fps); /* the number that goes in the headers */
void     rata_av2_close(RataAv2* v);

#endif
