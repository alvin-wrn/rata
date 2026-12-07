#define COBJMACROS
#include "stream/rata_avenc.h"

#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mftransform.h>
#include <mferror.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* From wmcodecdsp.h, here so no extra import library is needed */
static const GUID kClsidAacEnc    = { 0x93af0c51, 0x2275, 0x45d2, { 0xa3, 0x5b, 0xf2, 0xba, 0x21, 0xca, 0xed, 0x00 } };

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

bool rata_aac_finish(RataAac* e, RataAacOut out, void* user) {
    if (!e) return false;
    IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_NOTIFY_END_OF_STREAM, 0);
    IMFTransform_ProcessMessage(e->mft, MFT_MESSAGE_COMMAND_DRAIN, 0);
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
