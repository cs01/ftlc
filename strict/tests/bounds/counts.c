// Pointers with a declared count, and the count and pointer of a group.
typedef __SIZE_TYPE__ size_t;
struct _View buf { size_t len; char *__counted_by(len) data; };
struct fx { int n; int d[] __counted_by(n); };
struct two { int n; int *_Nullable _Owned __counted_by_or_null(n) p; };
int ext(void);

void counts_1(void) { char a[4]; struct buf c = {4, a}; (void)c; }
void counts_2(void) { char a[4]; struct buf c = {5, a}; (void)c; } // refused
void counts_3(void) { char a[4] = {0}; struct buf c; c.data = a; c.len = 4; (void)c; }
void counts_4(struct fx *b) { b->n = 1; } // refused
void counts_5(struct fx *b) { if (b->n > 1) b->n = b->n - 1; } // refused
void counts_6(struct fx *b, struct fx *c) { b = c; b->n = c->n; } // refused
void counts_7(int *__counted_by(4) p) { p = p + 1; } // refused
void counts_8(int *__counted_by(4) p, int *__counted_by(5) q) { p = q; }
void counts_9(int *__counted_by(4) p, int *__counted_by(3) q) { p = q; } // refused
void counts_10(int *__counted_by(4) p, int *__counted_by(n) q, int n) { if (n >= 4) p = q; }
void counts_11(struct buf *b, int x) { b->data[x ? 1 : 0] = 0; } // refused
void counts_12(char *__counted_by(n) p, size_t n) { char *q = p; q++; n = 2; } // refused
void counts_13(void) { int a[4] = {0}; int n = 4; int *__counted_by(n) p = a; p[3] = 1; n = 3; } // refused
void counts_14(void) { int a[4] = {0}; int n = 5; int *__counted_by(n) p = a; p[3] = 1; } // refused
int counts_15(int *__counted_by(n) p, int n) { int *__counted_by(n) q = p; return n > 0 ? q[0] : 0; } // refused
int counts_16(int *__counted_by(m) p, int m) { int n = m; int *__counted_by(n) q = p; return n > 0 ? q[0] : 0; }
int counts_17(int *__counted_by(m) p, int m) { int n = m; { int *__counted_by(n) q = p; return n > 0 ? q[0] : 0; } } // refused
int counts_18(struct two *t) { return t->p && t->n > 0 ? t->p[0] : 0; }
int counts_19(struct two *t) { return t->p ? t->p[0] : 0; } // refused
int counts_20(struct two *t) { int *_Nullable p = t->p; if (!p || t->n < 2) return 0; return p[1]; }
int counts_21(struct two *t) { int *_Nullable p = t->p; if (!p) return 0; int n = t->n; if (n < 2) return 0; ext(); return p[1]; }
