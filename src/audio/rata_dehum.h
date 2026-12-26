/* Hum: what a single-coil pickup picks up from the mains, taken out while the guitar plays.

   The hum is the mains frequency (50 or 60 Hz) and a long row of its harmonics, a buzz that reaches
   several kHz. It is steady: every harmonic is followed as a slowly changing tone at an exact
   multiple of the mains, and subtracted. Between the harmonics nothing is touched, and the mains
   frequency itself is followed as it drifts. */
#ifndef RATA_DEHUM_H
#define RATA_DEHUM_H

#include <stdbool.h>
#include <stdint.h>

enum { RATA_DEHUM_AUTO = 0, RATA_DEHUM_50, RATA_DEHUM_60 };

typedef struct RataDehumParams {
    int   mains;        /* RATA_DEHUM_AUTO, _50, _60 */
    float amount;       /* 0..1 of the hum taken out */
    float up_to_hz;     /* highest harmonic */
    float follow_ms;    /* how fast a change in the hum is followed (narrower notches when slower) */
    bool  hold;         /* while the guitar plays, the hum is kept as it was: the notes are left alone */
    bool  listen;       /* output only what is taken out */
} RataDehumParams;

typedef struct RataDehumStatus {
    float hz;           /* mains frequency followed now; 0 while it is still being found */
    float hum_db;       /* level of the hum found (dBFS, a channel) */
    bool  playing;      /* the hum is being held */
} RataDehumStatus;

typedef struct RataDehum RataDehum;

RataDehum* rata_dehum_create(uint32_t sr);
void       rata_dehum_destroy(RataDehum* d);
void       rata_dehum_reset(RataDehum* d);
/* Stereo interleaved, in place, no delay */
void       rata_dehum_process(RataDehum* d, const RataDehumParams* p, float* lr, uint32_t frames);
void       rata_dehum_status(const RataDehum* d, RataDehumStatus* o);

#endif
