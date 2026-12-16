I64 write(I32 fd, U0 *buf, U64 n);
int main() {
  I64 big = 1234567890123LL;
  I64 q = big / 7;
  if (q == 176366841446LL) write(1,"BIGDIV7Q-OK\n",13); else write(1,"BIGDIV7Q-BAD\n",14);
  return 0;
}
