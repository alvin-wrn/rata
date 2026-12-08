#include "net/rata_files.h"
#include "common/rata_node.h"
#include "video/rata_vfx.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum {
    F_ASK = RATA_FILES_MSG,                 /* Ask: who has it */
    F_HAVE,                                 /* Have: me; or the one you have is the same */
    F_GET,                                  /* Get: that part */
    F_PART                                  /* Get, and the bytes */
};

#define PART      (128u * 1024u)
#define MAX_SIZE  (256ull * 1024ull * 1024ull)
#define MAX_WANTS 64
#define AGAIN_MS  3000u

typedef struct Ask  { uint64_t key, size, time; RataOwner owner; wchar_t path[260]; } Ask;
typedef struct Have { uint64_t key, size, time; } Have;       /* size 0: it did not change */
typedef struct Get  { uint64_t key, at; wchar_t path[260]; RataOwner owner; } Get;

typedef struct Want {
    uint64_t  key;
    RataOwner owner;
    wchar_t   path[260];
    DWORD     asked;                        /* 0: never */
    bool      same;                         /* it is here and up to date, the last time that was asked */
    bool      seen;
    int       from;                         /* being received, -1 no */
    uint64_t  size, time, at;
    HANDLE    f;
} Want;

static Want g_want[MAX_WANTS];
static int  g_wants;

static uint64_t key_of(const wchar_t* path, RataOwner o) {
    uint64_t k = 1469598103934665603ull;
    for (const wchar_t* p = path; *p; ++p) k = (k ^ (uint64_t)towlower(*p)) * 1099511628211ull;
    k = (k ^ o.ip) * 1099511628211ull;
    return (k ^ o.no) * 1099511628211ull;
}

static const wchar_t* ext_of(const wchar_t* path) {
    const wchar_t* d = wcsrchr(path, L'.');
    return d && !wcspbrk(d, L"\\/:") ? d : L"";
}

static bool allowed(const wchar_t* path) {
    static const wchar_t* k[] = { L".png", L".jpg", L".jpeg", L".jfif", L".bmp", L".gif", L".tif", L".tiff", L".webp", L".heic", L".heif",
                                  L".avif", L".ico", L".jxr", L".dds", L".cube", L".3dl", L".mid", L".midi" };
    const wchar_t* e = ext_of(path);
    for (size_t i = 0; i < sizeof(k) / sizeof(k[0]); ++i) if (_wcsicmp(e, k[i]) == 0) return true;
    return false;
}

static void copy_path(uint64_t key, const wchar_t* path, wchar_t buf[260]) {
    wchar_t ap[200];
    DWORD n = GetEnvironmentVariableW(L"APPDATA", ap, 200);
    if (!n || n >= 200) wcscpy(ap, L".");
    swprintf(buf, 260, L"%ls\\RATA", ap);
    CreateDirectoryW(buf, NULL);
    wcscat(buf, L"\\shared");
    CreateDirectoryW(buf, NULL);
    swprintf(buf, 260, L"%ls\\RATA\\shared\\%016llx%.8ls", ap, (unsigned long long)key, ext_of(path));
}

static bool stat_of(const wchar_t* path, uint64_t* size, uint64_t* time) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    *size = *time = 0u;
    if (!GetFileAttributesExW(path, GetFileExInfoStandard, &a) || (a.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) return false;
    *size = (uint64_t)a.nFileSizeHigh << 32 | a.nFileSizeLow;
    *time = (uint64_t)a.ftLastWriteTime.dwHighDateTime << 32 | a.ftLastWriteTime.dwLowDateTime;
    return true;
}

const wchar_t* rata_files_here(const wchar_t* path, RataOwner owner, wchar_t buf[260]) {
    uint64_t s, t;
    if (!path || !path[0]) return path;
    if (!owner.ip && !owner.no && stat_of(path, &s, &t)) return path;
    copy_path(key_of(path, owner), path, buf);
    return owner.ip || owner.no || stat_of(buf, &s, &t) ? buf : path;
}

static void want_close(Want* w, bool gone) {
    if (w->f) {
        wchar_t p[260];
        CloseHandle(w->f);
        w->f = NULL;
        copy_path(w->key, w->path, p);
        wcscat(p, L"~");
        if (gone) DeleteFileW(p);
    }
    w->from = -1;
}

static void want(const wchar_t* path, RataOwner o) {
    if (!path[0] || !allowed(path)) return;
    const uint64_t k = key_of(path, o);
    for (int i = 0; i < g_wants; ++i) if (g_want[i].key == k) { g_want[i].seen = true; return; }
    if (!o.ip && !o.no) {
        uint64_t s, t;
        if (stat_of(path, &s, &t)) return;       /* it is in this computer too */
    }
    if (g_wants == MAX_WANTS) return;
    Want* w = &g_want[g_wants++];
    memset(w, 0, sizeof(*w));
    w->key = k; w->owner = o; w->from = -1; w->seen = true;
    wcsncpy(w->path, path, 259);
}

void rata_files_sync(RataShare* sh, const RataAppState* st) {
    static DWORD last;
    const RataOwner any = { 0u, 0u };
    const DWORD now = GetTickCount();
    if (!sh || !rata_share_ready(sh) || now - last < 250u) return;
    last = now;
    for (int i = 0; i < g_wants; ++i) g_want[i].seen = false;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used && !nd->parked) continue;
        if (nd->kind == RATA_NODE_SCREEN && wcsncmp(nd->dev_id, L"IMG:", 4) == 0 && !rata_share_mine(nd->owner)) want(nd->dev_id + 4, nd->owner);
        if (nd->kind == RATA_NODE_VIDEO_PROC) want(nd->vc_lut_path, any);
        if (nd->kind == RATA_NODE_AUDIO_PROC) want(nd->at_midi_path, any);
    }
    for (int i = 0; i < g_wants; ++i) {
        Want* w = &g_want[i];
        const bool owned = w->owner.ip || w->owner.no;
        const int  to    = owned ? rata_share_owner(sh, w->owner) : -1;
        if (w->from >= 0 && (!w->seen || !rata_share_person(sh, w->from) || now - w->asked > 15000u)) want_close(w, true);
        if (!w->seen) { *w = g_want[--g_wants]; i--; continue; }
        if (w->from >= 0 || (owned && to < 0) || (w->same && !owned) || (w->asked && now - w->asked < AGAIN_MS)) continue;
        Ask a;
        wchar_t p[260];
        memset(&a, 0, sizeof(a));
        copy_path(w->key, w->path, p);
        stat_of(p, &a.size, &a.time);
        a.key = w->key; a.owner = w->owner;
        wcscpy(a.path, w->path);
        rata_share_send(sh, to, F_ASK, &a, sizeof(a), false);
        w->asked = now ? now : 1u;
    }
}

/* Only what the map says, so nothing else of this computer can be asked for */
static bool on_map(const RataAppState* st, const wchar_t* path, RataOwner o) {
    if (!allowed(path)) return false;
    const bool owned = o.ip || o.no;
    if (owned && !rata_share_mine(o)) return false;
    for (int i = 0; i < rata_top.nodes; ++i) {
        const RataNode* nd = &st->nodes[i];
        if (!nd->used && !nd->parked) continue;
        if (owned ? nd->kind == RATA_NODE_SCREEN && rata_share_mine(nd->owner) && wcsncmp(nd->dev_id, L"IMG:", 4) == 0 && wcscmp(nd->dev_id + 4, path) == 0
                  : (nd->kind == RATA_NODE_VIDEO_PROC && wcscmp(nd->vc_lut_path, path) == 0) || (nd->kind == RATA_NODE_AUDIO_PROC && wcscmp(nd->at_midi_path, path) == 0)) return true;
    }
    return false;
}

static void get_part(RataShare* sh, Want* w) {
    Get g;
    memset(&g, 0, sizeof(g));
    g.key = w->key; g.at = w->at; g.owner = w->owner;
    wcscpy(g.path, w->path);
    w->asked = GetTickCount() | 1u;
    rata_share_send(sh, w->from, F_GET, &g, sizeof(g), false);
}

bool rata_files_msg(RataShare* sh, const RataAppState* st, int from, uint8_t type, const uint8_t* data, uint32_t len) {
    const RataOwner none = { 0u, 0u };
    Want* w = NULL;
    uint64_t key = 0u;
    if (len >= 8u) memcpy(&key, data, 8u);
    for (int i = 0; i < g_wants; ++i) if (g_want[i].key == key) w = &g_want[i];
    if (type == F_ASK && len == sizeof(Ask)) {
        Ask  a;
        Have h;
        wchar_t b[260];
        memcpy(&a, data, sizeof(a));
        a.path[259] = L'\0';
        if (!on_map(st, a.path, a.owner)) return false;
        memset(&h, 0, sizeof(h));
        h.key = a.key;
        if (!stat_of(rata_files_here(a.path, none, b), &h.size, &h.time) || !h.size || h.size > MAX_SIZE) return false;
        if (h.size == a.size && h.time == a.time) h.size = 0u;
        rata_share_send(sh, from, F_HAVE, &h, sizeof(h), false);
    } else if (type == F_HAVE && len == sizeof(Have) && w && w->from < 0) {
        Have h;
        wchar_t p[260];
        memcpy(&h, data, sizeof(h));
        w->same = h.size == 0u;
        if (w->same || h.size > MAX_SIZE) return false;
        copy_path(w->key, w->path, p);
        wcscat(p, L"~");
        w->f = CreateFileW(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
        if (w->f == INVALID_HANDLE_VALUE) { w->f = NULL; return false; }
        w->from = from; w->size = h.size; w->time = h.time; w->at = 0u;
        get_part(sh, w);
    } else if (type == F_GET && len == sizeof(Get)) {
        Get g;
        wchar_t b[260];
        memcpy(&g, data, sizeof(g));
        g.path[259] = L'\0';
        if (!on_map(st, g.path, g.owner)) return false;
        uint8_t* m = (uint8_t*)malloc(sizeof(Get) + PART);
        HANDLE   f = CreateFileW(rata_files_here(g.path, none, b), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
        LARGE_INTEGER at;
        DWORD n = 0;
        at.QuadPart = (LONGLONG)g.at;
        if (m && f != INVALID_HANDLE_VALUE && SetFilePointerEx(f, at, NULL, FILE_BEGIN) && ReadFile(f, m + sizeof(Get), PART, &n, NULL)) {
            memcpy(m, &g, sizeof(Get));
            rata_share_send(sh, from, F_PART, m, (uint32_t)sizeof(Get) + n, false);
        }
        if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
        free(m);
    } else if (type == F_PART && len >= sizeof(Get) && w && w->from == from && w->f) {
        Get g;
        memcpy(&g, data, sizeof(g));
        const uint32_t n = len - (uint32_t)sizeof(Get);
        DWORD done = 0;
        if (g.at != w->at) return false;
        if (!n || w->at + n > w->size || !WriteFile(w->f, data + sizeof(Get), n, &done, NULL) || done != n) { want_close(w, true); return false; }   /* it changed meanwhile: asked again */
        w->at += n;
        if (w->at < w->size) { get_part(sh, w); return false; }
        wchar_t p[260], t[260];
        FILETIME ft = { (DWORD)w->time, (DWORD)(w->time >> 32) };
        SetFileTime(w->f, NULL, NULL, &ft);
        want_close(w, false);
        copy_path(w->key, w->path, p);
        swprintf(t, 260, L"%ls~", p);
        if (!MoveFileExW(t, p, MOVEFILE_REPLACE_EXISTING)) { DeleteFileW(t); return false; }
        w->same = true;
        rata_lut_refresh(w->path);
        return true;
    }
    return false;
}

void rata_files_end(void) {
    for (int i = 0; i < g_wants; ++i) want_close(&g_want[i], true);
    g_wants = 0;
}
