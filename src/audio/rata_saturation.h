#ifndef RATA_SATURATION_H
#define RATA_SATURATION_H

/* Saturation analyzer: finds out why something distorts. Fed from the inspector, not from the audio
   thread. From the signal alone:
     - clipped tops, also when the clipping happened earlier and the level was lowered afterwards;
     - samples and true peaks (between samples) over the ceiling;
     - clicks and gaps;
     - aliasing under a held note: partials folded back at the sampling rate, the rasp of a
       distortion without oversampling;
     - how far the lows push the cone of a speaker, and which frequency does it.
   With a reference (the sound before the chain, or what is being played while a microphone listens
   to the speaker): what the path adds that no filter, delay or room could, by frequency and by level. */

#include <stdbool.h>
#include <stdint.h>

#define RATA_SAT_SLOTS  256     /* history, RATA_SAT_SLOT_S each */
#define RATA_SAT_SLOT_S 0.05f
#define RATA_SAT_COLS   120     /* columns of the spectra, 20 Hz .. 20 kHz, logarithmic */
#define RATA_SAT_LEVELS 20      /* distortion by level: 3 dB steps up to 0 dBFS */

typedef struct RataSatParams {
    float ceiling_db;           /* over this it is an over */
    float speaker_hz;           /* the lowest note the speaker can really play */
    float travel_db;            /* travel of the cone to warn at */
} RataSatParams;

typedef struct RataSatSlot {
    float clip;                 /* clipped samples, 0..1 of the slot */
    float over_db;              /* true peak over the ceiling, 0 none */
    float click;                /* clicks and gaps */
    float alias_db;             /* against the sound, -200 none */
    float travel_db;
    float dist_db;              /* against the reference, -200 not known */
    float peak_db;
} RataSatSlot;

typedef enum RataSatNote { RATA_SAT_NOTE_NONE = 0, RATA_SAT_NOTE_HELD } RataSatNote;
typedef enum RataSatRef { RATA_SAT_REF_NONE = 0, RATA_SAT_REF_SEARCH, RATA_SAT_REF_LEARN, RATA_SAT_REF_OK, RATA_SAT_REF_OTHER /* another sound */ } RataSatRef;

typedef struct RataSatView {
    /* last 3 s */
    float    clip_rate;         /* clipped tops a second */
    float    clip_db;           /* where they are cut */
    float    clip_ms;           /* the longest */
    float    sample_db, true_db;/* highest sample and true peak */
    float    over_rate;         /* overs a second */
    float    click_rate, gap_rate;
    float    travel_db, travel_hz;
    float    dc_db;
    /* held note */
    RataSatNote note;
    float    f0;
    float    alias_db;          /* -200: none found */
    float    alias_hz;          /* the strongest folded partial */
    /* reference */
    RataSatRef ref;
    float    delay_ms;
    float    dist_db;           /* all of it, against the sound */
    float    dist_hz;           /* where most of it is */
    float    onset_db;          /* level of the reference where it starts to grow, -200 not found */
    float    out_db[RATA_SAT_COLS], add_db[RATA_SAT_COLS];
    float    by_level[RATA_SAT_LEVELS];     /* dB, -200 no sound that loud yet */
    /* history, the newest slot at (head - 1) */
    const RataSatSlot* slot;
    uint32_t head;
} RataSatView;

typedef struct RataSat RataSat;

RataSat* rata_sat_create(uint32_t sample_rate);
void     rata_sat_destroy(RataSat* s);
void     rata_sat_reset(RataSat* s);
/* lr: stereo; ref: stereo of the same frames, or NULL */
void     rata_sat_push(RataSat* s, const RataSatParams* p, const float* lr, const float* ref, uint32_t frames);
void     rata_sat_view(const RataSat* s, RataSatView* out);
/* Centre of a column, in Hz */
float    rata_sat_col_hz(int c);

#endif
