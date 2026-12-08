#ifndef RATA_WASAPI_H
#define RATA_WASAPI_H

/* One WASAPI stream of an Input, System / device loopback, App or Output node, converted to and
   from the engine's rate by a resampler that follows the device's clock.
   open / close / check: the engine's device thread (they block). pull / push: the audio thread
   (they never wait, allocate nor lock). */

#include <windows.h>
#include "rata_audio.h"

typedef struct RataWaEnv    RataWaEnv;      /* COM objects shared by the streams */
typedef struct RataWaStream RataWaStream;

/* What a stream was opened for: any difference means another stream */
typedef struct RataWaKey {
    RataNodeKind  kind;
    RataAudioMode mode;
    uint32_t      buf;                      /* the node's Buf */
    uint32_t      req_sr;                   /* the node's rate, 0 = the device's */
    uint32_t      eng_sr;
    uint32_t      ch_pair;                  /* RataNode.ch_pair */
    wchar_t       dev_id[256];
} RataWaKey;

RataWaEnv* rata_wa_env_create(void);        /* on a thread with COM (multithreaded) */
void       rata_wa_env_destroy(RataWaEnv* env);

/* app_pid: App nodes, the process to listen to. NULL on failure (why: RataStreamState) */
RataWaStream* rata_wa_open(RataWaEnv* env, const RataWaKey* key, uint32_t app_pid, int* why);
void          rata_wa_close(RataWaStream* s);   /* lets an output play what it already holds */
/* False when the stream has to be opened again: the device is gone or Windows now means another
   one (default device changed, the chosen one came back), or the app is another process */
bool          rata_wa_check(RataWaEnv* env, const RataWaStream* s, uint32_t app_pid);

/* now: QPC in 100 ns units. Both always take / give `frames` frames at the engine's rate.
   A capture can be read at two places at once: `live` as soon as it is safe, `deep` this long after
   the sound happened, so packets Windows delivers late are not missed. NULL: not needed.
   When it happened is the time Windows stamps on the packets (for a loopback, when it is played:
   that can be after it arrives). Without usable stamps, when they arrive. */
#define RATA_WA_DEEP_S 0.100
void rata_wa_pull(RataWaStream* s, float* live_lr, float* deep_lr, uint32_t frames, int64_t now);
void rata_wa_push(RataWaStream* s, const float* in_lr, uint32_t frames, int64_t now);
bool rata_wa_lost(const RataWaStream* s);       /* the device failed: no more audio from this stream */
const RataWaKey* rata_wa_key(const RataWaStream* s);
/* A device of another computer of a shared workspace (dev_id of an Input): its sound comes over the network.
   And of an Output: what is played there goes to the others */
#define RATA_WA_FROM L"NET<"               /* person:stream, both in hex */
#define RATA_WA_TO   L"NET>"               /* stream */
/* Seconds from when what is about to be pushed happened to now, for those who get it */
void rata_wa_happened(RataWaStream* s, double age);
/* Seconds from when the last frame of a block happened to the block coming out of pull (live:
   averaged, may be under 0) */
double rata_wa_age(const RataWaStream* s, bool deep);
void rata_wa_info(const RataWaStream* s, RataAudioStreamInfo* out);

#endif
