#define COBJMACROS
#include "ui/rata_shot.h"
#include "media/rata_jpeg.h"
#include "media/rata_webp.h"

#include <objbase.h>
#include <wincodec.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct RataShot {
    RataSurface s;
    RataShotFormat fmt;
    wchar_t     path[MAX_PATH];
    HWND        hwnd;
    UINT        msg;
    HANDLE      thread;
    bool        ok;
};

#define SHOT_ROWS 64

static bool write_rows(IWICBitmapFrameEncode* fr, const RataSurface* s, UINT w, UINT h) {
    UINT     stride = (w * 3u + 3u) & ~3u;
    uint8_t* b = (uint8_t*)malloc((size_t)stride * SHOT_ROWS);
    bool     ok = b != NULL;
    for (UINT y = 0; ok && y < h; y += SHOT_ROWS) {
        UINT n = h - y < SHOT_ROWS ? h - y : SHOT_ROWS;
        for (UINT r = 0; r < n; ++r) {
            const uint32_t* src = s->px + (size_t)(y + r) * (size_t)w;
            uint8_t*        d   = b + (size_t)r * (size_t)stride;
            for (UINT x = 0; x < w; ++x, d += 3) {
                d[0] = (uint8_t)src[x];
                d[1] = (uint8_t)(src[x] >> 8);
                d[2] = (uint8_t)(src[x] >> 16);
            }
        }
        ok = SUCCEEDED(IWICBitmapFrameEncode_WritePixels(fr, n, stride, stride * n, b));
    }
    free(b);
    return ok;
}

static bool write_png(const RataShot* j, UINT k, UINT w, UINT h) {
    const RataSurface*     s   = &j->s;
    IWICImagingFactory*    fac = NULL;
    IWICStream*            st  = NULL;
    IWICBitmapEncoder*     enc = NULL;
    IWICBitmapFrameEncode* fr  = NULL;
    WICPixelFormatGUID     pf  = GUID_WICPixelFormat24bppBGR;
    bool ok = SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void**)&fac)) &&
              SUCCEEDED(IWICImagingFactory_CreateStream(fac, &st)) &&
              SUCCEEDED(IWICStream_InitializeFromFilename(st, j->path, GENERIC_WRITE)) &&
              SUCCEEDED(IWICImagingFactory_CreateEncoder(fac, &GUID_ContainerFormatPng, NULL, &enc)) &&
              SUCCEEDED(IWICBitmapEncoder_Initialize(enc, (IStream*)st, WICBitmapEncoderNoCache)) &&
              SUCCEEDED(IWICBitmapEncoder_CreateNewFrame(enc, &fr, NULL)) &&
              SUCCEEDED(IWICBitmapFrameEncode_Initialize(fr, NULL)) &&
              SUCCEEDED(IWICBitmapFrameEncode_SetSize(fr, w, h)) &&
              SUCCEEDED(IWICBitmapFrameEncode_SetResolution(fr, 96.0 * k, 96.0 * k)) &&
              SUCCEEDED(IWICBitmapFrameEncode_SetPixelFormat(fr, &pf)) && IsEqualGUID(&pf, &GUID_WICPixelFormat24bppBGR) &&
              write_rows(fr, s, w, h) &&
              SUCCEEDED(IWICBitmapFrameEncode_Commit(fr)) &&
              SUCCEEDED(IWICBitmapEncoder_Commit(enc));
    bool made = st != NULL;
    if (fr)  IWICBitmapFrameEncode_Release(fr);
    if (enc) IWICBitmapEncoder_Release(enc);
    if (st)  IWICStream_Release(st);
    if (fac) IWICImagingFactory_Release(fac);
    if (!ok && made) DeleteFileW(j->path);
    return ok;
}

static bool write_jpeg(const RataShot* j, int w, int h) {
    RataJpegEnc*   e = rata_jpeg_create(w, h, 100, RATA_JPEG_444, 0);
    const uint8_t* b = NULL;
    size_t         n = e ? rata_jpeg_encode_bgra(e, (const uint8_t*)j->s.px, w * 4, &b) : 0;
    FILE*          f = n ? _wfopen(j->path, L"wb") : NULL;
    bool           ok = f && fwrite(b, 1, n, f) == n;
    if (f) {
        ok = fclose(f) == 0 && ok;
        if (!ok) DeleteFileW(j->path);
    }
    rata_jpeg_destroy(e);
    return ok;
}

static DWORD WINAPI shot_thread(void* arg) {
    RataShot* j = (RataShot*)arg;
    const int k = j->s.scale > 1 ? j->s.scale : 1, w = j->s.w * k, h = j->s.h * k;
    if (j->fmt == RATA_SHOT_WEBP)      j->ok = rata_webp_write(j->path, j->s.px, w, h);
    else if (j->fmt == RATA_SHOT_JPEG) j->ok = write_jpeg(j, w, h);
    else {
        HRESULT hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
        j->ok = write_png(j, (UINT)k, (UINT)w, (UINT)h);
        if (SUCCEEDED(hr)) CoUninitialize();
    }
    PostMessageW(j->hwnd, j->msg, 0, 0);
    return 0;
}

RataShot* rata_shot_save(RataSurface* s, RataShotFormat fmt, const wchar_t* path, HWND hwnd, UINT msg) {
    RataShot* j = (RataShot*)calloc(1, sizeof(*j));
    if (!j || wcslen(path) >= MAX_PATH) { free(j); rata_surface_free(s); return NULL; }
    GdiFlush();
    j->s = *s;
    memset(s, 0, sizeof(*s));
    j->fmt = fmt;
    wcscpy(j->path, path);
    j->hwnd   = hwnd;
    j->msg    = msg;
    j->thread = CreateThread(NULL, 0, shot_thread, j, 0, NULL);
    if (!j->thread) { rata_surface_free(&j->s); free(j); return NULL; }
    return j;
}

bool rata_shot_finish(RataShot* j) {
    if (!j) return false;
    WaitForSingleObject(j->thread, INFINITE);
    CloseHandle(j->thread);
    bool ok = j->ok;
    rata_surface_free(&j->s);
    free(j);
    return ok;
}
