/* tools/app_full2.hc -- BROAD full app (single main): helpers via G4 (fact/fib/gcd),
 * FP via G1 (double arithmetic OK/BAD), division (64-bit /7 direct OK/BAD),
 * struct (field access OK/BAD), strings (pointer walk OK/BAD), formatted print
 * (G2 fixed so reverse-copy works), exit 0. */
I64 write(I32 fd, U0 *buf, U64 n);

I64 fact(I64 n){ return n<=1?1:n*fact(n-1); }
I64 fib(I64 n){ return n<2?n:fib(n-1)+fib(n-2); }
I64 gcd(I64 a, I64 b){ return b==0?a:gcd(b, a%b); }

int main() {
    U8 msg[256]; I64 len=0;
    /* helpers/recursion */
    if (fact(10)==3628800 && fib(10)==55 && gcd(48,18)==6) write(1,"HELPER-RECUR-OK\n",16); else write(1,"HELPER-RECUR-BAD\n",17);
    /* FP double arithmetic */
    double d = 1.5 * 2.0 + 0.5;   /* 3.5 */
    if (d == 3.5) write(1,"FP-ARITH-OK\n",12); else write(1,"FP-ARITH-BAD\n",13);
    /* 64-bit division direct compare (works per i64c) */
    I64 q = 1234567890123LL / 7;
    if (q == 176366841446LL) write(1,"I64DIV-OK\n",10); else write(1,"I64DIV-BAD\n",11);
    /* struct field access */
    struct Pt { I64 x; I64 y; } pt; pt.x=7; pt.y=9;
    if (pt.x==7 && pt.y==9) write(1,"STRUCT-OK\n",10); else write(1,"STRUCT-BAD\n",11);
    /* string pointer walk checksum */
    char *s = "WUbuOS"; I64 sum=0; char *p=s; while(*p){ sum=sum+(I64)(U8)*p; p=p+1; }
    if (sum==549) write(1,"STR-WALK-OK\n",12); else write(1,"STR-WALK-BAD\n",13);
    return 0;
}
