#ifndef RATA_RTMP_H
#define RATA_RTMP_H

/* RTMP / RTMPS publisher: connects to an ingest server (Twitch, YouTube, Facebook or any
   rtmp[s]://host[:port]/app[/key] URL), publishes a live stream and sends FLV-style H.264
   video and AAC audio messages. Blocking calls, one thread per connection. */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct RataRtmpUrl {
    bool     tls;
    char     host[256];
    uint16_t port;
    char     app[256];        /* "app", "live2", "live/instance"... */
    char     key[512];        /* play path: the stream key */
    char     tc_url[640];     /* rtmp[s]://host[:port]/app */
} RataRtmpUrl;

/* Splits a server URL. With a `key` the whole path is the application; without one the
   application is the first part of the path and the rest is the key.
   False with a reason when the URL is not usable. */
bool rata_rtmp_parse_url(const char* url, const char* key, RataRtmpUrl* out, char* err, size_t err_cap);

typedef struct RataRtmpMeta {
    uint32_t width, height;
    double   fps;
    uint32_t video_kbps;
    bool     has_audio;
    uint32_t audio_rate;      /* Hz */
    uint32_t audio_channels;
    uint32_t audio_kbps;
} RataRtmpMeta;

typedef struct RataRtmp RataRtmp;

/* Connects, handshakes and publishes; returns once the server answered
   NetStream.Publish.Start. NULL with a reason (server's own text when it gives one).
   Setting *abort (may be NULL) ends any wait of this connection within ~100 ms. */
RataRtmp* rata_rtmp_connect(const RataRtmpUrl* url, int timeout_ms, volatile long* abort, char* err, size_t err_cap);

bool rata_rtmp_send_metadata(RataRtmp* r, const RataRtmpMeta* m);

/* Video: `seq_header` sends an AVCDecoderConfigurationRecord, otherwise `data` holds
   length-prefixed (4-byte) NAL units of one frame. Times in ms; cts = pts - dts. */
bool rata_rtmp_send_video(RataRtmp* r, uint32_t dts_ms, int32_t cts_ms, bool keyframe, bool seq_header,
                          const uint8_t* data, size_t len);

/* Audio: `seq_header` sends the AudioSpecificConfig, otherwise one raw AAC frame */
bool rata_rtmp_send_audio(RataRtmp* r, uint32_t ts_ms, bool seq_header, const uint8_t* data, size_t len);

/* Reads what the server sent (pings, acknowledgements, status) without waiting. False once
   the connection is gone or the server stopped the stream; `err` gets the reason. */
bool rata_rtmp_poll(RataRtmp* r, char* err, size_t err_cap);

uint64_t rata_rtmp_bytes_sent(const RataRtmp* r);

/* Total rate about to be sent: keeps at most half a second of it waiting in Windows */
void rata_rtmp_set_rate(RataRtmp* r, uint32_t kbps);

/* Unpublishes (FCUnpublish, deleteStream) and closes */
void rata_rtmp_close(RataRtmp* r);

#endif
