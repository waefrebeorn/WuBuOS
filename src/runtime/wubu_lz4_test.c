/* wubu_lz4_test.c -- SLERM-2009 gate.
 *
 * Two directions, and the second one is the whole point:
 *   1. blocks the REFERENCE produced  -> our decompressor -> byte-identical to the original;
 *   2. blocks WE produced             -> written out for tools/verify_lz4_blocks.py, which decompresses
 *      them with /usr/bin/python3's lz4.block. Our encoder agreeing with our decoder proves nothing:
 *      a shared misunderstanding of the offset or the length nibble round-trips perfectly.
 *
 * Negative cases assert the refusal CODES, not just failure, because "returns -1" is also what a
 * truncated read does.
 */
#include "wubu_lz4.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int checks, failures;

static void check(int cond, const char *what)
{
    checks++;
    if (!cond) { failures++; printf("FAIL: %s\n", what); }
}

static unsigned char *slurp(const char *path, size_t *n)
{
    FILE *f = fopen(path, "rb");
    if (!f) { printf("cannot open %s\n", path); *n = 0; return NULL; }
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    unsigned char *buf = malloc((size_t)sz + 1);
    if (buf && fread(buf, 1, (size_t)sz, f) != (size_t)sz) { free(buf); buf = NULL; }
    fclose(f);
    *n = buf ? (size_t)sz : 0;
    return buf;
}

static const char *FIXTURES[] = {
    "text_repeat", "zeros_64k", "noise_8k", "real_source",
    "tiny3", "twelve", "mixed", "longrun"
};

int main(void)
{
    const char *ours_dir = getenv("TMPDIR");
    char dir[512];
    snprintf(dir, sizeof dir, "%s/lz4_ours", ours_dir ? ours_dir : "/tmp");
    char cmd[600];
    snprintf(cmd, sizeof cmd, "mkdir -p %s", dir);
    if (system(cmd) != 0) { printf("cannot create %s\n", dir); return 1; }

    double ratio_sum = 0.0;
    int n_ratio = 0;

    for (size_t i = 0; i < sizeof FIXTURES / sizeof FIXTURES[0]; i++) {
        char po[600], pl[600];
        snprintf(po, sizeof po, "tests/fixtures/lz4/%s.orig", FIXTURES[i]);
        snprintf(pl, sizeof pl, "tests/fixtures/lz4/%s.lz4", FIXTURES[i]);
        size_t on = 0, ln = 0;
        unsigned char *orig = slurp(po, &on);
        unsigned char *blk = slurp(pl, &ln);
        if (!orig || !blk) { printf("missing fixture %s\n", FIXTURES[i]); free(orig); free(blk); return 1; }

        /* 1. the reference's block, through our decoder */
        unsigned char *out = malloc(on + 1);
        int err = 0;
        long got = wubu_lz4_decompress(blk, ln, out, on, &err);
        check(got == (long)on, FIXTURES[i]);
        if (got == (long)on) check(memcmp(out, orig, on) == 0, FIXTURES[i]);
        if (got != (long)on) printf("  %s: decompress %ld != %zu (%s)\n", FIXTURES[i], got, on,
                                     wubu_lz4_reason(err));

        /* 2. our block, for the external verifier */
        size_t cap = wubu_lz4_compress_bound(on);
        unsigned char *mine = malloc(cap ? cap : 1);
        err = 0;
        long clen = wubu_lz4_compress(orig, on, mine, cap, &err);
        check(clen > 0, FIXTURES[i]);
        if (clen > 0) {
            char path[700];
            snprintf(path, sizeof path, "%s/%s.lz4", dir, FIXTURES[i]);
            FILE *f = fopen(path, "wb");
            check(f != NULL, path);
            if (f) { check(fwrite(mine, 1, (size_t)clen, f) == (size_t)clen, path); fclose(f); }

            /* and it must survive our own decoder too (necessary, not sufficient) */
            unsigned char *rt = malloc(on + 1);
            err = 0;
            long back = wubu_lz4_decompress(mine, (size_t)clen, rt, on, &err);
            check(back == (long)on && memcmp(rt, orig, on) == 0, FIXTURES[i]);
            free(rt);

            if (on) {
                double r = (double)clen / (double)on;
                ratio_sum += r;
                n_ratio++;
                printf("  %-12s %7zu -> %6ld (%.3f)\n", FIXTURES[i], on, clen, r);
            }
        }
        free(mine);
        free(out);
        free(orig);
        free(blk);
    }

    /* Negative cases: the refusal codes are the contract. */
    {
        unsigned char dst[64];
        int err = 0;
        unsigned char off0[] = { 0x00, 0x00, 0x00 };            /* token 0, offset 0 */
        check(wubu_lz4_decompress(off0, sizeof off0, dst, sizeof dst, &err) == -1, "offset 0 refused");
        check(err == WUBU_LZ4_BAD_OFFSET, "offset 0 code");

        unsigned char far[] = { 0x10, 'A', 0xFF, 0x7F };         /* offset 32767 with 1 byte out */
        check(wubu_lz4_decompress(far, sizeof far, dst, sizeof dst, &err) == -1, "far offset refused");
        check(err == WUBU_LZ4_BAD_OFFSET, "far offset code");

        unsigned char trunc[] = { 0xF0 };                        /* literal length extension missing */
        check(wubu_lz4_decompress(trunc, sizeof trunc, dst, sizeof dst, &err) == -1, "truncated refused");
        check(err == WUBU_LZ4_TRUNCATED, "truncated code");

        unsigned char many[604];                                 /* 600 literals into 64 bytes */
        many[0] = 0xF0; many[1] = 255; many[2] = 255; many[3] = 75;   /* 15+255+255+75 = 600 */
        memset(many + 4, 'x', 600);
        check(wubu_lz4_decompress(many, sizeof many, dst, sizeof dst, &err) == -1, "overflow refused");
        check(err == WUBU_LZ4_OVERFLOW, "overflow code");

        /* 4 literals, offset 1, matchlen 4 (token low nibble 0), then the input ENDS: illegal tail. */
        unsigned char tail[] = { 0x40, 'a', 'b', 'c', 'd', 0x01, 0x00 };
        check(wubu_lz4_decompress(tail, sizeof tail, dst, sizeof dst, &err) == -1, "match-ended block refused");
        check(err == WUBU_LZ4_BAD_TAIL, "bad tail code");

        check(wubu_lz4_decompress(NULL, 4, dst, sizeof dst, &err) == -1, "null src refused");
        check(err == WUBU_LZ4_ARGS, "null src code");
    }

    if (n_ratio) printf("mean ratio %.3f over %d fixture(s)\n", ratio_sum / n_ratio, n_ratio);
    printf("=== wubu_lz4: %d passed, %d failed ===\n", checks - failures, failures);
    return failures ? 1 : 0;
}
