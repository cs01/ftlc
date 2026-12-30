// Conversions between kinds of pointers.
#include <stdlib.h>
struct o; struct s { int a, b; };
struct vf { void *_Unchecked u; struct s *_Unchecked su; void *__unsafe_indexable _Unchecked w; };

void f0(void *p) { __unsafe { int *q = (int *)p; (void)q; } }
void f1(void *p) { __unsafe { int *q = (int *__single)p; (void)q; } }
void f2(void *p) { __unsafe { int *__single q = p; (void)q; } }
void f3(void *p) { __unsafe { void *q = p; (void)q; } } // refused
void f4(void *p) { __unsafe { int *q; q = p; (void)q; } } // refused
void f5(void *p) { __unsafe { char *q = p; (void)q; } } // refused
void f6(void *p) { __unsafe { struct s *q = (struct s *)p; q->a = 1; } }
void f7(void *p) { __unsafe { ((struct s *)p)->a = 1; } }
void f8(void *p) { __unsafe { ((struct s *)p)[0].a = 1; } }
void f9(void *p) { __unsafe { ((struct s *)p)[1].a = 1; } } // refused
void f10(void *p) { __unsafe { *(int *)p = 1; } }
void g11(int *p); void f11(void *p) { __unsafe { g11(p); } }
int *f12(void *p) { __unsafe { return p; } }
void f13(struct o *p) { __unsafe { int *q = (int *)p; (void)q; } }
void f14(void *__sized_by(8) p) { __unsafe { int *q = p; (void)q; } }
void f15(void *p) { void *q = p; __unsafe { int *r = q; (void)r; } } // refused
void f16(char *p) { __unsafe { int *q = (int *)p; (void)q; } }
void f17(char *p) { __unsafe { int *__single q = (int *)p; (void)q; } }
void f18(struct s *p) { __unsafe { char *q = (char *)p; (void)q; } }
void f21(unsigned long p) { __unsafe { int *__unsafe_indexable q = (int *)p; (void)q; } }
void f22(unsigned long p) { __unsafe { int *__single q = (int *)p; (void)q; } } // refused
void g23(int *p); void f23(unsigned long p) { __unsafe { g23((int *)p); } } // refused
void f24(unsigned long p) { __unsafe { int *q = __unsafe_forge_single(int *, p); (void)q; } }
void f25(unsigned long p) { __unsafe { int *__single q = (int *__single)p; (void)q; } } // refused
int f26(unsigned long p) { __unsafe { return (int *)p == 0; } }
void f27(struct vf *v) { __unsafe { struct s *q = v->su; (void)q; } }
void f28(struct vf *v) { __unsafe { struct s *q = v->u; (void)q; } } // refused
void f29(struct vf *v) { __unsafe { struct s *q = v->w; (void)q; } } // refused
void f30(struct vf *v) { __unsafe { struct s *q = (struct s *)v->u; (void)q; } }
void f31(void) { __unsafe { int a[4]; int *__indexable p = a; p--; } } // refused
void f32(void) { __unsafe { int a[4]; int *p = a; p--; (void)p; } }
void f33(int i) { __unsafe { int a[4]; int *__indexable p = a; int *__indexable q = p - i; (void)q; } }
void f34(int i) { __unsafe { int a[4]; int *__indexable p = a; int *__indexable q = p + i; (void)q; } }
void f35(void) { __unsafe { int a[4]; int *__indexable p = a; int *__indexable q = p + -1; (void)q; } } // refused
void f36(void) { __unsafe { int a[4]; int *__indexable p = a; p -= 1; (void)p; } } // refused
void f37(void) { __unsafe { int a[4]; int *__indexable p = a; p[-1] = 1; } } // refused
void f38(void) { __unsafe { int a[4]; int *p = a; p[-1] = 1; } }
void f39(void) { __unsafe { int *q = 0; int **p = &q; (void)p; } } // refused
void f41(void) { __unsafe { int *q = 0; int **p = (int **)&q; (void)p; } } // refused
void f44(void) { __unsafe { const char *q = ""; const char **p = &q; (void)p; } } // refused
void f45(void) { __unsafe { const char *q = 0; const char *__null_terminated *p = &q; (void)p; } } // refused
int **f46(int **a) { __unsafe { int *q = 0; return &q; } } // refused
void f47(const char *__null_terminated p) { __unsafe { const char *__single q = p; (void)q; } } // refused
void f48(const char *__null_terminated p) { const char *__single q = p; (void)q; } // refused
void g49(const char *__single p); void f49(const char *p) { g49(p); } // refused
const char *__single f50(const char *p) { return p; } // refused
void f51(const char *__single p) { const char *q = p; (void)q; }
void f52(const char *__single p) { const char *__null_terminated q = p; (void)q; } // refused
void f53(int a[4]) { __unsafe { a[5] = 1; } }
