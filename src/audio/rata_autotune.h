#ifndef RATA_AUTOTUNE_H
#define RATA_AUTOTUNE_H

/* Auto-Tune: puts what is sung or played on the notes it is given. The sound is never taken apart
   into a spectrum and rebuilt: it is played back a little faster or slower, and whole periods are
   skipped or repeated to keep in time. */

#include <stdbool.h>
#include <stdint.h>

/* The delay, any time. The shift itself moves it by up to half a period around that (more when it is
   short and the notes low: a whole period ahead is needed) */
#define RATA_AUTOTUNE_MIN_MS 0.5f
#define RATA_AUTOTUNE_MAX_MS 40.0f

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
    float    delay_ms;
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
uint32_t      rata_autotune_latency(float delay_ms, uint32_t sr);
/* The same reading head moved by a vibrato instead of by what is sung. When the delay is enough for the
   whole swing nothing is ever skipped nor repeated: the sound is only read faster and slower. */
typedef struct RataVibratoParams {
    float lo, hi;           /* semitones */
    float hz;
    bool  on, start;        /* it moves; it begins with this block */
    float delay_ms;
} RataVibratoParams;
void          rata_autotune_vibrato(RataAutotune* at, const RataVibratoParams* q, double* phase, float* lr, uint32_t frames);     /* phase: radians */
void          rata_autotune_status(const RataAutotune* at, RataAutotuneStatus* o);

#endif /* RATA_AUTOTUNE_H */
