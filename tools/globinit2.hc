I64 write(I32 fd, U0 *buf, U64 n);
int g = 42;
char *msg = "WUbuOS";
int main() {
    if (g == 42) write(1,"G-INT-OK\n",9); else write(1,"G-INT-BAD\n",10);
    I64 sum = 0; char *p = msg; while(*p){ sum = sum + (I64)(U8)*p; p = p + 1; }
    if (sum == 549) write(1,"G-STR-OK\n",9); else write(1,"G-STR-BAD\n",10);
    return 0;
}
