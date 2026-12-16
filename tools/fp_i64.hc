/* tools/fp_i64.hc -- isolate FP and large-I64 (self-consistent checks) */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    double a = 1.5, b = 2.25;
    double s = a + b;
    if (s == 3.75) write(1, "FPADD-OK\n", 9); else write(1, "FPADD-BAD\n", 10);
    double t = 2.0;
    if (t == 2.0) write(1, "FPCMP-OK\n", 9); else write(1, "FPCMP-BAD\n", 10);
    I64 big = 1234567890123LL;
    if (big == 1234567890123LL) write(1, "I64CONST-OK\n", 13); else write(1, "I64CONST-BAD\n", 14);
    I64 q = big / 7;
    I64 r = big % 7;
    if (q * 7 + r == big) write(1, "I64DIV7-OK\n", 12); else write(1, "I64DIV7-BAD\n", 13);
    I64 q2 = 3124 / 7;
    if (q2 * 7 + 3124 % 7 == 3124) write(1, "I64DIV7S-OK\n", 13); else write(1, "I64DIV7S-BAD\n", 14);
    return 0;
}
