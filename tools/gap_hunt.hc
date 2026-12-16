/* tools/gap_hunt.hc -- T3 gap hunt (single main, working index patterns).
 * Tests FP, struct, 64-bit div, recursion-via-helper, using DIRECT literals
 * (no strinit -- that's a known bug) and OK/BAD via equality (no formatting).
 * Recursion uses a helper `fact` -> tests the thin-emitter helper limitation. */
I64 write(I32 fd, U0 *buf, U64 n);

I64 fact(I64 n) { if (n <= 1) return 1; return n * fact(n - 1); }

int main() {
    /* FP: double arithmetic (1.5+2.25 == 3.75) */
    double d = 1.5 + 2.25;
    if (d == 3.75) write(1, "FP-OK\n", 6); else write(1, "FP-BAD\n", 7);
    /* struct field access in main */
    struct Pt { I64 x; I64 y; } pt;
    pt.x = 10; pt.y = 20;
    if (pt.x == 10 && pt.y == 20) write(1, "STRUCT-OK\n", 11); else write(1, "STRUCT-BAD\n", 12);
    /* 64-bit divide (known-good, re-confirm) */
    I64 big = 1234567890123LL;
    I64 q = big / 7;
    if (q == 1763668414461LL) write(1, "I64DIV-OK\n", 10); else write(1, "I64DIV-BAD\n", 11);
    /* recursion via helper fact(5)==120 -> tests thin-emitter helper emission */
    I64 f = fact(5);
    if (f == 120) write(1, "RECUR-OK\n", 9); else write(1, "RECUR-BAD\n", 10);
    return 0;
}
