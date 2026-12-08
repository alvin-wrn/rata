#ifndef RATA_AUTOTUNE_H
#define RATA_AUTOTUNE_H

/* Auto-Tune: puts what is sung or played on the notes it is given. The sound is never taken apart
   into a spectrum and rebuilt: it is played back a little faster or slower, and whole periods are
   skipped or repeated to keep in time. */

#include <stdbool.h>
#include <stdint.h>

#define RATA_AUTOTUNE_DELAYS 4      /* 1, 3, 6 and 12 ms. The shift itself moves the delay by up to half
                                       a period around that (more at 1 ms with low notes: a whole one ahead is needed) */

typedef enum RataAtListen { RATA_AT_LISTEN_AUTO = 0, RATA_AT_LISTEN_VOICE, RATA_AT_LISTEN_CHORDS } RataAtListen;

typedef struct RataAutotuneParams {
    uint32_t notes[4];      /* where the pitch may go: 128 bits, by MIDI note. None: nothing moves. */
    float    tune;          /* 0..1: how far each note is brought to its place */
    float    steady;        /* 0..1: how much of the movement within a note goes (vibrato, drift) */
    float    speed_ms;      /* time to get there */
    float    hold;          /* 0..1: how hard it is to leave a note for the next */
    float    ref;           /* A4, Hz */
    float    lo_hz, hi_hz;  /* where the voice is looked for */
    bool     keep;          /* formants stay */
    float    formant;       /* and move by these semitones */
    int      listen;        /* RataAtListen */
    int      delay;         /* 0 .. RATA_AUTOTUNE_DELAYS - 1 */
} RataAutotuneParams;

typedef struct RataAutotuneStatus {
    float in;               /* MIDI note of what comes in, 0 = none */
    float out;              /* and of what goes out */
    int   note;             /* note it is taken to, -1 = none */
    float shift;            /* semitones, also for chords */
    bool  chord;
} RataAutotuneStatus;

typedef struct RataAutotune RataAutotune;

RataAutotune* rata_autotune_create(uint32_t sample_rate);
void          rata_autotune_destroy(RataAutotune* at);
void          rata_autotune_reset(RataAutotune* at);
void          rata_autotune_process(RataAutotune* at, const RataAutotuneParams* q, float* lr, uint32_t frames);
uint32_t      rata_autotune_latency(int delay, uint32_t sr);
void          rata_autotune_status(const RataAutotune* at, RataAutotuneStatus* o);

#endif /* RATA_AUTOTUNE_H */
