// The same in a function annotated __unsafe.
#include <stdlib.h>
#include <string.h>
struct bf { size_t n; int *__counted_by(n) p; };
struct fl { size_t n; int a[] __counted_by(n); };
void takes(int *__counted_by(n) p, int n);
void str(const char *__null_terminated s);
void one(int *p);

__unsafe void f0(const char *p) { const char *__bidi_indexable q = p; (void)q; } // refused
__unsafe void f1(const char *__null_terminated p) { const char *__single q = p; (void)q; } // refused
__unsafe void f2(char *__counted_by(4) p) { const char *__null_terminated q = p; (void)q; }
__unsafe void f3(char *__counted_by(4) p) { str(p); }
__unsafe void f4(struct bf *b, int *__counted_by(4) p) { b->p = p; } // refused
__unsafe void f5(struct bf *b) { b->n = 4; } // refused
__unsafe void f6(struct bf *b) { b->n++; } // refused
__unsafe void f7(struct bf *b) { size_t *q = &b->n; (void)q; } // refused
__unsafe void f8(struct bf *b, int *__counted_by(4) p) { b->p = p; b->n = 4; }
__unsafe void f9(int *__counted_by(n) p, int n) { n = 3; } // refused
__unsafe void f10(int *__counted_by(n) p, int n) { p = p + 1; } // refused
__unsafe void f11(int *p) { p++; } // refused
__unsafe void f12(int *p) { p[1] = 2; } // refused
__unsafe void f13(int *__single p) { int *q = p + 1; (void)q; } // refused
__unsafe void f14(void) { int a[4]; takes(a, 5); } // refused
__unsafe void f15(int *__counted_by(4) p) { takes(p, 5); }
__unsafe void f16(int *__counted_by(4) p) { one(p); }
__unsafe void f17(int *__counted_by(4) p) { p[5] = 1; }
__unsafe void f18(void) { int a[4]; a[5] = 1; }
__unsafe void f19(void) { int a[4]; int *__indexable p = a; int *__indexable q = p - 1; (void)q; } // refused
__unsafe void f20(void *p) { int *q = p; (void)q; } // refused
__unsafe void f21(void *p) { p++; } // refused
__unsafe void f22(unsigned long p) { int *q = (int *)p; (void)q; } // refused
__unsafe void f23(const char *p) { while (*p) p++; }
__unsafe void f24(const char *__null_terminated p) { char c = p[1]; (void)c; } // refused
__unsafe void f25(const char *__null_terminated p) { p += 2; } // refused
__unsafe void f26(char *__null_terminated p) { p[0] = 'a'; }
__unsafe void f27(char *__null_terminated p) { *p = 'a'; }
__unsafe void f28(char *__null_terminated p) { (*p)++; }
__unsafe void f29(int n) { int m = n; int *__counted_by(m) q = 0; (void)q; }
__unsafe void f30(int m, int *p) { { int *__counted_by(m) q = p; (void)q; } } // refused
__unsafe void f31(int *p) { int m = 1; int *__counted_by(m) q = p; m = 2; (void)q; } // refused
__unsafe void f32(int *p) { int *__counted_by(2) q = p; (void)q; } // refused
__unsafe void f33(struct fl *p) { p->n = 3; } // refused
__unsafe void f35(int **p) { int *q; p = &q; } // refused
__unsafe void f36(void) { int *q = 0; int *__single *p = &q; (void)p; } // refused
__unsafe void f37(void) { strlen("a"); char b[4]; strlen(b); }
__unsafe void f38(const void *p, int *q) { memcpy(q, p, 8); } // refused
__unsafe void f39(int *q) { memset(q, 0, 8); } // refused
__unsafe void f40(int *__ended_by(e) q, int *e) { q++; } // refused
__unsafe void f41(int *__ended_by(e) q, int *e) { e = q; } // refused
struct o42; __unsafe void f42(struct o42 *p) { struct o42 *q = p; (void)q; }
struct o43; __unsafe void f43(struct o43 *p) { (void)(p + 1); } // refused
struct o44; __unsafe void f44(void *p) { struct o44 *q = p; (void)q; }
__unsafe void f45(void (*p)(int *)) { void (*q)(int *__counted_by(4)) = p; (void)q; }
__unsafe void f46(int *__counted_by(4) p) { int *__single q = p; (void)q; }
__unsafe void f47(int *_Nullable p) { *p = 1; }
__unsafe void f48(int *_Nullable p) { one(p); }
