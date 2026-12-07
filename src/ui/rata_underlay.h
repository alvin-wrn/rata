#ifndef RATA_UNDERLAY_H
#define RATA_UNDERLAY_H

/* Live spectrum of the sound reaching a node, drawn faintly behind its EQ curves. UI thread only. */

#include <stdbool.h>

struct RataAudioEngine;

#define RATA_UNDERLAY_MAX 640   /* columns */

/* Level (dB, 0 = full-scale sine, louder channel pair summed as power) around each of the n rising
   frequencies hz[], with a slow fall. Points the engine's tap at the node, so the caller must keep
   others from moving it while this is on screen. False while there is nothing to show yet. */
bool rata_underlay_spectrum(struct RataAudioEngine* audio, int node, const float* hz, float* db, int n);

#endif