// What a local may be.
struct s { int a; int *_Owned _Nullable o; };
struct _View vw { int *p; };

void f2(void) { int *a[3] = {0}; int **p = a; (void)p; } // refused
int f3(int *x) { int *a[2] = {x, x}; return *a[1]; } // refused
int f4(int *x) { int *a[2]; a[0] = x; a[1] = x; return *a[1]; } // refused
int f5(int *x) { struct vw v = {x}; struct vw *w = &v; return *w->p; } // refused
int f6(int *x) { struct vw v = {x}; return *v.p; }
int f7(struct s *x) { struct s *q = x; struct s *__single *w = 0; return q->a; } // refused
int f8(struct s *x) { int *_Owned _Nullable *__single w = &x->o; return *w != 0; } // refused
int f9(const char *__null_terminated s) { const char *__null_terminated a[2] = {s, s}; return a[1][0]; } // refused
int f10(void) { const char *_Static a[2] = {"x", "y"}; return a[1][0]; } // refused
int f11(int i) { static const char *const a[2] = {"x", "y"}; return a[i & 1][0]; }
void f12(void) { int *q = 0; int *__bidi_indexable *p; p = &q; } // refused
int f14(int *x) { int *__single a[2][2] = {{x, x}, {x, x}}; return *a[1][0]; } // refused
int f15(int *x) { int *__single q = x; int **p = 0; if (*x) p = &q; return p != 0; } // refused
int f16(int *x) { typeof(x) q = x; return *(1 ? &q : 0) != 0; } // refused
int f17(int *x) { int *__single q = x; return **&q; }
int f18(int *x) { int *__single q = x; int **p = 0; return p == &q; } // refused
