// The order facts are learned in, and the value of 'p++' and 'i--'.
#include <stdlib.h>
struct vec { int len; int *_Owned _Nullable __counted_by(len) data; int tag; };
struct bits { unsigned lo : 3; int hi : 5; int whole; };
struct node { int v; struct node *_Owned _Nullable next; };
struct _View view { const char *__counted_by(len) p; size_t len; };
static const int ro[8] = {1, 2, 3, 4, 5, 6, 7, 8};
void use(int); void eat(char *_Owned p); void eat_node(struct node *_Owned p);

int f0(struct view y, int c) { if (c < y.len && c >= 0) use(y.p[c]); return 0; } // refused
int f1(struct view y, int c) { if (c >= 0 && c < y.len) use(y.p[c]); return 0; }
int f2(struct view y, int c) { if (c < y.len) if (c >= 0) use(y.p[c]); return 0; } // refused
int f3(struct view y, int c) { if (c >= y.len || c < 0) return 0; use(y.p[c]); return 0; } // refused
int f4(struct view y, int c) { if (!(c < y.len && c >= 0)) return 0; use(y.p[c]); return 0; } // refused
int f5(int *__counted_by(n) d, size_t n, int c) { if (c < n && c >= 0) use(d[c]); return 0; } // refused
int f6(int *__counted_by(n) d, unsigned n, int c) { if (c < n && c >= 0) use(d[c]); return 0; } // refused
int f7(int *__counted_by(n) d, int n, int c) { if (c < n && c >= 0) use(d[c]); return 0; }
int f8(int c) { if (c < sizeof ro / sizeof *ro && c >= 0) use(ro[c]); return 0; } // refused
int f9(int c) { if (c < 8u && c >= 0) use(ro[c]); return 0; } // refused
int f10(int c, unsigned u) { if (c <= u && c >= 0 && u < 8) use(ro[c]); return 0; }
int f11(int c, int n) { if (c + 1 < n && n <= 8 && c >= 0) use(ro[c]); return 0; } // refused
int f12(int c, int n) { if (c < n - 1 && n > 0 && n <= 8 && c >= 0) use(ro[c]); return 0; }
int f13(int c, int n) { if (c < n * 2 && n > 0 && n <= 4 && c >= 0) use(ro[c]); return 0; }
int f14(int c) { if (c < 0 || c >= 8) return c; use(ro[c++]); return c; }
int f15(unsigned c) { if (c >= 8) return c; use(ro[c++]); return c; }
int f16(unsigned c) { if (c >= 8) return c; use(ro[c--]); return c; } // refused
int f17(unsigned c) { if (c >= 8) return c; int x = ro[c++]; return x; }
int f18(unsigned c) { if (c >= 8) return c; int x = ro[c]; c++; return x; }
int f19(unsigned c) { if (c >= 7) return c; int x = ro[++c]; return x; }
int f20(int *__counted_by(n) d, int n) { int i = 0, s = 0; while (i < n) s += d[i++]; return s; }
int f21(int *__counted_by(n) d, int n) { int i = 0; while (i < n) d[i++] = 0; return 0; }
int f22(int *__counted_by(n) d, int n) { int i = 0; while (i < n) use(d[i++]); return 0; }
int f23(int *__counted_by(n) d, int n) { int i = n; while (i > 0) use(d[--i]); return 0; }
int f24(int *__counted_by(n) d, int n) { int i = n; while (i-- > 0) use(d[i]); return 0; }
int f25(int *__counted_by(n) d, int n) { int i = 0; while (i < n) { int x = d[i++]; use(x); } return 0; }
int f26(int *__counted_by(n) d, int n) { int i = 0; while (i < n) { (void)d[i++]; } return 0; }
int f27(int *__counted_by(n) d, int n) { int i = 0, x; while (i < n) { x = d[i++]; use(x); } return 0; }
int f28(int *__counted_by(n) d, int n) { int i = 0; while (i < n) { d[i++]++; } return 0; }
int f29(int *__counted_by(n) d, int n) { int i = 0; while (i < n) { d[i++] += 2; } return 0; }
int f30(int *__counted_by(n) d, int n) { int i = 0; while (i + 1 < n) { d[i++] = 1; d[i++] = 2; } return 0; } // refused
int f31(int *__counted_by(n) d, int n) { int i = 0; if (i < n) return d[i++]; return 0; }
int f32(int *__counted_by(n) d, int n) { int i = 0; if (i < n && d[i++] == 3) return 1; return 0; }
int f33(void) { char *p = malloc(8); if (!p) return 0; char *q = p; *q++; free(p); return 0; } // refused
int f34(void) { char *p = malloc(8); if (!p) return 0; char *q = p; *q++ = 1; free(p); return 0; } // refused
int f35(void) { char *p = malloc(8); if (!p) return 0; char *q = p; *q = 1; q++; *q = 2; free(p); return 0; }
int f36(void) { char *p = malloc(8); if (!p) return 0; char *q = p; *++q = 1; free(p); return 0; }
int f37(void) { char *p = malloc(8); if (!p) return 0; char *q = p; char c = *q++; free(p); return c; } // refused
int f38(void) { char *p = malloc(8); if (!p) return 0; char *q = p; char *r = q++; *r = 1; free(p); return 0; } // refused
int f39(int *__counted_by(n) d, int n) { if (n < 2) return 0; int *q = d; use(*q++); use(*q++); return 0; } // refused
int f40(int *__counted_by(n) d, int n) { if (n < 2) return 0; int *q = d; use(*q++); use(q[0]); return 0; } // refused
int f41(int *__counted_by(n) d, int n) { if (n < 2) return 0; int *q = d + 1; use(*q--); use(*q); return 0; } // refused
int f42(int *__counted_by(n) d, int n) { int *q = d; for (int i = 0; i < n; i++) use(*q++); return 0; } // refused
int f43(struct bits *b) { b->lo = 3; return ro[b->lo]; }
int f44(struct bits *b) { b->hi = 3; return ro[b->hi]; }
int f45(struct bits *b) { b->whole = 3; return ro[b->whole]; }
int f46(struct bits *b, int *w) { b->lo = 3; *w = 1; return ro[b->lo]; } // refused
int f47(void) { struct bits b = {0}; b.lo = 3; return ro[b.lo]; }
int f48(struct bits *b) { if (b->lo < 4) return ro[b->lo]; return 0; } // refused
int f49(struct bits *b) { unsigned k = b->lo; return ro[k]; } // refused
int f50(struct bits *b) { unsigned k = b->lo; if (k < 8) return ro[k]; return 0; }
int f51(struct bits *b) { int k = b->whole; if (k >= 0 && k < 8) return ro[b->whole]; return 0; }
