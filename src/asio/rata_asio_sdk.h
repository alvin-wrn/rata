#ifndef RATA_ASIO_SDK_H
#define RATA_ASIO_SDK_H

#include <stdint.h>
#include <windows.h>
#include <unknwn.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t  ASIOBool;
#define ASIOFalse 0
#define ASIOTrue  1

typedef double   ASIOSampleRate;
typedef int32_t  ASIOError;

#define ASE_OK               0
#define ASE_SUCCESS          0x3f4847a0
#define ASE_NotPresent      -1000
#define ASE_HWMalfunction   -999
#define ASE_InvalidParameter -998
#define ASE_InvalidMode     -997
#define ASE_SPNotAdvancing  -996
#define ASE_NoClock         -995
#define ASE_NoMemory        -994

typedef int32_t ASIOSampleType;
#define ASIOSTInt24LSB   17
#define ASIOSTInt32LSB   18
#define ASIOSTFloat32LSB 19

#define kAsioSelectorSupported     1
#define kAsioEngineVersion         2
#define kAsioResetRequest          3
#define kAsioBufferSizeChange      4
#define kAsioResyncRequest         5
#define kAsioLatenciesChanged      6
#define kAsioSupportsTimeInfo      7
#define kAsioSupportsTimeCode      8
#define kAsioOverload             15

#define kAsioCanTimeInfo          10
#define kAsioCanReportOverload    0x24042012

#pragma pack(push, 4)

typedef struct ASIOSamples {
    uint32_t hi;
    uint32_t lo;
} ASIOSamples;

typedef struct ASIOTimeStamp {
    uint32_t hi;
    uint32_t lo;
} ASIOTimeStamp;

typedef struct ASIOClockSource {
    int32_t  index;
    int32_t  associatedChannel;
    int32_t  associatedGroup;
    ASIOBool isCurrentSource;
    char     name[32];
} ASIOClockSource;

typedef struct ASIOChannelInfo {
    int32_t        channel;
    ASIOBool       isInput;
    ASIOBool       isActive;
    int32_t        channelGroup;
    ASIOSampleType type;
    char           name[32];
} ASIOChannelInfo;

typedef struct ASIOBufferInfo {
    ASIOBool isInput;
    int32_t  channelNum;
    void*    buffers[2];
} ASIOBufferInfo;

typedef struct AsioTimeInfo {
    double         speed;
    ASIOTimeStamp  systemTime;
    ASIOSamples    samplePosition;
    ASIOSampleRate sampleRate;
    uint32_t       flags;
    char           reserved[12];
} AsioTimeInfo;

#define kSystemTimeValid     (1u << 0)
#define kSamplePositionValid (1u << 1)
#define kSampleRateValid     (1u << 2)
#define kSpeedValid          (1u << 3)

typedef struct ASIOTimeCode {
    double      speed;
    ASIOSamples timeCodeSamples;
    uint32_t    flags;
    char        future[64];
} ASIOTimeCode;

typedef struct ASIOTime {
    int32_t      reserved[4];
    AsioTimeInfo timeInfo;
    ASIOTimeCode timeCode;
} ASIOTime;

typedef struct ASIOCallbacks {
    void      (*bufferSwitch)(int32_t doubleBufferIndex, ASIOBool directProcess);
    void      (*sampleRateDidChange)(ASIOSampleRate sRate);
    int32_t   (*asioMessage)(int32_t selector, int32_t value, void* message, double* opt);
    ASIOTime* (*bufferSwitchTimeInfo)(ASIOTime* params, int32_t doubleBufferIndex, ASIOBool directProcess);
} ASIOCallbacks;

#pragma pack(pop)

#if defined(_M_IX86) || defined(__i386__)
#define ASIO_METHOD __attribute__((thiscall))
#else
#define ASIO_METHOD
#endif

typedef struct IASIOVtbl {
    HRESULT   (STDMETHODCALLTYPE *QueryInterface)(void* This, REFIID riid, void** ppvObject);
    ULONG     (STDMETHODCALLTYPE *AddRef)(void* This);
    ULONG     (STDMETHODCALLTYPE *Release)(void* This);
    ASIOBool  (ASIO_METHOD *init)(void* This, void* sysHandle);
    void      (ASIO_METHOD *getDriverName)(void* This, char* name);
    int32_t   (ASIO_METHOD *getDriverVersion)(void* This);
    void      (ASIO_METHOD *getErrorMessage)(void* This, char* string);
    ASIOError (ASIO_METHOD *start)(void* This);
    ASIOError (ASIO_METHOD *stop)(void* This);
    ASIOError (ASIO_METHOD *getChannels)(void* This, int32_t* numInputChannels, int32_t* numOutputChannels);
    ASIOError (ASIO_METHOD *getLatencies)(void* This, int32_t* inputLatency, int32_t* outputLatency);
    ASIOError (ASIO_METHOD *getBufferSize)(void* This, int32_t* minSize, int32_t* maxSize, int32_t* preferredSize, int32_t* granularity);
    ASIOError (ASIO_METHOD *canSampleRate)(void* This, ASIOSampleRate sampleRate);
    ASIOError (ASIO_METHOD *getSampleRate)(void* This, ASIOSampleRate* sampleRate);
    ASIOError (ASIO_METHOD *setSampleRate)(void* This, ASIOSampleRate sampleRate);
    ASIOError (ASIO_METHOD *getClockSources)(void* This, ASIOClockSource* clocks, int32_t* numSources);
    ASIOError (ASIO_METHOD *setClockSource)(void* This, int32_t reference);
    ASIOError (ASIO_METHOD *getSamplePosition)(void* This, ASIOSamples* sPos, ASIOTimeStamp* tStamp);
    ASIOError (ASIO_METHOD *getChannelInfo)(void* This, ASIOChannelInfo* info);
    ASIOError (ASIO_METHOD *createBuffers)(void* This, ASIOBufferInfo* bufferInfos, int32_t numChannels, int32_t bufferSize, ASIOCallbacks* callbacks);
    ASIOError (ASIO_METHOD *disposeBuffers)(void* This);
    ASIOError (ASIO_METHOD *controlPanel)(void* This);
    ASIOError (ASIO_METHOD *future)(void* This, int32_t selector, void* opt);
    ASIOError (ASIO_METHOD *outputReady)(void* This);
} IASIOVtbl;

typedef struct IASIO {
    const IASIOVtbl* lpVtbl;
} IASIO;

#ifdef __cplusplus
}
#endif

#endif
