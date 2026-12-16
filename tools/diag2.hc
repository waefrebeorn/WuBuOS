/* tools/diag2.hc -- is idiv correct? test via equality, no formatting */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    I64 q = 3124 / 10;
    I64 r = 3124 % 10;
    I32 wq = 3124 / 10;
    I32 wr = 3124 % 10;
    if (q == 312) write(1, "Q64-OK\n", 7); else write(1, "Q64-BAD\n", 8);
    if (r == 4)   write(1, "R64-OK\n", 7); else write(1, "R64-BAD\n", 8);
    if (wq == 312) write(1, "Q32-OK\n", 7); else write(1, "Q32-BAD\n", 8);
    if (wr == 4)   write(1, "R32-OK\n", 7); else write(1, "R32-BAD\n", 8);
    return 0;
}
