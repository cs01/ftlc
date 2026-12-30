// What a pointer is, and what it may become, does not change inside __unsafe.
#include <stdlib.h>
#include <string.h>
struct bf { size_t n; int *__counted_by(n) p; };
struct fl { size_t n; int a[] __counted_by(n); };
void takes(int *__counted_by(n) p, int n);
void str(const char *__null_terminated s);
void one(int *p);

void f0(const char *p) { __unsafe { const char *__bidi_indexable q = p; (void)q; } } // refused
void f1(const char *__null_terminated p) { __unsafe { const char *__single q = p; (void)q; } } // refused
void f2(char *__counted_by(4) p) { __unsafe { const char *__null_terminated q = p; (void)q; } }
void f3(char *__counted_by(4) p) { __unsafe { str(p); } }
void f4(struct bf *b, int *__counted_by(4) p) { __unsafe { b->p = p; } } // refused
void f5(struct bf *b) { __unsafe { b->n = 4; } } // refused
void f6(struct bf *b) { __unsafe { b->n++; } } // refused
void f7(struct bf *b) { __unsafe { size_t *q = &b->n; (void)q; } } // refused
void f9(int *__counted_by(n) p, int n) { __unsafe { n = 3; } } // refused
void f10(int *__counted_by(n) p, int n) { __unsafe { p = p + 1; } } // refused
void f11(int *p) { __unsafe { p++; } } // refused
void f12(int *p) { __unsafe { p[1] = 2; } } // refused
void f13(int *__single p) { __unsafe { int *q = p + 1; (void)q; } } // refused
void f14(void) { __unsafe { int a[4]; takes(a, 5); } } // refused
void f15(int *__counted_by(4) p) { __unsafe { takes(p, 5); } }
void f16(int *__counted_by(4) p) { __unsafe { one(p); } }
void f17(int *__counted_by(4) p) { __unsafe { p[5] = 1; } }
void f18(void) { __unsafe { int a[4]; a[5] = 1; } }
void f19(void) { __unsafe { int a[4]; int *__indexable p = a; int *__indexable q = p - 1; (void)q; } } // refused
void f20(void *p) { __unsafe { int *q = p; (void)q; } } // refused
void f21(void *p) { __unsafe { p++; } } // refused
void f22(unsigned long p) { __unsafe { int *q = (int *)p; (void)q; } } // refused
void f23(const char *p) { __unsafe { while (*p) p++; } }
void f24(const char *__null_terminated p) { __unsafe { char c = p[1]; (void)c; } } // refused
void f25(const char *__null_terminated p) { __unsafe { p += 2; } } // refused
void f26(char *__null_terminated p) { __unsafe { p[0] = 'a'; } }
void f27(char *__null_terminated p) { __unsafe { *p = 'a'; } }
void f28(char *__null_terminated p) { __unsafe { (*p)++; } }
void f29(int n) { __unsafe { int m = n; int *__counted_by(m) q = 0; (void)q; } }
void f30(int m, int *p) { __unsafe { { int *__counted_by(m) q = p; (void)q; } } } // refused
void f31(int *p) { __unsafe { int m = 1; int *__counted_by(m) q = p; m = 2; (void)q; } } // refused
void f32(int *p) { __unsafe { int *__counted_by(2) q = p; (void)q; } } // refused
void f33(struct fl *p) { __unsafe { p->n = 3; } } // refused
void f35(int **p) { __unsafe { int *q; p = &q; } } // refused
void f36(void) { __unsafe { int *q = 0; int *__single *p = &q; (void)p; } } // refused
void f37(void) { __unsafe { strlen("a"); char b[4]; strlen(b); } }
void f38(const void *p, int *q) { __unsafe { memcpy(q, p, 8); } } // refused
void f39(int *q) { __unsafe { memset(q, 0, 8); } } // refused
void f40(int *__ended_by(e) q, int *e) { __unsafe { q++; } } // refused
void f41(int *__ended_by(e) q, int *e) { __unsafe { e = q; } } // refused
struct o42; void f42(struct o42 *p) { __unsafe { struct o42 *q = p; (void)q; } }
struct o43; void f43(struct o43 *p) { __unsafe { (void)(p + 1); } } // refused
struct o44; void f44(void *p) { __unsafe { struct o44 *q = p; (void)q; } }
void f45(void (*p)(int *)) { __unsafe { void (*q)(int *__counted_by(4)) = p; (void)q; } }
void f46(int *__counted_by(4) p) { __unsafe { int *__single q = p; (void)q; } }
void f47(int *_Nullable p) { __unsafe { *p = 1; } }
void f48(int *_Nullable p) { __unsafe { one(p); } }
