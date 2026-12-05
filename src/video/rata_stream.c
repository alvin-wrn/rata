#include "video/rata_stream.h"
#include "common/rata_graph.h"
#include "common/rata_node.h"

#include <windows.h>
#include <stdio.h>
#include <string.h>

typedef struct StreamSlot {
    bool             live;
    ULONGLONG        t0_ms;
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

static DWORD windows_build(void) {
    typedef LONG (WINAPI *RtlGetVersionFn)(OSVERSIONINFOW*);
    HMODULE nt = GetModuleHandleW(L"ntdll.dll");
    RtlGetVersionFn fn = nt ? (RtlGetVersionFn)(void*)GetProcAddress(nt, "RtlGetVersion") : NULL;
    OSVERSIONINFOW vi;
    memset(&vi, 0, sizeof(vi));
    vi.dwOSVersionInfoSize = sizeof(vi);
    if (!fn || fn(&vi) != 0) return 0;
    return vi.dwBuildNumber;
}

bool rata_stream_vcam_supported(char* why, size_t why_cap) {
    if (why && why_cap) why[0] = '\0';
    if (windows_build() < 22000u) {
        if (why && why_cap) snprintf(why, why_cap, "The virtual camera needs Windows 11");
        return false;
    }
    return true;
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

bool rata_stream_start(int node, const RataAppState* st, char* msg, size_t msg_cap) {
    lock_init();
    if (!rata_stream_check(st, node, msg, msg_cap)) return false;
    snprintf(msg, msg_cap, "Streaming is not available in this build yet");
    return false;
}

void rata_stream_stop(int node) {
    if (node < 0 || node >= RATA_MAX_NODES) return;
    lock_init();
    EnterCriticalSection(&g_lock);
    g_slots[node].live = false;
    memset(&g_slots[node].st, 0, sizeof(g_slots[node].st));
    LeaveCriticalSection(&g_lock);
}

bool rata_stream_is_live(int node) {
    if (node < 0 || node >= RATA_MAX_NODES) return false;
    return g_slots[node].live;
}

void rata_stream_get_status(int node, RataStreamStatus* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (node < 0 || node >= RATA_MAX_NODES) return;
    lock_init();
    EnterCriticalSection(&g_lock);
    *out = g_slots[node].st;
    out->live = g_slots[node].live;
    if (out->live) out->elapsed_ms = GetTickCount64() - g_slots[node].t0_ms;
    LeaveCriticalSection(&g_lock);
}

void rata_stream_shutdown_all(void) {
    for (int i = 0; i < RATA_MAX_NODES; ++i) {
        if (g_slots[i].live) rata_stream_stop(i);
    }
}
