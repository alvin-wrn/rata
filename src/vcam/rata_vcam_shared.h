#ifndef RATA_VCAM_SHARED_H
#define RATA_VCAM_SHARED_H

/* Frame exchange between RATA (writer, user session) and the RATA Camera media source
   (reader, loaded by the Windows Camera Frame Server service in session 0).

   RATA creates the section "Local\RataCamFrames_<cam>" (= "Session\<id>\RataCamFrames_<cam>") with a
   DACL that lets LocalService and SYSTEM read it; the media source opens it through the
   "Session\<id>\" prefix. Frames are NV12, tightly packed (stride = width), in a ring of
   RATA_VCAM_SLOTS slots. Each slot carries its own sequence number: 0 while it is being
   written, the frame number once complete, so a reader can tell a torn copy. */

#include <stdint.h>

/* One camera per Stream node, told apart by its id (1..65535): section "RataCamFrames_<id>",
   CLSID {1E7A4D04-<id as 4 hex digits>-4DFE-BBAD-E7368C0FD594}. */
#define RATA_VCAM_SECTION_FMT L"RataCamFrames_%u"
#define RATA_VCAM_MAGIC       0x4D414352u   /* 'RCAM' */
#define RATA_VCAM_VERSION     1u
#define RATA_VCAM_SLOTS       3
#define RATA_VCAM_HEADER_SIZE 4096u
#define RATA_VCAM_MAX_W       3840u
#define RATA_VCAM_MAX_H       2160u

/* CLSID family of the media source (RataCam64.dll); Data2 carries the camera id */
#define RATA_VCAM_CLSID_FMT   L"{1E7A4D04-%04X-4DFE-BBAD-E7368C0FD594}"
#define RATA_VCAM_CLSID_D1    0x1E7A4D04u
#define RATA_VCAM_CLSID_D3    0x4DFEu
#define RATA_VCAM_CLSID_D4    { 0xBB, 0xAD, 0xE7, 0x36, 0x8C, 0x0F, 0xD5, 0x94 }
/* Single-camera CLSID of the first builds (registered by DllRegisterServer); removed on
   the next registration */
#define RATA_VCAM_LEGACY_CLSID_STR L"{1E7A4D04-E128-4DFE-BBAD-E7368C0FD594}"
#ifndef RATA_VCAM_MAX_ID
#define RATA_VCAM_MAX_ID      0xFFFFu
#endif

typedef struct RataVcamHeader {
    uint32_t          magic;
    uint32_t          version;
    uint32_t          width;
    uint32_t          height;
    uint32_t          fps_num;
    uint32_t          fps_den;
    uint32_t          frame_bytes;    /* width * height * 3 / 2 */
    uint32_t          slot_stride;    /* bytes between slots, 4 KiB aligned */
    uint32_t          writer_pid;
    uint32_t          reserved0;
    volatile int64_t  seq;            /* number of the newest complete frame (0 = none yet) */
    volatile int32_t  latest;         /* slot holding frame `seq` */
    volatile int32_t  active;         /* 1 while RATA is live, 0 once it stopped */
    volatile int64_t  writer_tick;    /* GetTickCount64() of the last frame written */
    volatile int64_t  slot_seq[RATA_VCAM_SLOTS];
    /* Written by the media source (diagnostics shown by RATA) */
    volatile int32_t  streaming;      /* 1 while the camera stream runs (an app is reading) */
    volatile int32_t  src_pid;        /* process hosting the source (Frame Server) */
    volatile int64_t  src_requests;   /* samples requested by the pipeline */
    volatile int64_t  src_delivered;  /* samples delivered */
    volatile int64_t  src_repeats;    /* delivered without a new frame from RATA */
    volatile int32_t  src_last_hr;    /* last failure inside the source, 0 if none */
    volatile int32_t  reserved1;
} RataVcamHeader;

#endif
