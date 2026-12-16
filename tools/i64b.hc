I64 write(I32 fd, U0 *buf, U64 n);
int main() {
  I64 big = 1234567890123LL;
  I64 q = big / 7;
  if (q*7 + big%7 == big) write(1,"BIGDIV7-OK\n",11); else write(1,"BIGDIV7-BAD\n",12);
  return 0;
}
