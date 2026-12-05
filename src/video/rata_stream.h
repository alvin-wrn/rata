#ifndef RATA_STREAM_H
#define RATA_STREAM_H

/* Stream export nodes: Go Live sends the Video Encoder (and Audio Encoder) wired into the
   node to the RATA virtual camera, which any camera app (Meet, Teams, Zoom, Discord, OBS,
   the browser) can pick, and/or to an RTMP / RTMPS server (Twitch, YouTube, Facebook,
   custom). Everything runs while the node is live; settings are locked meanwhile. */

#include "common/rata_types.h"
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
    uint32_t            vcam_clients;    /* Apps reading the camera right now */
    RataStreamLinkState rtmp;
    uint32_t            rtmp_kbps;       /* Measured send rate */
    uint32_t            rtmp_dropped;    /* Video frames dropped because the link was slow */
    char                status_text[160];
} RataStreamStatus;

/* Whether this Windows build can host the virtual camera, and why not ("" when it can) */
bool rata_stream_vcam_supported(char* why, size_t why_cap);

/* Checks the node can go live: a Video Encoder wired in, at least one destination on, and a
   valid server and key for RTMP. On failure writes a short reason to msg. */
bool rata_stream_check(const RataAppState* st, int node, char* msg, size_t msg_cap);

bool rata_stream_start(int node, const RataAppState* st, char* msg, size_t msg_cap);
void rata_stream_stop(int node);
bool rata_stream_is_live(int node);
void rata_stream_get_status(int node, RataStreamStatus* out);
void rata_stream_shutdown_all(void);

#endif
