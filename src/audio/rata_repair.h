#ifndef RATA_REPAIR_H
#define RATA_REPAIR_H

/* Diagnosis analyzer, second half: how the sound is as a whole (level, how even it is, balance of lows,
   mids and highs, noise in the pauses, hum, channels) and the chain of RATA's own processors that brings
   it where it should be. The settings are found by least squares (Levenberg-Marquardt) running the real
   processors on the sound just heard, so what is promised is what will come out. */

#include "../common/rata_types.h"

#define RATA_HEARD_BANDS 31         /* third octaves, 20 Hz .. 20 kHz */
#define RATA_HEARD_S     20.0f      /* seconds remembered */

enum { RATA_CONTENT_AUTO = 0, RATA_CONTENT_VOICE, RATA_CONTENT_MUSIC };

typedef struct RataFeat {
    float seconds;                  /* heard, at most RATA_HEARD_S */
    float active_s;                 /* of them with sound */
    bool  voice;                    /* what it is taken for */
    float lufs;                     /* gated, -200 nothing */
    float spread;                   /* loudest to softest passages, LU (windows of 1 s) */
    float peak_db;                  /* sample peak */
    float spec[RATA_HEARD_BANDS];   /* while it sounds, dB */
    float dev[RATA_HEARD_BANDS];    /* against what is usual for this kind of sound, dB */
    int   low;                      /* lowest band with sound of its own: under it there is nothing to bring up */
    float tone[3];                  /* lows, mids, highs: the same, mean */
    bool  has_pauses;
    float noise_db;                 /* loudness of the pauses, LUFS; -200 silent */
    float ess_db;                   /* the loud S against the voice */
    float hum_hz, hum_db;           /* 0: none */
    float side_db;                  /* left over right, dB */
    float corr;                     /* left and right, -1 .. 1 */
    int   one_side;                 /* 0 both, 1 only left, 2 only right */
    float dc_db;
} RataFeat;

/* What is wanted */
typedef struct RataGoal {
    int   content;                  /* RATA_CONTENT_ */
    float lufs;                     /* loudness to reach */
    float ceiling_db;               /* true peak */
    float speaker_hz;               /* lowest note of the speaker; used when low_cut */
    bool  low_cut;                  /* the lows push the cone too far */
    float strength;                 /* 0..1: how much of the way */
} RataGoal;

/* ---- The ear: hears everything, remembers the last RATA_HEARD_S ---- */
typedef struct RataHeard RataHeard;
RataHeard* rata_heard_create(uint32_t sr);
void       rata_heard_destroy(RataHeard* h);
void       rata_heard_reset(RataHeard* h);
void       rata_heard_push(RataHeard* h, const float* lr, uint32_t frames);
void       rata_heard_feat(const RataHeard* h, int content, RataFeat* out);
/* The last seconds of sound, newly allocated (free it); NULL when there is none */
float*     rata_heard_copy(const RataHeard* h, float seconds, uint32_t* frames);

/* Off by how much, 0 inside what is usual (dB, with sign) */
float rata_feat_tone_off(const RataFeat* f, int third);       /* 0 lows, 1 mids, 2 highs */
float rata_feat_spread_goal(bool voice);
float rata_feat_snr_goal(bool voice);

/* ---- The repair, in its own thread ---- */
#define RATA_REPAIR_STEPS 6
typedef struct RataRepairStep {
    int            type;            /* RATA_APROC_ */
    RataFxSettings fx;
    char           why[96];
} RataRepairStep;

typedef struct RataRepairResult {
    int            n;               /* steps; 0: nothing to repair */
    RataRepairStep step[RATA_REPAIR_STEPS];
    RataFeat       before, after;
    float          peak_after;      /* true peak, dB */
    float          ms;              /* it took */
    int            runs;            /* of the chain */
} RataRepairResult;

typedef struct RataRepair RataRepair;
/* Takes lr (stereo, from malloc) over */
RataRepair* rata_repair_start(float* lr, uint32_t frames, uint32_t sr, const RataGoal* goal);
float       rata_repair_progress(const RataRepair* r);                  /* 0..1 */
const RataRepairResult* rata_repair_result(const RataRepair* r);        /* NULL until it is done */
void        rata_repair_free(RataRepair* r);                            /* stops it first */

#endif
