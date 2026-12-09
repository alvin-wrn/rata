#include <windows.h>
#include <bcrypt.h>

#include "net/rata_seal.h"

#include <string.h>

#ifndef BCRYPT_SUCCESS
#define BCRYPT_SUCCESS(s) ((NTSTATUS)(s) >= 0)
#endif

/* ---- numbers modulo 2^255 - 19: 16 limbs of 16 bits, the same steps whatever they hold ---- */

typedef int64_t Fe[16];

static const Fe kJ = { 0x6D06, 7 };                             /* 486662, of the curve */

static void fe_carry(Fe o)
{
    for (int i = 0; i < 16; ++i) {
        o[i] += (int64_t)1 << 16;
        const int64_t c = o[i] >> 16;
        o[(i + 1) % 16] += i < 15 ? c - 1 : 38 * (c - 1);
        o[i] -= c * 65536;
    }
}

static void fe_swap(Fe a, Fe b, int64_t yes)
{
    const int64_t m = ~(yes - 1);
    for (int i = 0; i < 16; ++i) { const int64_t t = m & (a[i] ^ b[i]); a[i] ^= t; b[i] ^= t; }
}

static void fe_add(Fe o, const Fe a, const Fe b) { for (int i = 0; i < 16; ++i) o[i] = a[i] + b[i]; }
static void fe_sub(Fe o, const Fe a, const Fe b) { for (int i = 0; i < 16; ++i) o[i] = a[i] - b[i]; }

static void fe_mul(Fe o, const Fe a, const Fe b)
{
    int64_t t[31] = { 0 };
    for (int i = 0; i < 16; ++i) for (int j = 0; j < 16; ++j) t[i + j] += a[i] * b[j];
    for (int i = 0; i < 15; ++i) t[i] += 38 * t[i + 16];
    memcpy(o, t, sizeof(Fe));
    fe_carry(o);
    fe_carry(o);
}

/* a to the power of a number of that many bits, all ones but the last five: low */
static void fe_pow(Fe o, const Fe a, int bits, const uint8_t low)
{
    Fe c;
    memcpy(c, a, sizeof(Fe));
    for (int i = bits - 2; i >= 0; --i) {
        fe_mul(c, c, c);
        if (i >= 5 || (low >> i & 1)) fe_mul(c, c, a);
    }
    memcpy(o, c, sizeof(Fe));
}

static void fe_invert(Fe o, const Fe a) { fe_pow(o, a, 255, 11); }          /* p - 2 = 2^255 - 21: ones down to 01011 */
static void fe_square_q(Fe o, const Fe a) { fe_pow(o, a, 254, 22); }        /* (p - 1) / 2 = 2^254 - 10: ones down to 10110 */

static void fe_get(Fe o, const uint8_t b[32])
{
    for (int i = 0; i < 16; ++i) o[i] = b[2 * i] + ((int64_t)b[2 * i + 1] << 8);
    o[15] &= 0x7FFF;
}

static void fe_put(uint8_t b[32], const Fe a)
{
    Fe t, m;
    memcpy(t, a, sizeof(Fe));
    for (int k = 0; k < 3; ++k) fe_carry(t);
    for (int k = 0; k < 2; ++k) {
        m[0] = t[0] - 0xFFED;
        for (int i = 1; i < 15; ++i) { m[i] = t[i] - 0xFFFF - (m[i - 1] >> 16 & 1); m[i - 1] &= 0xFFFF; }
        m[15] = t[15] - 0x7FFF - (m[14] >> 16 & 1);
        const int64_t neg = m[15] >> 16 & 1;
        m[14] &= 0xFFFF;
        fe_swap(t, m, 1 - neg);
    }
    for (int i = 0; i < 16; ++i) { b[2 * i] = (uint8_t)(t[i] & 0xFF); b[2 * i + 1] = (uint8_t)(t[i] >> 8 & 0xFF); }
}

/* RFC 7748 */
void rata_seal_x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32])
{
    static const Fe k121665 = { 0xDB41, 1 };
    uint8_t z[32];
    Fe x, a = { 1 }, b, c = { 0 }, d = { 1 }, e, f;
    memcpy(z, scalar, 32);
    z[31] = (uint8_t)((z[31] & 127) | 64);
    z[0] &= 248;
    fe_get(x, point);
    memcpy(b, x, sizeof(Fe));
    for (int i = 254; i >= 0; --i) {
        const int64_t r = z[i >> 3] >> (i & 7) & 1;
        fe_swap(a, b, r);
        fe_swap(c, d, r);
        fe_add(e, a, c); fe_sub(a, a, c);
        fe_add(c, b, d); fe_sub(b, b, d);
        fe_mul(d, e, e); fe_mul(f, a, a);
        fe_mul(a, c, a); fe_mul(c, b, e);
        fe_add(e, a, c); fe_sub(a, a, c);
        fe_mul(b, a, a); fe_sub(c, d, f);
        fe_mul(a, c, k121665);
        fe_add(a, a, d);
        fe_mul(c, c, a); fe_mul(a, d, f);
        fe_mul(d, b, x); fe_mul(b, e, e);
        fe_swap(a, b, r);
        fe_swap(c, d, r);
    }
    fe_invert(c, c);
    fe_mul(a, a, c);
    fe_put(out, a);
    SecureZeroMemory(z, sizeof(z));
}

/* Any 32 bytes to a point of the curve (Elligator 2, RFC 9380): -J / (1 + 2 r^2), or the other root when that is not one */
void rata_seal_map(uint8_t out[32], const uint8_t r[32])
{
    static const Fe one = { 1 }, zero = { 0 };
    Fe u, t, x, y, g, e;
    uint8_t b[32];
    fe_get(u, r);
    fe_mul(t, u, u);
    fe_add(t, t, t);
    fe_add(t, t, one);
    fe_invert(t, t);
    fe_mul(x, t, kJ);
    fe_sub(x, zero, x);
    fe_carry(x);
    fe_add(g, x, kJ);                                           /* x^3 + J x^2 + x = x (x (x + J) + 1) */
    fe_mul(g, g, x);
    fe_add(g, g, one);
    fe_mul(g, g, x);
    fe_square_q(e, g);
    fe_put(b, e);                                               /* 1, 0, or p - 1 when it has no root */
    fe_sub(y, zero, x);
    fe_sub(y, y, kJ);
    fe_carry(y);
    fe_swap(x, y, (b[31] >> 6) & 1);
    fe_put(out, x);
}

/* ---- of Windows ---- */

static BCRYPT_ALG_HANDLE g_sha512, g_mac256, g_gcm;

static BOOL CALLBACK algs_open(PINIT_ONCE o, PVOID a, PVOID* b)
{
    (void)o; (void)a; (void)b;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&g_sha512, BCRYPT_SHA512_ALGORITHM, NULL, 0)) ||
        !BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&g_mac256, BCRYPT_SHA256_ALGORITHM, NULL, BCRYPT_ALG_HANDLE_HMAC_FLAG)) ||
        !BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&g_gcm, BCRYPT_AES_ALGORITHM, NULL, 0)) ||
        !BCRYPT_SUCCESS(BCryptSetProperty(g_gcm, BCRYPT_CHAINING_MODE, (PUCHAR)(size_t)BCRYPT_CHAIN_MODE_GCM, sizeof(BCRYPT_CHAIN_MODE_GCM), 0))) return FALSE;
    return TRUE;
}

static bool algs(void)
{
    static INIT_ONCE once = INIT_ONCE_STATIC_INIT;
    return InitOnceExecuteOnce(&once, algs_open, NULL, NULL) != 0;
}

bool rata_seal_random(void* out, size_t n)
{
    return BCRYPT_SUCCESS(BCryptGenRandom(NULL, (PUCHAR)out, (ULONG)n, BCRYPT_USE_SYSTEM_PREFERRED_RNG));
}

typedef struct Bit { const void* p; size_t n; } Bit;

static bool sha512(const Bit* b, int nb, uint8_t out[64])       /* each with its length before */
{
    BCRYPT_HASH_HANDLE h = NULL;
    bool ok = algs() && BCRYPT_SUCCESS(BCryptCreateHash(g_sha512, &h, NULL, 0, NULL, 0, 0));
    for (int i = 0; ok && i < nb; ++i) {
        uint32_t n = (uint32_t)b[i].n;
        ok = BCRYPT_SUCCESS(BCryptHashData(h, (PUCHAR)&n, 4, 0)) && BCRYPT_SUCCESS(BCryptHashData(h, (PUCHAR)(size_t)b[i].p, n, 0));
    }
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(h, out, 64, 0));
    if (h) BCryptDestroyHash(h);
    return ok;
}

/* ---- two sides that meet ---- */

bool rata_seal_half(const char* password, const uint8_t sid[RATA_SEAL_SID], uint8_t mine[32], uint8_t say[32])
{
    static const char what[] = "RATA workspace, point";
    const Bit b[3] = { { what, sizeof(what) }, { password, strlen(password) }, { sid, RATA_SEAL_SID } };
    uint8_t h[64], at[32];
    if (!sha512(b, 3, h) || !rata_seal_random(mine, 32)) return false;
    rata_seal_map(at, h);
    rata_seal_x25519(say, mine, at);
    SecureZeroMemory(h, sizeof(h));
    SecureZeroMemory(at, sizeof(at));
    return true;
}

bool rata_seal_agree(const uint8_t sid[RATA_SEAL_SID], const uint8_t mine[32], const uint8_t said[32], const uint8_t heard[32],
                     bool host, uint8_t tx[RATA_SEAL_KEY], uint8_t rx[RATA_SEAL_KEY])
{
    static const char what[] = "RATA workspace, keys";
    uint8_t k[32], h[64], any = 0;
    rata_seal_x25519(k, mine, heard);
    for (int i = 0; i < 32; ++i) any |= k[i];
    const Bit b[5] = { { what, sizeof(what) }, { sid, RATA_SEAL_SID }, { k, 32 }, { host ? said : heard, 32 }, { host ? heard : said, 32 } };
    const bool ok = any && sha512(b, 5, h);                     /* nothing: what came was no real point */
    if (ok) { memcpy(tx, host ? h : h + 32, 32); memcpy(rx, host ? h + 32 : h, 32); }
    SecureZeroMemory(k, sizeof(k));
    SecureZeroMemory(h, sizeof(h));
    return ok;
}

bool rata_seal_derive(const uint8_t key[RATA_SEAL_KEY], const void* label, size_t n, uint8_t out[RATA_SEAL_KEY])
{
    BCRYPT_HASH_HANDLE h = NULL;
    const bool ok = algs() && BCRYPT_SUCCESS(BCryptCreateHash(g_mac256, &h, NULL, 0, (PUCHAR)(size_t)key, RATA_SEAL_KEY, 0)) &&
                    BCRYPT_SUCCESS(BCryptHashData(h, (PUCHAR)(size_t)label, (ULONG)n, 0)) && BCRYPT_SUCCESS(BCryptFinishHash(h, out, RATA_SEAL_KEY, 0));
    if (h) BCryptDestroyHash(h);
    return ok;
}

/* ---- messages ---- */

bool rata_seal_open(RataSeal* s, const uint8_t key[RATA_SEAL_KEY])
{
    BCRYPT_KEY_HANDLE k = NULL;
    rata_seal_free(s);
    if (!algs() || !BCRYPT_SUCCESS(BCryptGenerateSymmetricKey(g_gcm, &k, NULL, 0, (PUCHAR)(size_t)key, RATA_SEAL_KEY, 0))) return false;
    s->k = k;
    return true;
}

void rata_seal_free(RataSeal* s)
{
    if (s->k) BCryptDestroyKey((BCRYPT_KEY_HANDLE)s->k);
    s->k = NULL;
}

static void info(BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO* a, uint8_t nonce[12], uint64_t no, const void* head, size_t hn, uint8_t* tag)
{
    memset(nonce, 0, 12);
    memcpy(nonce + 4, &no, 8);
    BCRYPT_INIT_AUTH_MODE_INFO(*a);
    a->pbNonce    = nonce;
    a->cbNonce    = 12;
    a->pbAuthData = hn ? (PUCHAR)(size_t)head : NULL;
    a->cbAuthData = (ULONG)hn;
    a->pbTag      = tag;
    a->cbTag      = RATA_SEAL_TAG;
}

bool rata_seal_put(RataSeal* s, uint64_t no, const void* head, size_t hn, uint8_t* d, size_t n, uint8_t tag[RATA_SEAL_TAG])
{
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO a;
    uint8_t nonce[12];
    ULONG   got = 0;
    info(&a, nonce, no, head, hn, tag);
    return s->k && BCRYPT_SUCCESS(BCryptEncrypt((BCRYPT_KEY_HANDLE)s->k, d, (ULONG)n, &a, NULL, 0, d, (ULONG)n, &got, 0)) && got == n;
}

bool rata_seal_get(RataSeal* s, uint64_t no, const void* head, size_t hn, uint8_t* d, size_t n, const uint8_t tag[RATA_SEAL_TAG])
{
    BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO a;
    uint8_t nonce[12];
    ULONG   got = 0;
    info(&a, nonce, no, head, hn, (uint8_t*)(size_t)tag);
    return s->k && BCRYPT_SUCCESS(BCryptDecrypt((BCRYPT_KEY_HANDLE)s->k, d, (ULONG)n, &a, NULL, 0, d, (ULONG)n, &got, 0)) && got == n;
}
