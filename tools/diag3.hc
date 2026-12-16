/* tools/diag3.hc -- local arrays: fill loop + read; and init from string */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    U8 tmp[8]; I64 i;
    for (i=0;i<8;i++) tmp[i] = (U8)('A'+i);
    write(1, tmp, 8);            /* expect "ABCDEFGH" */

    U8 b4[4];
    b4[0]='X'; b4[1]='Y'; b4[2]='Z'; b4[3]='\n';
    write(1, b4, 4);             /* expect "XYZ\n" */

    U8 c1[16];
    /* init from string literal via copy loop (avoid direct init) */
    U8 src[16];
    /* copy a literal using a string literal pointer */
    char *lit = "CONST-3124";
    i = 0;
    while (lit[i]) { c1[i] = (U8)lit[i]; i = i + 1; }
    c1[i] = '\n';
    write(1, c1, i+1);           /* expect "CONST-3124\n" */
    return 0;
}
