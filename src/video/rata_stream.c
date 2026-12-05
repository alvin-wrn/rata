#define COBJMACROS
#include "video/rata_stream.h"
#include "video/rata_screen.h"
#include "vcam/rata_vcam.h"
#include "video/rata_export.h"
#include "stream/rata_rtmp.h"
#include "stream/rata_avenc.h"
#include "common/rata_graph.h"
#include "common/rata_node.h"

#include <windows.h>
#include <mfapi.h>
#include <mfobjects.h>
#include <stdio.h>
#include <string.h>

/* Server sending: the Video Encoder's thread copies frames into a small queue; the RTMP
   thread encodes them (H.264), takes the Audio Encoder's audio from a live feed (AAC) and
   sends both. When the link is slower than the stream the queue fills and new frames are
   dropped (counted) instead of piling up delay; a lost connection is retried with backoff
   while the stream stays live. */
#define RQ_LEN 4
typedef struct RtmpSide {
    RataRtmpUrl      url;
    int              aenc_node;          /* -1: no audio */
    uint32_t         a_sr, a_kbps;
    uint32_t         kbps;               /* video */
    HANDLE           thread;
    HANDLE           stop;
    HANDLE           wake;
    volatile long    abort;              /* set by teardown: network waits give up at once */
    volatile LONG    connected;          /* frames are queued only while publishing */
    /* video queue (Video Encoder thread -> RTMP thread) */
    SRWLOCK          qlock;
    uint8_t*         qbuf[RQ_LEN];
    int64_t          qpts[RQ_LEN];
    int              qhead, qcount;
    volatile LONG    dropped;
    /* RTMP thread only */
    RataAudioFeed*   feed;
    RataRtmp*        rtmp;
    RataH264*        h264;
    RataAac*         aac;
    bool             sent_vcfg;
    bool             force_key;
    bool             send_fail;
} RtmpSide;

/* One live Stream node. The camera is created and removed on its own MTA thread (the
   virtual camera API wants COM + Media Foundation); frames reach it from the Video
   Encoder's thread through rata_vcam_push, which never blocks. */
typedef struct StreamSlot {
    volatile LONG    live;
    ULONGLONG        t0_ms;
    int              venc_node;
    uint32_t         w, h, fps;
    RataVencRun*     venc;
    RataVcam* volatile vcam;
    HANDLE           cam_thread;
    HANDLE           cam_stop;
    HANDLE           cam_ready;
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
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        RataNode* nd = &st->nodes[i];
        if (nd->used && nd->kind == RATA_NODE_STREAM) nd->str_cam_reg = (uint8_t)rata_vcam_reg_state(nd->str_cam_id);
    }
}

bool rata_stream_cam_register(HWND owner, RataAppState* st, const int* nodes, int n, bool unregister) {
    if (!st || !nodes) return false;
    uint32_t ids[64];
    int k = 0;
    for (int i = 0; i < n && k < 64; ++i) {
        if (nodes[i] < 0 || nodes[i] >= RATA_MAX_NODES) continue;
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

    int venc[4], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, node, venc, &nv, aenc, &na, 4);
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

/* ---- Virtual camera thread ------------------------------------------------------------ */
static DWORD WINAPI cam_thread(void* arg) {
    StreamSlot* s = (StreamSlot*)arg;
    HRESULT hc = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hm = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    RataVcam* v = rata_vcam_open(s->cam_id, s->cam_name, s->w, s->h, s->fps, 1, true, s->cam_err, sizeof(s->cam_err));
    InterlockedExchangePointer((PVOID*)&s->vcam, v);
    SetEvent(s->cam_ready);
    if (v) {
        WaitForSingleObject(s->cam_stop, INFINITE);
        InterlockedExchangePointer((PVOID*)&s->vcam, NULL);
        rata_vcam_close(v);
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
    s->st.has_error = (ls == RATA_LINK_ERROR || ls == RATA_LINK_RETRYING);
    LeaveCriticalSection(&g_lock);
}

/* Video Encoder thread: queue a copy for the RTMP thread, or drop it when the queue is full */
static void rtmp_enqueue(StreamSlot* s, const uint8_t* nv12, int64_t pts) {
    RtmpSide* r = &s->rt;
    if (!InterlockedCompareExchange(&r->connected, 0, 0)) return;   /* connecting: nothing to send yet */
    size_t bytes = (size_t)s->w * s->h * 3u / 2u;
    AcquireSRWLockExclusive(&r->qlock);
    if (r->qcount >= RQ_LEN) {
        ReleaseSRWLockExclusive(&r->qlock);
        InterlockedIncrement(&r->dropped);
        return;
    }
    int slot = (r->qhead + r->qcount) % RQ_LEN;
    ReleaseSRWLockExclusive(&r->qlock);
    memcpy(r->qbuf[slot], nv12, bytes);    /* the consumer does not touch a slot past qcount */
    r->qpts[slot] = pts;
    AcquireSRWLockExclusive(&r->qlock);
    r->qcount++;
    ReleaseSRWLockExclusive(&r->qlock);
    SetEvent(r->wake);
}

static void on_h264(void* user, const RataH264Frame* f) {
    StreamSlot* s = (StreamSlot*)user;
    RtmpSide* r = &s->rt;
    if (!r->rtmp || r->send_fail) return;
    uint32_t dts = (uint32_t)(f->dts / 10000);
    if (!r->sent_vcfg) {
        uint8_t cfg[600];
        size_t n = 0;
        if (!f->keyframe || !rata_h264_config(r->h264, cfg, sizeof(cfg), &n)) return;   /* wait for a keyframe */
        if (!rata_rtmp_send_video(r->rtmp, dts, 0, true, true, cfg, n)) { r->send_fail = true; return; }
        r->sent_vcfg = true;
    }
    if (!rata_rtmp_send_video(r->rtmp, dts, (int32_t)((f->pts - f->dts) / 10000), f->keyframe, false, f->data, f->len))
        r->send_fail = true;
}

static void on_aac(void* user, const uint8_t* frame, size_t len, int64_t pts) {
    StreamSlot* s = (StreamSlot*)user;
    RtmpSide* r = &s->rt;
    if (!r->rtmp || r->send_fail || !r->sent_vcfg) return;   /* audio starts with the first keyframe */
    if (!rata_rtmp_send_audio(r->rtmp, (uint32_t)(pts < 0 ? 0 : pts / 10000), false, frame, len)) r->send_fail = true;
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
}

static bool rtmp_connect(StreamSlot* s, char* err, size_t err_cap) {
    RtmpSide* r = &s->rt;
    r->rtmp = rata_rtmp_connect(&r->url, 10000, &r->abort, err, err_cap);
    if (!r->rtmp) return false;
    RataRtmpMeta md = { s->w, s->h, (double)s->fps, r->kbps, r->aenc_node >= 0, r->a_sr, 2u, r->a_kbps };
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
    r->sent_vcfg = false;
    r->force_key = true;
    r->send_fail = false;
    InterlockedExchange(&r->connected, 1);
    return true;
}

static DWORD WINAPI rtmp_thread(void* arg) {
    StreamSlot* s = (StreamSlot*)arg;
    RtmpSide* r = &s->rt;
    HRESULT hc = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hm = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    char err[200] = "";
    r->h264 = rata_h264_open(s->w, s->h, s->fps, r->kbps, 2, err, sizeof(err));
    if (r->h264 && r->aenc_node >= 0) r->aac = rata_aac_open(r->a_sr, 2, r->a_kbps, err, sizeof(err));
    if (!r->h264 || (r->aenc_node >= 0 && !r->aac)) {
        set_rtmp_state(s, RATA_LINK_ERROR, err[0] ? err : "Cannot start the encoder");
        WaitForSingleObject(r->stop, INFINITE);
    } else {
        uint32_t backoff_ms = 2000;
        ULONGLONG next_try = 0, rate_t0 = GetTickCount64();
        uint64_t rate_b0 = 0;
        bool ever = false;
        while (WaitForSingleObject(r->stop, 0) != WAIT_OBJECT_0) {
            ULONGLONG now = GetTickCount64();
            if (!r->rtmp && now >= next_try) {
                set_rtmp_state(s, ever ? RATA_LINK_RETRYING : RATA_LINK_STARTING, ever ? "Reconnecting to the server..." : "Connecting to the server...");
                if (rtmp_connect(s, err, sizeof(err))) {
                    ever = true;
                    backoff_ms = 2000;
                    rate_t0 = GetTickCount64();
                    rate_b0 = rata_rtmp_bytes_sent(r->rtmp);
                    set_rtmp_state(s, RATA_LINK_ON, "");
                } else {
                    char msg[220];
                    snprintf(msg, sizeof(msg), "%s \u00B7 retrying in %u s", err, (unsigned)(backoff_ms / 1000));
                    set_rtmp_state(s, ever ? RATA_LINK_RETRYING : RATA_LINK_ERROR, msg);
                    next_try = GetTickCount64() + backoff_ms;
                    if (backoff_ms < 30000) backoff_ms *= 2;
                }
            }
            HANDLE hs[2] = { r->stop, r->wake };
            WaitForMultipleObjects(2, hs, FALSE, 10);
            /* video: encode what is queued (dropped while disconnected) */
            for (;;) {
                AcquireSRWLockExclusive(&r->qlock);
                int n = r->qcount, head = r->qhead;
                ReleaseSRWLockExclusive(&r->qlock);
                if (n == 0) break;
                if (r->rtmp && !r->send_fail) {
                    bool key = r->force_key;
                    r->force_key = false;
                    if (!rata_h264_encode(r->h264, r->qbuf[head], s->w, r->qpts[head], key, on_h264, s)) {
                        snprintf(err, sizeof(err), "The H.264 encoder failed");
                        r->send_fail = true;
                    }
                }
                AcquireSRWLockExclusive(&r->qlock);
                r->qhead = (r->qhead + 1) % RQ_LEN;
                r->qcount--;
                ReleaseSRWLockExclusive(&r->qlock);
            }
            if (r->feed) rata_audio_feed_drain(r->feed);
            if (r->rtmp && !r->send_fail && !rata_rtmp_poll(r->rtmp, err, sizeof(err))) r->send_fail = true;
            if (r->rtmp && r->send_fail) {
                rtmp_disconnect(r);
                char msg[220];
                snprintf(msg, sizeof(msg), "Connection lost (%s) \u00B7 reconnecting", err[0] ? err : "send failed");
                set_rtmp_state(s, RATA_LINK_RETRYING, msg);
                next_try = GetTickCount64() + 1000;
                err[0] = '\0';
            }
            now = GetTickCount64();
            if (r->rtmp && now - rate_t0 >= 1000) {
                uint64_t b = rata_rtmp_bytes_sent(r->rtmp);
                EnterCriticalSection(&g_lock);
                s->st.rtmp_kbps    = (uint32_t)((b - rate_b0) * 8ULL / (now - rate_t0));
                s->st.rtmp_dropped = (uint32_t)r->dropped;
                LeaveCriticalSection(&g_lock);
                rate_t0 = now;
                rate_b0 = b;
            }
        }
    }
    rtmp_disconnect(r);
    rata_h264_close(r->h264); r->h264 = NULL;
    rata_aac_close(r->aac);   r->aac  = NULL;
    if (SUCCEEDED(hm)) MFShutdown();
    if (SUCCEEDED(hc)) CoUninitialize();
    return 0;
}

static void rtmp_teardown(StreamSlot* s) {
    RtmpSide* r = &s->rt;
    if (r->thread) {
        /* every network wait gives up within ~100 ms (a name lookup may take a little longer),
           so the thread is always waited for before its resources go */
        InterlockedExchange((volatile LONG*)&r->abort, 1);
        SetEvent(r->stop);
        WaitForSingleObject(r->thread, INFINITE);
        CloseHandle(r->thread);
        r->thread = NULL;
    }
    if (r->feed) { rata_audio_feed_destroy(r->feed); r->feed = NULL; }
    if (r->stop) { CloseHandle(r->stop); r->stop = NULL; }
    if (r->wake) { CloseHandle(r->wake); r->wake = NULL; }
    for (int i = 0; i < RQ_LEN; ++i) { free(r->qbuf[i]); r->qbuf[i] = NULL; }
    r->qcount = r->qhead = 0;
    SecureZeroMemory(r->url.key, sizeof(r->url.key));
}

/* Video Encoder thread: one NV12 frame */
static void on_frame(void* user, void* mf_buffer, int64_t pts, int64_t now) {
    (void)now;
    StreamSlot* s = (StreamSlot*)user;
    if (!mf_buffer) return;
    RataVcam* v = (RataVcam*)InterlockedCompareExchangePointer((PVOID*)&s->vcam, NULL, NULL);
    bool rt = s->rt.thread != NULL;
    if (!v && !rt) return;
    IMFMediaBuffer* buf = (IMFMediaBuffer*)mf_buffer;
    BYTE* p = NULL;
    DWORD len = 0;
    if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &p, NULL, &len))) {
        if (len >= s->w * s->h * 3u / 2u) {
            if (v)  rata_vcam_push(v, p, s->w);
            if (rt) rtmp_enqueue(s, p, pts);
        }
        IMFMediaBuffer_Unlock(buf);
    }
}

static void slot_teardown(StreamSlot* s) {
    if (s->venc) { rata_venc_stop(s->venc); s->venc = NULL; }   /* no more frames after this */
    rtmp_teardown(s);
    if (s->cam_thread) {
        SetEvent(s->cam_stop);
        WaitForSingleObject(s->cam_thread, 10000);
        CloseHandle(s->cam_thread);
        s->cam_thread = NULL;
    }
    if (s->cam_stop)  { CloseHandle(s->cam_stop);  s->cam_stop = NULL; }
    if (s->cam_ready) { CloseHandle(s->cam_ready); s->cam_ready = NULL; }
}

bool rata_stream_start(int node, const RataAppState* st, char* msg, size_t msg_cap) {
    lock_init();
    if (node < 0 || node >= RATA_MAX_NODES) return false;
    if (rata_stream_is_live(node)) return true;
    if (!rata_stream_check(st, node, msg, msg_cap)) return false;
    const RataNode* nd = &st->nodes[node];

    StreamSlot* s = &g_slots[node];
    EnterCriticalSection(&g_lock);
    memset(&s->st, 0, sizeof(s->st));
    LeaveCriticalSection(&g_lock);
    s->want_vcam = nd->str_vcam;
    s->want_rtmp = nd->str_rtmp;
    int venc[4], aenc[RATA_EXPORT_MAX_FILES], nv = 0, na = 0;
    rata_graph_export_encoders(st, node, venc, &nv, aenc, &na, 4);
    s->venc_node = venc[0];
    const RataNode* en = &st->nodes[s->venc_node];
    rata_screen_resolve_dims(en, &s->w, &s->h);
    s->w &= ~1u;
    s->h &= ~1u;
    s->fps = en->scr_fps;
    if (s->fps < 5u)   s->fps = 5u;
    if (s->fps > 120u) s->fps = 120u;

    if (s->want_vcam) {
        s->cam_err[0] = '\0';
        s->cam_id     = nd->str_cam_id;
        rata_stream_cam_name(nd, s->cam_name, 80);
        s->cam_stop   = CreateEventW(NULL, TRUE, FALSE, NULL);
        s->cam_ready  = CreateEventW(NULL, TRUE, FALSE, NULL);
        s->cam_thread = (s->cam_stop && s->cam_ready) ? CreateThread(NULL, 0, cam_thread, s, 0, NULL) : NULL;
        if (!s->cam_thread || WaitForSingleObject(s->cam_ready, 15000) != WAIT_OBJECT_0 || !s->vcam) {
            snprintf(msg, msg_cap, "%s", s->cam_err[0] ? s->cam_err : "The virtual camera did not start");
            slot_teardown(s);
            return false;
        }
    }

    LARGE_INTEGER q;
    QueryPerformanceCounter(&q);
    if (s->want_rtmp) {
        RtmpSide* r = &s->rt;
        memset(r, 0, sizeof(*r));
        InitializeSRWLock(&r->qlock);
        const char* url = (nd->str_service == RATA_STREAM_CUSTOM) ? nd->str_server : rata_stream_service_url(nd->str_service);
        char why[160];
        if (!rata_rtmp_parse_url(url, nd->str_key, &r->url, why, sizeof(why))) {
            snprintf(msg, msg_cap, "%s", why);
            slot_teardown(s);
            return false;
        }
        r->kbps = rata_stream_video_kbps(nd, en, s->w, s->h, s->fps);
        r->aenc_node = (na > 0) ? aenc[0] : -1;
        if (r->aenc_node >= 0) {
            const RataNode* an = &st->nodes[r->aenc_node];
            uint32_t sr = an->aenc_sample_rate ? an->aenc_sample_rate : 48000u;
            r->a_sr   = (sr == 44100u || sr == 22050u || sr == 88200u) ? 44100u : 48000u;
            r->a_kbps = an->aenc_bitrate_kbps ? an->aenc_bitrate_kbps : 160u;
            if (r->a_kbps > 192u) r->a_kbps = 192u;
            r->feed = rata_audio_feed_create(r->aenc_node, r->a_sr, q.QuadPart, on_pcm, s);
        }
        bool ok = (r->aenc_node < 0 || r->feed);
        for (int i = 0; ok && i < RQ_LEN; ++i) ok = (r->qbuf[i] = (uint8_t*)malloc((size_t)s->w * s->h * 3u / 2u)) != NULL;
        r->stop = CreateEventW(NULL, TRUE, FALSE, NULL);
        r->wake = CreateEventW(NULL, FALSE, FALSE, NULL);
        EnterCriticalSection(&g_lock);
        s->st.rtmp = RATA_LINK_STARTING;
        snprintf(s->st.status_text, sizeof(s->st.status_text), "Connecting to the server...");
        LeaveCriticalSection(&g_lock);
        if (ok && r->stop && r->wake) r->thread = CreateThread(NULL, 0, rtmp_thread, s, 0, NULL);
        if (!r->thread) {
            snprintf(msg, msg_cap, "Cannot start sending to the server");
            slot_teardown(s);
            return false;
        }
    }
    s->venc = rata_venc_start(s->venc_node, st, q.QuadPart, on_frame, s);
    if (!s->venc) {
        snprintf(msg, msg_cap, "Cannot start %s", en->name);
        slot_teardown(s);
        return false;
    }

    EnterCriticalSection(&g_lock);
    s->t0_ms = GetTickCount64();
    s->st.vcam = s->want_vcam ? RATA_LINK_ON : RATA_LINK_OFF;
    InterlockedExchange(&s->live, 1);
    LeaveCriticalSection(&g_lock);
    return true;
}

void rata_stream_stop(int node) {
    if (node < 0 || node >= RATA_MAX_NODES) return;
    lock_init();
    StreamSlot* s = &g_slots[node];
    if (!InterlockedExchange(&s->live, 0)) return;
    slot_teardown(s);
    EnterCriticalSection(&g_lock);
    memset(&s->st, 0, sizeof(s->st));
    LeaveCriticalSection(&g_lock);
}

bool rata_stream_is_live(int node) {
    if (node < 0 || node >= RATA_MAX_NODES) return false;
    return InterlockedCompareExchange(&g_slots[node].live, 0, 0) != 0;
}

void rata_stream_get_status(int node, RataStreamStatus* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (node < 0 || node >= RATA_MAX_NODES) return;
    lock_init();
    StreamSlot* s = &g_slots[node];
    EnterCriticalSection(&g_lock);
    *out = s->st;
    out->live = s->live != 0;
    if (out->live) {
        out->elapsed_ms = GetTickCount64() - s->t0_ms;
        RataVcam* v = (RataVcam*)InterlockedCompareExchangePointer((PVOID*)&s->vcam, NULL, NULL);
        if (v) {
            RataVcamStats vs;
            rata_vcam_get_stats(v, &vs);
            out->vcam_clients = vs.streaming ? 1u : 0u;
            out->vcam_frames  = (uint64_t)vs.frames_written;
            out->vcam_sent    = (uint64_t)vs.delivered;
        }
    }
    LeaveCriticalSection(&g_lock);
}

void rata_stream_update_live(const RataAppState* st) {
    if (!st) return;
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        StreamSlot* s = &g_slots[i];
        if (!rata_stream_is_live(i) || !s->venc) continue;
        const RataNode* en = &st->nodes[s->venc_node];
        if (en->used && en->kind == RATA_NODE_VIDEO_ENC) rata_venc_update_live(s->venc, st);
    }
}

void rata_stream_shutdown_all(void) {
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        if (rata_stream_is_live(i)) rata_stream_stop(i);
    }
}
