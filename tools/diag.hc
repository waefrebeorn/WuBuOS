/* tools/diag.hc -- isolate: literal vs I64 vs I32 division formatting */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    U8 msg[256]; I64 len = 0;
    U8 c1[] = "CONST-3124\n";
    write(1, c1, 11);

    I64 v = 3124;
    U8 tmp[32]; I64 n = 0;
    if (v == 0) tmp[n++] = '0';
    while (v > 0) { tmp[n++] = (U8)('0' + (v % 10)); v = v / 10; }
    write(1, "I64:", 4);
    while (n > 0) msg[len++] = tmp[--n];
    msg[len++] = '\n';
    write(1, msg, len);

    I32 w = 3124;
    n = 0;
    if (w == 0) tmp[n++] = '0';
    while (w > 0) { tmp[n++] = (U8)('0' + (w % 10)); w = w / 10; }
    len = 0;
    write(1, "I32:", 4);
    while (n > 0) msg[len++] = tmp[--n];
    msg[len++] = '\n';
    write(1, msg, len);
    return 0;
}
