#define COBJMACROS
#include "net/rata_share.h"
#include "video/rata_stream.h"
#include "video/rata_screen.h"
#include "vcam/rata_vcam.h"
#include "video/rata_export.h"
#include "stream/rata_rtmp.h"
#include "stream/rata_avenc.h"
#include "stream/rata_videnc.h"
#include "common/rata_graph.h"
#include "common/rata_node.h"

#include <windows.h>
#include <mfapi.h>
#include <mfobjects.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* Server sending: the Video Encoder's thread puts its frames in a small queue; the RTMP
   thread encodes them (H.264), takes the audio of every Audio Encoder wired in from a live
   feed (AAC) and sends both. When the link or the encoder is slower than the stream the queue
   fills and new frames are dropped (counted apart) instead of piling up delay; before that the
   bitrate is lowered to what the link takes. A lost connection is retried with backoff while
   the stream stays live. */
#define RQ_LEN 4
typedef struct RtmpSide {
    RataRtmpUrl      url;
    int              aenc[RATA_EXPORT_MAX_FILES];    /* Audio Encoders, mixed */
    int              n_aenc;
    uint32_t         a_sr, a_kbps;
    RataVideoEncOpts vo;
    char             engine[RATA_VIDEO_ENGINE_NAME];
    int64_t          key_hns;            /* keyframe interval, 100 ns */
    HANDLE           thread;
    HANDLE           stop;
    HANDLE           wake;
    volatile long    abort;              /* set by teardown: network waits give up at once */
    volatile LONG    connected;          /* frames are queued only while publishing */
    /* video queue (Video Encoder thread -> RTMP thread) */
    SRWLOCK          qlock;
    IMFMediaBuffer*  qbuf[RQ_LEN];
    int64_t          qpts[RQ_LEN];
    int              qhead, qcount;
    volatile LONG    sending;            /* RTMP thread is waiting for the network */
    volatile LONG    drop_net;           /* frames dropped while it was */
    volatile LONG    drop_enc;           /* frames dropped because encoding is late */
    /* RTMP thread only */
    RataAudioFeed*   feed;
    RataRtmp*        rtmp;
    RataVideoEnc*    venc;
    RataAac*         aac;
    bool             sent_vcfg;
    bool             force_key;
    bool             send_fail;
    bool             enc_fail;
    int64_t          base;               /* stream time 0: decoding time of the first keyframe sent */
    int64_t          last_key;           /* pts of the last keyframe asked for or seen */
    /* bitrate following the link */
    bool             dyn;
    uint32_t         cur_kbps, min_kbps;
    double           blocked_ms;         /* time inside sends in this window */
    LONG             win_drops;
    ULONGLONG        win_t0, last_down, last_up, good_since;
    uint32_t         up_wait_ms;
} RtmpSide;

/* One Stream node. The camera is created and removed on its own MTA thread (the virtual
   camera API wants COM + Media Foundation); frames reach it from the Video Encoder's thread
   through rata_vcam_push, which never blocks. Going live and stopping never wait on the UI
   thread: a camera or a server that is slow shows as starting, and what stopped is taken down
   by a closing thread while the node already counts as not live. */
typedef struct StreamSlot {
    volatile LONG    live;
    volatile LONG    ready;              /* on_frame may use the fields below */
    HANDLE           closer;             /* takes down a stopped stream, NULL = nothing to close */
    ULONGLONG        t0_ms;
    int              venc_node;
    uint32_t         w, h, fps_num, fps_den;
    RataVencRun*     venc;
    RataVcam* volatile vcam;
    HANDLE           cam_thread;
    HANDLE           cam_stop;
    uint32_t         cam_id;
    wchar_t          cam_name[80];
    char             cam_err[160];
    bool             want_vcam;
    bool             want_rtmp;
    RtmpSide         rt;
    RataStreamStatus st;
} StreamSlot;
static StreamSlot       g_slots[RATA_MAX_NODES];
static CRITICAL_SECTION g_lock;
static volatile LONG    g_lock_init = 0;

static void lock_init(void) {
    if (InterlockedCompareExchange(&g_lock_init, 1, 0) == 0) {
        InitializeCriticalSection(&g_lock);
        InterlockedExchange(&g_lock_init, 2);
    }
    while (g_lock_init != 2) Sleep(0);
}

/* Forgets the closing thread of a stopped stream once it ended; false while it still runs */
static bool slot_reap(StreamSlot* s, DWORD wait_ms) {
    if (!s->closer) return true;
    if (WaitForSingleObject(s->closer, wait_ms) != WAIT_OBJECT_0) return false;
    CloseHandle(s->closer);
    s->closer = NULL;
    return true;
}

bool rata_stream_vcam_supported(char* why, size_t why_cap) {
    if (why && why_cap) why[0] = '\0';
    if (!rata_vcam_api_available()) {
        if (why && why_cap) snprintf(why, why_cap, "The virtual camera needs Windows 11");
        return false;
    }
    return true;
}

void rata_stream_sync_cameras(RataAppState* st) {
    if (!st) return;
    for (int i = 0; i < rata_top.nodes; ++i) {
        RataNode* nd = &st->nodes[i];
        if (nd->used && nd->kind == RATA_NODE_STREAM && rata_share_mine(nd->owner)) nd->str_cam_reg = (uint8_t)rata_vcam_reg_state(nd->str_cam_id);
    }
}

bool rata_stream_cam_register(HWND owner, RataAppState* st, const int* nodes, int n, bool unregister) {
    if (!st || !nodes) return false;
    uint32_t ids[64];
    int k = 0;
    for (int i = 0; i < n && k < 64; ++i) {
        if (nodes[i] < 0 || nodes[i] >= RATA_MAX_NODES) continue;
        slot_reap(&g_slots[nodes[i]], 15000);     /* a camera just stopped leaves Windows first */
        const RataNode* nd = &st->nodes[nodes[i]];
        if (nd->used && nd->kind == RATA_NODE_STREAM && nd->str_cam_id) ids[k++] = nd->str_cam_id;
    }
    bool ok = rata_vcam_register(owner, ids, k, unregister);
    rata_stream_sync_cameras(st);
    return ok;
}

void rata_stream_cam_name(const RataNode* nd, wchar_t* out, size_t cap) {
    wchar_t nm[64] = L"";
    if (nd) MultiByteToWideChar(CP_UTF8, 0, nd->name, -1, nm, 64);
    if (!nm[0])                            swprintf(out, cap, L"RATA Camera");
    else if (_wcsnicmp(nm, L"RATA", 4) == 0) swprintf(out, cap, L"%ls", nm);
    else                                   swprintf(out, cap, L"RATA %ls", nm);
}

uint32_t rata_stream_video_kbps(const RataNode* stream, const RataNode* venc, uint32_t w, uint32_t h, uint32_t fps) {
    if (venc && venc->scr_bitrate_kbps) return venc->scr_bitrate_kbps;   /* chosen on the encoder */
    /* Auto: about 0.07 bits per pixel, within what each service ingests */
    double k = (double)w * (double)h * (double)(fps ? fps : 30u) * 0.07 / 1000.0;
    uint32_t cap = 8000u;
    if (stream && stream->str_rtmp) {
        if (stream->str_service == RATA_STREAM_TWITCH)   cap = 6000u;
        if (stream->str_service == RATA_STREAM_YOUTUBE)  cap = 9000u;
        if (stream->str_service == RATA_STREAM_FACEBOOK) cap = 6000u;
    }
    uint32_t kbps = (uint32_t)k;
    if (kbps < 800u) kbps = 800u;
    if (kbps > cap)  kbps = cap;
    return kbps;
}

static bool str_starts(const char* s, const char* p) {
    return _strnicmp(s, p, strlen(p)) == 0;
}

bool rata_stream_check(const RataAppState* st, int node, char* msg, size_t msg_cap) {
    if (msg && msg_cap) msg[0] = '\0';
    if (!st || node < 0 || node >= RATA_MAX_NODES) return false;
    const RataNode* nd = &st->nodes[node];
    if (!nd->used || nd->kind != RATA_NODE_STREAM) return false;

    int venc[RATA_EXPORT_MAX_FILES], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, node, venc, &nv, aenc, &na, RATA_EXPORT_MAX_FILES);
    if (nv == 0) {
        snprintf(msg, msg_cap, "Wire a Video Encoder into the left pin");
        return false;
    }
    if (!nd->str_vcam && !nd->str_rtmp) {
        snprintf(msg, msg_cap, "Turn on the virtual camera or a server");
        return false;
    }
    if (nd->str_vcam) {
        char why[96];
        if (!rata_stream_vcam_supported(why, sizeof(why))) {
            snprintf(msg, msg_cap, "%s", why);
            return false;
        }
        if (nd->str_cam_reg != RATA_VCAM_REGISTERED) {
            snprintf(msg, msg_cap, nd->str_cam_reg == RATA_VCAM_REG_ELSEWHERE
                                   ? "RATA moved: right-click the node > Register Camera"
                                   : "Register the camera: right-click the node > Register Camera");
            return false;
        }
    }
    if (nd->str_rtmp) {
        const char* url = (nd->str_service == RATA_STREAM_CUSTOM) ? nd->str_server : rata_stream_service_url(nd->str_service);
        if (!url || !url[0]) {
            snprintf(msg, msg_cap, "Set the server URL");
            return false;
        }
        if (!str_starts(url, "rtmp://") && !str_starts(url, "rtmps://")) {
            snprintf(msg, msg_cap, "The server URL must start with rtmp:// or rtmps://");
            return false;
        }
        if (nd->str_service == RATA_STREAM_CUSTOM) {
            RataRtmpUrl u;
            char why[120];
            if (!rata_rtmp_parse_url(url, nd->str_key, &u, why, sizeof(why))) {
                snprintf(msg, msg_cap, "%s", why);
                return false;
            }
        }
        /* A custom server may carry the key in its URL */
        if (nd->str_service != RATA_STREAM_CUSTOM && !nd->str_key[0]) {
            snprintf(msg, msg_cap, "Set the stream key from %s", rata_stream_service_name(nd->str_service));
            return false;
        }
        if (na == 0 && nd->str_service != RATA_STREAM_CUSTOM) {
            snprintf(msg, msg_cap, "Wire an Audio Encoder: %s needs an audio track", rata_stream_service_name(nd->str_service));
            return false;
        }
    }
    return true;
}

bool rata_stream_split_url_key(char* url, char* key, size_t key_cap) {
    if (!url || !key || key[0]) return false;
    char* p = strstr(url, "://");
    p = p ? strchr(p + 3, '/') : NULL;           /* the application */
    p = p ? strchr(p + 1, '/') : NULL;           /* the key */
    if (!p || !p[1] || strlen(p + 1) >= key_cap) return false;
    if (p[strlen(p) - 1] == '/') return false;   /* rtmp://host/app/instance/: no key in it */
    snprintf(key, key_cap, "%s", p + 1);
    SecureZeroMemory(p, strlen(p));
    return true;
}

/* ---- Virtual camera thread ------------------------------------------------------------ */
static void set_vcam_state(StreamSlot* s, RataStreamLinkState ls) {
    EnterCriticalSection(&g_lock);
    s->st.vcam = ls;
    LeaveCriticalSection(&g_lock);
}

static DWORD WINAPI cam_thread(void* arg) {
    StreamSlot* s = (StreamSlot*)arg;
    HRESULT hc = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hm = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    char err[160] = "";
    RataVcam* v = rata_vcam_open(s->cam_id, s->cam_name, s->w, s->h, s->fps_num, s->fps_den, true, err, sizeof(err));
    if (v) {
        InterlockedExchangePointer((PVOID*)&s->vcam, v);
        set_vcam_state(s, RATA_LINK_ON);
        WaitForSingleObject(s->cam_stop, INFINITE);
        InterlockedExchangePointer((PVOID*)&s->vcam, NULL);    /* no frame is being pushed: the encoder stopped first */
        rata_vcam_close(v);
    } else {
        EnterCriticalSection(&g_lock);
        s->st.vcam = RATA_LINK_ERROR;
        snprintf(s->cam_err, sizeof(s->cam_err), "%s", err[0] ? err : "The virtual camera did not start");
        LeaveCriticalSection(&g_lock);
    }
    if (SUCCEEDED(hm)) MFShutdown();
    if (SUCCEEDED(hc)) CoUninitialize();
    return 0;
}

/* ---- Server (RTMP) side ---------------------------------------------------------------- */
static void set_rtmp_state(StreamSlot* s, RataStreamLinkState ls, const char* text) {
    EnterCriticalSection(&g_lock);
    s->st.rtmp = ls;
    if (text) {
        /* truncated on a UTF-8 character boundary */
        size_t cap = sizeof(s->st.status_text) - 1, n = strlen(text);
        if (n > cap) { n = cap; while (n > 0 && ((unsigned char)text[n] & 0xC0) == 0x80) n--; }
        memcpy(s->st.status_text, text, n);
        s->st.status_text[n] = '\0';
    }
    LeaveCriticalSection(&g_lock);
}

/* Video Encoder thread: queue the frame for the RTMP thread, or drop it when the queue is full */
static void rtmp_enqueue(RtmpSide* r, IMFMediaBuffer* buf, int64_t pts) {
    if (!InterlockedCompareExchange(&r->connected, 0, 0)) return;   /* connecting: nothing to send yet */
    AcquireSRWLockExclusive(&r->qlock);
    bool room = r->qcount < RQ_LEN;
    if (room) {
        int slot = (r->qhead + r->qcount) % RQ_LEN;
        IMFMediaBuffer_AddRef(buf);
        r->qbuf[slot] = buf;
        r->qpts[slot] = pts;
        r->qcount++;
    }
    ReleaseSRWLockExclusive(&r->qlock);
    if (room) SetEvent(r->wake);
    else InterlockedIncrement(InterlockedCompareExchange(&r->sending, 0, 0) ? &r->drop_net : &r->drop_enc);
}

static IMFMediaBuffer* rtmp_dequeue(RtmpSide* r, int64_t* pts) {
    IMFMediaBuffer* b = NULL;
    AcquireSRWLockExclusive(&r->qlock);
    if (r->qcount > 0) {
        b    = r->qbuf[r->qhead];
        *pts = r->qpts[r->qhead];
        r->qhead = (r->qhead + 1) % RQ_LEN;
        r->qcount--;
    }
    ReleaseSRWLockExclusive(&r->qlock);
    return b;
}

static double now_ms(void) {
    LARGE_INTEGER q, f;
    QueryPerformanceCounter(&q);
    QueryPerformanceFrequency(&f);
    return (double)q.QuadPart * 1000.0 / (double)f.QuadPart;
}

/* Around every send: how long the network holds this thread is what the bitrate follows */
static double send_begin(RtmpSide* r) { InterlockedExchange(&r->sending, 1); return now_ms(); }
static void   send_end(RtmpSide* r, double t0, bool ok) {
    r->blocked_ms += now_ms() - t0;
    InterlockedExchange(&r->sending, 0);
    if (!ok) r->send_fail = true;
}

static void on_h264(void* user, const RataVideoFrame* f) {
    StreamSlot* s = (StreamSlot*)user;
    RtmpSide* r = &s->rt;
    if (f->keyframe) r->last_key = f->pts;
    if (!r->rtmp || r->send_fail) return;
    if (!r->sent_vcfg || f->new_config) {
        uint8_t cfg[1600];
        size_t n = 0;
        if (!f->keyframe || !rata_video_config(r->venc, cfg, sizeof(cfg), &n)) return;   /* wait for a keyframe */
        if (!r->sent_vcfg) r->base = f->dts;
        double t0 = send_begin(r);
        bool ok = rata_rtmp_send_video(r->rtmp, (uint32_t)((f->dts - r->base) / 10000), 0, true, true, cfg, n);
        send_end(r, t0, ok);
        if (!ok) return;
        r->sent_vcfg = true;
    }
    double t0 = send_begin(r);
    uint32_t dts = (uint32_t)((f->dts - r->base) / 10000), pts = (uint32_t)((f->pts - r->base) / 10000);
    send_end(r, t0, rata_rtmp_send_video(r->rtmp, dts, (int32_t)(pts - dts), f->keyframe, false, f->data, f->len));
}

static void on_aac(void* user, const uint8_t* frame, size_t len, int64_t pts) {
    StreamSlot* s = (StreamSlot*)user;
    RtmpSide* r = &s->rt;
    /* audio starts with the first keyframe; what was captured before it has no picture */
    if (!r->rtmp || r->send_fail || !r->sent_vcfg || pts < r->base) return;
    double t0 = send_begin(r);
    send_end(r, t0, rata_rtmp_send_audio(r->rtmp, (uint32_t)((pts - r->base) / 10000), false, frame, len));
}

/* Audio feed packets (RTMP thread, from rata_audio_feed_drain) */
static void on_pcm(void* user, const int16_t* lr, uint32_t frames, uint64_t first_frame) {
    StreamSlot* s = (StreamSlot*)user;
    RtmpSide* r = &s->rt;
    if (!r->aac || !r->rtmp) return;   /* not connected: the audio is dropped */
    rata_aac_encode(r->aac, lr, frames, (int64_t)(first_frame * 10000000ULL / r->a_sr), on_aac, s);
}

static void rtmp_disconnect(RtmpSide* r) {
    InterlockedExchange(&r->connected, 0);
    if (r->rtmp) { rata_rtmp_close(r->rtmp); r->rtmp = NULL; }
    int64_t pts;
    IMFMediaBuffer* b;
    while ((b = rtmp_dequeue(r, &pts)) != NULL) IMFMediaBuffer_Release(b);
}

static bool rtmp_connect(StreamSlot* s, char* err, size_t err_cap) {
    RtmpSide* r = &s->rt;
    r->rtmp = rata_rtmp_connect(&r->url, 10000, &r->abort, err, err_cap);
    if (!r->rtmp) return false;
    RataRtmpMeta md = { s->w, s->h, (double)s->fps_num / (double)s->fps_den, r->vo.kbps, r->n_aenc > 0, r->a_sr, 2u, r->a_kbps };
    bool ok = rata_rtmp_send_metadata(r->rtmp, &md);
    if (ok && r->aac) {
        uint8_t asc[2];
        rata_aac_config(r->aac, asc);
        ok = rata_rtmp_send_audio(r->rtmp, 0, true, asc, 2);
    }
    if (!ok) {
        snprintf(err, err_cap, "The server closed the connection");
        rtmp_disconnect(r);
        return false;
    }
    rata_rtmp_set_rate(r->rtmp, r->cur_kbps + r->a_kbps);
    r->sent_vcfg = false;
    r->force_key = true;
    r->send_fail = false;
    /* The audio that arrived while connecting is old: taken out before the first picture */
    if (r->feed) rata_audio_feed_drain(r->feed);
    r->blocked_ms = 0.0;
    r->win_t0     = r->good_since = GetTickCount64();
    r->win_drops  = InterlockedCompareExchange(&r->drop_net, 0, 0);
    InterlockedExchange(&r->connected, 1);
    return true;
}

/* Every half second: when the network held the sender for a quarter of it (or frames were
   dropped for it), the bitrate goes to what the link really took; it climbs back in steps
   while the link is free, waiting longer each time a step turns out to be too much. */
#define DYN_WINDOW_MS 500u
static void rtmp_follow_link(StreamSlot* s, uint32_t sent_kbps) {
    RtmpSide* r = &s->rt;
    ULONGLONG now = GetTickCount64();
    LONG drops = InterlockedCompareExchange(&r->drop_net, 0, 0);
    bool busy  = r->blocked_ms > DYN_WINDOW_MS / 4.0 || drops != r->win_drops;
    r->blocked_ms = 0.0;
    r->win_drops  = drops;
    r->win_t0     = now;
    if (!r->dyn) return;
    uint32_t to = r->cur_kbps;
    if (busy) {
        r->good_since = now;
        if (r->last_up && now - r->last_up < 10000 && r->up_wait_ms < 60000u) { r->up_wait_ms *= 2u; r->last_up = 0; }
        uint32_t link = sent_kbps > r->a_kbps ? (sent_kbps - r->a_kbps) * 85u / 100u : 0u;
        if (now - r->last_down >= 1000) to = link < r->cur_kbps / 2u ? r->cur_kbps / 2u : link;
        if (to > r->cur_kbps) to = r->cur_kbps;
        if (to < r->min_kbps) to = r->min_kbps < r->cur_kbps ? r->min_kbps : r->cur_kbps;
    } else if (r->cur_kbps < r->vo.kbps && now - r->good_since >= r->up_wait_ms) {
        to = r->cur_kbps + r->vo.kbps / 8u;
        if (to > r->vo.kbps) to = r->vo.kbps;
        r->good_since = r->last_up = now;
    }
    if (to == r->cur_kbps) return;
    if (to < r->cur_kbps) r->last_down = now;
    if (rata_video_set_kbps(r->venc, to)) r->cur_kbps = to;
    else r->dyn = false;                  /* this encoder cannot change it while running */
    rata_rtmp_set_rate(r->rtmp, r->cur_kbps + r->a_kbps);
}

static bool open_video(StreamSlot* s, char* err, size_t err_cap) {
    RtmpSide* r = &s->rt;
    r->vo.engine = r->engine;
    r->venc      = rata_video_open(&r->vo, err, err_cap);
    r->cur_kbps  = r->vo.kbps;
    r->force_key = true;
    return r->venc != NULL;
}

/* Encodes one queued frame; a hardware encoder that fails is replaced by the software one when
   the choice was left to RATA */
static void rtmp_video(StreamSlot* s, IMFMediaBuffer* buf, int64_t pts, char* err, size_t err_cap) {
    RtmpSide* r = &s->rt;
    for (int go = 0; go < 2; ++go) {
        bool key = r->force_key || pts - r->last_key >= r->key_hns;     /* by time: the frame rate may vary */
        if (key) r->last_key = pts;
        r->force_key = false;
        if (r->venc && rata_video_encode(r->venc, buf, pts, key, on_h264, s)) return;
        RataVideoEncInfo in;
        rata_video_info(r->venc, &in);
        rata_video_close(r->venc);
        r->venc = NULL;
        if (go == 0 && in.hardware && !r->engine[0]) {
            snprintf(r->engine, sizeof(r->engine), "software");
            if (open_video(s, err, err_cap)) continue;
        }
        snprintf(err, err_cap, "The H.264 encoder failed (0x%08lX)", (unsigned long)in.hr);
        r->enc_fail = true;
        return;
    }
}

static void rtmp_publish_stats(StreamSlot* s, uint32_t kbps) {
    RtmpSide* r = &s->rt;
    RataVideoEncInfo in;
    rata_video_info(r->venc, &in);
    EnterCriticalSection(&g_lock);
    s->st.rtmp_kbps       = kbps;
    s->st.rtmp_video_kbps = r->cur_kbps;
    s->st.rtmp_set_kbps   = r->vo.kbps;
    s->st.rtmp_dropped    = (uint32_t)InterlockedCompareExchange(&r->drop_net, 0, 0);
    s->st.enc_dropped     = (uint32_t)InterlockedCompareExchange(&r->drop_enc, 0, 0);
    if (r->venc) rata_video_describe(&in, false, s->st.enc_text, sizeof(s->st.enc_text));
    LeaveCriticalSection(&g_lock);
}

static DWORD WINAPI rtmp_thread(void* arg) {
    StreamSlot* s = (StreamSlot*)arg;
    RtmpSide* r = &s->rt;
    HRESULT hc = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hm = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    char err[200] = "";
    bool ok = open_video(s, err, sizeof(err));
    if (ok && r->n_aenc > 0) {
        r->aac = rata_aac_open(r->a_sr, 2, r->a_kbps, err, sizeof(err));
        ok = r->aac != NULL;
    }
    if (!ok) set_rtmp_state(s, RATA_LINK_ERROR, err[0] ? err : "Cannot start the encoder");
    uint32_t  backoff_ms = 2000;
    ULONGLONG next_try = 0, rate_t0 = 0;
    uint64_t  rate_b0 = 0, win_b0 = 0;
    bool      ever = false;
    while (ok && WaitForSingleObject(r->stop, 0) != WAIT_OBJECT_0) {
        if (!r->rtmp && GetTickCount64() >= next_try) {
            set_rtmp_state(s, ever ? RATA_LINK_RETRYING : RATA_LINK_STARTING, ever ? "Reconnecting to the server..." : "Connecting to the server...");
            if (rtmp_connect(s, err, sizeof(err))) {
                ever = true;
                backoff_ms = 2000;
                rate_t0 = GetTickCount64();
                rate_b0 = win_b0 = rata_rtmp_bytes_sent(r->rtmp);
                rtmp_publish_stats(s, 0);
                set_rtmp_state(s, RATA_LINK_ON, "");
            } else {
                char msg[240];
                snprintf(msg, sizeof(msg), "%s · retrying in %u s", err, (unsigned)(backoff_ms / 1000));
                set_rtmp_state(s, ever ? RATA_LINK_RETRYING : RATA_LINK_ERROR, msg);
                next_try = GetTickCount64() + backoff_ms;
                if (backoff_ms < 30000) backoff_ms *= 2;
            }
        }
        /* video: one frame a round (on a slow link the queue never empties, and the audio and the
           bitrate must still have their turn), then what a hardware encoder finished since */
        int64_t pts;
        IMFMediaBuffer* b = rtmp_dequeue(r, &pts);
        if (!b) {
            HANDLE hs[2] = { r->stop, r->wake };
            WaitForMultipleObjects(2, hs, FALSE, 10);
            b = rtmp_dequeue(r, &pts);
        }
        if (b) {
            if (r->rtmp && !r->send_fail && !r->enc_fail) rtmp_video(s, b, pts, err, sizeof(err));
            IMFMediaBuffer_Release(b);
        }
        if (r->venc && !rata_video_pump(r->venc, on_h264, s)) r->send_fail = true;
        if (r->feed) rata_audio_feed_drain(r->feed);
        if (r->enc_fail) {
            rtmp_disconnect(r);
            set_rtmp_state(s, RATA_LINK_ERROR, err);
            break;
        }
        if (r->rtmp && !r->send_fail && !rata_rtmp_poll(r->rtmp, err, sizeof(err))) r->send_fail = true;
        if (r->rtmp && r->send_fail) {
            rtmp_disconnect(r);
            char msg[240];
            snprintf(msg, sizeof(msg), "Connection lost (%s) · reconnecting", err[0] ? err : "send failed");
            set_rtmp_state(s, RATA_LINK_RETRYING, msg);
            next_try = GetTickCount64() + 1000;
            err[0] = '\0';
        }
        ULONGLONG now = GetTickCount64();
        if (r->rtmp && now - r->win_t0 >= DYN_WINDOW_MS) {
            uint64_t sent = rata_rtmp_bytes_sent(r->rtmp);
            uint32_t k = (uint32_t)((sent - win_b0) * 8ULL / (now - r->win_t0));
            win_b0 = sent;
            rtmp_follow_link(s, k);
        }
        if (r->rtmp && now - rate_t0 >= 1000) {
            uint64_t sent = rata_rtmp_bytes_sent(r->rtmp);
            rtmp_publish_stats(s, (uint32_t)((sent - rate_b0) * 8ULL / (now - rate_t0)));
            rate_t0 = now;
            rate_b0 = sent;
        }
    }
    if (WaitForSingleObject(r->stop, 0) != WAIT_OBJECT_0) WaitForSingleObject(r->stop, INFINITE);   /* failed: until stopped */
    rtmp_disconnect(r);
    rata_video_close(r->venc); r->venc = NULL;
    rata_aac_close(r->aac);    r->aac  = NULL;
    if (SUCCEEDED(hm)) MFShutdown();
    if (SUCCEEDED(hc)) CoUninitialize();
    return 0;
}

/* Video Encoder thread: one NV12 frame */
static void on_frame(void* user, void* mf_buffer, int64_t pts, int64_t now) {
    (void)now;
    StreamSlot* s = (StreamSlot*)user;
    if (!mf_buffer || !InterlockedCompareExchange(&s->ready, 0, 0)) return;
    IMFMediaBuffer* buf = (IMFMediaBuffer*)mf_buffer;
    DWORD len = 0;
    if (FAILED(IMFMediaBuffer_GetCurrentLength(buf, &len)) || len < s->w * s->h * 3u / 2u) return;
    RataVcam* v = (RataVcam*)InterlockedCompareExchangePointer((PVOID*)&s->vcam, NULL, NULL);
    BYTE* p = NULL;
    if (v && SUCCEEDED(IMFMediaBuffer_Lock(buf, &p, NULL, NULL))) {
        rata_vcam_push(v, p, s->w);
        IMFMediaBuffer_Unlock(buf);
    }
    if (s->want_rtmp) rtmp_enqueue(&s->rt, buf, pts);
}

/* ---- Start and stop --------------------------------------------------------------------- */
/* Asks everything to end; nothing is waited for except the last frame in flight */
static void slot_signal_stop(StreamSlot* s) {
    if (s->venc) { rata_venc_stop(s->venc); s->venc = NULL; }   /* no more frames after this */
    InterlockedExchange(&s->ready, 0);
    InterlockedExchange((volatile LONG*)&s->rt.abort, 1);       /* every network wait gives up within ~100 ms */
    if (s->rt.stop)  SetEvent(s->rt.stop);
    if (s->cam_stop) SetEvent(s->cam_stop);
}

static DWORD WINAPI slot_close_thread(void* arg) {
    StreamSlot* s = (StreamSlot*)arg;
    RtmpSide* r = &s->rt;
    /* the threads use the slot: always waited for to the end before anything is freed */
    if (r->thread)     { WaitForSingleObject(r->thread, INFINITE); CloseHandle(r->thread); r->thread = NULL; }
    if (s->cam_thread) { WaitForSingleObject(s->cam_thread, INFINITE); CloseHandle(s->cam_thread); s->cam_thread = NULL; }
    if (r->feed)     { rata_audio_feed_destroy(r->feed); r->feed = NULL; }
    if (r->stop)     { CloseHandle(r->stop); r->stop = NULL; }
    if (r->wake)     { CloseHandle(r->wake); r->wake = NULL; }
    if (s->cam_stop) { CloseHandle(s->cam_stop); s->cam_stop = NULL; }
    SecureZeroMemory(r->url.key, sizeof(r->url.key));
    EnterCriticalSection(&g_lock);
    memset(&s->st, 0, sizeof(s->st));
    LeaveCriticalSection(&g_lock);
    return 0;
}

static void slot_close(StreamSlot* s) {
    slot_signal_stop(s);
    s->closer = CreateThread(NULL, 0, slot_close_thread, s, 0, NULL);
    if (!s->closer) slot_close_thread(s);
}

static RataStreamStatus* g_far[RATA_MAX_NODES];      /* only the thread of the window, like the key */
static struct { int node; char key[256]; } g_key = { -1, "" };

void rata_stream_far(int node, const RataStreamStatus* s) {
    if (node < 0) { for (int i = 0; i < RATA_MAX_NODES; ++i) rata_stream_far(i, NULL); return; }
    if (node >= RATA_MAX_NODES) return;
    if (!s) { free(g_far[node]); g_far[node] = NULL; return; }
    if (!g_far[node]) g_far[node] = (RataStreamStatus*)malloc(sizeof(RataStreamStatus));
    if (g_far[node]) *g_far[node] = *s;
}

void rata_stream_key(int node, const char* key) {
    SecureZeroMemory(g_key.key, sizeof(g_key.key));
    g_key.node = key ? node : -1;
    if (key) snprintf(g_key.key, sizeof(g_key.key), "%s", key);
}

static bool rtmp_prepare(StreamSlot* s, const RataAppState* st, const RataNode* nd, const RataNode* en,
                         const int* aenc, int na, int64_t t0, char* msg, size_t msg_cap) {
    RtmpSide* r = &s->rt;
    const char* url = (nd->str_service == RATA_STREAM_CUSTOM) ? nd->str_server : rata_stream_service_url(nd->str_service);
    const bool masked = strcmp(nd->str_key, RATA_SHARE_KEY_MASK) == 0 && g_key.node == (int)(nd - st->nodes);
    if (!rata_rtmp_parse_url(url, masked ? g_key.key : nd->str_key, &r->url, msg, msg_cap)) return false;
    uint32_t key_ms = en->venc_keyint_ds ? (uint32_t)en->venc_keyint_ds * 100u : 2000u;
    if (key_ms < 500u)  key_ms = 500u;
    if (key_ms > 8000u) key_ms = 8000u;         /* viewers and services wait for one */
    r->key_hns      = (int64_t)key_ms * 10000;
    r->vo.live      = true;
    r->vo.w         = s->w;
    r->vo.h         = s->h;
    r->vo.fps_num   = s->fps_num;
    r->vo.fps_den   = s->fps_den;
    r->vo.rc        = RATA_VENC_RC_CBR;
    r->vo.kbps      = rata_stream_video_kbps(nd, en, s->w, s->h, (s->fps_num + s->fps_den / 2u) / s->fps_den);
    r->vo.keyint_ms = key_ms;
    r->vo.bframes   = en->venc_bframes;
    r->vo.profile   = en->venc_profile;
    r->vo.speed     = en->venc_speed;
    snprintf(r->engine, sizeof(r->engine), "%s", en->venc_engine);
    r->dyn          = nd->str_dyn;
    r->min_kbps     = nd->str_min_kbps ? nd->str_min_kbps : r->vo.kbps / 4u;
    r->up_wait_ms   = 5000u;
    r->n_aenc       = na;
    if (na > 0) {
        /* Every Audio Encoder wired in is mixed; the first one sets the format, like in a single file */
        const RataNode* an = &st->nodes[aenc[0]];
        memcpy(r->aenc, aenc, (size_t)na * sizeof(int));
        uint32_t sr = an->aenc_sample_rate ? an->aenc_sample_rate : 48000u;
        r->a_sr   = (sr == 44100u || sr == 22050u || sr == 88200u) ? 44100u : 48000u;
        r->a_kbps = an->aenc_bitrate_kbps ? an->aenc_bitrate_kbps : 160u;
        if (r->a_kbps > 192u) r->a_kbps = 192u;
        r->feed = rata_audio_feed_create(r->aenc, na, r->a_sr, t0, an->aenc_offset_ms, an->aenc_dither, on_pcm, s);
        if (!r->feed) { snprintf(msg, msg_cap, "Cannot take the audio"); return false; }
    }
    r->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
    r->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
    EnterCriticalSection(&g_lock);
    s->st.rtmp = RATA_LINK_STARTING;
    snprintf(s->st.status_text, sizeof(s->st.status_text), "Connecting to the server...");
    LeaveCriticalSection(&g_lock);
    if (r->stop && r->wake) r->thread = CreateThread(NULL, 0, rtmp_thread, s, 0, NULL);
    if (!r->thread) { snprintf(msg, msg_cap, "Cannot start sending to the server"); return false; }
    return true;
}

bool rata_stream_start(int node, const RataAppState* st, char* msg, size_t msg_cap) {
    lock_init();
    if (node < 0 || node >= RATA_MAX_NODES) return false;
    if (rata_stream_is_live(node)) return true;
    if (!rata_stream_check(st, node, msg, msg_cap)) return false;
    const RataNode* nd = &st->nodes[node];
    StreamSlot* s = &g_slots[node];
    if (!slot_reap(s, 0)) {
        snprintf(msg, msg_cap, "The previous stream is still closing");
        return false;
    }
    EnterCriticalSection(&g_lock);
    memset(&s->st, 0, sizeof(s->st));
    s->cam_err[0] = '\0';
    LeaveCriticalSection(&g_lock);
    memset(&s->rt, 0, sizeof(s->rt));
    InitializeSRWLock(&s->rt.qlock);
    s->want_vcam = nd->str_vcam;
    s->want_rtmp = nd->str_rtmp;
    int venc[RATA_EXPORT_MAX_FILES], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, node, venc, &nv, aenc, &na, RATA_EXPORT_MAX_FILES);
    s->venc_node = venc[0];
    const RataNode* en = &st->nodes[s->venc_node];

    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    s->venc = rata_venc_start(s->venc_node, st, q.QuadPart, on_frame, s);
    if (!s->venc) {
        snprintf(msg, msg_cap, "Cannot start %s", en->name);
        return false;
    }
    /* An encoder that was already running for another export keeps the size it started with */
    uint32_t fps = 0;
    rata_venc_get_info(s->venc, &s->w, &s->h, &fps, NULL, NULL);
    if (!s->w || !s->h) rata_screen_resolve_dims(en, &s->w, &s->h);
    s->w &= ~1u;
    s->h &= ~1u;
    rata_node_fps(en, &s->fps_num, &s->fps_den);
    if (fps && fps != en->scr_fps) { s->fps_num = fps; s->fps_den = 1u; }

    bool ok = true;
    if (s->want_vcam) {
        s->cam_id = nd->str_cam_id;
        rata_stream_cam_name(nd, s->cam_name, 80);
        set_vcam_state(s, RATA_LINK_STARTING);
        s->cam_stop   = CreateEventW(NULL, TRUE, FALSE, NULL);
        s->cam_thread = s->cam_stop ? CreateThread(NULL, 0, cam_thread, s, 0, NULL) : NULL;
        ok = s->cam_thread != NULL;
        if (!ok) snprintf(msg, msg_cap, "The virtual camera did not start");
    }
    if (ok && s->want_rtmp) ok = rtmp_prepare(s, st, nd, en, aenc, na, q.QuadPart, msg, msg_cap);
    if (!ok) {
        slot_close(s);
        return false;
    }
    s->t0_ms = GetTickCount64();
    InterlockedExchange(&s->ready, 1);
    InterlockedExchange(&s->live, 1);
    return true;
}

void rata_stream_stop(int node) {
    if (node < 0 || node >= RATA_MAX_NODES) return;
    lock_init();
    StreamSlot* s = &g_slots[node];
    if (InterlockedExchange(&s->live, 0)) slot_close(s);
}

bool rata_stream_is_live(int node) {
    if (node < 0 || node >= RATA_MAX_NODES) return false;
    if (g_far[node]) return g_far[node]->live;
    return InterlockedCompareExchange(&g_slots[node].live, 0, 0) != 0;
}

bool rata_stream_any_active(void) {
    for (int i = 0; i < rata_top.nodes; ++i) if (rata_stream_is_live(i)) return true;
    return false;
}

void rata_stream_get_status(int node, RataStreamStatus* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (node < 0 || node >= RATA_MAX_NODES) return;
    if (g_far[node]) { *out = *g_far[node]; return; }
    lock_init();
    StreamSlot* s = &g_slots[node];
    if (!rata_stream_is_live(node)) { slot_reap(s, 0); out->closing = s->closer != NULL; return; }
    EnterCriticalSection(&g_lock);
    *out = s->st;
    if (s->st.vcam == RATA_LINK_ERROR) {
        char srv[160];
        memcpy(srv, s->st.status_text, sizeof(srv));
        if (srv[0] && s->st.rtmp != RATA_LINK_ON) snprintf(out->status_text, sizeof(out->status_text), "%.70s · %.70s", s->cam_err, srv);
        else                                      snprintf(out->status_text, sizeof(out->status_text), "%s", s->cam_err);
    }
    LeaveCriticalSection(&g_lock);
    out->live       = true;
    out->has_error  = out->vcam == RATA_LINK_ERROR || out->rtmp == RATA_LINK_ERROR || out->rtmp == RATA_LINK_RETRYING;
    out->elapsed_ms = GetTickCount64() - s->t0_ms;
    /* The camera closes only after a stop, which comes from this same (UI) thread */
    RataVcam* v = (RataVcam*)InterlockedCompareExchangePointer((PVOID*)&s->vcam, NULL, NULL);
    if (v) {
        RataVcamStats vs;
        rata_vcam_get_stats(v, &vs);
        out->vcam_clients = vs.streaming ? 1u : 0u;
        out->vcam_frames  = (uint64_t)vs.frames_written;
        out->vcam_sent    = (uint64_t)vs.delivered;
    }
}

void rata_stream_update_live(const RataAppState* st) {
    if (!st) return;
    for (int i = 0; i < rata_top.nodes; ++i) {
        StreamSlot* s = &g_slots[i];
        if (g_far[i] || !rata_stream_is_live(i) || !s->venc) continue;
        const RataNode* en = &st->nodes[s->venc_node];
        if (en->used && en->kind == RATA_NODE_VIDEO_ENC) rata_venc_update_live(s->venc, st);
    }
}

void rata_stream_shutdown_all(void) {
    for (int i = 0; i < rata_top.nodes; ++i) rata_stream_stop(i);         /* all together, then wait */
    ULONGLONG end = GetTickCount64() + 10000;
    for (int i = 0; i < rata_top.nodes; ++i) {
        ULONGLONG now = GetTickCount64();
        slot_reap(&g_slots[i], now < end ? (DWORD)(end - now) : 0);
    }
}
