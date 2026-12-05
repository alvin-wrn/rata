#define COBJMACROS
#include "video/rata_stream.h"
#include "video/rata_screen.h"
#include "vcam/rata_vcam.h"
#include "common/rata_graph.h"
#include "common/rata_node.h"

#include <windows.h>
#include <mfapi.h>
#include <mfobjects.h>
#include <stdio.h>
#include <string.h>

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
    char             cam_err[160];
    bool             want_vcam;
    bool             want_rtmp;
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

bool rata_stream_vcam_installed(bool* out_elsewhere) {
    wchar_t reg[MAX_PATH], mine[MAX_PATH];
    bool ok = rata_vcam_source_registered(reg, MAX_PATH);
    rata_vcam_dll_path(mine, MAX_PATH);
    if (out_elsewhere) *out_elsewhere = ok && _wcsicmp(reg, mine) != 0;
    return ok;
}

bool rata_stream_vcam_install(HWND owner, bool uninstall) {
    return rata_vcam_install(owner, uninstall);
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
        if (!rata_stream_vcam_installed(NULL)) {
            snprintf(msg, msg_cap, "Install the RATA Camera first (once, needs administrator)");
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
    RataVcam* v = rata_vcam_open(s->w, s->h, s->fps, 1, true, s->cam_err, sizeof(s->cam_err));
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

/* Video Encoder thread: one NV12 frame */
static void on_frame(void* user, void* mf_buffer, int64_t pts, int64_t now) {
    (void)pts; (void)now;
    StreamSlot* s = (StreamSlot*)user;
    RataVcam* v = (RataVcam*)InterlockedCompareExchangePointer((PVOID*)&s->vcam, NULL, NULL);
    if (!v || !mf_buffer) return;
    IMFMediaBuffer* buf = (IMFMediaBuffer*)mf_buffer;
    BYTE* p = NULL;
    DWORD len = 0;
    if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &p, NULL, &len))) {
        if (len >= s->w * s->h * 3u / 2u) rata_vcam_push(v, p, s->w);
        IMFMediaBuffer_Unlock(buf);
    }
}

static void slot_teardown(StreamSlot* s) {
    if (s->venc) { rata_venc_stop(s->venc); s->venc = NULL; }   /* no more frames after this */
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
    if (nd->str_rtmp && !nd->str_vcam) {
        snprintf(msg, msg_cap, "Sending to a server is not available yet: use the virtual camera");
        return false;
    }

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
    s->venc = rata_venc_start(s->venc_node, st, q.QuadPart, on_frame, s);
    if (!s->venc) {
        snprintf(msg, msg_cap, "Cannot start %s", en->name);
        slot_teardown(s);
        return false;
    }

    EnterCriticalSection(&g_lock);
    s->t0_ms = GetTickCount64();
    s->st.vcam = s->want_vcam ? RATA_LINK_ON : RATA_LINK_OFF;
    if (s->want_rtmp) {
        s->st.rtmp = RATA_LINK_ERROR;
        snprintf(s->st.status_text, sizeof(s->st.status_text), "Server sending is not available yet");
    }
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
