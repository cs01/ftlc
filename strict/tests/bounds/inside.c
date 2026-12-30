// The address of one element of a struct's array lets a store reach the whole struct.
#include <stdlib.h>
#include <string.h>
struct arr { int a[8]; int n; unsigned u; struct { int x, y; } in; };
void set(int *p); void use(int);
void fill(int *__counted_by(n) p, int n);
void maybe(int *_Nullable p);
int *_Static _Nullable get(void);

int f0(void) { struct arr v = {0}; if (v.u < 8) use(v.a[v.u]); set(&v.a[0]); return 0; } // refused
int f1(void) { struct arr v = {0}; if (v.u < 8) use(v.a[v.u]); set(v.a); return 0; }
int f2(void) { struct arr v = {0}; if (v.u < 8) use(v.a[v.u]); set(&v.n); return 0; } // refused
int f3(void) { struct arr v = {0}; if (v.u < 8) use(v.a[v.u]); fill(v.a, 8); return 0; }
int f4(void) { struct arr v = {0}; if (v.u < 8) set(&v.a[v.u]); return 0; } // refused
int f5(void) { struct arr v = {0}; int *q = v.a; if (v.u < 8) use(v.a[v.u]); return *q; }
int f6(void) { struct arr v = {0}; int *q = &v.a[1]; if (v.u < 8) use(v.a[v.u]); return *q; } // refused
int f7(void) { struct arr v = {0}; int *q = v.a + 1; if (v.u < 8) use(v.a[v.u]); return *q; }
int f8(void) { struct arr v = {0}; if (v.u < 8) use(v.a[v.u]); return *&v.a[1]; } // refused
