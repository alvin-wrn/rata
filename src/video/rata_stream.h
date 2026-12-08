#ifndef RATA_STREAM_H
#define RATA_STREAM_H

/* Stream export nodes: Go Live sends the Video Encoder (and Audio Encoder) wired into the
   node to the RATA virtual camera, which any camera app (Meet, Teams, Zoom, Discord, OBS,
   the browser) can pick, and/or to an RTMP / RTMPS server (Twitch, YouTube, Facebook,
   custom). Everything runs while the node is live; settings are locked meanwhile. */

#include "common/rata_types.h"
#include <windows.h>
#include <stdbool.h>
#include <stdint.h>

typedef enum RataStreamLinkState {
    RATA_LINK_OFF = 0,
    RATA_LINK_STARTING,      /* Camera registering / server connecting */
    RATA_LINK_ON,            /* Camera available / server receiving */
    RATA_LINK_RETRYING,      /* Server connection lost, reconnecting */
    RATA_LINK_ERROR
} RataStreamLinkState;

typedef struct RataStreamStatus {
    bool                live;
    bool                has_error;
    uint64_t            elapsed_ms;
    RataStreamLinkState vcam;
    uint32_t            vcam_clients;    /* 1 while apps read the camera (the Frame Server shares one stream) */
    uint64_t            vcam_frames;     /* Frames published to the camera */
    uint64_t            vcam_sent;       /* Frames the camera delivered to apps */
    RataStreamLinkState rtmp;
    uint32_t            rtmp_kbps;       /* Measured send rate */
    uint32_t            rtmp_dropped;    /* Video frames dropped because the link was slow */
    uint32_t            enc_dropped;     /* ... because the encoder was late */
    uint32_t            rtmp_video_kbps; /* Video bitrate in use (lower than the set one while the link is slow) */
    uint32_t            rtmp_set_kbps;
    char                enc_text[160];   /* Encoder in use and the settings it applied */
    bool                closing;         /* Stopped, the camera or the server still being let go */
    char                status_text[160];
} RataStreamStatus;

/* Whether this Windows build can host the virtual camera, and why not ("" when it can) */
bool rata_stream_vcam_supported(char* why, size_t why_cap);

/* Each Stream node has its own virtual camera, registered in Windows when the node is
   created (one UAC prompt, like an ASIO bus) and unregistered when it is deleted or from
   its context menu. The camera is named after the node ("RATA <node name>"). */

/* Reads every Stream node's camera registration (str_cam_reg) from the registry */
void rata_stream_sync_cameras(RataAppState* st);

/* Registers or unregisters the cameras of the given Stream nodes with one UAC prompt at
   most, then refreshes str_cam_reg. True when all ended in the wanted state. */
bool rata_stream_cam_register(HWND owner, RataAppState* st, const int* nodes, int n, bool unregister);

/* Name the camera of a Stream node shows in apps (without " (Windows Virtual Camera)") */
void rata_stream_cam_name(const RataNode* nd, wchar_t* out, size_t cap);

/* Checks the node can go live: a Video Encoder wired in, at least one destination on, and a
   valid server and key for RTMP. On failure writes a short reason to msg. */
bool rata_stream_check(const RataAppState* st, int node, char* msg, size_t msg_cap);

/* Video bit rate sent to a server: the Video Encoder's own setting, or for Auto one
   picked from the size and frame rate within what the service ingests */
uint32_t rata_stream_video_kbps(const RataNode* stream, const RataNode* venc, uint32_t w, uint32_t h, uint32_t fps);

/* A key written into a custom server URL (rtmp://host/app/key) moves to `key` when that is
   empty: the key is stored encrypted and left out of presets, the URL is not */
bool rata_stream_split_url_key(char* url, char* key, size_t key_cap);

/* Neither waits: the camera and the server start (and end) on their own threads; the status
   tells how far they are and what failed */
bool rata_stream_start(int node, const RataAppState* st, char* msg, size_t msg_cap);
void rata_stream_stop(int node);
bool rata_stream_is_live(int node);
/* Like rata_export_far */
void rata_stream_far(int node, const RataStreamStatus* s);
/* The key it starts with when the node only has RATA_SHARE_KEY_MASK (the host keeps them); NULL: none */
void rata_stream_key(int node, const char* key);
bool rata_stream_any_active(void);
void rata_stream_get_status(int node, RataStreamStatus* out);
/* Graph or settings changed while live: the running Video Encoder re-reads its views */
void rata_stream_update_live(const RataAppState* st);
/* Stops every stream and waits for it, 10 s at most; may be called again, and from
   WM_ENDSESSION */
void rata_stream_shutdown_all(void);

#endif
