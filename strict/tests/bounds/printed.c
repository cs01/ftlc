// A count tested before a 'printf' still holds for its arguments, and not after it.
#include <stdio.h>
struct list { int *_Owned _Nullable __counted_by(n) v; int n; };
void other(void); void use(int);
void f0(const struct list *l) { if (!l->v) return; for (int i = 0; i < l->n; i++) printf("%d %d", l->v[i], l->v[i]); }
void f1(const struct list *l, int i) { if (!l->v) return; if (i >= 0 && i < l->n) printf("%d", l->v[i]); }
void f2(const struct list *l, int i) { if (!l->v) return; if (i >= 0 && i < l->n) printf("%d %d", (other(), i), l->v[i]); } // refused
void f3(const struct list *l, int i) { if (!l->v) return; if (i >= 0 && i < l->n) { printf("%d", i); use(l->v[i]); } } // refused
void f4(const struct list *l, int i) { if (!l->v) return; if (i >= 0 && i < l->n) { fprintf(stderr, "%d", i); use(l->v[i]); } } // refused
void f5(const struct list *l, int i) { if (!l->v) return; if (i >= 0 && i < l->n) { char b[32]; snprintf(b, sizeof b, "%d %d", l->v[i], l->v[i]); } }
void f6(const struct list *l, int i) { if (!l->v) return; if (i >= 0 && i < l->n) { char b[32]; snprintf(b, sizeof b, "%d", i); use(l->v[i]); } } // refused
void f7(const struct list *l, int i) { if (!l->v) return; if (i >= 0 && i < l->n) fprintf(stderr, "%d %d %s", l->v[i], l->v[i], "x"); }
void f8(const struct list *l, int i) { if (!l->v) return; if (i >= 0 && i < l->n) { printf("%d", l->v[i]); printf("%d", l->v[i]); } } // refused
static const char name[] = "x";
void f9(int i) { fprintf(stderr, "%d %s %s", i, "x", name); }
void f10(int i) { char b[32]; snprintf(b, sizeof b, "%d %s", i, "x"); }
void f11(int i) { char b[4] = {(char)i, 1, 1, 1}; fprintf(stderr, "%d %s", i, b); } // refused
