// Forms no access is lost in and Safe C still refuses in proven mode: its prover
// does not reason about them, so neither does this one.
typedef __SIZE_TYPE__ size_t;
struct _View buf { size_t len; char *__counted_by(len) data; };
struct arr { int a[8]; int n; };
struct bits { unsigned i : 3; int a[8]; };
static const int ro[4] = {1, 2, 3, 4};

// None of these can go out of bounds.
int negated(int i) { return i > -4 && i <= 0 ? ro[-i] : 0; } // refused
int xored(int i) { return i >= 0 && i < 4 ? ro[i ^ 1] : 0; } // refused
int ored(int i) { return i >= 0 && i < 4 ? ro[i | 1] : 0; } // refused
int shifted(unsigned k) { return ro[k >> 30]; } // refused
int case_range(int k) { switch (k) { case 0 ... 3: return ro[k]; } return 0; } // refused
int bit_field(struct bits *b) { return b->a[b->i]; } // refused
int counted_up(int *__counted_by(n) p, int n) { int s = 0, i = 0; if (n > 0) do { s += p[i]; i++; } while (i < n); return s; } // refused
int read_through(int i) { int *p = &i; if (i >= 0 && i < 4) return ro[i] + *p; return 0; } // refused
int tested_then_copied(struct buf *b) { if (b->len > 2) { struct buf c = *b; return c.data[2]; } return 0; } // refused
int copied_then_tested(struct arr *a) { struct arr b = *a; if (b.n < 0 || b.n > 7) return 0; a->n = 99; return b.a[b.n]; } // refused
int one_of_two(const char *__counted_by(n) p, size_t n, int c) { const char *q = c ? p : p + 1; return n > 1 ? q[0] : 0; } // refused

// Safe C accepts this one: it takes a length n that is 0 or less for a run-time matter, and there is no such check here.
int unknown_length(int n) { int v[n]; v[0] = 1; return 1; } // refused
