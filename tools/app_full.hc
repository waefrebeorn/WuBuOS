/* tools/app_full.hc -- FULL HolyC app, single main: computes CHK over a string
 * plus a 1..50 loop, prints "CHK=<sum>\n" via write(1,...), exits 0.
 * NOTE: uses SEPARATE index updates (arr[i]=v; i++; and src-- then tmp[src])
 * because WuBuNOS miscompiles index side-effects INSIDE a subscript
 * (arr[i++]=v / arr[--n]) -- a known T4 codegen gap (see diag6). */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    U8 msg[128];
    I64 len = 0;
    char *s = "WUbuOS full app test";
    char *p = s;
    I64 sum = 0;
    while (*p) { sum = sum + (I64)(U8)*p; p = p + 1; }
    I64 i;
    for (i = 1; i <= 50; i++) sum = sum + i;
    /* prefix "CHK=" */
    msg[0]='C'; msg[1]='H'; msg[2]='K'; msg[3]='='; len = 4;
    /* fill tmp LSB-first with SEPARATE index updates (avoids codegen gap) */
    U8 tmp[32]; I64 n = 0;
    if (sum == 0) { tmp[n] = '0'; n++; }
    while (sum > 0) { tmp[n] = (U8)('0' + (sum % 10)); n++; sum = sum / 10; }
    /* copy tmp MSB-first to msg using separate index ops (avoids gap) */
    I64 src = n;
    while (src > 0) { src--; msg[len] = tmp[src]; len++; }
    msg[len] = '\n'; len++;
    write(1, msg, len);
    return 0;
}
