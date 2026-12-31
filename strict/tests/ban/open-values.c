// A struct that ends in an array with no length is never a value: a copy has the count and not the elements.
#include <stdlib.h>
struct F { int n; int a[] __counted_by(n); };
struct G { int n; int a[]; };
struct W { int k; struct G g; };
struct One { int n; int a[1]; };
static const struct F big = {2, {1, 2}};
void v1(struct F *to, const struct F *from) { *to = *from; } // refused
void v2(struct G *to, const struct G *from) { *to = *from; } // refused
int v3(const struct F *f) { struct F t = *f; return t.n; } // refused
struct F v4(void); // refused
int v5(struct F f) { return f.n; } // refused
int v6(const struct F *f) { return v5(*f); } // refused
void v7(struct F *f) { *f = (struct F){0}; } // refused
void v8(struct W *to, const struct W *from) { *to = *from; } // refused
void v9(struct F *to, const struct F *from) { __unsafe { *to = *from; } } // refused
void v10(struct One *to, const struct One *from) { *to = *from; }
int v11(void) { struct F f = {0}; return f.n + big.n; }
int v12(const struct F *f) { const struct F *g = f; return g->n > 0 ? g->a[0] : (*g).n; }
unsigned long v13(const struct F *f) { return sizeof(*f); }
