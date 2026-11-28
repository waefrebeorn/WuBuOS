/* wubu_lz4.c -- LZ4 block decompression and compression (own implementation, SLERM-2009).
 *
 * Format notes that matter for correctness, all from the published block spec:
 *   - a block is a run of SEQUENCES; a sequence is [token][litlen ext][literals][offset LE16][mlen ext]
 *   - token high nibble = literal length (15 => 255-byte extensions), low nibble = match length - 4
 *   - the match length is stored MINUS FOUR; an offset of 0 is never legal
 *   - the block ENDS in a literal-only sequence, and matches may not cover the last 5 bytes,
 *     nor start within 12 bytes of the end. The decoder enforces the ending rule; the encoder
 *     obeys all three. Without the 5/12 rules the reference decoder rejects our output, which
 *     is exactly what an oracle is for.
 */
#include "wubu_lz4.h"

#include <stdint.h>
#include <string.h>

#define LZ4_MINMATCH 4u
#define LZ4_LASTLITERALS 5u
#define LZ4_MFLIMIT 12u
#define LZ4_MAX_OFFSET 65535u
#define LZ4_HASH_BITS 13
#define LZ4_HASH_SIZE (1u << LZ4_HASH_BITS)

size_t wubu_lz4_compress_bound(size_t n) { return n + n / 255u + 16u; }

const char *wubu_lz4_reason(int err)
{
    switch (err) {
    case WUBU_LZ4_OK:         return "ok";
    case WUBU_LZ4_ARGS:       return "null pointer or zero capacity";
    case WUBU_LZ4_TRUNCATED:  return "sequence continues past the end of the input";
    case WUBU_LZ4_BAD_OFFSET: return "match offset 0 or beyond the bytes produced";
    case WUBU_LZ4_OVERFLOW:   return "output larger than the destination capacity";
    case WUBU_LZ4_BAD_TAIL:   return "block ends on a match instead of literals";
    case WUBU_LZ4_SHORT_OUT:  return "produced fewer bytes than required";
    default:                  return "unknown";
    }
}

long wubu_lz4_decompress(const unsigned char *src, size_t srclen,
                         unsigned char *dst, size_t dstcap, int *err)
{
    if (err) *err = WUBU_LZ4_OK;
    if (!src || !dst) { if (err) *err = WUBU_LZ4_ARGS; return -1; }
    /* An empty block is a legal encoding of empty output (the reference accepts it). */
    if (srclen == 0) return 0;

    size_t ip = 0, op = 0;
    for (;;) {
        if (ip >= srclen) { if (err) *err = WUBU_LZ4_BAD_TAIL; return -1; }
        unsigned token = src[ip++];

        size_t lit = token >> 4;
        if (lit == 15u) {
            unsigned s;
            do {
                if (ip >= srclen) { if (err) *err = WUBU_LZ4_TRUNCATED; return -1; }
                s = src[ip++];
                lit += s;
            } while (s == 255u);
        }
        if (lit > srclen - ip) { if (err) *err = WUBU_LZ4_TRUNCATED; return -1; }
        if (lit > dstcap - op) { if (err) *err = WUBU_LZ4_OVERFLOW; return -1; }
        if (lit) {
            memcpy(dst + op, src + ip, lit);
            ip += lit;
            op += lit;
        }
        /* Literals to the end of the input: the final (literal-only) sequence. */
        if (ip == srclen) break;
        if (srclen - ip < 2) { if (err) *err = WUBU_LZ4_TRUNCATED; return -1; }

        size_t offset = (size_t)src[ip] | ((size_t)src[ip + 1] << 8);
        ip += 2;
        if (offset == 0 || offset > op) { if (err) *err = WUBU_LZ4_BAD_OFFSET; return -1; }

        size_t mlen = token & 15u;
        if (mlen == 15u) {
            unsigned s;
            do {
                if (ip >= srclen) { if (err) *err = WUBU_LZ4_TRUNCATED; return -1; }
                s = src[ip++];
                mlen += s;
            } while (s == 255u);
        }
        mlen += LZ4_MINMATCH;
        if (mlen > dstcap - op) { if (err) *err = WUBU_LZ4_OVERFLOW; return -1; }

        /* Overlapping copies are the point of LZ4: copy byte by byte, never memcpy. */
        size_t from = op - offset;
        for (size_t i = 0; i < mlen; i++) dst[op + i] = dst[from + i];
        op += mlen;

        /* A block that ends immediately after a match is malformed: the format requires a
         * trailing literal run, and the reference decoder rejects it too. */
        if (ip == srclen) { if (err) *err = WUBU_LZ4_BAD_TAIL; return -1; }
    }
    return (long)op;
}

/* ---- encoder ------------------------------------------------------------------------- */

static unsigned lz4_hash(const unsigned char *p)
{
    unsigned v = (unsigned)p[0] | ((unsigned)p[1] << 8) |
                 ((unsigned)p[2] << 16) | ((unsigned)p[3] << 24);
    return (v * 2654435761u) >> (32 - LZ4_HASH_BITS);
}

static int emit_len(unsigned char *dst, size_t dstcap, size_t *op, size_t n)
{
    while (n >= 255u) {
        if (*op >= dstcap) return -1;
        dst[(*op)++] = 255u;
        n -= 255u;
    }
    if (*op >= dstcap) return -1;
    dst[(*op)++] = (unsigned char)n;
    return 0;
}

static int emit_sequence(unsigned char *dst, size_t dstcap, size_t *op,
                         const unsigned char *lit, size_t litlen,
                         size_t offset, size_t mlen)
{
    if (litlen > dstcap - *op) return -1;
    size_t need = 1 + litlen + 2;
    if (need > dstcap - *op) return -1;
    unsigned l4 = litlen < 15u ? litlen : 15u;
    unsigned m4 = mlen < 19u ? (unsigned)(mlen - LZ4_MINMATCH) : 15u;
    dst[(*op)++] = (unsigned char)((l4 << 4) | m4);
    if (litlen >= 15u && emit_len(dst, dstcap, op, litlen - 15u)) return -1;
    if (litlen) { memcpy(dst + *op, lit, litlen); *op += litlen; }
    if (*op + 2 > dstcap) return -1;
    dst[(*op)++] = (unsigned char)(offset & 0xffu);
    dst[(*op)++] = (unsigned char)((offset >> 8) & 0xffu);
    if (mlen - LZ4_MINMATCH >= 15u && emit_len(dst, dstcap, op, mlen - LZ4_MINMATCH - 15u)) return -1;
    return 0;
}

/* The final sequence carries literals only: no offset, no matchlength nibble. */
static int emit_last_literals(unsigned char *dst, size_t dstcap, size_t *op,
                              const unsigned char *lit, size_t litlen)
{
    if (dstcap - *op < 1 || litlen > dstcap - *op - 1) return -1;
    unsigned l4 = litlen < 15u ? (unsigned)litlen : 15u;
    dst[(*op)++] = (unsigned char)(l4 << 4);
    if (litlen >= 15u && emit_len(dst, dstcap, op, litlen - 15u)) return -1;
    if (litlen) { memcpy(dst + *op, lit, litlen); *op += litlen; }
    return 0;
}

long wubu_lz4_compress(const unsigned char *src, size_t srclen,
                       unsigned char *dst, size_t dstcap, int *err)
{
    if (err) *err = WUBU_LZ4_OK;
    if (!src || !dst) { if (err) *err = WUBU_LZ4_ARGS; return -1; }

    if (srclen == 0) {
        if (dstcap < 1) { if (err) *err = WUBU_LZ4_OVERFLOW; return -1; }
        dst[0] = 0; /* token: 0 literals, and the block ends here */
        return 1;
    }

    static const int32_t NONE = -1;
    int32_t table[LZ4_HASH_SIZE];
    for (size_t i = 0; i < LZ4_HASH_SIZE; i++) table[i] = NONE;

    size_t op = 0, anchor = 0, ip = 0;

    /* Too short for the 12/5 end rules: one literal-only sequence. */
    if (srclen >= LZ4_MFLIMIT + 1u) {
        size_t mflimit = srclen - LZ4_MFLIMIT;
        size_t matchlimit = srclen - LZ4_LASTLITERALS;
        while (ip <= mflimit) {
            unsigned h = lz4_hash(src + ip);
            int32_t ref = table[h];
            table[h] = (int32_t)ip;
            if (ref < 0 || (size_t)ref >= ip || ip - (size_t)ref > LZ4_MAX_OFFSET) { ip++; continue; }
            if (memcmp(src + ref, src + ip, LZ4_MINMATCH) != 0) { ip++; continue; }

            size_t mlen = LZ4_MINMATCH;
            while (ip + mlen < matchlimit && src[ref + mlen] == src[ip + mlen]) mlen++;
            if (emit_sequence(dst, dstcap, &op, src + anchor, ip - anchor, ip - (size_t)ref, mlen)) {
                if (err) *err = WUBU_LZ4_OVERFLOW;
                return -1;
            }
            ip += mlen;
            anchor = ip;
        }
    }

    /* Trailing literals (at least the last 5 bytes by construction). */
    if (emit_last_literals(dst, dstcap, &op, src + anchor, srclen - anchor)) {
        if (err) *err = WUBU_LZ4_OVERFLOW;
        return -1;
    }
    return (long)op;
}
