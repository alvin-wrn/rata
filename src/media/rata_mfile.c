#include "media/rata_mfile.h"

#include <stdlib.h>
#include <string.h>

#define MF_BUF (1u << 20)

bool rata_mf_open(RataMFile* f, const wchar_t* path) {
    memset(f, 0, sizeof(*f));
    f->h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS,
                       FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    if (f->h == INVALID_HANDLE_VALUE) { f->h = NULL; return false; }
    f->buf = (uint8_t*)malloc(MF_BUF);
    if (!f->buf) { CloseHandle(f->h); f->h = NULL; return false; }
    f->cap = MF_BUF;
    return true;
}

static bool mf_flush(RataMFile* f) {
    if (f->failed) { f->pos += f->len; f->len = 0; return false; }
    size_t off = 0;
    while (off < f->len) {
        DWORD chunk = (DWORD)((f->len - off) > 0x40000000u ? 0x40000000u : (f->len - off)), wr = 0;
        if (!WriteFile(f->h, f->buf + off, chunk, &wr, NULL) || wr != chunk) { f->failed = true; break; }
        off += chunk;
    }
    f->pos += f->len;
    f->len = 0;
    return !f->failed;
}

bool rata_mf_write(RataMFile* f, const void* p, size_t n) {
    if (!f->h) return false;
    const uint8_t* s = (const uint8_t*)p;
    while (n > 0) {
        if (f->len == f->cap && !mf_flush(f)) return false;
        size_t k = f->cap - f->len;
        if (k > n) k = n;
        memcpy(f->buf + f->len, s, k);
        f->len += k;
        s += k;
        n -= k;
    }
    return !f->failed;
}

uint64_t rata_mf_tell(const RataMFile* f) { return f->pos + f->len; }

bool rata_mf_patch(RataMFile* f, uint64_t at, const void* p, size_t n) {
    if (!f->h) return false;
    if (at >= f->pos && at + n <= f->pos + f->len) {   /* still buffered */
        memcpy(f->buf + (at - f->pos), p, n);
        return true;
    }
    if (!mf_flush(f)) return false;
    LARGE_INTEGER li, end;
    li.QuadPart = (LONGLONG)at;
    end.QuadPart = (LONGLONG)f->pos;
    DWORD wr = 0;
    if (!SetFilePointerEx(f->h, li, NULL, FILE_BEGIN) || !WriteFile(f->h, p, (DWORD)n, &wr, NULL) || wr != n ||
        !SetFilePointerEx(f->h, end, NULL, FILE_BEGIN)) {
        f->failed = true;
        return false;
    }
    return true;
}

bool rata_mf_close(RataMFile* f) {
    if (!f->h) return false;
    bool ok = mf_flush(f);
    if (!CloseHandle(f->h)) ok = false;
    free(f->buf);
    ok = ok && !f->failed;
    memset(f, 0, sizeof(*f));
    return ok;
}
