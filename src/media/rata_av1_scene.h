/* Pictures and movements, for the encoders that work in real time */
#ifndef RATA_AV1_SCENE_H
#define RATA_AV1_SCENE_H

#include <stdint.h>

enum { PAD = 160 };                                /* around a reference; half for colour */

typedef struct Mv { int16_t y, x; } Mv;            /* eighths of a pixel, always even */
typedef struct Pl { uint16_t* base; uint16_t* p; int stride, w, h; } Pl; /* w, h: the real ones */
typedef struct Pic { Pl pl[3]; } Pic;

#endif
