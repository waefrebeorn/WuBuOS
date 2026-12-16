/* tools/diag5.hc -- isolate reverse-copy (no div) vs digit-loop vs strinit */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    /* A: reverse copy, NO division */
    U8 tmp[4]; tmp[0]='D'; tmp[1]='C'; tmp[2]='B'; tmp[3]='A';
    U8 msg[8]; I64 len=0; I64 n=4;
    while(n>0) msg[len++]=tmp[--n];
    msg[len++]='\n';
    write(1,"revcopy:",8); write(1,msg,len);   /* expect "ABCD\n" */

    /* B: digit loop, direct read (no reverse copy) */
    U8 t2[8]; I64 n2=0; I64 v=3124;
    while(v>0){ t2[n2++]=(U8)('0'+(v%10)); v=v/10; }
    write(1,"digit-direct:",13); write(1,t2,n2);  /* expect "4213" */

    /* C: string-initialized array */
    U8 c1[] = "ABC";
    write(1,"strinit:",9); write(1,c1,4);
    return 0;
}
