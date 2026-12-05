#ifndef RATA_MFILE_H
#define RATA_MFILE_H

/* Buffered binary file writer for the media writers (WAV, AVI, FLAC): little / big endian
   helpers, 64-bit positions, and patching of bytes already written (chunk sizes, indexes). */

#include <windows.h>
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

typedef struct RataMFile {
    HANDLE   h;
    uint8_t* buf;
    size_t   cap;
    size_t   len;        /* bytes waiting in buf */
    uint64_t pos;        /* file position of buf[0] */
    bool     failed;     /* a write failed (disk full...): everything after is dropped */
} RataMFile;

bool     rata_mf_open(RataMFile* f, const wchar_t* path);
bool     rata_mf_close(RataMFile* f);        /* flushes; false if anything failed */
bool     rata_mf_write(RataMFile* f, const void* p, size_t n);
uint64_t rata_mf_tell(const RataMFile* f);
/* Overwrites n bytes at an earlier position (flushes first) and returns to the end */
bool     rata_mf_patch(RataMFile* f, uint64_t at, const void* p, size_t n);

static inline bool rata_mf_u8(RataMFile* f, uint8_t v) { return rata_mf_write(f, &v, 1); }
static inline bool rata_mf_le16(RataMFile* f, uint16_t v) { uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; return rata_mf_write(f, b, 2); }
static inline bool rata_mf_le32(RataMFile* f, uint32_t v) {
    uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) };
    return rata_mf_write(f, b, 4);
}
static inline bool rata_mf_le64(RataMFile* f, uint64_t v) { return rata_mf_le32(f, (uint32_t)v) && rata_mf_le32(f, (uint32_t)(v >> 32)); }
static inline bool rata_mf_fourcc(RataMFile* f, const char* cc) { return rata_mf_write(f, cc, 4); }
static inline void rata_put_le32(uint8_t* b, uint32_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); b[2] = (uint8_t)(v >> 16); b[3] = (uint8_t)(v >> 24); }
static inline void rata_put_le16(uint8_t* b, uint16_t v) { b[0] = (uint8_t)v; b[1] = (uint8_t)(v >> 8); }
static inline void rata_put_le64(uint8_t* b, uint64_t v) { rata_put_le32(b, (uint32_t)v); rata_put_le32(b + 4, (uint32_t)(v >> 32)); }
static inline bool rata_mf_patch32(RataMFile* f, uint64_t at, uint32_t v) { uint8_t b[4]; rata_put_le32(b, v); return rata_mf_patch(f, at, b, 4); }

#endif
