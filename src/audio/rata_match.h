#ifndef RATA_MATCH_H
#define RATA_MATCH_H

/* Match analyzer: which of RATA's processors, with which settings, make one sound (the base) have the
   tone of another (the target). Neither the notes nor the words have to be the same: both are described
   by what does not depend on them (balance, how every range of frequencies moves in time, how tonal it
   is, how wide, what echoes it has) and every candidate chain is run on the base and described the same
   way. A processor that the target does not ask for is not added. */

#include "rata_repair.h"

#define RATA_MATCH_SECONDS 14.0f        /* of each sound are enough */
#define RATA_MATCH_MIN_S   4.0f

enum { RATA_MATCH_TONE = 0, RATA_MATCH_DRIVE, RATA_MATCH_MOVE, RATA_MATCH_SPACE, RATA_MATCH_ASPECTS };

/* What may be changed */
enum { RATA_MATCH_DO_EQ = 1u, RATA_MATCH_DO_DRIVE = 2u, RATA_MATCH_DO_DYN = 4u, RATA_MATCH_DO_SPACE = 8u, RATA_MATCH_DO_LEVEL = 16u, RATA_MATCH_DO_ALL = 31u };

typedef struct RataMatchResult {
    bool           ok;
    int            n;                               /* steps; 0: they are already alike */
    RataRepairStep step[RATA_REPAIR_STEPS];
    float          before[RATA_MATCH_ASPECTS];      /* how alike, 0..100 */
    float          after[RATA_MATCH_ASPECTS];
    float          base[RATA_HEARD_BANDS];          /* balance, dB, same mean */
    float          target[RATA_HEARD_BANDS];
    float          out[RATA_HEARD_BANDS];
    int            lo, hi;                          /* bands that count */
    char           note[200];                       /* what stays different and why; empty: nothing */
    float          ms;
    int            runs;
} RataMatchResult;

typedef struct RataMatch RataMatch;
/* Takes base and target (stereo, from malloc) over */
RataMatch* rata_match_start(float* base, uint32_t nb, float* target, uint32_t nt, uint32_t sr, unsigned parts);
float      rata_match_progress(const RataMatch* m);                 /* 0..1 */
const RataMatchResult* rata_match_result(const RataMatch* m);       /* NULL until it is done */
void       rata_match_free(RataMatch* m);                           /* stops it first */

#endif