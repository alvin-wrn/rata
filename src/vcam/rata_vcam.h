#ifndef RATA_VCAM_H
#define RATA_VCAM_H

/* RATA side of the virtual cameras: one per Stream node, told apart by a camera id
   (1..65535). Registering a camera writes its CLSID (pointing to RataCam64.dll) in HKLM,
   once, like an ASIO bus; going live publishes NV12 frames in the camera's shared section
   and keeps a session virtual camera registered with Windows while it is open. */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

#ifndef RATA_VCAM_MAX_ID
#define RATA_VCAM_MAX_ID 0xFFFFu   /* camera ids are 1..65535 */
#endif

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

typedef enum RataVcamReg {
    RATA_VCAM_UNREGISTERED = 0,
    RATA_VCAM_REGISTERED,        /* points to the RataCam64.dll next to this rata.exe */
    RATA_VCAM_REG_ELSEWHERE      /* points to another (moved or missing) RataCam64.dll */
} RataVcamReg;

/* Path of the source DLL next to rata.exe */
void rata_vcam_dll_path(wchar_t* path, size_t path_cap);

void        rata_vcam_format_clsid(uint32_t cam_id, wchar_t* out, size_t cap);
RataVcamReg rata_vcam_reg_state(uint32_t cam_id);

/* Writes / deletes the HKLM keys of the given cameras (needs administrator rights: used by
   the elevated "rata.exe --reg-cam / --unreg-cam id..." run). Registering also removes the
   single-camera key of the first builds. */
bool rata_vcam_reg_direct(const uint32_t* ids, int n);
bool rata_vcam_unreg_direct(const uint32_t* ids, int n);

/* Registers or unregisters the given cameras, with one UAC prompt for all of them when the
   process is not elevated. True when every camera ended in the wanted state. */
bool rata_vcam_register(HWND owner, const uint32_t* ids, int n, bool unregister);

/* Creates camera `cam_id`'s shared section for w x h NV12 frames (w, h even) and, if
   `with_camera`, adds and starts the session virtual camera named `name`. Must be called
   on a thread with COM (MTA) and Media Foundation started. On failure returns NULL and a
   reason in `err`. */
RataVcam* rata_vcam_open(uint32_t cam_id, const wchar_t* name, uint32_t w, uint32_t h, uint32_t fps_num,
                         uint32_t fps_den, bool with_camera, char* err, size_t err_cap);

/* Publishes one frame: NV12 with a luma pitch of `pitch` bytes (rows of the chroma plane
   follow the luma plane at height * pitch). Lock-free, never blocks. */
void rata_vcam_push(RataVcam* v, const uint8_t* nv12, uint32_t pitch);

void rata_vcam_get_stats(RataVcam* v, RataVcamStats* out);

/* Removes the camera from Windows and frees the section */
void rata_vcam_close(RataVcam* v);

#endif
