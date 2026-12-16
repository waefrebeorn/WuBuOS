/* tools/app_neg.hc -- NEGATIVE CONTROL: single main, prints a WRONG CHK (12345) */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    U8 msg[64];
    I64 len = 0;
    msg[0]='C'; msg[1]='H'; msg[2]='K'; msg[3]='='; len = 4;
    U8 tmp[32]; I64 n = 0;
    I64 v = 12345;
    if (v == 0) { tmp[n] = '0'; n++; }
    while (v > 0) { tmp[n] = (U8)('0' + (v % 10)); n++; v = v / 10; }
    I64 src = n;
    while (src > 0) { src--; msg[len] = tmp[src]; len++; }
    msg[len] = '\n'; len++;
    write(1, msg, len);
    return 0;
}
