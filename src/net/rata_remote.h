#ifndef RATA_REMOTE_H
#define RATA_REMOTE_H

/* Sound and pictures between the computers of a shared workspace, straight from one to the other (UDP).

   Nobody sends anything that was not asked for: whoever needs a source says so again and again, and it stops
   when they no longer do. Sound goes as it is, 32-bit float at the rate of the engine it comes from, every
   packet with the one before it, so one that gets lost is not missed. Pictures go as H.264: a piece that does
   not arrive is asked for again. Everything is sealed (net/rata_seal.h) with a key that the people of the
   workspace share.

   Persons are numbered as in rata_share.h. Streams: what a node of the sender gives, see RATA_REMOTE_ID. */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

#define RATA_REMOTE_PEOPLE 16
/* pair: the channels of a Bus; video: the picture of the node instead of its sound */
#define RATA_REMOTE_ID(node, pair, video) ((uint32_t)(node) | (uint32_t)(pair) << 16 | ((video) ? 0x80000000u : 0u))
#define RATA_REMOTE_NODE(id)  ((int)((id) & 0xFFFFu))
#define RATA_REMOTE_PAIR(id)  ((int)((id) >> 16 & 0x7FFFu))
#define RATA_REMOTE_VIDEO(id) (((id) & 0x80000000u) != 0u)

/* msg goes to the window when what others ask for changes */
bool     rata_remote_start(HWND hwnd, UINT msg);
void     rata_remote_stop(void);                          /* the streams open here are silent from then on */
uint16_t rata_remote_port(void);                          /* 0: not running */
void     rata_remote_peer(int no, uint32_t ip, uint16_t port);   /* where they are; port 0: not there */
/* The key everyone has (32 bytes). Another one can come while it runs: nothing is lost if all get it within KEY_MS */
void     rata_remote_key(const uint8_t* key);
/* Streams of this computer that others want now, sorted */
int      rata_remote_asked(uint32_t* ids, int cap);

/* ---- sound ---- */

typedef struct RataRemoteIn  RataRemoteIn;
typedef struct RataRemoteOut RataRemoteOut;

RataRemoteIn*  rata_remote_in_open(int from, uint32_t id);       /* NULL: they are not there */
void           rata_remote_in_close(RataRemoteIn* in);
/* Waits until the first packet says it; 0: none came */
uint32_t       rata_remote_in_rate(RataRemoteIn* in, DWORD wait_ms);
bool           rata_remote_in_dead(const RataRemoteIn* in);      /* another rate, or they are gone: open it again */
/* Audio thread: the next frames, NULL when there are no more. t: when the first one happened, QPC in 100 ns units
   of this computer. lost: something before them never came. Then done */
const float*   rata_remote_in_next(RataRemoteIn* in, uint32_t* frames, int64_t* t, bool* lost);
void           rata_remote_in_done(RataRemoteIn* in);

RataRemoteOut* rata_remote_out_open(uint32_t id, uint32_t rate);
void           rata_remote_out_close(RataRemoteOut* o);
/* Audio thread. t: when the last of these frames happened */
void           rata_remote_out_push(RataRemoteOut* o, const float* lr, uint32_t frames, int64_t t);

/* ---- pictures ---- */

typedef struct RataRemoteVid RataRemoteVid;
typedef struct RataRemotePic { uint8_t* data; uint32_t size; bool key; uint16_t w, h; int64_t t; } RataRemotePic;

/* An encoded frame, to whoever asked for it. True: somebody needs one that can be read alone, as soon as possible */
bool           rata_remote_video_send(uint32_t id, const void* data, uint32_t size, bool key, uint16_t w, uint16_t h, int64_t t);
bool           rata_remote_video_key(uint32_t id);               /* the same question without sending */
RataRemoteVid* rata_remote_video_open(int from, uint32_t id);
void           rata_remote_video_close(RataRemoteVid* v);
/* The next frame in order; false: none came in that time. The caller frees data */
bool           rata_remote_video_next(RataRemoteVid* v, RataRemotePic* out, DWORD wait_ms);
void           rata_remote_video_restart(RataRemoteVid* v);      /* it can't be read any more: from a whole one */

/* For the tests: loses this many packets of a thousand */
void           rata_remote_test_loss(int per_mille);

#endif
