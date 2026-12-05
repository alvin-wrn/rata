#ifndef RATA_VCAM_H
#define RATA_VCAM_H

/* RATA side of the virtual camera: publishes NV12 frames in the shared section and keeps a
   session virtual camera ("RATA Camera") registered with Windows while it is open. */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

typedef struct RataVcam RataVcam;

typedef struct RataVcamStats {
    bool     camera_on;      /* Windows accepted and started the virtual camera */
    bool     streaming;      /* an app is reading the camera right now */
    int64_t  frames_written;
    int64_t  requests;       /* samples requested by the Frame Server */
    int64_t  delivered;      /* samples the source delivered */
    int64_t  repeats;        /* delivered without a new frame (RATA was late) */
    int32_t  source_hr;      /* last failure reported by the source, 0 if none */
} RataVcamStats;

/* Whether this Windows build has the virtual camera API (Windows 11) */
bool rata_vcam_api_available(void);

/* Whether the RATA Camera source DLL is registered (HKLM). `path` gets the registered DLL
   path, if any. */
bool rata_vcam_source_registered(wchar_t* path, size_t path_cap);

/* Path of the source DLL next to rata.exe */
void rata_vcam_dll_path(wchar_t* path, size_t path_cap);

/* Registers (or unregisters) the source DLL with regsvr32 through a UAC prompt and waits
   for it. Returns false if the prompt was declined or registration failed. */
bool rata_vcam_install(HWND owner, bool uninstall);

/* Creates the shared section for w x h NV12 frames (w, h even) and, if `with_camera`,
   registers and starts the session virtual camera. Must be called on a thread with COM
   (MTA) and Media Foundation started. On failure returns NULL and a reason in `err`. */
RataVcam* rata_vcam_open(uint32_t w, uint32_t h, uint32_t fps_num, uint32_t fps_den, bool with_camera,
                         char* err, size_t err_cap);

/* Publishes one frame: NV12 with a luma pitch of `pitch` bytes (rows of the chroma plane
   follow the luma plane at height * pitch). Lock-free, never blocks. */
void rata_vcam_push(RataVcam* v, const uint8_t* nv12, uint32_t pitch);

void rata_vcam_get_stats(RataVcam* v, RataVcamStats* out);

/* Removes the camera from Windows and frees the section */
void rata_vcam_close(RataVcam* v);

#endif
