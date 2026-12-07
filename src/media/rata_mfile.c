#include "media/rata_mfile.h"

#include <stdlib.h>
#include <string.h>

#define MF_BUF     (1u << 20)
#define MF_SYNC_MS 3000u

#ifdef RATA_MF_TEST
uint64_t rata_mf_test_full = 0;      /* tests: the disk is full past this many bytes of a file */
#endif

/* Own handle: a flush through the writing one would hold every write back until it is done */
static DWORD WINAPI sync_thread(void* arg) {
    RataMFile* f = (RataMFile*)arg;
    while (WaitForSingleObject(f->sync_stop, MF_SYNC_MS) == WAIT_TIMEOUT) FlushFileBuffers(f->sync_h);
    return 0;
}

bool rata_mf_open(RataMFile* f, const wchar_t* path) {
    memset(f, 0, sizeof(*f));
    f->h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, CREATE_NEW,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f->h == INVALID_HANDLE_VALUE) { f->h = NULL; return false; }
    f->buf = (uint8_t*)malloc(MF_BUF);
    if (!f->buf) { CloseHandle(f->h); f->h = NULL; DeleteFileW(path); SetLastError(ERROR_NOT_ENOUGH_MEMORY); return false; }
    f->cap = MF_BUF;
    f->sync_h = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f->sync_h == INVALID_HANDLE_VALUE) f->sync_h = NULL;
    f->sync_stop = f->sync_h ? CreateEventW(NULL, TRUE, FALSE, NULL) : NULL;
    if (f->sync_stop) f->sync_thread = CreateThread(NULL, 0, sync_thread, f, 0, NULL);
    return true;
}

static bool raw_write(RataMFile* f, const void* p, DWORD n, uint64_t at) {
    DWORD wr = 0;
#ifdef RATA_MF_TEST
    if (rata_mf_test_full && at + n > rata_mf_test_full) { SetLastError(ERROR_DISK_FULL); return false; }
#else
    (void)at;
#endif
    return WriteFile(f->h, p, n, &wr, NULL) && wr == n;
}

bool rata_mf_flush(RataMFile* f) {
    if (f->failed) { f->pos += f->len; f->len = 0; return false; }
    size_t off = 0, piece = f->len;
    while (off < f->len) {
        size_t k = f->len - off;
        if (k > piece) k = piece;
        if (!raw_write(f, f->buf + off, (DWORD)k, f->pos + off)) {
            /* Again in small pieces: a full disk still takes part of the buffer */
            DWORD e = GetLastError();
            LARGE_INTEGER li;
            li.QuadPart = (LONGLONG)(f->pos + off);
            if (piece > 65536u && SetFilePointerEx(f->h, li, NULL, FILE_BEGIN)) { piece = 65536u; continue; }
            f->failed = true;
            f->error  = e;
            break;
        }
        off += k;
        if (f->pos + off > f->disk) f->disk = f->pos + off;
    }
    f->pos += f->len;
    f->len = 0;
    if (f->failed) SetLastError(f->error);
    return !f->failed;
}

bool rata_mf_write(RataMFile* f, const void* p, size_t n) {
    if (!f->h) return false;
    const uint8_t* s = (const uint8_t*)p;
    while (n > 0) {
        if (f->len == f->cap && !rata_mf_flush(f)) return false;
        size_t k = f->cap - f->len;
        if (k > n) k = n;
        memcpy(f->buf + f->len, s, k);
        f->len += k;
        s += k;
        n -= k;
    }
    if (f->failed) SetLastError(f->error);
    return !f->failed;
}

uint64_t rata_mf_tell(const RataMFile* f) { return f->pos + f->len; }

bool rata_mf_patch(RataMFile* f, uint64_t at, const void* p, size_t n) {
    if (!f->h) return false;
    if (at >= f->pos && at + n <= f->pos + f->len) {   /* still buffered */
        memcpy(f->buf + (at - f->pos), p, n);
        return true;
    }
    rata_mf_flush(f);
    if (at + n > f->disk) return false;
    LARGE_INTEGER li, end;
    li.QuadPart  = (LONGLONG)at;
    end.QuadPart = (LONGLONG)f->pos;
    bool ok = SetFilePointerEx(f->h, li, NULL, FILE_BEGIN) && raw_write(f, p, (DWORD)n, at);
    if (!ok && !f->failed) { f->error = GetLastError(); f->failed = true; }
    if (!f->failed && !SetFilePointerEx(f->h, end, NULL, FILE_BEGIN)) { f->error = GetLastError(); f->failed = true; ok = false; }
    return ok;
}

bool rata_mf_rewind(RataMFile* f, uint64_t at) {
    if (!f->h) return false;
    if (!f->failed) rata_mf_flush(f);
    LARGE_INTEGER li;
    li.QuadPart = (LONGLONG)at;
    if (at > f->disk || !SetFilePointerEx(f->h, li, NULL, FILE_BEGIN)) return false;
    f->len    = 0;
    f->pos    = at;
    f->failed = false;
    f->cut    = true;
    return true;
}

bool rata_mf_close(RataMFile* f) {
    if (!f->h) return false;
    if (f->sync_thread) {
        SetEvent(f->sync_stop);
        WaitForSingleObject(f->sync_thread, INFINITE);
        CloseHandle(f->sync_thread);
    }
    if (f->sync_stop) CloseHandle(f->sync_stop);
    if (f->sync_h)    CloseHandle(f->sync_h);
    bool ok = rata_mf_flush(f);
    if (f->cut && ok) SetEndOfFile(f->h);            /* the pointer is at the end of what counts */
    if (!CloseHandle(f->h)) ok = false;
    free(f->buf);
    memset(f, 0, sizeof(*f));
    return ok;
}
