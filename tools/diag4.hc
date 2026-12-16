/* tools/diag4.hc -- isolate: small vs large array in digit loop, reverse-copy,
 * and array-declared-with-string-initializer */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    /* 1: small array (8) digit format + reverse */
    U8 tmp8[8]; I64 n=0; I64 v=3124;
    while (v>0) { tmp8[n++]=(U8)('0'+(v%10)); v=v/10; }
    U8 msg8[16]; I64 len=0;
    while(n>0) msg8[len++]=tmp8[--n];
    msg8[len++]='\n';
    write(1,"small8:",7); write(1,msg8,len);

    /* 2: large array (32) digit format + reverse */
    U8 tmp32[32]; n=0; v=3124;
    while (v>0) { tmp32[n++]=(U8)('0'+(v%10)); v=v/10; }
    I64 len2=0;
    while(n>0) msg8[len2++]=tmp32[--n];
    msg8[len2++]='\n';
    write(1,"large32:",8); write(1,msg8,len2);

    /* 3: array declaration with string initializer */
    U8 c1[] = "ABC";
    write(1,"strinit:",9); write(1,c1,4);

    return 0;
}
