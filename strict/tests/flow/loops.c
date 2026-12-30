// Loops, and the jumps out of, into and round them.
int f(int);

int while_loop(int n) { while (n) n--; return n; }
int do_loop(int n) { do n--; while (n); return n; }
int for_loop(int n) { int s = 0; for (int i = 0; i < n; i++) s += i; return s; }
int while_break(int n) { while (1) { if (n == 3) break; n--; } return n; }
int for_continue(int n) { for (int i = 0; i < n; i++) { int k = f(i); if (k) continue; f(k); } return n; }
// 'continue' goes to the test, not to the top.
int do_continue(int n) { do { if (n == 2) continue; f(n); } while (--n); return n; }
int nested_break(int n) {
  for (int i = 0; i < n; i++) {
    int a = i;
    for (;;) { int b = a; if (b) break; a++; }
  }
  return n;
}
void forever(void) { for (;;); }
int and_loop(int a, int b) { while (a && b) a--; return a; }

int goto_out(int n) {
  for (int i = 0; i < n; i++) {
    int k = f(i);
    while (k) { int j = k; if (j == 5) goto out; k--; }
  }
  return 0;
out:
  return 1;
}
int goto_in(int c) {
  if (c) goto in;
  for (;;) {
    int k = 1;
in:
    k = f(c);
    if (k) return k;
  }
}
int goto_back(int n) {
again:;
  int k = f(n);
  if (k) { int j = k; n = j; goto again; }
  return n;
}
int goto_first(int n) { top: n--; if (n) goto top; return n; }
int computed_goto(int n) {
  static void *const to[] = {&&a, &&b};
  { int k = n; goto *to[k & 1]; }
a: return 1;
b: return 2;
}
int statement_label_only(int n) { if (n) goto end; f(n); end: ; return 0; }
