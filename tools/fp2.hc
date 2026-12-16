I64 write(I32 fd, U0 *buf, U64 n);
int main() {
  double s = 1.0 + 1.0;
  if (s == 2.0) write(1,"FP1-OK\n",7); else write(1,"FP1-BAD\n",8);
  double s2 = 0.5 + 0.25;
  if (s2 == 0.75) write(1,"FP2-OK\n",7); else write(1,"FP2-BAD\n",8);
  I64 big = 1234567890123LL;
  I64 q = big / 7, r = big % 7;
  if (q*7 + r == big) write(1,"BIGDIV-OK\n",10); else write(1,"BIGDIV-BAD\n",11);
  return 0;
}
