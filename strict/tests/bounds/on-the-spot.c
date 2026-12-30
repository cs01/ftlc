// What an index says of the sum in it is not there the next time round a loop.
#include <stdlib.h>
#include <string.h>
void use(int); void eat(char *_Owned p);
void make_into(char *_Owned _Nullable *p); void plain_into(char **p); void str_into(char *__null_terminated *p); void cinto(const char **p);
char *_Owned _Nullable make(int n);

int f0(int *__counted_by(n) d, int n, int i, int c) { if (n <= 0) return 0; if (c) i = 0; else if (i < 0 || i >= n) return 0; int k = n - 1 - i; use(d[k]); return n; }
int f1(int *__counted_by(n) d, int n, int i, int c) { if (n <= 0) return 0; if (c) i = 0; else if (i < 0 || i >= n) return 0; use(d[n - 1 - i]); return n; }
int f2(int *__counted_by(n) d, int n, int i) { if (i < n && i >= 0) { int *q = d + (n - 1 - i); use(*q); } return n; }
int f3(int *__counted_by(n) d, int n, int i) { if (i < n && i >= 0) { int k = n - 1 - i; int *q = d + k; use(*q); } return n; }
int f4(int *__counted_by(n) d, int n, int i) { if (i < n && i >= 0) use(d[n - 1 - i]); return n; }
int f5(int *__counted_by(n) d, int n) { for (int i = 0; i < n; i++) { int *q = &d[n - 1 - i]; use(*q); } return n; }
int f6(int *__counted_by(n) d, int n) { for (int i = 0; i < n; i++) { int *q = d + (n - 1 - i); use(*q); } return n; }
int f7(int *__counted_by(n) d, int n) { for (int i = 0; i < n; i++) { int *q = d + n - 1 - i; use(*q); } return n; }
int f8(int *__counted_by(n) d, int n) { for (int i = 0; i < n; i++) use(d[n - 1 - i]); return n; }
int f9(int *__counted_by(n) d, int n) { if (n > 0) for (int i = 0; ; i++) { use(d[n - 1 - i]); if (i + 1 >= n) break; } return n; } // refused
int f10(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { (void)(n - 1 - i); use(d[n - 1 - i]); i++; } while (i < n); return n; } // refused
int f11(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { d[0] = n - 1 - i; use(d[n - 1 - i]); i++; } while (i < n); return n; } // refused
int f12(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { d[i + 0] += 2; i++; } while (i < n); return n; } // refused
int f13(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { d[i] += 2; i++; } while (i < n); return n; } // refused
int f14(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { d[n - 1 - i] += 2; i++; } while (i < n); return n; } // refused
int f15(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { if (n - 1 - i == 3) use(1); use(d[n - 1 - i]); i++; } while (i < n); return n; }
int f16(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { int *q = d + (n - 1 - i); if (*q) use(1); i++; } while (i < n); return n; }
int f17(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { int *q = d + (n - 1 - i); use(*q); i++; } while (i < n); return n; }
int f18(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { int *q = d + (n - 1 - i); use(d[n - 1 - i]); i++; } while (i < n); return n; }
int f19(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { int k = n - 1 - i; int *q = d + k; use(*q); i++; } while (i < n); return n; }
int f20(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { int k = n - i; use(d[i]); i++; } while (i < n); return n; }
int f21(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { int k = n - i; use(d[k - 1]); i++; } while (i < n); return n; }
int f22(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { int k = n - i; use(k); i++; } while (i < n); return n; }
int f23(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { use(*(d + (n - 1 - i))); i++; } while (i < n); return n; } // refused
int f24(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { use(d[i]); i++; } while (i < n); return n; } // refused
int f25(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { use(d[n - i - 1]); i++; } while (i < n); return n; } // refused
int f26(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) do { use(n - 1 - i); use(d[n - 1 - i]); i++; } while (i < n); return n; } // refused
int f27(int *__counted_by(n) d, int n) { int i = 0; if (n > 0) use(d[n - 1 - i]); return n; }
int f28(int *__counted_by(n) d, int n) { int i = 0; if (n > 1) do { d[n - 1 - i] += 2; i++; } while (i < n); return n; } // refused
int f29(int *__counted_by(n) d, int n) { int i = 0; int *q; if (n > 0) do { q = d + (n - 1 - i); use(*q); i++; } while (i < n); return n; }
int f30(int *__counted_by(n) d, int n) { int i = 0; while (i < n) { d[n - 1 - i] += 2; i++; } return n; }
