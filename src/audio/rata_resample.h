#ifndef RATA_RESAMPLE_H
#define RATA_RESAMPLE_H

/* Sample-rate conversion of stereo streams with a ratio that may move while it runs, and the
   loop that steers that ratio so two clocks stay together. Used by every WASAPI stream of the
   engine and by the ASIO driver.

   The converter is a windowed sinc (Kaiser) read from a table of 512 phases with linear
   interpolation between them: flat to 20 kHz, about 100 dB of rejection, 32 frames of delay
   (of the lower rate). Tables are shared by the streams that need the same one. */

#include <stdbool.h>
#include <stdint.h>

typedef struct RataRs RataRs;

/* Allocates and builds tables: never call it (nor destroy) from an audio thread.
   max_in: the most input frames fed between two runs. */
RataRs*  rata_rs_create(double in_sr, double out_sr, uint32_t max_in);
void     rata_rs_destroy(RataRs* r);

/* The rest allocates nothing. step: input frames per output frame. */
void     rata_rs_reset(RataRs* r);
uint32_t rata_rs_need(const RataRs* r, uint32_t out_frames, double step);  /* input still missing for out_frames */
uint32_t rata_rs_room(const RataRs* r);                                    /* input frames feed accepts now */
void     rata_rs_feed(RataRs* r, const float* in_lr, uint32_t frames);     /* in_lr NULL: silence */
uint32_t rata_rs_run(RataRs* r, float* out_lr, uint32_t max_out, double step); /* what the input allows */
double   rata_rs_delay(const RataRs* r);                                   /* input frames */

/* Clock follower. Windows says when each frame was at the converter: what that position gains on
   the nominal rate, second by second, is the device's clock. Seconds in which it jumped (Windows
   was late, the device stopped for a moment) do not agree with the others and do not count. The
   level of the buffer, which jumps by a whole period whenever Windows likes, only adds a
   correction too small to be heard until it is back where it has to be. Without those times the
   correction alone keeps the two clocks together. */
#define RATA_DRIFT_N 60                 /* seconds remembered */
typedef struct RataDrift {
    double  sr;                         /* nominal rate of the buffer */
    bool    any, have;                  /* a first point, the average of the second before */
    int64_t idx0;                       /* the first point */
    double  t0, last_t;
    double  sum, prev;                  /* frames gained on sr: of this second, average of the last */
    int     cnt, sec;
    double  gain[RATA_DRIFT_N];         /* frames gained from each second to the next */
    int     n, at;
    double  rate;                       /* ratio minus 1 */
    double  level;                      /* averaged */
    bool    level_on;
} RataDrift;

void   rata_drift_init(RataDrift* d, double sr);
void   rata_drift_restart(RataDrift* d);   /* after a gap: the level starts over, the rate is kept */
/* Frame idx (counted from any start) was at the converter at second t */
void   rata_drift_point(RataDrift* d, int64_t idx, double t);
/* level: frames in the buffer; target: the average wanted; slack: how far from it does not matter;
   dt: seconds since the last call. Returns the correction: over 0 empties the buffer. */
double rata_drift_level(RataDrift* d, double level, double target, double slack, double dt);
/* Real rate of the device over its nominal one */
static inline double rata_drift_rate(const RataDrift* d) { return 1.0 + d->rate; }

#endif
