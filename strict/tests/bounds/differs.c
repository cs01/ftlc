// Where this checker and Safe C disagree in proven mode. The marks say what
// this one does; each case it accepts and Safe C refuses can't go out of bounds.
typedef __SIZE_TYPE__ size_t;
struct _View buf { size_t len; char *__counted_by(len) data; };
struct arr { int a[8]; int n; };
struct bits { unsigned i : 3; int a[8]; };
static const int ro[4] = {1, 2, 3, 4};

// Safe C refuses these.
int negated(int i) { return i > -4 && i <= 0 ? ro[-i] : 0; }
int xored(int i) { return i >= 0 && i < 4 ? ro[i ^ 1] : 0; }
int ored(int i) { return i >= 0 && i < 4 ? ro[i | 1] : 0; }
int shifted(unsigned k) { return ro[k >> 30]; }
int case_range(int k) { switch (k) { case 0 ... 3: return ro[k]; } return 0; }
int bit_field(struct bits *b) { return b->a[b->i]; }
int counted_up(int *__counted_by(n) p, int n) { int s = 0, i = 0; if (n > 0) do { s += p[i]; i++; } while (i < n); return s; }
int read_through(int i) { int *p = &i; if (i >= 0 && i < 4) return ro[i] + *p; return 0; }
int tested_then_copied(struct buf *b) { if (b->len > 2) { struct buf c = *b; return c.data[2]; } return 0; }
int copied_then_tested(struct arr *a) { struct arr b = *a; if (b.n < 0 || b.n > 7) return 0; a->n = 99; return b.a[b.n]; }
int one_of_two(const char *__counted_by(n) p, size_t n, int c) { const char *q = c ? p : p + 1; return n > 1 ? q[0] : 0; }

// Safe C accepts this one: it takes a length n that is 0 or less for a run-time matter, and there is no such check here.
int unknown_length(int n) { int v[n]; v[0] = 1; return 1; } // refused
