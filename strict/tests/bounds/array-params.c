// The length of 'a[n]' in a parameter list, and argc for argv, are set together with their pointer as any count is.
#include <stdio.h>
int p1(int n, const int a[n]) { n = 5; return a[n - 1]; } // refused
int p2(int n, const int a[n]) { n--; return n > 0 ? a[n - 1] : 0; } // refused
int p3(int n, const int a[n]) { a++; return n; } // refused
int p4(int n, const int a[2 * n]) { n = 4; return a[n]; } // refused
int p5(int n, const int a[static n]) { n = 4; return n > 2 ? a[2] : 0; } // refused
void change(int *);
int p6(int n, const int a[n]) { change(&n); return n > 0 ? a[0] : 0; } // refused
int p7(int n, const int a[n]) { int s = 0; while (n > 0) { s += *a; a++, n--; } return s; }
int p8(int n, const int a[n]) { int s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
int p9(int n, int m, const int a[n]) { m = 3; return n > 3 ? a[m] : 0; }
int p10(int n, int a[n]) { int b[3] = {1, 2, 3}; a = b, n = 3; return a[2]; }
int p11(int n, int m, int a[n]) { int b[3] = {1, 2, 3}; a = b, n = m; return a[2]; } // refused
int main(int argc, char **argv) {
  if (argc > 7) argc = 1000; // refused
  if (argc > 1) argc--, argv++;
  for (int i = 0; i < argc; i++) puts(argv[i]);
  return 0;
}
