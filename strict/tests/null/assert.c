// What follows an assert, or any test whose other side never returns, runs only when the test held.
#include <assert.h>
#include <stdlib.h>
_Noreturn void die(void);
#define CHECK(c) do { if (!(c)) die(); } while (0)
#define CHECK2(c) ((c) ? (void)0 : die())
int a1(int *_Nullable p) { assert(p); return *p; }
int a2(int *_Nullable p) { assert(p && "text"); return *p; }
int a3(int *_Nullable p) { assert(p != 0); return *p; }
int a4(int *_Nullable p) { return assert(p), *p; }
int a5(int *_Nullable p) { assert(__builtin_expect(p != 0, 1)); return *p; }
int a6(int *_Nullable p) { CHECK(p); return *p; }
int a7(int *_Nullable p) { CHECK2(p); return *p; }
int a8(int *_Nullable p, int c) { assert(c || p); return *p; } // refused
int a9(int *_Nullable p) { assert(!p); return *p; } // refused
int a10(int *_Nullable p) { int r = *p; assert(p); return r; } // refused
int a11(int *_Nullable p) { if (!p) assert(0); return *p; }
int a12(int *_Nullable p) { if (!p) assert(!"never"); return *p; }
int a13(int *_Nullable p, int *_Nullable q) { assert(p && q); return *p + *q; }
int i1(int c) { int v; if (c) v = 1; else assert(0); return v; }
int i2(int c) { int v; if (c) v = 1; assert(c); return v; } // refused
struct shape { int kind; union _Tagged_by(kind) { int i _When(1); float f _When(2); } u; };
int t1(struct shape *s) { assert(s->kind == 1); return s->u.i; }
int t2(struct shape *s) { assert(s->kind == 2); return s->u.i; } // refused
int t3(struct shape *s) { if (s->kind != 1) abort(); return s->u.i; }
int t4(struct shape *s) { CHECK2(s->kind == 1); return s->u.i; }
