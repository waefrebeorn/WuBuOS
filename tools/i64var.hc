I64 write(I32 fd, U0 *buf, U64 n);
int main() {
  I64 big = 1234567890123LL;
  I64 q2 = big / 2;
  if (q2 == 617283945061LL) write(1,"BIGDIV2-OK\n",11); else write(1,"BIGDIV2-BAD\n",12);
  I64 v = 987654321098LL;
  I64 q7 = v / 7;
  if (q7*7 + v%7 == v) write(1,"VARDIV7-OK\n",11); else write(1,"VARDIV7-BAD\n",12);
  I64 s = big + 1;
  if (s == 1234567890124LL) write(1,"I64ADD-OK\n",10); else write(1,"I64ADD-BAD\n",11);
  return 0;
}
