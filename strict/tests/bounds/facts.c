// What a test proves, and the writes and calls that end it.
typedef __SIZE_TYPE__ size_t;
struct _View buf { size_t len; char *__counted_by(len) data; };
struct arr { int a[8]; int n; };
static const int ro[4] = {1, 2, 3, 4};
_Thread_local int gi;
int ext(void);
int look(const int *p);
void put(int *p);
void sink(int *p);

int facts_1(int *__counted_by(n) p, int n, int i) { if (i >= 0 && i < n) { ext(); return p[i]; } return 0; }
int facts_2(int *__counted_by(n) p, int n) { if (gi >= 0 && gi < n) { ext(); return p[gi]; } return 0; } // refused
int facts_3(int *__counted_by(n) p, int n) { if (gi >= 0 && gi < n) return p[gi]; return 0; } // refused
int facts_4(int *__counted_by(n) p, int n, int i) { if (i >= 0 && i < n) { sink(&i); return p[i]; } return 0; } // refused
int facts_5(int *__counted_by(n) p, int n, int i) { if (i >= 0 && i < n) { i++; return p[i]; } return 0; } // refused
int facts_6(int *__counted_by(n) p, int n, int i) { if (i >= 0 && i < n - 1) { i++; return p[i]; } return 0; }
int facts_7(struct buf *b, size_t i) { if (i < b->len) { ext(); return b->data[i]; } return 0; } // refused
int facts_8(struct buf *b, size_t i) { if (i < b->len) return b->data[i]; return 0; }
int facts_9(struct buf b, size_t i) { if (i < b.len) { ext(); return b.data[i]; } return 0; }
int facts_10(struct arr *a) { if (a->n >= 0 && a->n < 8) return a->a[a->n]; return 0; }
int facts_11(struct arr *a, struct arr *b) { if (a->n >= 0 && a->n < 8) { b->n = 9; return a->a[a->n]; } return 0; } // refused
int facts_12(struct arr *a, int *q) { if (a->n >= 0 && a->n < 8) { *q = 9; return a->a[a->n]; } return 0; } // refused
int facts_13(struct arr *a, char *q) { if (a->n >= 0 && a->n < 8) { *q = 9; return a->a[a->n]; } return 0; } // refused
int facts_14(struct arr *a, struct arr *b) { if (a->n >= 0 && a->n < 8) { a = b; return a->a[a->n]; } return 0; } // refused
int facts_15(struct arr *a) { int n = a->n; if (n < 0 || n >= 8) return 0; ext(); return a->a[n]; }
int facts_16(void) { volatile int i = 2; return i >= 0 && i < 4 ? ro[i] : 0; } // refused
int facts_18(int i) { int *p = &i; if (i >= 0 && i < 4) { *p = 9; return ro[i]; } return 0; } // refused
int facts_19(int i) { if (i >= 0 && i < 4) { look(&i); return ro[i]; } return 0; } // refused
int facts_20(int i) { if (i >= 0 && i < 4) { put(&i); return ro[i]; } return 0; } // refused
