// A goto or a case that skips '= value' leaves the variable without one.
#include <stdlib.h>
struct P { int *a; int n; };
void use(int);

int f0(int c) { if (c) goto out; int v = c + 1; out: return v; } // refused
int f1(int c) { switch (c) { int v = 3; case 1: return v; } return 0; } // refused
int f2(int c) { switch (c) { case 0: { int v = 3; use(v); break; } case 1: return 1; } return 0; }
int f3(int c) { switch (c) { case 0:; int v = 3; use(v); break; case 1: v = 2; return v; } return 0; }
int f4(int c) { switch (c) { case 0:; int v = 3; use(v); case 1: return v; } return 0; } // refused
int f5(int c) { for (int i = 0; i < 4; i++) { if (i == c) goto next; int v = i; use(v); next:; } return 0; }
int f6(int c) { for (int i = 0; i < 4; i++) { if (i == c) goto next; int v = i; use(v); next: use(v); } return 0; } // refused
int f7(int c) { again:; int v = c; if (v > 3) { c--; goto again; } return v; }
int f8(int c) { int v = c; if (v > 3) goto out; v++; out: return v; }
int f9(int c) { if (c) goto out; int v[2] = {0, 1}; use(1); out: return v[0]; }
int f10(int c) { switch (c) case 1: for (int i = 0; i < 3; i++) { case 2: use(i); } return 0; } // refused
int f11(int c) { switch (c) { case 1: for (int i = 0; i < 3; i++) use(i); } return 0; }
int f12(int c) { switch (c) { case 1:; int i = 3; int *p = &i; *p = 3; use(i); } return 0; }
