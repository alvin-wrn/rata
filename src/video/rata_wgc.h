#ifndef RATA_WGC_H
#define RATA_WGC_H

/* Pictures of a window, whether it is covered or not, or of a monitor, through Windows.Graphics.Capture (Windows 10
 * 1903 and later): the desktop compositor hands over every picture as a texture with the time it was
 * composed at. The WinRT interfaces are declared by hand and their functions loaded at run time.
 *
 * Opening and closing happen on a thread of the capture itself; the caller only ever takes
 * pictures that are already there. One thread at a time per RataWgc. */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct RataWgc RataWgc;

typedef struct RataWgcPic {
    void*    tex;         /* ID3D11Texture2D (BGRA, or half floats) of the capture's device, valid until the next take or the close */
    int      w, h;        /* size of the picture, at the top left of the texture */
    int64_t  qpc;         /* when it was on screen */
    uint32_t seq;         /* 1, 2, ...: which picture it is */
    bool     whole;       /* anything may differ from the picture taken before, else only what is inside */
    RECT     dirty[8];    /* these (n_dirty of them) */
    int      n_dirty;
} RataWgcPic;

/* False where the system has no capture of this kind, or it cannot do as asked (cursor: the pointer is part of the
   picture; leaving it out needs Windows 10 2004) */
bool rata_wgc_supported(bool cursor);
/* False where the system draws a yellow border around what is captured (before Windows 11) */
bool rata_wgc_borderless(void);

/* hw or, when that is NULL, monitor hm. dev: ID3D11Device the pictures are for; it must allow use from several threads (rata_gpu_device).
   NULL: a device of its own, for rata_wgc_read. hdr: RGBA half floats, linear light, 1 = 80 nits (not for rata_wgc_read). fps: pictures a second worth having. NULL when out of memory */
RataWgc* rata_wgc_open(HWND hw, HMONITOR hm, void* dev, bool cursor, bool hdr, uint32_t fps);
void     rata_wgc_close(RataWgc* w);
bool     rata_wgc_failed(RataWgc* w);      /* could not be opened, or stopped working */

/* The picture that was on screen at `want` (QPC time); up to 3/4 step off when that gives every picture of a window which
   draws as often as this is called. step: distance to the next time that will be asked for, so
   pictures nobody will ask for are let go at once. want 0: the newest. False while there is none */
bool rata_wgc_take(RataWgc* w, int64_t want, int64_t step, RataWgcPic* out);

/* Copies the picture taken last into px (w x h BGRA, rows packed). Only for captures with a device of their own */
bool rata_wgc_read(RataWgc* w, uint8_t* px);

/* Pictures that have arrived so far, taken or not */
uint32_t rata_wgc_count(RataWgc* w);

#endif
