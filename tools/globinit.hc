/* tools/globinit.hc -- test global initializers (int g=42; char *msg="WUbuOS") */
I64 write(I32 fd, U0 *buf, U64 n);
int g = 42;              /* global int init */
char *msg = "WUbuOS";    /* global pointer to string init */
int main() {
    int h = g * 2;                       /* depends on global init applied */
    I64 sum = 0; char *p = msg; while(*p){ sum = sum + (I64)(U8)*p; p = p + 1; }
    if (h == 84 && sum == 549) write(1,"GLOBINIT-OK\n",12); else write(1,"GLOBINIT-BAD\n",13);
    return 0;
}
