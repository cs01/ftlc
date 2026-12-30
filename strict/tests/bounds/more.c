// Bit-fields, '_Pre' and pointers that may be null.
typedef __SIZE_TYPE__ size_t;
struct S { int x; };
struct sb { int b; unsigned u; long l; unsigned long ul; int a[4]; };
struct q { int *_Unchecked p; };

int f0(struct S *_Nullable s) { int *_Nullable x = s ? &s->x : 0; if (x) return s->x + *x; return 0; } // refused
int f1(int c) { int v = 1; int *_Nullable p = c ? &v : 0; if (c) return *p; return 0; } // refused
int f2(int c) { int v = 1; int *_Nullable p = c ? &v : 0; if (p) return *p; return 0; } // refused
int f3(int c) { int v = 1; int *_Nullable __single p = c ? &v : 0; if (p) return *p; return 0; } // refused
int f4(int c, int *k) { int *_Nullable p = c ? k : 0; if (p) return *p; return 0; }
int f5(int c, struct q *k) { return 0 ? *k->p : 1; }
int f6(int c, struct q *k) { return 1 ? 2 : *k->p; }
int f7(int c, struct q *k) { if (0) return *k->p; return 1; }
int f8(const char *__null_terminated s) { while (s[0]) s++; return *s; }
int f9(const int *__counted_by(n) p, size_t off, size_t n) _Pre(off + 4 <= n) { return p[off] + p[off + 1] + p[off + 2] + p[off + 3]; }
int f10(const int *__counted_by(n) p, size_t off, size_t n) _Pre(off < n) { return p[off]; }
int f11(const int *__counted_by(n) p, int off, int n) _Pre(off >= 0 && off + 4 <= n) { return p[off] + p[off + 1] + p[off + 2] + p[off + 3]; }
int f12(struct sb *s, int *a) { s->u = 2; *a = 1; return s->a[s->u]; } // refused
int f13(struct sb *s, int *a) { if (s->u < 4) return s->a[s->u]; return 0; }
int f14(struct sb *s, int *a) { if (s->u < 4) { return s->a[s->u]; } return 0; }
int f15(struct sb *s, int *a) { if (s->u < 4) { int *q = &s->a[1]; q[0] = 1; return s->a[s->u]; } return 0; } // refused
