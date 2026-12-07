#ifndef RATA_MFILE_H
#define RATA_MFILE_H

/* Buffered binary file writer for the media writers (WAV, AVI, FLAC, MP4): little / big endian
   helpers, 64-bit positions, and patching of bytes already written (chunk sizes, indexes).
   While a file is open a small thread asks Windows every few seconds to put what was written
   on the disk itself, so a power cut costs seconds, not everything in the system's cache; it
   is never waited for. */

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
    DWORD    error;      /* Windows error of that write */
    uint64_t disk;       /* bytes at the start of the file that were really written */
    bool     cut;        /* rewound: the end of the file is set at close */
    HANDLE   sync_h, sync_thread, sync_stop;
} RataMFile;

/* Creates the file; an existing one is never touched (fails with ERROR_FILE_EXISTS) */
bool     rata_mf_open(RataMFile* f, const wchar_t* path);
bool     rata_mf_close(RataMFile* f);        /* flushes; false if anything failed */
bool     rata_mf_write(RataMFile* f, const void* p, size_t n);
bool     rata_mf_flush(RataMFile* f);        /* hands what is buffered to Windows */
uint64_t rata_mf_tell(const RataMFile* f);
/* Overwrites n bytes at an earlier position (flushes first) and returns to the end. Also works
   after a failure, for bytes that reached the file. */
bool     rata_mf_patch(RataMFile* f, uint64_t at, const void* p, size_t n);
/* Goes back to `at` (at most f->disk) and continues there: after a full disk the last data
   makes room for the index. What lies behind the final position is cut off at close. */
bool     rata_mf_rewind(RataMFile* f, uint64_t at);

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
