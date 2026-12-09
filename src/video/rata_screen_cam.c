/* Cameras (Media Foundation): their modes and controls, their pictures to BGRA, and the thread of each. */
#include "video/rata_screen_int.h"

/* When a camera took a picture (QPC): its driver's own time, or the time of the stream where that runs on the system
 * clock; otherwise the moment it arrived */
static LONG64 cam_sample_qpc(IMFSample* smp, LONGLONG ts, LONG64 now) {
    static const GUID kDeviceTime = { 0x8F3E35E7, 0x2DCD, 0x4887, { 0x86, 0x22, 0x2A, 0x58, 0xBA, 0xA6, 0x52, 0xB0 } };
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    UINT64   dev = 0;
    LONGLONG t[2] = { SUCCEEDED(IMFSample_GetUINT64(smp, &kDeviceTime, &dev)) ? (LONGLONG)dev : 0, ts };
    for (int i = 0; i < 2; i++) {
        LONG64 q = (LONG64)((double)t[i] * ((double)f.QuadPart / 1e7));
        if (t[i] > 0 && q <= now && now - q < f.QuadPart) return q;
    }
    return now;
}

/* How the pixels of an opened camera lie and what their colours mean */
typedef struct CamPix {
    UINT32 w, h;
    INT32  stride;
    GUID   sub;
    UINT32 matrix, range;           /* MF_MT_YUV_MATRIX, MF_MT_VIDEO_NOMINAL_RANGE; 0 = not said */
    UINT32 mfps;
} CamPix;

static const GUID kMF_MtYuvMatrix  = { 0x3e23d450, 0x2c75, 0x4d25, { 0xa0, 0x0e, 0xb9, 0x16, 0x70, 0xd1, 0x23, 0x27 } };
static const GUID kMF_MtRange      = { 0xc21b8ee5, 0xb956, 0x4071, { 0x8d, 0xaf, 0x32, 0x5e, 0xdf, 0x5c, 0xab, 0x11 } };
static const GUID kMF_MtFrameRate  = { 0xc459a2e8, 0x3d2c, 0x4e44, { 0xb1, 0x32, 0xfe, 0xe5, 0x15, 0x6c, 0x7b, 0xb0 } };

static bool guid_is(const GUID* a, const GUID* b) { return memcmp(a, b, sizeof(GUID)) == 0; }

static uint32_t cam_mfps(IMFMediaType* mt) {
    UINT64 fr = 0;
    if (FAILED(IMFMediaType_GetUINT64(mt, &kMF_MtFrameRate, &fr)) || !(UINT32)fr) return 0;
    return (uint32_t)(((fr >> 32) * 1000u + (UINT32)fr / 2u) / (UINT32)fr);
}

static void cam_read_media_info(IMFSourceReader* reader, CamPix* p) {
    IMFMediaType* cur = NULL;
    if (FAILED(IMFSourceReader_GetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, &cur)) || !cur) return;
    GUID sub = kMF_VidRGB32;
    IMFMediaType_GetGUID(cur, &kMF_MtSub, &sub);
    p->sub = sub;
    UINT64 fs = 0;
    if (SUCCEEDED(IMFMediaType_GetUINT64(cur, &kMF_MtFSize, &fs))) {
        UINT32 w = (UINT32)(fs >> 32), h = (UINT32)(fs & 0xFFFFFFFFu);
        if (w >= 16u && h >= 16u) { p->w = w; p->h = h; }
    }
    UINT32 st_u = 0;
    if (SUCCEEDED(IMFMediaType_GetUINT32(cur, &kMF_MtDefStride, &st_u)) && st_u != 0u) p->stride = (INT32)st_u;
    else if (guid_is(&sub, &kMF_VidYUY2))  p->stride = (INT32)(p->w * 2u);
    else if (guid_is(&sub, &kMF_VidNV12))  p->stride = (INT32)p->w;
    else if (guid_is(&sub, &kMF_VidRGB24)) p->stride = (INT32)(p->w * 3u);
    else                                   p->stride = (INT32)(p->w * 4u);
    p->matrix = p->range = 0;
    IMFMediaType_GetUINT32(cur, &kMF_MtYuvMatrix, &p->matrix);
    IMFMediaType_GetUINT32(cur, &kMF_MtRange, &p->range);
    p->mfps = cam_mfps(cur);
    IMFMediaType_Release(cur);
}

static uint8_t cam_fmt_of(const GUID* sub) {
    if (guid_is(sub, &kMF_VidNV12)) return RATA_CAMF_NV12;
    if (guid_is(sub, &kMF_VidYUY2)) return RATA_CAMF_YUY2;
    if (guid_is(sub, &kMF_VidRGB32) || guid_is(sub, &kMF_VidARGB32) || guid_is(sub, &kMF_VidRGB24)) return RATA_CAMF_RGB;
    if (sub->Data1 == MAKEFOURCC('M', 'J', 'P', 'G')) return RATA_CAMF_MJPG;
    if (sub->Data1 == MAKEFOURCC('H', '2', '6', '4')) return RATA_CAMF_H264;
    return RATA_CAMF_AUTO;
}

/* The offered mode nearest to what is asked: the size first, then the format, then the rate. What is
   left on Auto stays near the camera's own mode (the first), fast up to 60 fps and not compressed.
   -1 when everything is on Auto: the camera is not touched. */
static int cam_pick_mode(const CamMode* m, int n, const float* v) {
    int ri = (int)v[RATA_CAM_RES], fi = (int)v[RATA_CAM_FPS], fmt = (int)v[RATA_CAM_FMT];
    if (ri < 0 || ri >= RATA_CAM_RES_N)  ri = 0;
    if (fi < 0 || fi >= RATA_CAM_FPS_N)  fi = 0;
    if (fmt < 0 || fmt >= RATA_CAMF_COUNT) fmt = 0;
    if ((!ri && !fi && !fmt) || n < 1) return -1;
    int ww = ri ? rata_cam_res[ri][0] : m[0].w, wh = ri ? rata_cam_res[ri][1] : m[0].h, best = -1;
    double bs = 0.0;
    for (int i = 0; i < n; i++) {
        double size = fabs((double)m[i].w - ww) + fabs((double)m[i].h - wh);
        double form = fmt ? (m[i].fmt == fmt ? 0.0 : 1.0)
                          : (m[i].fmt == RATA_CAMF_NV12 ? 0.0 : m[i].fmt == RATA_CAMF_YUY2 || m[i].fmt == RATA_CAMF_RGB ? 0.1 : m[i].fmt == RATA_CAMF_MJPG ? 0.2 : 0.3);
        double fps  = (double)m[i].mfps / 1000.0;
        double rate = fi ? fabs(fps - rata_cam_fps[fi]) : fabs(60.0 - fps);
        double s = size * 1e6 + (fmt ? form * 1e4 + rate * 10.0 : rate * 10.0 + form);
        if (best < 0 || s < bs) { best = i; bs = s; }
    }
    return best;
}

/* Controls: which interface and property each one is */
static const struct { uint8_t amp, prop; } kCamCtl[RATA_CAMC_COUNT] = {
    { 0, 4 }, { 0, 5 }, { 1, 9 }, { 1, 8 }, { 0, 6 }, { 1, 7 }, { 1, 0 }, { 1, 1 }, { 1, 3 }, { 1, 2 }, { 1, 5 }, { 1, 4 }, { 0, 3 }, { 0, 0 }, { 0, 1 }
};
static const GUID kIID_CamControl = { 0xC6E13370, 0x30AC, 0x11d0, { 0xA1, 0x8C, 0x00, 0xA0, 0xC9, 0x11, 0x89, 0x56 } };
static const GUID kIID_ProcAmp    = { 0xC6E13360, 0x30AC, 0x11d0, { 0xA1, 0x8C, 0x00, 0xA0, 0xC9, 0x11, 0x89, 0x56 } };

/* Sets the controls that differ between have and want; one whose switch goes off returns to automatic, or to
   the driver's default. have: what was set so far (all off after opening). Returns the controls the camera has. */
static uint32_t cam_apply_ctls(IMFMediaSource* src, const float* want, float* have) {
    IAMCameraControl* cc = NULL;
    IAMVideoProcAmp*  pa = NULL;
    uint32_t has = 0;
    IMFMediaSource_QueryInterface(src, &kIID_CamControl, (void**)&cc);
    IMFMediaSource_QueryInterface(src, &kIID_ProcAmp, (void**)&pa);
    for (int k = 0; k < RATA_CAMC_COUNT; k++) {
        long lo = 0, hi = 0, step = 0, def = 0, caps = 0;
        int  p = kCamCtl[k].prop, io = RATA_CAM_CTL + 2 * k;
        HRESULT hr = E_FAIL;
        if (kCamCtl[k].amp) { if (pa) hr = IAMVideoProcAmp_GetRange(pa, p, &lo, &hi, &step, &def, &caps); }
        else                { if (cc) hr = IAMCameraControl_GetRange(cc, p, &lo, &hi, &step, &def, &caps); }
        if (FAILED(hr) || hi <= lo) continue;
        has |= 1u << k;
        bool on = want[io] >= 0.5f, was = have[io] >= 0.5f;
        if (!on && !was) continue;
        if (on && was && want[io + 1] == have[io + 1]) continue;
        long val = def, flags = (caps & 1) ? 1 : 2;       /* 1 = automatic, 2 = manual */
        if (on) {
            if (step < 1) step = 1;
            double f = want[io + 1] * 0.01;
            f = f < 0.0 ? 0.0 : f > 1.0 ? 1.0 : f;
            val = lo + (long)llround(f * (double)(hi - lo) / (double)step) * step;
            if (val > hi) val = hi;
            flags = 2;
        }
        if (kCamCtl[k].amp) IAMVideoProcAmp_Set(pa, p, val, flags);
        else                IAMCameraControl_Set(cc, p, val, flags);
        have[io]     = want[io];
        have[io + 1] = want[io + 1];
    }
    if (cc) IAMCameraControl_Release(cc);
    if (pa) IAMVideoProcAmp_Release(pa);
    return has;
}

/* Notes the modes the camera offers, sets the one asked for and a format RATA can read */
static void cam_set_mode(const wchar_t* dev_id, IMFSourceReader* reader, bool use_vp, const float* v) {
    CamMode modes[CAM_MODES];
    uint8_t idx[CAM_MODES];
    int n = 0;
    for (DWORD i = 0; i < 256u && n < CAM_MODES; i++) {
        IMFMediaType* mt = NULL;
        if (FAILED(IMFSourceReader_GetNativeMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, i, &mt)) || !mt) break;
        UINT64 fs = 0;
        GUID sub;
        memset(&sub, 0, sizeof(sub));
        IMFMediaType_GetGUID(mt, &kMF_MtSub, &sub);
        if (SUCCEEDED(IMFMediaType_GetUINT64(mt, &kMF_MtFSize, &fs)) && (fs >> 32) >= 16u && (fs >> 32) < 65536u && (UINT32)fs >= 16u && (UINT32)fs < 65536u) {
            CamMode m = { (uint16_t)(fs >> 32), (uint16_t)fs, cam_mfps(mt), cam_fmt_of(&sub) };
            idx[n] = (uint8_t)i;
            modes[n++] = m;
        }
        IMFMediaType_Release(mt);
    }
    cam_use_lock();
    CamUseEntry* e = cam_use_find(dev_id, true);
    if (e) { memcpy(e->modes, modes, (size_t)n * sizeof(CamMode)); e->n_modes = n; }
    LeaveCriticalSection(&g_cam_use_lock);

    int pick = cam_pick_mode(modes, n, v);
    if (pick >= 0) {
        IMFMediaType* mt = NULL;
        if (SUCCEEDED(IMFSourceReader_GetNativeMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, idx[pick], &mt)) && mt) {
            HRESULT hr = IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, mt);
            CAM_DBG("[cam] mode %ux%u %u.%03u fps fmt %u hr=%08lx\n", modes[pick].w, modes[pick].h, modes[pick].mfps / 1000u, modes[pick].mfps % 1000u, modes[pick].fmt, (unsigned long)hr);
            (void)hr;
            IMFMediaType_Release(mt);
        }
    }
    const GUID* fmts_vp[4]   = { &kMF_VidRGB32, &kMF_VidARGB32, &kMF_VidYUY2, &kMF_VidNV12 };
    const GUID* fmts_novp[4] = { &kMF_VidARGB32, &kMF_VidYUY2, &kMF_VidNV12, &kMF_VidRGB32 };
    const GUID* const* fmts  = use_vp ? fmts_vp : fmts_novp;
    /* with the size and rate of the mode first: without them the reader may choose another one */
    for (int pass = pick >= 0 ? 0 : 1; pass < 2; pass++) {
        for (int k = 0; k < 4; k++) {
            IMFMediaType* mt_try = NULL;
            if (FAILED(MFCreateMediaType(&mt_try)) || !mt_try) continue;
            IMFMediaType_SetGUID(mt_try, &kMF_MtMajor, &kMF_TypeVid);
            IMFMediaType_SetGUID(mt_try, &kMF_MtSub,   fmts[k]);
            if (pass == 0) {
                IMFMediaType_SetUINT64(mt_try, &kMF_MtFSize, ((UINT64)modes[pick].w << 32) | modes[pick].h);
                if (modes[pick].mfps) IMFMediaType_SetUINT64(mt_try, &kMF_MtFrameRate, ((UINT64)modes[pick].mfps << 32) | 1000u);
            }
            HRESULT hr_mt = IMFSourceReader_SetCurrentMediaType(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM, NULL, mt_try);
            IMFMediaType_Release(mt_try);
            if (SUCCEEDED(hr_mt)) return;
        }
    }
}

/* Opens the camera in the mode nearest to v (settings of the source) */
static bool cam_open_source(const wchar_t* dev_id, bool use_vp, bool prefer_devsrc, const float* v,
                            IMFMediaSource** out_src, IMFSourceReader** out_reader, CamPix* pix, HRESULT* out_hr) {
    *out_src = NULL; *out_reader = NULL;
    *out_hr = E_FAIL;
    const wchar_t* key = (dev_id && wcsncmp(dev_id, L"CAM:", 4) == 0) ? (dev_id + 4) : L"";
    size_t key_len = wcslen(key);

    IMFAttributes* enum_attr = NULL;
    if (FAILED(MFCreateAttributes(&enum_attr, 1)) || !enum_attr) return false;
    IMFAttributes_SetGUID(enum_attr, &kMF_DevSrcType, &kMF_VidCapGuid);

    IMFActivate** acts = NULL;
    UINT32 cnt = 0;
    HRESULT hr = MFEnumDeviceSources(enum_attr, &acts, &cnt);
    IMFAttributes_Release(enum_attr);
    CAM_DBG("[cam] enum hr=%08lx count=%u key=%ls\n", (unsigned long)hr, cnt, key);
    if (FAILED(hr) || !acts || cnt == 0u) {
        if (acts) CoTaskMemFree(acts);
        *out_hr = FAILED(hr) ? hr : MF_E_NOT_FOUND;
        return false;
    }

    int match_idx = -1;
    wchar_t match_sym[512] = L"";
    for (UINT32 i = 0; i < cnt; i++) {
        LPWSTR fname = NULL, slink = NULL;
        UINT32 fl = 0, sl = 0;
        IMFActivate_GetAllocatedString(acts[i], &kMF_VidCapFriendly, &fname, &fl);
        IMFActivate_GetAllocatedString(acts[i], &kMF_VidCapSymLink,  &slink, &sl);
        bool hit = false;
        if (key_len == 0u && i == 0u) {
            hit = true;
        } else if (key_len > 0u) {
            if (slink && _wcsnicmp(slink, key, key_len) == 0) hit = true;
            else if (fname && _wcsicmp(fname, key) == 0)     hit = true;
        }
        if (hit && match_idx < 0) {
            match_idx = (int)i;
            if (slink && slink[0]) {
                wcsncpy(match_sym, slink, 511);
                match_sym[511] = L'\0';
            }
        }
        if (fname) CoTaskMemFree(fname);
        if (slink) CoTaskMemFree(slink);
    }

    IMFMediaSource* src = NULL;
    if (match_idx >= 0) {
        if (prefer_devsrc && match_sym[0]) {
            IMFAttributes* d_attr = NULL;
            if (SUCCEEDED(MFCreateAttributes(&d_attr, 2)) && d_attr) {
                IMFAttributes_SetGUID(d_attr, &kMF_DevSrcType, &kMF_VidCapGuid);
                IMFAttributes_SetString(d_attr, &kMF_VidCapSymLink, match_sym);
                MFCreateDeviceSource(d_attr, &src);
                IMFAttributes_Release(d_attr);
            }
        }
        if (!src) {
            hr = IMFActivate_ActivateObject(acts[match_idx], &IID_IMFMediaSource, (void**)&src);
            if ((FAILED(hr) || !src) && match_sym[0]) {
                IMFAttributes* d_attr = NULL;
                if (SUCCEEDED(MFCreateAttributes(&d_attr, 2)) && d_attr) {
                    IMFAttributes_SetGUID(d_attr, &kMF_DevSrcType, &kMF_VidCapGuid);
                    IMFAttributes_SetString(d_attr, &kMF_VidCapSymLink, match_sym);
                    MFCreateDeviceSource(d_attr, &src);
                    IMFAttributes_Release(d_attr);
                }
            }
        }
    }
    for (UINT32 i = 0; i < cnt; i++) IMFActivate_Release(acts[i]);
    CoTaskMemFree(acts);
    CAM_DBG("[cam] match=%d activate hr=%08lx src=%p\n", match_idx, (unsigned long)hr, (void*)src);
    if (!src) {
        *out_hr = (match_idx < 0) ? MF_E_NOT_FOUND : (FAILED(hr) ? hr : E_FAIL);
        return false;
    }

    IMFAttributes* sr_attr = NULL;
    MFCreateAttributes(&sr_attr, 1);
    if (sr_attr) IMFAttributes_SetUINT32(sr_attr, &kMF_SrVidProc, use_vp ? 1u : 0u);
    IMFSourceReader* reader = NULL;
    hr = MFCreateSourceReaderFromMediaSource(src, sr_attr, &reader);
    if (sr_attr) IMFAttributes_Release(sr_attr);
    CAM_DBG("[cam] reader hr=%08lx\n", (unsigned long)hr);
    *out_hr = hr;
    if (FAILED(hr) || !reader) {
        IMFMediaSource_Shutdown(src);
        IMFMediaSource_Release(src);
        return false;
    }

    cam_set_mode(dev_id, reader, use_vp, v);
    pix->w = 1280u; pix->h = 720u; pix->stride = 1280 * 4; pix->sub = kMF_VidRGB32;
    cam_read_media_info(reader, pix);
    *out_src    = src;
    *out_reader = reader;
    return true;
}

/* A camera that does not say how its colours are coded: Rec. 709 from 720 lines up, 601 below, limited range
   (what Windows itself assumes, so both ways of opening a camera give the same picture) */
YuvK cam_yuv_k(UINT32 h, UINT32 matrix, UINT32 range) {
    if (matrix < 1u || matrix > 5u) matrix = h >= 720u ? 1u : 2u;
    double kr = matrix == 2u ? 0.299 : matrix == 3u ? 0.212 : matrix >= 4u ? 0.2627 : 0.2126;
    double kb = matrix == 2u ? 0.114 : matrix == 3u ? 0.087 : matrix >= 4u ? 0.0593 : 0.0722;
    double kg = 1.0 - kr - kb;
    bool full = range == 1u;
    double ys = full ? 1.0 : 255.0 / 219.0, cs = full ? 1.0 : 255.0 / 224.0;
    YuvK k;
    k.y0 = full ? 0 : 16;
    k.ky = (int)lround(ys * 16384.0);
    k.rv = (int)lround(cs * 2.0 * (1.0 - kr) * 2048.0);
    k.bu = (int)lround(cs * 2.0 * (1.0 - kb) * 2048.0);
    k.gu = (int)lround(cs * 2.0 * (1.0 - kb) * kb / kg * 2048.0);
    k.gv = (int)lround(cs * 2.0 * (1.0 - kr) * kr / kg * 2048.0);
    return k;
}

#define CAM_MAX_W 8192

/* cu, cv: chroma of each pixel pair times 4 (one more after the last), centred on the even pixel */
static void cam_yuv_row(const YuvK* kk, const uint8_t* restrict y, const int16_t* restrict cu, const int16_t* restrict cv,
                        uint32_t* restrict d, int w) {
    const YuvK k = *kk;
    int n = w / 2;
    for (int i = 0; i < n; i++) {
        int u0 = 2 * cu[i], v0 = 2 * cv[i], u1 = cu[i] + cu[i + 1], v1 = cv[i] + cv[i + 1];
        int a = (y[2 * i] - k.y0) * k.ky + 8192, b = (y[2 * i + 1] - k.y0) * k.ky + 8192;
        int r0 = (a + k.rv * v0) >> 14, g0 = (a - k.gu * u0 - k.gv * v0) >> 14, b0 = (a + k.bu * u0) >> 14;
        int r1 = (b + k.rv * v1) >> 14, g1 = (b - k.gu * u1 - k.gv * v1) >> 14, b1 = (b + k.bu * u1) >> 14;
        r0 = r0 < 0 ? 0 : r0; r0 = r0 > 255 ? 255 : r0;
        g0 = g0 < 0 ? 0 : g0; g0 = g0 > 255 ? 255 : g0;
        b0 = b0 < 0 ? 0 : b0; b0 = b0 > 255 ? 255 : b0;
        r1 = r1 < 0 ? 0 : r1; r1 = r1 > 255 ? 255 : r1;
        g1 = g1 < 0 ? 0 : g1; g1 = g1 > 255 ? 255 : g1;
        b1 = b1 < 0 ? 0 : b1; b1 = b1 > 255 ? 255 : b1;
        d[2 * i]     = 0xFF000000u | (uint32_t)r0 << 16 | (uint32_t)g0 << 8 | (uint32_t)b0;
        d[2 * i + 1] = 0xFF000000u | (uint32_t)r1 << 16 | (uint32_t)g1 << 8 | (uint32_t)b1;
    }
    if ((w & 1) && w > 1) d[w - 1] = d[w - 2];
}

static void cam_yuy2_to_bgra(const YuvK* k, const uint8_t* src, int src_stride, uint8_t* dst, int w, int h) {
    uint8_t y[CAM_MAX_W];
    int16_t cu[CAM_MAX_W / 2 + 1], cv[CAM_MAX_W / 2 + 1];
    if (w < 2 || w > CAM_MAX_W) return;
    int n = w / 2;
    for (int r = 0; r < h; r++) {
        const uint8_t* s = src + (size_t)r * (size_t)src_stride;
        for (int i = 0; i < n; i++) {
            y[2 * i]     = s[4 * i];
            y[2 * i + 1] = s[4 * i + 2];
            cu[i] = (int16_t)(4 * (s[4 * i + 1] - 128));
            cv[i] = (int16_t)(4 * (s[4 * i + 3] - 128));
        }
        cu[n] = cu[n - 1];
        cv[n] = cv[n - 1];
        cam_yuv_row(k, y, cu, cv, (uint32_t*)(void*)(dst + (size_t)r * (size_t)w * 4u), w);
    }
}

/* A chroma row lies between two rows of luma: three parts of the nearer one and one of the next */
void cam_nv12_planes(const YuvK* k, const uint8_t* src, const uint8_t* uvp, int src_stride, uint8_t* dst, int w, int h) {
    int16_t cu[CAM_MAX_W / 2 + 1], cv[CAM_MAX_W / 2 + 1];
    if (w < 2 || w > CAM_MAX_W) return;
    int n = w / 2, rows = h / 2;
    for (int r = 0; r < h; r++) {
        int near_r = r >> 1, far_r = (r & 1) ? near_r + 1 : near_r - 1;
        if (near_r > rows - 1) near_r = rows - 1;
        if (far_r < 0) far_r = 0;
        if (far_r > rows - 1) far_r = rows - 1;
        const uint8_t* a = uvp + (size_t)near_r * (size_t)src_stride;
        const uint8_t* b = uvp + (size_t)far_r * (size_t)src_stride;
        for (int i = 0; i < n; i++) {
            cu[i] = (int16_t)(3 * a[2 * i] + b[2 * i] - 512);
            cv[i] = (int16_t)(3 * a[2 * i + 1] + b[2 * i + 1] - 512);
        }
        cu[n] = cu[n - 1];
        cv[n] = cv[n - 1];
        cam_yuv_row(k, src + (size_t)r * (size_t)src_stride, cu, cv, (uint32_t*)(void*)(dst + (size_t)r * (size_t)w * 4u), w);
    }
}

static void cam_nv12_to_bgra(const YuvK* k, const uint8_t* src, int src_stride, uint8_t* dst, int w, int h) {
    cam_nv12_planes(k, src, src + (size_t)src_stride * (size_t)h, src_stride, dst, w, h);
}

static void cam_rgb24_to_bgra(const uint8_t* src, int src_stride, uint8_t* dst, int w, int h, bool bottom_up) {
    for (int y = 0; y < h; y++) {
        const uint8_t* sp = bottom_up ? (src + (size_t)(h - 1 - y) * (size_t)src_stride)
                                      : (src + (size_t)y * (size_t)src_stride);
        uint8_t* dp = dst + (size_t)y * (size_t)w * 4u;
        for (int x = 0; x < w; x++, sp += 3, dp += 4) {
            dp[0] = sp[0]; dp[1] = sp[1]; dp[2] = sp[2]; dp[3] = 255;
        }
    }
}

static void cam_copy_bgra_opaque(const uint8_t* src, int src_stride, uint8_t* dst, int w, int h, bool bottom_up) {
    for (int y = 0; y < h; y++) {
        const uint32_t* sp = (const uint32_t*)(bottom_up ? (src + (size_t)(h - 1 - y) * (size_t)src_stride)
                                                         : (src + (size_t)y * (size_t)src_stride));
        uint32_t* dp = (uint32_t*)(dst + (size_t)y * (size_t)w * 4u);
        for (int x = 0; x < w; x++) dp[x] = sp[x] | 0xFF000000u;
    }
}

/* The camera runs in this mode now; ctls: the controls it has (0: as noted before) */
static void cam_note_open(const wchar_t* dev_id, const CamPix* p, uint32_t ctls) {
    cam_cache_set_dims(dev_id, p->w, p->h);
    cam_use_lock();
    CamUseEntry* e = cam_use_find(dev_id, true);
    if (e) {
        CamMode m = { (uint16_t)p->w, (uint16_t)p->h, p->mfps, cam_fmt_of(&p->sub) };
        e->now = m;
        if (ctls) e->ctls = ctls;
    }
    LeaveCriticalSection(&g_cam_use_lock);
}

DWORD WINAPI cam_worker_proc(LPVOID param) {
    AsyncSrc* c = (AsyncSrc*)param;
    if (c->prev) {
        WaitForSingleObject(c->prev, 4000);
        CloseHandle(c->prev);
        c->prev = NULL;
    }
    HRESULT hr_com = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    HRESULT hr_mf  = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
    DibSurf local = {0};

    if (SUCCEEDED(hr_mf)) {
        wchar_t target_id[256];
        wcsncpy(target_id, c->dev_id, 255);
        target_id[255] = L'\0';
        int   attempt    = 0;         /* way of opening it: kept while it delivers pictures, the next one after a failure */
        bool  black_done = false;
        float want[RATA_SRC_V];
        LONG  want_gen   = 0;
        DWORD backoff_ms = 250u;
        int   open_fails = 0;

        while (!cam_over(c)) {
            /* After a camera drops out (e.g. iVCam losing Wi-Fi) the process can keep a
             * stale Frame Server session: the device still enumerates but activation
             * fails with HRESULT_FROM_WIN32(ERROR_NOT_FOUND) forever, while a fresh
             * process opens it fine. Every few failures, fully restart Media Foundation
             * on this thread (this worker is the only long-lived MFStartup holder). */
            if (open_fails > 0 && (open_fails % 3) == 0) {
                MFShutdown();
                hr_mf = MFStartup(MF_VERSION, MFSTARTUP_NOSOCKET);
                if (FAILED(hr_mf)) break;
            }
            IMFMediaSource*  src    = NULL;
            IMFSourceReader* reader = NULL;
            CamPix pix;
            float  have[RATA_SRC_V];
            memset(&pix, 0, sizeof(pix));
            memset(have, 0, sizeof(have));
            bool   use_vp = ((attempt & 1) == 0);
            bool   prefer_devsrc = ((attempt & 2) != 0);
            EnterCriticalSection(&c->lock);
            memcpy(want, c->want, sizeof(want));
            want_gen = c->want_gen;
            LeaveCriticalSection(&c->lock);

            HRESULT open_hr = S_OK;
            if (!cam_open_source(target_id, use_vp, prefer_devsrc, want, &src, &reader, &pix, &open_hr)) {
                CAM_DBG("[cam] open failed (attempt %d) hr=%08lx\n", attempt, (unsigned long)open_hr);
                InterlockedExchange(&c->err, (LONG)open_hr);
                if (open_hr != MF_E_NOT_FOUND) attempt++;   /* not plugged in: the way it was opened is not to blame */
                /* Back off exponentially (250 ms .. 4 s): re-enumerating and activating a
                 * busy or disconnected camera every 150 ms kept Wi-Fi cameras (iVCam)
                 * renegotiating and starved the device. Wake early on stop. */
                for (DWORD waited = 0; waited < backoff_ms && !cam_over(c); waited += 50u) {
                    Sleep(50);
                }
                if (backoff_ms < 4000u) backoff_ms *= 2u;
                open_fails++;
                continue;
            }
            open_fails = 0;
            CAM_DBG("[cam] opened vp=%d devsrc=%d %ux%u stride=%d sub=%08lx\n", use_vp, prefer_devsrc,
                    pix.w, pix.h, pix.stride, (unsigned long)pix.sub.Data1);
            cam_use_mark_open(target_id, true);
            cam_note_open(target_id, &pix, cam_apply_ctls(src, want, have));
            YuvK  yuv = cam_yuv_k(pix.h, pix.matrix, pix.range);
            bool  remode = false, next_way = false;
            DWORD last_smp_ms = GetTickCount();
            bool  saw_nonzero = false;
            bool  got_frame   = false;
            int   zero_frames = 0;

            while (!cam_over(c)) {
                if (InterlockedCompareExchange(&c->want_gen, 0, 0) != want_gen) {
                    float old[3] = { want[0], want[1], want[2] };
                    EnterCriticalSection(&c->lock);
                    memcpy(want, c->want, sizeof(want));
                    want_gen = c->want_gen;
                    LeaveCriticalSection(&c->lock);
                    if (memcmp(old, want, sizeof(old)) != 0) { remode = true; break; }    /* another mode: open it again */
                    cam_apply_ctls(src, want, have);
                }
                IMFSample* smp = NULL;
                DWORD fl = 0; LONGLONG ts = 0;
                HRESULT hr = IMFSourceReader_ReadSample(reader, (DWORD)MF_SOURCE_READER_FIRST_VIDEO_STREAM,
                                                        0, NULL, &fl, &ts, &smp);
                if (FAILED(hr) || (fl & MF_SOURCE_READERF_ENDOFSTREAM)) {
                    CAM_DBG("[cam] read end hr=%08lx fl=%lx\n", (unsigned long)hr, (unsigned long)fl);
                    if (smp) IMFSample_Release(smp);
                    break;
                }
                if (fl & MF_SOURCE_READERF_CURRENTMEDIATYPECHANGED) {
                    cam_read_media_info(reader, &pix);
                    yuv = cam_yuv_k(pix.h, pix.matrix, pix.range);
                    cam_note_open(target_id, &pix, 0);
                }
                if (!smp) {
                    /* Stream ticks / gaps: Wi-Fi cameras routinely stall for a second or two.
                     * Tearing the device down after ~1 s (as before) forced iVCam to reconnect
                     * to the phone again and again; only give up after a long silence. */
                    if ((DWORD)(GetTickCount() - last_smp_ms) > 8000u) break;
                    Sleep(15);
                    continue;
                }
                last_smp_ms = GetTickCount();
                LONG64 taken = cam_sample_qpc(smp, ts, qpc_now());
                if (!got_frame) { got_frame = true; backoff_ms = 250u; InterlockedExchange(&c->err, 0); }

                IMFMediaBuffer* buf = NULL;
                if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(smp, &buf)) && buf) {
                    int iw = (int)pix.w, ih = (int)pix.h, stride = pix.stride;
                    bool decoded = false;
                    if (iw >= 16 && ih >= 16 && dib_ensure(&local, iw, ih)) {
                        IMF2DBuffer* b2d = NULL;
                        BYTE* sptr = NULL;
                        LONG  spitch = 0;
                        bool is_rgb32 = (memcmp(&pix.sub, &kMF_VidRGB32,  sizeof(GUID)) == 0 ||
                                         memcmp(&pix.sub, &kMF_VidARGB32, sizeof(GUID)) == 0);
                        bool is_yuy2  = (memcmp(&pix.sub, &kMF_VidYUY2,   sizeof(GUID)) == 0);
                        bool is_nv12  = (memcmp(&pix.sub, &kMF_VidNV12,   sizeof(GUID)) == 0);
                        bool is_rgb24 = (memcmp(&pix.sub, &kMF_VidRGB24,  sizeof(GUID)) == 0);
                        if (SUCCEEDED(IMFMediaBuffer_QueryInterface(buf, &kIID_IMF2DBuffer, (void**)&b2d)) && b2d) {
                            if (SUCCEEDED(IMF2DBuffer_Lock2D(b2d, &sptr, &spitch)) && sptr) {
                                int abs_sp = (spitch < 0) ? (int)(-spitch) : (int)spitch;
                                /* Lock2D returns the TOP row; with a negative pitch (bottom-up)
                                 * the other rows live at lower addresses. The RGB helpers expect
                                 * the lowest-address row plus a positive stride and flip
                                 * themselves, so rebase instead of reading past the buffer. */
                                const BYTE* low_ptr = (spitch < 0) ? (sptr + (ptrdiff_t)(ih - 1) * (ptrdiff_t)spitch) : sptr;
                                if (is_rgb32 && abs_sp >= iw * 4) {
                                    cam_copy_bgra_opaque(low_ptr, abs_sp, local.px, iw, ih, spitch < 0);
                                    decoded = true;
                                } else if (is_yuy2 && abs_sp >= iw * 2 && spitch > 0) {
                                    cam_yuy2_to_bgra(&yuv, sptr, abs_sp, local.px, iw, ih);
                                    decoded = true;
                                } else if (is_nv12 && abs_sp >= iw && spitch > 0) {
                                    cam_nv12_to_bgra(&yuv, sptr, abs_sp, local.px, iw, ih);
                                    decoded = true;
                                } else if (is_rgb24 && abs_sp >= iw * 3) {
                                    cam_rgb24_to_bgra(low_ptr, abs_sp, local.px, iw, ih, spitch < 0);
                                    decoded = true;
                                }
                                IMF2DBuffer_Unlock2D(b2d);
                            }
                            IMF2DBuffer_Release(b2d);
                        }
                        if (!decoded) {
                            DWORD cur_len = 0;
                            if (SUCCEEDED(IMFMediaBuffer_Lock(buf, &sptr, NULL, &cur_len)) && sptr) {
                                int abs_st = (stride < 0) ? -stride : stride;
                                if (is_yuy2) {
                                    if (abs_st < iw * 2) abs_st = iw * 2;
                                    if ((size_t)abs_st * (size_t)ih <= (size_t)cur_len) {
                                        cam_yuy2_to_bgra(&yuv, sptr, abs_st, local.px, iw, ih);
                                        decoded = true;
                                    }
                                } else if (is_nv12) {
                                    if (abs_st < iw) abs_st = iw;
                                    if ((size_t)abs_st * (size_t)(ih * 3 / 2) <= (size_t)cur_len) {
                                        cam_nv12_to_bgra(&yuv, sptr, abs_st, local.px, iw, ih);
                                        decoded = true;
                                    }
                                } else if (is_rgb24) {
                                    if (abs_st < iw * 3) abs_st = iw * 3;
                                    if ((size_t)abs_st * (size_t)ih <= (size_t)cur_len) {
                                        cam_rgb24_to_bgra(sptr, abs_st, local.px, iw, ih, stride < 0);
                                        decoded = true;
                                    }
                                } else {
                                    if (abs_st < iw * 4) abs_st = iw * 4;
                                    if ((size_t)abs_st * (size_t)ih <= (size_t)cur_len) {
                                        cam_copy_bgra_opaque(sptr, abs_st, local.px, iw, ih, stride < 0);
                                        decoded = true;
                                    }
                                }
                                IMFMediaBuffer_Unlock(buf);
                            }
                        }
                        bool retry_mode = false;
                        if (decoded) {
                            EnterCriticalSection(&c->lock);
                            if (dib_ensure(&c->ready, iw, ih)) {
                                memcpy(c->ready.px, local.px, (size_t)iw * (size_t)ih * 4u);
                                c->ready_valid = true;
                            }
                            LeaveCriticalSection(&c->lock);
                            async_note_frame(c, taken);
                            LARGE_INTEGER fq;
                            QueryPerformanceFrequency(&fq);
                            LONG lag = (LONG)((qpc_now() - taken) * 1000000 / fq.QuadPart), cnt = c->lag_n;
                            InterlockedExchange(&c->lag_us, c->lag_us + (lag - c->lag_us) / (cnt < 60 ? cnt + 1 : 60));
                            if (cnt < 1000) InterlockedIncrement(&c->lag_n);
                            if (!saw_nonzero) {
                                size_t total_px = (size_t)iw * (size_t)ih;
                                size_t step_px  = (total_px > 1024u) ? (total_px / 1024u) : 1u;
                                const uint32_t* p32 = (const uint32_t*)local.px;
                                for (size_t pi = 0; pi < total_px; pi += step_px) {
                                    if ((p32[pi] & 0x00FFFFFFu) > 0x060606u) { saw_nonzero = true; break; }
                                }
                                /* Virtual/Wi-Fi cameras send black frames while they connect.
                                 * Try the alternate pipeline only once, after ~3 s of black. */
                                if (!saw_nonzero && ++zero_frames >= 90 && !black_done) {
                                    retry_mode = black_done = true;
                                }
                            }
                        }
                        if (retry_mode) {
                            next_way = true;
                            IMFMediaBuffer_Release(buf);
                            IMFSample_Release(smp);
                            break;
                        }
                    }
                    IMFMediaBuffer_Release(buf);
                }
                IMFSample_Release(smp);
            }
            IMFSourceReader_Release(reader);
            IMFMediaSource_Shutdown(src);
            IMFMediaSource_Release(src);
            cam_use_mark_open(target_id, false);
            /* A camera that worked comes back the same way, with the same colours */
            if ((!got_frame || next_way) && !remode) attempt++;
            if (!remode && !cam_over(c)) {
                DWORD pause_ms = got_frame ? 300u : backoff_ms;
                for (DWORD waited = 0; waited < pause_ms && !cam_over(c); waited += 50u) {
                    Sleep(50);
                }
                if (!got_frame && backoff_ms < 4000u) backoff_ms *= 2u;
            }
        }
        if (SUCCEEDED(hr_mf)) MFShutdown();
    }

    dib_free(&local);
    if (SUCCEEDED(hr_com)) CoUninitialize();
    InterlockedExchange(&c->stop, 1);      /* whoever still shows it starts another worker */
    async_src_release(c);
    return 0;
}

/* Attaches c to the camera and hands it the settings of the layer when they change. Two views may show one
 * camera with different settings: the last change counts, they do not fight over it. */
void ensure_cam_async(RataScreenCap* c, const RataLayoutLayer* l) {
    if (c->cam && InterlockedCompareExchange(&c->cam->stop, 0, 0)) stop_cam_async(c);
    if (!c->cam) {
        bool fresh = false;
        c->cam = cam_attach(l->dev_id, &fresh);
        if (!c->cam) return;
        c->frames_async -= InterlockedCompareExchange(&c->cam->frames, 0, 0);   /* frames from before do not count */
        bool asks = l->src_v[0] != 0.0f || l->src_v[1] != 0.0f || l->src_v[2] != 0.0f;
        for (int k = 0; k < RATA_CAMC_COUNT; k++) asks = asks || l->src_v[RATA_CAM_CTL + 2 * k] >= 0.5f;
        c->cam_set = !fresh && !asks;                 /* nothing of its own: the camera stays as the others have it */
        memcpy(c->cam_v, l->src_v, sizeof(c->cam_v));
    }
    if (c->cam_set && memcmp(c->cam_v, l->src_v, sizeof(c->cam_v)) == 0) return;
    memcpy(c->cam_v, l->src_v, sizeof(c->cam_v));
    c->cam_set = true;
    EnterCriticalSection(&c->cam->lock);
    if (memcmp(c->cam->want, l->src_v, sizeof(c->cam->want)) != 0) {
        memcpy(c->cam->want, l->src_v, sizeof(c->cam->want));
        c->cam->want_gen++;
    }
    LeaveCriticalSection(&c->cam->lock);
}
