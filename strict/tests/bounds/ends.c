// What is left after an offset, addresses inside a struct, and memory a counted pointer was given.
#include <stdlib.h>
#include <string.h>
void use(int); void set(int *p);
void fill(int *__counted_by(n) p, int n);
void fillz(int *__counted_by(n) p, size_t n);

int f0(void) { int v[8] = {1}; fill(v + 2, 6); return 0; }
int f1(void) { int v[8] = {1}; int s = 2; fill(&v[s], 6); return 0; } // refused
int f2(void) { int v[8] = {1}; int s = 2; int *q = v + s; fill(q, 6); return 0; }
int f3(void) { int v[8] = {1}; int s = 2; int *q = v + s; use(q[5]); return 0; }
int f4(void) { int v[8] = {1}; int s = 2; int *q = v + s; use(q[0]); return 0; }
int f5(void) { int v[8] = {1}; int s = 2; use(*(v + s)); return 0; }
int f6(void) { int v[8] = {1}; int s = 2; int *q = v; q += s; fill(q, 6); return 0; }
int f7(void) { int v[8] = {1}; int s = 2; int *q = v; q += 2; fill(q, 6); return 0; }
int f8(void) { int v[8] = {1}; int s = 2; int *q = v; q += s; use(q[5]); return 0; }
int f9(void) { int v[8] = {1}; size_t s = 2; fill(v + s, 6); return 0; } // refused
int f10(void) { int v[8] = {1}; size_t s = 2; fillz(v + s, 8 - s); return 0; } // refused
int f11(size_t s) { int v[8] = {1}; if (s > 8) return 0; fillz(v + s, 8 - s); return 0; } // refused
int f12(size_t s, int *__counted_by(n) d, size_t n) { if (s > n) return 0; fillz(d + s, n - s); return 0; }
int f13(int s, int *__counted_by(n) d, int n) { if (s < 0 || s > n) return 0; fill(d + s, n - s); return 0; }
int f14(int s, int *__counted_by(n) d, int n) { if (s < 0 || s >= n) return 0; fill(d + s, 1); return 0; }
int f15(size_t s, int *__counted_by(n) d, size_t n) { if (s >= n) return 0; fillz(d + s, 1); return 0; }
int f16(int *__counted_by(n) d, int n) { if (n < 4) return 0; int s = 2; fill(d + s, 2); return 0; }
int f17(int *__counted_by(n) d, int n) { if (n < 4) return 0; int s = 2; set(d + s); return 0; }
int f18(void) { int v[8] = {1}; int s = 2; set(v + s); return 0; }
int f19(void) { int v[8] = {1}; int s = 2; memset(v + s, 0, 4); return 0; } // refused
int f20(void) { int v[8] = {1}; int s = 0; memset(v + s, 0, 4); return 0; } // refused
int f21(void) { char v[8] = {1}; int s = 2; memset(v + s, 0, 4); return 0; } // refused
int f22(void) { char v[8] = {1}; int s = 2; memset(v, 0, s); return 0; }
int f23(void) { int *p = calloc(8, 4); if (!p) return 0; int s = 2; fill(p + s, 6); free(p); return 0; } // refused
int f24(void) { int v[8] = {1}; int s = 2; int *__counted_by(6) q = v + s; return *q; } // refused
int f25(void) { int v[8] = {1}; int s = 2; fill(v + s, 5); return 0; } // refused
int f26(void) { int v[8] = {1}; int s = 2; fill(v + s, 1); return 0; } // refused
int f27(void) { int v[8] = {1}; int s = 2; fill(v + s, s); return 0; } // refused
int f28(void) { int v[8] = {1}; fill(v + (1 + 1), 6); return 0; }
int f29(void) { int v[8] = {1}; int s = 2; fill(v + s + 1, 5); return 0; } // refused
int f30(void) { int v[8] = {1}; int s = 2; fill(v + (s + 1), 5); return 0; } // refused
