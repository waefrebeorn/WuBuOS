I64 write(I32 fd, U0 *buf, U64 n);
double dblret(double x){ return x + 1.0; }
int main() {
  double r = dblret(2.5) + 1.0;
  if (r == 4.5) write(1,"D1-VAR-OK\n",9); else write(1,"D1-VAR-BAD\n",10);
  if (dblret(1.0) == 2.0) write(1,"D1-DIRECT-OK\n",13); else write(1,"D1-DIRECT-BAD\n",14);
  return 0;
}
