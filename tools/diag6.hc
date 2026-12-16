/* tools/diag6.hc -- pinpoint: forward copy (separate inc) vs value-from-counter
 * vs strinit. All with separate increments to avoid double-increment confound. */
I64 write(I32 fd, U0 *buf, U64 n);

int main() {
    /* A1: forward copy tmp[n] -> msg[len], separate increments, NO division */
    U8 tmp[4]; tmp[0]='D'; tmp[1]='C'; tmp[2]='B'; tmp[3]='A';
    U8 msg[8]; I64 len=0; I64 n=0;
    while(n<4){ msg[len]=tmp[n]; len++; n++; }
    msg[len]='\n'; len++;
    write(1,"fwdcopy:",8); write(1,msg,len);   /* expect "DCBA\n" */

    /* B1: value-from-counter loop (NO division), direct read */
    U8 t2[8]; I64 n2=0; I64 x=48;
    while(n2<8){ t2[n2]=x; n2++; x=x+1; }
    write(1,"valcounter:",12); write(1,t2,n2);  /* expect "01234567" */

    /* B2: value-from-counter with DIVISION in value, direct read */
    U8 t3[8]; I64 n3=0; I64 y=3124;
    while(y>0){ t3[n3]=(U8)('0'+(y%10)); n3++; y=y/10; }
    write(1,"valdiv:",8); write(1,t3,n3);        /* expect "4213" */

    /* C: strinit */
    U8 c1[] = "XYZ";
    write(1,"strinit2:",10); write(1,c1,4);
    return 0;
}
