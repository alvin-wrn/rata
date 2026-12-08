#ifndef RATA_SIMPLIFY_H
#define RATA_SIMPLIFY_H

/* Fewer processors that sound (or look) the same. A chain of processors is run on sounds made to show
   everything it does: noise and notes from silence to over full scale, hits, a voice, both sides apart
   (for video, on a picture with every color, edges and texture). Then shorter chains are proposed: one
   without a processor, with two made one, with a level moved into another processor... and run on the
   same. Only those nobody could tell from the first one are taken, so a proposal may be wrong without
   harm. The result is always compared with the original chain, never with the step before. */

#include "common/rata_types.h"

typedef struct RataSimplifyStep {
    RataNode nd;          /* its settings; kind says whether the chain is of sound or of pictures */
    int      from;        /* which node of the map it is (the result keeps it) */
    bool     side;        /* something is wired to its Sidechain */
} RataSimplifyStep;

typedef struct RataSimplifyChain {
    int               n, was;        /* processors now, and before */
    RataSimplifyStep* step;
    float             diff;          /* what is left of difference: dB, or of color (under 1 is not seen side by side) */
} RataSimplifyChain;

typedef struct RataSimplifyResult {
    int                n;
    RataSimplifyChain* chain;
    int                runs;
    float              ms;
} RataSimplifyResult;

typedef struct RataSimplify RataSimplify;

/* Takes the chains (and their steps, all from malloc). NULL: no memory, and they are freed */
RataSimplify* rata_simplify_start(RataSimplifyChain* chain, int n, uint32_t sr);
const RataSimplifyResult* rata_simplify_result(const RataSimplify* s);   /* NULL: still at it */
void          rata_simplify_free(RataSimplify* s);                       /* stops it too */

/* ---- Between rata_simplify.c (the search, and sound) and rata_simplify_v.c (pictures) ---- */

#define RATA_SIMPLIFY_GRID 200    /* places a curve is fitted at, even from one end to the other */
#define RATA_SIMPLIFY_MAX 64       /* processors in a chain that are looked at together */

typedef struct RataSimCand {
    int               n, first;    /* steps before first are those of the chain it comes from */
    RataSimplifyStep* s;
    bool              soft;        /* pictures: resampled once less, so the finest detail may be sharper */
    bool              ok;
    float             cost, diff;
} RataSimCand;

/* Draws c (which has its two ends and its range) through want, with as few points as it takes to miss it
   by less than tol; returns the most it misses */
float rata_simplify_fit(const float* want, RataEqCurve* c, float tol, float lo, float hi);
/* Two of a kind with the settings of both. Where both moved the same one: way 0 they add up, 1 the second
   one stays (false when none was) */
bool  rata_simplify_same(const RataSimplifyStep* a, const RataSimplifyStep* b, int way, RataSimplifyStep* o);

typedef struct RataSimVideo RataSimVideo;
RataSimVideo* rata_simv_open(const RataSimplifyStep* s, int n);          /* the original: what everything is compared with */
void      rata_simv_close(RataSimVideo* v);
void      rata_simv_judge(const RataSimVideo* v, RataSimCand* c);        /* fills ok, cost and diff; any thread */
void      rata_simv_thread_end(void);
/* One step that may do what a and b do, way = 0, 1, 2...; -1 there are no more, 0 not this one, 1 here it is */
int       rata_simv_merge(const RataSimplifyStep* a, const RataSimplifyStep* b, int way, RataSimplifyStep* o, bool* soft);
bool      rata_simv_idle(const RataSimplifyStep* s);                     /* off, or every control neutral */
bool      rata_simv_fixed(const RataSimplifyStep* s);

#endif
