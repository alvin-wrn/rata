#define COBJMACROS
#include "stream/rata_avenc.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <strmif.h>
#include <codecapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* GUIDs from wmcodecdsp.h / codecapi.h / strmif.h, here so no extra import library is needed */
static const GUID kClsidH264Enc   = { 0x6ca50344, 0x051a, 0x4ded, { 0x97, 0x79, 0xa4, 0x33, 0x05, 0x16, 0x5e, 0x35 } };
static const GUID kClsidAacEnc    = { 0x93af0c51, 0x2275, 0x45d2, { 0xa3, 0x5b, 0xf2, 0xba, 0x21, 0xca, 0xed, 0x00 } };
static const GUID kIidCodecApi    = { 0x901db4c7, 0x31ce, 0x41a2, { 0x85, 0xdc, 0x8f, 0xa0, 0xbf, 0x41, 0xb8, 0xda } };
static const GUID kApiRateMode    = { 0x1c0608e9, 0x370c, 0x4710, { 0x8a, 0x58, 0xcb, 0x61, 0x81, 0xc4, 0x24, 0x23 } };
static const GUID kApiMeanBitRate = { 0xf7222374, 0x2144, 0x4815, { 0xb5, 0x50, 0xa3, 0x7f, 0x8e, 0x12, 0xee, 0x52 } };
static const GUID kApiGopSize     = { 0x95f31b26, 0x95a4, 0x41aa, { 0x93, 0x03, 0x24, 0x6a, 0x7f, 0xc6, 0xee, 0xf1 } };
static const GUID kApiBFrames     = { 0x8d390aac, 0xdc5c, 0x4200, { 0xb5, 0x7f, 0x81, 0x4d, 0x04, 0xba, 0xba, 0xb2 } };
static const GUID kApiLowLatency  = { 0x9c27891a, 0xed7a, 0x40e1, { 0x88, 0xe8, 0xb2, 0x27, 0x27, 0xa0, 0x24, 0xee } };
static const GUID kApiForceKey    = { 0x398c1b98, 0x8353, 0x475a, { 0x9e, 0xf2, 0x8f, 0x26, 0x5d, 0x26, 0x03, 0x45 } };
static const GUID kApiQvsSpeed    = { 0x98332df8, 0x03cd, 0x476b, { 0x89, 0xfa, 0x3f, 0x9e, 0x44, 0x2d, 0xec, 0x9f } };

static void api_set_u32(ICodecAPI* api, const GUID* key, ULONG v) {
    if (!api) return;
    VARIANT var;
    VariantInit(&var);
    var.vt    = VT_UI4;
    var.ulVal = v;
    ICodecAPI_SetValue(api, key, &var);
}
static void api_set_bool(ICodecAPI* api, const GUID* key, bool v) {
    if (!api) return;
    VARIANT var;
    VariantInit(&var);
    var.vt      = VT_BOOL;
    var.boolVal = v ? VARIANT_TRUE : VARIANT_FALSE;
    ICodecAPI_SetValue(api, key, &var);
}

/* Output sample for MFTs that do not allocate their own */
static IMFSample* make_sample(DWORD size) {
    IMFSample* s = NULL;
    IMFMediaBuffer* b = NULL;
    if (FAILED(MFCreateSample(&s))) return NULL;
    if (FAILED(MFCreateMemoryBuffer(size ? size : 1u << 20, &b))) { IMFSample_Release(s); return NULL; }
    IMFSample_AddBuffer(s, b);
    IMFMediaBuffer_Release(b);
    return s;
}

/* ===== H.264 ============================================================================ */
struct RataH264 {
    IMFTransform* mft;
    ICodecAPI*    api;
    uint32_t      w, h, fps;
    DWORD         out_size;
    bool          provides;
    uint8_t       sps[256], pps[256];
    size_t        sps_len, pps_len;
    uint8_t*      buf;        /* AVCC frame being built */
    size_t        buf_cap;
};

static bool buf_grow(RataH264* e, size_t need) {
    if (need <= e->buf_cap) return true;
    size_t cap = e->buf_cap ? e->buf_cap : 1u << 18;
    while (cap < need) cap *= 2;
    uint8_t* p = (uint8_t*)realloc(e->buf, cap);
    if (!p) return false;
    e->buf = p;
    e->buf_cap = cap;
    return true;
}

/* Annex-B -> AVCC; SPS/PPS are kept for the configuration record, access unit delimiters dropped */
static size_t annexb_to_avcc(RataH264* e, const uint8_t* p, size_t n, bool* has_idr) {
    size_t out = 0, i = 0;
    *has_idr = false;
    /* first start code */
    while (i + 3 <= n && !(p[i] == 0 && p[i + 1] == 0 && p[i + 2] == 1)) i++;
    while (i + 3 <= n) {
        size_t s = i + 3, j = s;
        while (j + 3 <= n && !(p[j] == 0 && p[j + 1] == 0 && p[j + 2] == 1)) j++;
        size_t end = (j + 3 <= n) ? j : n;
        while (end > s && p[end - 1] == 0) end--;     /* zero bytes before the next start code */
        size_t len = end - s;
        if (len > 0) {
            uint8_t t = p[s] & 0x1F;
            if (t == 7 && len <= sizeof(e->sps)) { memcpy(e->sps, p + s, len); e->sps_len = len; }
            else if (t == 8 && len <= sizeof(e->pps)) { memcpy(e->pps, p + s, len); e->pps_len = len; }
            else if (t != 9) {
                if (t == 5) *has_idr = true;
                if (!buf_grow(e, out + 4 + len)) return 0;
                e->buf[out]     = (uint8_t)(len >> 24);
                e->buf[out + 1] = (uint8_t)(len >> 16);
                e->buf[out + 2] = (uint8_t)(len >> 8);
                e->buf[out + 3] = (uint8_t)len;
                memcpy(e->buf + out + 4, p + s, len);
                out += 4 + len;
            }
        }
        i = j;
    }
    return out;
}

RataH264* rata_h264_open(uint32_t w, uint32_t h, uint32_t fps, uint32_t kbps, uint32_t keyint_s, char* err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    RataH264* e = (RataH264*)calloc(1, sizeof(RataH264));
    if (!e) return NULL;
    e->w = w & ~1u; e->h = h & ~1u; e->fps = fps ? fps : 30u;
    HRESULT hr = CoCreateInstance(&kClsidH264Enc, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void**)&e->mft);
    if (FAILED(hr)) { snprintf(err, err_cap, "The Windows H.264 encoder is missing (0x%08lX)", (unsigned long)hr); free(e); return NULL; }
    IMFTransform_QueryInterface(e->mft, &kIidCodecApi, (void**)&e->api);
    api_set_u32(e->api, &kApiRateMode, 0 /* eAVEncCommonRateControlMode_CBR */);
    api_set_u32(e->api, &kApiMeanBitRate, kbps * 1000u);
    api_set_u32(e->api, &kApiGopSize, e->fps * (keyint_s ? keyint_s : 2u));
    api_set_u32(e->api, &kApiBFrames, 0);
    api_set_bool(e->api, &kApiLowLatency, true);
    api_set_u32(e->api, &kApiQvsSpeed, 33);

    IMFMediaType* mt = NULL;
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&mt);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(mt, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(mt, &MF_MT_SUBTYPE, &MFVideoFormat_H264);
        IMFMediaType_SetUINT32(mt, &MF_MT_AVG_BITRATE, kbps * 1000u);
        IMFMediaType_SetUINT64(mt, &MF_MT_FRAME_SIZE, ((UINT64)e->w << 32) | e->h);
        IMFMediaType_SetUINT64(mt, &MF_MT_FRAME_RATE, ((UINT64)e->fps << 32) | 1u);
        IMFMediaType_SetUINT64(mt, &MF_MT_PIXEL_ASPECT_RATIO, ((UINT64)1 << 32) | 1u);
        IMFMediaType_SetUINT32(mt, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        IMFMediaType_SetUINT32(mt, &MF_MT_MPEG2_PROFILE, 100 /* High */);
        hr = IMFTransform_SetOutputType(e->mft, 0, mt, 0);
        if (FAILED(hr)) {   /* older builds: Main */
            IMFMediaType_SetUINT32(mt, &MF_MT_MPEG2_PROFILE, 77);
            hr = IMFTransform_SetOutputType(e->mft, 0, mt, 0);
        }
        IMFMediaType_Release(mt);
        mt = NULL;
    }
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&mt);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(mt, &MF_MT_MAJOR_TYPE, &MFMediaType_Video);
        IMFMediaType_SetGUID(mt, &MF_MT_SUBTYPE, &MFVideoFormat_NV12);
        IMFMediaType_SetUINT64(mt, &MF_MT_FRAME_SIZE, ((UINT64)e->w << 32) | e->h);
        IMFMediaType_SetUINT64(mt, &MF_MT_FRAME_RATE, ((UINT64)e->fps << 32) | 1u);
        IMFMediaType_SetUINT64(mt, &MF_MT_PIXEL_ASPECT_RATIO, ((UINT64)1 << 32) | 1u);
        IMFMediaType_SetUINT32(mt, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive);
        hr = IMFTransform_SetInputType(e->mft, 0, mt, 0);
        IMFMediaType_Release(mt);
    }
    if (FAILED(hr)) {
        snprintf(err, err_cap, "The H.264 encoder refused %ux%u at %u fps (0x%08lX)", (unsigned)e->w, (unsigned)e->h,
                 (unsigned)e->fps, (unsigned long)hr);
        rata_h264_close(e);
        return NULL;
    }
    MFT_OUTPUT_STREAM_INFO si;
    memset(&si, 0, sizeof(si));
    IMFTransform_GetOutputStreamInfo(e->mft, 0, &si);
    e->out_size = si.cbSize ? si.cbSize : e->w * e->h * 2u;
    e->provides = (si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
    IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    return e;
}

/* Pulls every finished frame */
static bool h264_drain(RataH264* e, RataH264Out out, void* user) {
    for (;;) {
        MFT_OUTPUT_DATA_BUFFER ob;
        memset(&ob, 0, sizeof(ob));
        if (!e->provides) {
            ob.pSample = make_sample(e->out_size);
            if (!ob.pSample) return false;
        }
        DWORD status = 0;
        HRESULT hr = IMFTransform_ProcessOutput(e->mft, 0, 1, &ob, &status);
        if (ob.pEvents) IMFCollection_Release(ob.pEvents);
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
            if (ob.pSample) IMFSample_Release(ob.pSample);
            return true;
        }
        if (hr == MF_E_TRANSFORM_STREAM_CHANGE) {
            if (ob.pSample) IMFSample_Release(ob.pSample);
            IMFMediaType* t = NULL;
            if (SUCCEEDED(IMFTransform_GetOutputAvailableType(e->mft, 0, 0, &t))) {
                IMFTransform_SetOutputType(e->mft, 0, t, 0);
                IMFMediaType_Release(t);
            }
            continue;
        }
        if (FAILED(hr) || !ob.pSample) {
            if (ob.pSample) IMFSample_Release(ob.pSample);
            return false;
        }
        IMFMediaBuffer* b = NULL;
        if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(ob.pSample, &b))) {
            BYTE* p = NULL;
            DWORD len = 0;
            if (SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
                bool idr = false;
                size_t n = annexb_to_avcc(e, p, len, &idr);
                IMFMediaBuffer_Unlock(b);
                UINT32 clean = 0;
                IMFSample_GetUINT32(ob.pSample, &MFSampleExtension_CleanPoint, &clean);
                LONGLONG t = 0;
                IMFSample_GetSampleTime(ob.pSample, &t);
                if (n > 0 && out) {
                    RataH264Frame f = { e->buf, n, t, t, clean != 0 || idr };
                    out(user, &f);
                }
            }
            IMFMediaBuffer_Release(b);
        }
        IMFSample_Release(ob.pSample);
    }
}

bool rata_h264_encode(RataH264* e, const uint8_t* nv12, uint32_t pitch, int64_t pts, bool force_key,
                      RataH264Out out, void* user) {
    if (!e || !nv12 || pitch < e->w) return false;
    DWORD bytes = e->w * e->h * 3u / 2u;
    IMFMediaBuffer* b = NULL;
    IMFSample* s = NULL;
    if (FAILED(MFCreateMemoryBuffer(bytes, &b))) return false;
    BYTE* dst = NULL;
    if (FAILED(IMFMediaBuffer_Lock(b, &dst, NULL, NULL))) { IMFMediaBuffer_Release(b); return false; }
    if (pitch == e->w) memcpy(dst, nv12, bytes);
    else for (uint32_t y = 0; y < e->h * 3u / 2u; ++y) memcpy(dst + (size_t)y * e->w, nv12 + (size_t)y * pitch, e->w);
    IMFMediaBuffer_Unlock(b);
    IMFMediaBuffer_SetCurrentLength(b, bytes);
    if (FAILED(MFCreateSample(&s))) { IMFMediaBuffer_Release(b); return false; }
    IMFSample_AddBuffer(s, b);
    IMFMediaBuffer_Release(b);
    IMFSample_SetSampleTime(s, pts);
    IMFSample_SetSampleDuration(s, 10000000LL / e->fps);
    if (force_key) api_set_u32(e->api, &kApiForceKey, 1);
    HRESULT hr = IMFTransform_ProcessInput(e->mft, 0, s, 0);
    if (hr == MF_E_NOTACCEPTING) {
        if (!h264_drain(e, out, user)) { IMFSample_Release(s); return false; }
        hr = IMFTransform_ProcessInput(e->mft, 0, s, 0);
    }
    IMFSample_Release(s);
    if (FAILED(hr)) return false;
    return h264_drain(e, out, user);
}

bool rata_h264_config(const RataH264* e, uint8_t* out, size_t cap, size_t* len) {
    if (!e || !e->sps_len || !e->pps_len || e->sps_len < 4) return false;
    size_t need = 11 + e->sps_len + e->pps_len;
    if (cap < need) return false;
    size_t i = 0;
    out[i++] = 1;
    out[i++] = e->sps[1];      /* profile */
    out[i++] = e->sps[2];      /* constraints */
    out[i++] = e->sps[3];      /* level */
    out[i++] = 0xFF;           /* 4-byte NAL lengths */
    out[i++] = 0xE1;           /* one SPS */
    out[i++] = (uint8_t)(e->sps_len >> 8);
    out[i++] = (uint8_t)e->sps_len;
    memcpy(out + i, e->sps, e->sps_len); i += e->sps_len;
    out[i++] = 1;              /* one PPS */
    out[i++] = (uint8_t)(e->pps_len >> 8);
    out[i++] = (uint8_t)e->pps_len;
    memcpy(out + i, e->pps, e->pps_len); i += e->pps_len;
    *len = i;
    return true;
}

void rata_h264_close(RataH264* e) {
    if (!e) return;
    if (e->mft) {
        IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
        IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
    }
    if (e->api) ICodecAPI_Release(e->api);
    if (e->mft) IMFTransform_Release(e->mft);
    free(e->buf);
    free(e);
}

/* ===== AAC ============================================================================== */
struct RataAac {
    IMFTransform* mft;
    uint32_t      sr, ch;
    DWORD         out_size;
    bool          provides;
    uint8_t       asc[2];
};

static uint32_t aac_bytes_per_sec(uint32_t kbps) {
    if (kbps <= 104u) return 12000u;
    if (kbps <= 144u) return 16000u;
    if (kbps <= 176u) return 20000u;
    return 24000u;
}

RataAac* rata_aac_open(uint32_t sr, uint32_t channels, uint32_t kbps, char* err, size_t err_cap) {
    if (err && err_cap) err[0] = '\0';
    if (sr != 44100u && sr != 48000u) sr = 48000u;
    if (channels != 1u) channels = 2u;
    RataAac* e = (RataAac*)calloc(1, sizeof(RataAac));
    if (!e) return NULL;
    e->sr = sr; e->ch = channels;
    HRESULT hr = CoCreateInstance(&kClsidAacEnc, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (void**)&e->mft);
    if (FAILED(hr)) { snprintf(err, err_cap, "The Windows AAC encoder is missing (0x%08lX)", (unsigned long)hr); free(e); return NULL; }

    IMFMediaType *in = NULL, *out = NULL;
    hr = MFCreateMediaType(&in);
    if (SUCCEEDED(hr)) hr = MFCreateMediaType(&out);
    if (SUCCEEDED(hr)) {
        IMFMediaType_SetGUID(in, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(in, &MF_MT_SUBTYPE, &MFAudioFormat_PCM);
        IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
        IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_NUM_CHANNELS, channels);
        IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_BLOCK_ALIGNMENT, channels * 2u);
        IMFMediaType_SetUINT32(in, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, sr * channels * 2u);
        IMFMediaType_SetGUID(out, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio);
        IMFMediaType_SetGUID(out, &MF_MT_SUBTYPE, &MFAudioFormat_AAC);
        IMFMediaType_SetUINT32(out, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16);
        IMFMediaType_SetUINT32(out, &MF_MT_AUDIO_SAMPLES_PER_SECOND, sr);
        IMFMediaType_SetUINT32(out, &MF_MT_AUDIO_NUM_CHANNELS, channels);
        IMFMediaType_SetUINT32(out, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, aac_bytes_per_sec(kbps));
        IMFMediaType_SetUINT32(out, &MF_MT_AAC_PAYLOAD_TYPE, 0);    /* raw frames */
        IMFMediaType_SetUINT32(out, &MF_MT_AAC_AUDIO_PROFILE_LEVEL_INDICATION, 0x29);
        hr = IMFTransform_SetInputType(e->mft, 0, in, 0);
        if (SUCCEEDED(hr)) hr = IMFTransform_SetOutputType(e->mft, 0, out, 0);
        if (FAILED(hr)) {   /* the other order */
            hr = IMFTransform_SetOutputType(e->mft, 0, out, 0);
            if (SUCCEEDED(hr)) hr = IMFTransform_SetInputType(e->mft, 0, in, 0);
        }
    }
    if (in) IMFMediaType_Release(in);
    if (out) IMFMediaType_Release(out);
    if (FAILED(hr)) {
        snprintf(err, err_cap, "The AAC encoder refused %u Hz (0x%08lX)", (unsigned)sr, (unsigned long)hr);
        rata_aac_close(e);
        return NULL;
    }
    MFT_OUTPUT_STREAM_INFO si;
    memset(&si, 0, sizeof(si));
    IMFTransform_GetOutputStreamInfo(e->mft, 0, &si);
    e->out_size = si.cbSize ? si.cbSize : 8192u;
    e->provides = (si.dwFlags & (MFT_OUTPUT_STREAM_PROVIDES_SAMPLES | MFT_OUTPUT_STREAM_CAN_PROVIDE_SAMPLES)) != 0;
    /* AudioSpecificConfig: AAC-LC (2), sampling frequency index, channel configuration */
    uint32_t fi = (sr == 44100u) ? 4u : 3u;
    uint16_t asc = (uint16_t)((2u << 11) | (fi << 7) | (channels << 3));
    e->asc[0] = (uint8_t)(asc >> 8);
    e->asc[1] = (uint8_t)asc;
    IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0);
    IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_START_OF_STREAM, 0);
    return e;
}

static bool aac_drain(RataAac* e, RataAacOut out, void* user) {
    for (;;) {
        MFT_OUTPUT_DATA_BUFFER ob;
        memset(&ob, 0, sizeof(ob));
        if (!e->provides) {
            ob.pSample = make_sample(e->out_size);
            if (!ob.pSample) return false;
        }
        DWORD status = 0;
        HRESULT hr = IMFTransform_ProcessOutput(e->mft, 0, 1, &ob, &status);
        if (ob.pEvents) IMFCollection_Release(ob.pEvents);
        if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT) {
            if (ob.pSample) IMFSample_Release(ob.pSample);
            return true;
        }
        if (FAILED(hr) || !ob.pSample) {
            if (ob.pSample) IMFSample_Release(ob.pSample);
            return false;
        }
        IMFMediaBuffer* b = NULL;
        if (SUCCEEDED(IMFSample_ConvertToContiguousBuffer(ob.pSample, &b))) {
            BYTE* p = NULL;
            DWORD len = 0;
            if (SUCCEEDED(IMFMediaBuffer_Lock(b, &p, NULL, &len))) {
                LONGLONG t = 0;
                IMFSample_GetSampleTime(ob.pSample, &t);
                if (len > 0 && out) out(user, p, len, t);
                IMFMediaBuffer_Unlock(b);
            }
            IMFMediaBuffer_Release(b);
        }
        IMFSample_Release(ob.pSample);
    }
}

bool rata_aac_encode(RataAac* e, const int16_t* pcm, uint32_t frames, int64_t pts, RataAacOut out, void* user) {
    if (!e || !pcm || frames == 0) return false;
    DWORD bytes = frames * e->ch * 2u;
    IMFMediaBuffer* b = NULL;
    IMFSample* s = NULL;
    if (FAILED(MFCreateMemoryBuffer(bytes, &b))) return false;
    BYTE* dst = NULL;
    if (FAILED(IMFMediaBuffer_Lock(b, &dst, NULL, NULL))) { IMFMediaBuffer_Release(b); return false; }
    memcpy(dst, pcm, bytes);
    IMFMediaBuffer_Unlock(b);
    IMFMediaBuffer_SetCurrentLength(b, bytes);
    if (FAILED(MFCreateSample(&s))) { IMFMediaBuffer_Release(b); return false; }
    IMFSample_AddBuffer(s, b);
    IMFMediaBuffer_Release(b);
    IMFSample_SetSampleTime(s, pts);
    IMFSample_SetSampleDuration(s, (LONGLONG)frames * 10000000LL / e->sr);
    HRESULT hr = IMFTransform_ProcessInput(e->mft, 0, s, 0);
    if (hr == MF_E_NOTACCEPTING) {
        if (!aac_drain(e, out, user)) { IMFSample_Release(s); return false; }
        hr = IMFTransform_ProcessInput(e->mft, 0, s, 0);
    }
    IMFSample_Release(s);
    if (FAILED(hr)) return false;
    return aac_drain(e, out, user);
}

size_t rata_aac_config(const RataAac* e, uint8_t out[2]) {
    if (!e) return 0;
    out[0] = e->asc[0];
    out[1] = e->asc[1];
    return 2;
}

void rata_aac_close(RataAac* e) {
    if (!e) return;
    if (e->mft) {
        IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_END_STREAMING, 0);
        IMFTransform_Release(e->mft);
    }
    free(e);
}
