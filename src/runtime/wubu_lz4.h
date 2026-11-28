/* wubu_lz4.h -- LZ4 block format (LZ4_compress_default / LZ4_decompress_safe layout).
 *
 * Own implementation (docs/GOAL-SLERM.json, SLERM-2009). LZ4 is the format under zstd's
 * fast path, squashfs, kernel initramfs compression and a dozen container layers, so
 * both directions matter: we must decompress what the reference produces, and what we
 * produce must be decompressible BY the reference. The oracle is external by
 * construction (lz4 CLI / python lz4.block), never our own encoder agreeing with itself.
 *
 * This is the BLOCK format only -- no frame header, no checksum, no dictionary. A frame
 * parser belongs above this and must not be faked here.
 */
#ifndef WUBU_LZ4_H
#define WUBU_LZ4_H

#include <stddef.h>

enum {
    WUBU_LZ4_OK          =  0,
    WUBU_LZ4_ARGS        = -1,  /* null pointers / zero capacity */
    WUBU_LZ4_TRUNCATED   = -2,  /* token or literal run continues past the input */
    WUBU_LZ4_BAD_OFFSET  = -3,  /* offset 0, or beyond the bytes produced so far */
    WUBU_LZ4_OVERFLOW    = -4,  /* output larger than dstcap */
    WUBU_LZ4_BAD_TAIL    = -5,  /* block does not end in a literal-only sequence */
    WUBU_LZ4_SHORT_OUT   = -6   /* produced fewer bytes than the caller requires */
};

/* Upper bound on a compressed block of `n` bytes (same bound the reference uses). */
size_t wubu_lz4_compress_bound(size_t n);

/* Decompress one block. `dstcap` must be the EXACT expected size or larger: the block
 * format does not carry an output size, so the caller owns that knowledge -- that is a
 * property of LZ4, not a simplification here. Returns bytes produced, or -1 with *err. */
long wubu_lz4_decompress(const unsigned char *src, size_t srclen,
                         unsigned char *dst, size_t dstcap, int *err);

/* Compress one block. Greedy hash-chain matcher, honouring the two end-of-block rules the
 * reference decoder enforces: the last 5 bytes are literals, and the last match starts at
 * least 12 bytes before the end. Returns bytes written, or -1 with *err. */
long wubu_lz4_compress(const unsigned char *src, size_t srclen,
                       unsigned char *dst, size_t dstcap, int *err);

const char *wubu_lz4_reason(int err);

#endif
