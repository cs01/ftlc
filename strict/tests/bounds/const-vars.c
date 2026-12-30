// 'const int n = 2;' is a variable: no constant offset, no null, no array size. And realloc to another type.
#include <stdlib.h>
void use(int); void fill(int *__counted_by(n) p, int n);
void takes(int *p);

int f0(void) { int v[8] = {1}; const int s = 2; int t = s; fill(v + t, 6); return 0; } // refused
int f1(void) { int v[8] = {1}; const int s = 2; fill(v + s, 6); return 0; } // refused
int f2(void) { int v[8] = {1}; static const int s = 2; fill(v + s, 6); return 0; } // refused
int f3(int c) { int v[8] = {1}; const int s = 2; use(c << s); if (c < s) return 1; return v[s]; }
int f4(void) { int *p = malloc(4); if (!p) return 0; *p = 1; unsigned *q = realloc(p, 8); if (!q) { free(p); return 0; } free(q); return 0; } // refused
int f5(void) { int *p = malloc(4); if (!p) return 0; *p = 1; char *q = realloc(p, 8); if (!q) { free(p); return 0; } free(q); return 0; } // refused
int f6(void) { char *p = malloc(4); if (!p) return 0; *p = 1; unsigned char *q = realloc(p, 8); if (!q) { free(p); return 0; } free(q); return 0; } // refused
int f7(void) { char *p = malloc(4); if (!p) return 0; *p = 1; int *q = realloc(p, 8); if (!q) { free(p); return 0; } free(q); return 0; } // refused
int f8(void) { int *p = malloc(4); if (!p) return 0; *p = 1; float *q = realloc(p, 8); if (!q) { free(p); return 0; } free(q); return 0; } // refused
int f9(void) { long *p = malloc(8); if (!p) return 0; *p = 1; unsigned char *q = realloc(p, 8); if (!q) { free(p); return 0; } free(q); return 0; } // refused
int f12(int c) { const int s = 2; switch (c) { case s: return 1; } return 0; }
int f13(int c) { const int s = 2; enum { A = s }; return A; }
int f14(int c) { const int s = 2; _Static_assert(s == 2, ""); return 0; }
int f15(int c) { const int s = 2; struct { int x : s; } q = {0}; return q.x; }
int f16(int c) { const int s = 0; int *p = s; return p == 0; } // refused
int f17(int c) { const int s = 0; if (s) return 1; int x; if (!s) x = 1; return x; }
int f18(int c) { const int s = 0; int x; if (s) use(x); return 0; }
int f19(int c) { const int s = 0; while (!s) { if (c) break; } return c; }
int f20(int c) { const int s = 0; int *p; p = s; return p == 0; } // refused
int f21(int c) { int *_Nullable p = 1; return 0; } // refused
int f22(int c) { int *_Nullable p = c; return 0; } // refused
int *_Nullable f23(int c) { const int s = 0; return s; } // refused
int f25(int c) { enum { Z }; int *_Nullable p = Z; return p == 0; }
int f26(int c) { int *_Nullable p = 1 - 1; return p == 0; }
int f27(int c) { int *_Nullable p = (int)0; return p == 0; }
int f28(int c) { int *_Nullable p = '\0'; return p == 0; }
