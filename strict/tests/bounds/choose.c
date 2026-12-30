// What is known of a pointer picked by '?:'.
typedef __SIZE_TYPE__ size_t;

int f0(const char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const char *q = c ? p : p; return q[0]; } // refused
int f1(char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; char *q = c ? p : p; return q[0]; } // refused
int f2(const char *__counted_by(n) p, int n, int c) { if (n < 2) return 0; const char *q = c ? p : p; return q[0]; } // refused
int f3(const unsigned char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const unsigned char *q = c ? p : p; return q[0]; } // refused
int f4(const short *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const short *q = c ? p : p; return q[0]; } // refused
int f5(int *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; int *q = c ? p : p; return q[0]; } // refused
int f6(int *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; int *q = c ? p : p + 1; return q[0]; } // refused
int f7(int *__counted_by(n) p, size_t n, int c) { if (n < 3) return 0; int *q = c ? p : p + 1; return q[1]; } // refused
int f8(int *__counted_by(n) p, size_t n, int c) { if (n < 100) return 0; int *q = c ? p : p + 1; return q[n - 1]; } // refused
int f9(char *__counted_by(n) p, size_t n, int c) { if (n < 3) return 0; char *q = c ? p : p + 1; return q[1]; } // refused
int f10(const char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const char *__bidi_indexable q = c ? p : p; return q[0]; } // refused
int f11(const char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const char *q = p; return q[0]; }
int f12(const char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; return (c ? p : p)[0]; } // refused
int f13(const char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const char *a = p; const char *q = c ? a : a; return q[0]; }
int f14(char *__counted_by(n) p, size_t n, int c) { if (n < 3) return 0; char *q = c ? p + 1 : p + 1; return q[1]; }
int f15(char *__counted_by(n) p, size_t n, int c) { if (n < 3) return 0; char a[4]; char *q = c ? p + 1 : a; return q[1]; }
int f16(int *__counted_by(n) p, size_t n, int c) { if (n < 3) return 0; int *q = c ? p + 1 : p + 1; return q[1]; }
