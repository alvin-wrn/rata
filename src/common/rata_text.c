#include "common/rata_text.h"

#include <windows.h>
#include <stdlib.h>
#include <string.h>

#define CHUNK   1024u
#define CHUNKS  1024u      /* a million texts */
#define BUCKETS 4096u

typedef struct Text {
    const void* p;
    uint32_t    bytes;     /* with its end */
    uint32_t    next;      /* in the bucket */
    uint32_t    unit;      /* 1: char, 2: wchar_t */
} Text;

static Text*    g_chunk[CHUNKS];
static uint32_t g_bucket[BUCKETS];
static uint32_t g_n = 1u;              /* 0 is the empty text */
static SRWLOCK  g_lock = SRWLOCK_INIT;

static Text* text_at(uint32_t id) { return &g_chunk[id / CHUNK][id % CHUNK]; }

static uint32_t intern(const void* s, size_t bytes, uint32_t unit) {
    const uint8_t* b = (const uint8_t*)s;
    uint32_t h = 2166136261u ^ unit;
    for (size_t i = 0; i < bytes; ++i) h = (h ^ b[i]) * 16777619u;
    h = (h ^ (h >> 15)) % BUCKETS;

    uint32_t id = 0u;
    AcquireSRWLockExclusive(&g_lock);
    for (uint32_t k = g_bucket[h]; k && !id; k = text_at(k)->next) {
        const Text* t = text_at(k);
        if (t->unit == unit && t->bytes == bytes && memcmp(t->p, s, bytes) == 0) id = k;
    }
    if (!id && g_n < CHUNK * CHUNKS) {
        uint32_t c = g_n / CHUNK;
        if (!g_chunk[c]) g_chunk[c] = (Text*)calloc(CHUNK, sizeof(Text));
        void* copy = g_chunk[c] ? malloc(bytes) : NULL;
        if (copy) {
            memcpy(copy, s, bytes);
            id = g_n++;
            *text_at(id) = (Text){ copy, (uint32_t)bytes, g_bucket[h], unit };
            g_bucket[h] = id;
        }
    }
    ReleaseSRWLockExclusive(&g_lock);
    return id;
}

uint32_t rata_text(const char* s) {
    return (s && s[0]) ? intern(s, strlen(s) + 1u, 1u) : 0u;
}

uint32_t rata_text_w(const wchar_t* s) {
    return (s && s[0]) ? intern(s, (wcslen(s) + 1u) * sizeof(wchar_t), 2u) : 0u;
}

/* An id comes from a call that ended before, so its text is there without the lock */
const char* rata_text_get(uint32_t id) {
    return (id && id < g_n && text_at(id)->unit == 1u) ? (const char*)text_at(id)->p : "";
}

const wchar_t* rata_text_w_get(uint32_t id) {
    return (id && id < g_n && text_at(id)->unit == 2u) ? (const wchar_t*)text_at(id)->p : L"";
}
