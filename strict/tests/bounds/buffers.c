// Buffers passed with a count.
#include <string.h>
struct arr { int a[8]; int n; };
void sink(int *p);
void sinkn(int *__counted_by(n) p, int n);
void sinkc(const int *__counted_by(n) p, size_t n);
void g(const char *__counted_by(n) p, size_t n);

int buffers_1(int *__counted_by(n) p, size_t n) { sinkc(p, n); return 0; }
int buffers_2(int *__counted_by(n) p, size_t n) { if (n > 3) sinkc(p + 3, n - 3); return 0; }
int buffers_3(int *__counted_by(n) p, size_t n) { if (n > 3) sinkc(p + 3, n); return 0; } // refused
int buffers_4(int *__counted_by(n) p, size_t n) { sinkc(p, n - 1); return 0; } // refused
int buffers_5(void) { int a[5] = {0}; sinkc(a, 5); sinkc(a, sizeof a / sizeof a[0]); return 0; }
int buffers_6(void) { int a[5] = {0}; sinkc(a, 6); return 0; } // refused
int buffers_7(void) { int a[5] = {0}; sinkc(&a[1], 4); return 0; }
int buffers_8(void) { int a[5] = {0}; sinkc(&a[2], 4); return 0; } // refused
int buffers_9(int k) { int a[5] = {0}; sinkn(a, k); return 0; } // refused
int buffers_10(int k) { int a[5] = {0}; if (k >= 0 && k <= 5) sinkn(a, k); return 0; }
int buffers_11(int k) { int a[5] = {0}; if (k <= 5) sinkn(a, k); return 0; } // refused
int buffers_12(int *__counted_by(n) p, int n) { sinkc(p, n); return 0; }
int buffers_13(int *__counted_by(n) p, int n) { sink(p); return 0; } // refused
int buffers_14(int *__counted_by(n) p, int n) { if (n) sink(p); return 0; }
int buffers_15(int *__counted_by(n) p, int n) { if (n > 0) sink(p); return 0; }
int buffers_16(int *__counted_by(n) p, int n, int i) { if (i >= 0 && i < n) sink(&p[i]); return 0; }
void buffers_17(char *b) { g(b, 4); } // refused
void buffers_18(char *b) { g(b, 1); }
void buffers_19(char *b, char *d) { memcpy(b, d, 4); } // refused
void buffers_20(struct arr *a) { g((char *)a, 4); } // refused
void buffers_21(char *__counted_by(3) b) { g(b, 4); } // refused
void buffers_22(int *b) { memset(b, 0, 4); }
void buffers_23(int *b) { memset(b, 0, 8); } // refused
void buffers_24(int *b) { memset(b, 0, sizeof *b); }
void buffers_25(struct arr *b) { memset(b, 0, sizeof *b); }
void buffers_26(struct arr *b) { memset(b->a, 0, sizeof b->a); }
void buffers_27(struct arr *b) { memset(b->a, 0, sizeof *b); } // refused
void buffers_28(void) { int a[4]; memset(a, 0, 17); } // refused
void buffers_29(void) { int a[4]; memset(a, 0, sizeof a); }
void buffers_30(void) { int a[4]; memset(a + 1, 0, sizeof a); } // refused
void buffers_31(void) { int a[4]; memset(&a[1], 0, sizeof a - sizeof a[0]); }
void buffers_32(void) { char a[4]; char *p = a; g(p, 5); } // refused
void buffers_33(void) { char x; g(&x, 1); }
void buffers_34(void) { char x; g(&x, 2); } // refused
size_t buffers_35(void) { char a[4] = "abc"; return strlen(a); } // refused
size_t buffers_36(const char *__counted_by(n) p, size_t n) { return strlen(p); } // refused
size_t buffers_37(const char *p) { return strlen(p); }
size_t buffers_38(const char *p) { return strlen(p + 1); } // refused
void buffers_39(char *__counted_by(n) d, size_t n, const char *s) { size_t l = strlen(s); if (l < n) memcpy(d, s, l); } // refused
void buffers_40(char *__counted_by(n) d, size_t n, const char *__counted_by(m) s, size_t m) { if (m <= n) memcpy(d, s, m); }
void buffers_41(char *__counted_by(n) d, size_t n, const char *__counted_by(m) s, size_t m) { memcpy(d, s, m); } // refused
void buffers_42(void) { struct arr b; memset(b.a, 0, 36); } // refused
void buffers_43(struct arr *a) { g((char *)a, sizeof *a); } // refused
void buffers_44(struct arr *a) { char *c = (char *)a; c[1] = 1; } // refused
void buffers_45(int *a) { int *w = a; g((char *)w, 4); }
void buffers_46(struct arr *a) { memset((char *)a, 0, sizeof *a); } // refused
void buffers_47(int *__counted_by(4) a) { int *b = a; memset(b, 0, 20); } // refused
void buffers_48(void) { int a[4]; int *b = a; memset(b, 0, 20); } // refused
void buffers_49(void) { int a[2][4]; memset(a[0], 0, 20); } // refused
void buffers_50(void) { int a[2][4]; memset(a, 0, 33); } // refused
