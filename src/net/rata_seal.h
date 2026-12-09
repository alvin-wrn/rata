#ifndef RATA_SEAL_H
#define RATA_SEAL_H

/* What travels between the computers of a shared workspace, closed to everyone else.

   Two computers that meet agree on keys with CPace: an X25519 exchange whose starting point comes out of the
   password, or of an empty one. Whoever listens learns nothing, and whoever pretends to be the other side can
   try one password each time and no more: nothing that was said lets them try others on their own. With
   no password it still keeps listeners out, but not someone who stands in between.

   The messages are AES-256-GCM with a number that never repeats. AES, SHA-2 and the random numbers are those
   of Windows; the curve is here. */

#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

#define RATA_SEAL_KEY 32
#define RATA_SEAL_TAG 16
#define RATA_SEAL_SID 16               /* drawn by the host for every connection */

bool rata_seal_random(void* out, size_t n);

/* This side's half: `mine` is kept, `say` is what the other one gets */
bool rata_seal_half(const char* password, const uint8_t sid[RATA_SEAL_SID], uint8_t mine[32], uint8_t say[32]);
/* Both halves: a key for each direction. The same on both sides only with the same password. False: it can't be used */
bool rata_seal_agree(const uint8_t sid[RATA_SEAL_SID], const uint8_t mine[32], const uint8_t said[32], const uint8_t heard[32],
                     bool host, uint8_t tx[RATA_SEAL_KEY], uint8_t rx[RATA_SEAL_KEY]);
/* Another key out of one, by a label */
bool rata_seal_derive(const uint8_t key[RATA_SEAL_KEY], const void* label, size_t n, uint8_t out[RATA_SEAL_KEY]);

typedef struct RataSeal { void* k; } RataSeal;      /* not from two threads at once */

bool rata_seal_open(RataSeal* s, const uint8_t key[RATA_SEAL_KEY]);
void rata_seal_free(RataSeal* s);
/* In place. no: of this message, never twice with the same key. head: goes in clear but can't be changed */
bool rata_seal_put(RataSeal* s, uint64_t no, const void* head, size_t hn, uint8_t* d, size_t n, uint8_t tag[RATA_SEAL_TAG]);
bool rata_seal_get(RataSeal* s, uint64_t no, const void* head, size_t hn, uint8_t* d, size_t n, const uint8_t tag[RATA_SEAL_TAG]);

/* For the tests */
void rata_seal_x25519(uint8_t out[32], const uint8_t scalar[32], const uint8_t point[32]);
void rata_seal_map(uint8_t out[32], const uint8_t r[32]);

#endif
