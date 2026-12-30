// Counts and indexes in fields.
typedef __SIZE_TYPE__ size_t;
struct _View buf { size_t len; char *__counted_by(len) data; };
struct _View ints { size_t len; int *__counted_by(len) data; };
struct _View iints { int len; int *__counted_by(len) data; };
struct fam { size_t n; int d[] __counted_by(n); };
struct arr { int a[8]; int n; };
struct sized { int a[8]; size_t n; };
int touch(struct fam *f);
int peek(const struct fam *f);
void g(const char *__counted_by(n) p, size_t n);

int fields_1(struct fam *f, size_t i) { return i < f->n ? f->d[i] : 0; }
int fields_2(struct fam *f, size_t i) { return i <= f->n ? f->d[i] : 0; } // refused
int fields_3(struct fam *f, size_t i) { if (i >= f->n) return 0; touch(f); return f->d[i]; } // refused
int fields_4(struct fam *f, size_t i) { if (i >= f->n) return 0; peek(f); return f->d[i]; } // refused
int fields_5(struct fam *f, size_t i) { if (i >= f->n) return 0; f->d[i] = 3; return f->d[i]; } // refused
int fields_6(struct fam *f) { size_t s = 0; for (size_t i = 0; i < f->n; i++) s += f->d[i]; return (int)s; }
void fields_7(struct fam *f) { for (size_t i = 0; i < f->n; i++) f->d[i] = 0; }
void fields_8(struct fam *f, size_t i) { if (i < f->n) f->d[i] = touch(f); } // refused
void fields_9(struct fam *f, size_t i) { if (i < f->n) f->d[i] += 1; }
void fields_10(struct fam *f, size_t i) { if (i < f->n) f->d[i]++; }
int fields_11(struct fam *f, size_t i) { return i < f->n ? f->d[i] + touch(f) : 0; }
int fields_12(struct fam *f, size_t i) { return i < f->n ? touch(f) + f->d[i] : 0; } // refused
int fields_13(struct fam *f, size_t i, int *q) { if (i >= f->n) return 0; *q = 3; return f->d[i]; } // refused
int fields_14(struct fam *f, size_t i, size_t *q) { if (i >= f->n) return 0; *q = 3; return f->d[i]; } // refused
int fields_15(struct fam *f, size_t i) { if (i >= f->n) return 0; f->d[i] = 3; return f->d[i]; } // refused
int fields_16(struct ints *f, size_t i) { if (i >= f->len) return 0; f->data[i] = 3; return f->data[i]; } // refused
int fields_17(struct iints *f, int i) { if (i < 0 || i >= f->len) return 0; f->data[i] = 3; return f->data[i]; } // refused
int fields_18(struct buf *f, size_t i) { if (i >= f->len) return 0; f->data[i] = 3; return f->data[i]; } // refused
int fields_19(struct sized *f) { if (f->n >= 8) return 0; f->a[f->n] = 3; return f->a[f->n]; } // refused
int fields_20(struct arr *f) { if (f->n < 0 || f->n >= 8) return 0; f->a[f->n] = 3; return f->a[f->n]; } // refused
int fields_21(struct sized *f, float *q) { if (f->n >= 8) return 0; *q = 3; return f->a[f->n]; } // refused
int fields_22(struct sized *f, struct sized *g) { if (f->n >= 8) return 0; g->a[1] = 3; return f->a[f->n]; } // refused
int fields_23(struct sized *f, int *q) { if (f->n >= 8) return 0; *q = 1; return f->a[f->n]; } // refused
int fields_24(struct sized *f, int *q) { if (f->n >= 8) return 0; f->a[0] = 1; return f->a[f->n]; } // refused
int fields_25(struct arr *f, int *q) { if (f->n < 0 || f->n >= 8) return 0; f->a[0] = 1; return f->a[f->n]; } // refused
int fields_26(struct sized f) { if (f.n >= 8) return 0; f.a[0] = 1; return f.a[f.n]; } // refused
int fields_27(int *__counted_by(n) p, int n) { if (n < 2) return 0; p[0] = 1; return p[1]; }
int fields_28(int *__counted_by(*n) p, int *n) { if (*n < 2) return 0; p[0] = 1; return p[1]; } // refused
int fields_29(int *__counted_by(*n) p, int *n) { if (*n < 2) return 0; return p[1]; } // refused
int fields_30(int *__counted_by(*n) p, size_t *n) { if (*n < 2) return 0; p[0] = 1; return p[1]; } // refused
void fields_31(struct fam *f, struct fam *g) { if (f->n < 4 || g->n < 4) return; for (int i = 0; i < 4; i++) f->d[i] = g->d[i]; } // refused
void fields_32(struct fam *f) { size_t n = f->n; for (size_t i = 0; i < n; i++) f->d[i] = 0; } // refused
void fields_33(struct ints *f) { size_t n = f->len; for (size_t i = 0; i < n; i++) f->data[i] = 0; } // refused
void fields_34(struct ints *f) { int *p = f->data; size_t n = f->len; for (size_t i = 0; i < n; i++) p[i] = 0; }
void fields_35(struct ints *f) { for (size_t i = 0; i + 1 < f->len; i += 2) { f->data[i] = 0; f->data[i + 1] = 0; } } // refused
