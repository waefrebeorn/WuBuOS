I64 write(I32 fd, U0 *buf, U64 n);
int main() {
  I64 big = 1234567890123LL;
  I64 q2 = big / 2;
  if (q2 == 617283945061LL) write(1,"BIGDIV2-OK\n",11); else write(1,"BIGDIV2-BAD\n",12);
  return 0;
}
