#ifndef RATA_DEFLATE_H
#define RATA_DEFLATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Most bytes rata_deflate writes for n bytes */
size_t rata_deflate_bound(size_t n);

/* Compresses n bytes at `src` (RFC 1951: hash chains, lazy matches, Huffman codes of its own per
   block). Matches may reach back into the `before` bytes that stand right before src, so that a
   long stream can be made in pieces by several threads: each piece but the last ends on a byte
   boundary and the next follows it. Returns the bytes written to out, 0 without memory. */
size_t rata_deflate(const uint8_t* src, size_t n, size_t before, bool last, uint8_t* out);

uint32_t rata_adler32(uint32_t a, const uint8_t* p, size_t n);   /* starts at 1 */
uint32_t rata_crc32(uint32_t c, const uint8_t* p, size_t n);     /* starts at 0 */

#endif
