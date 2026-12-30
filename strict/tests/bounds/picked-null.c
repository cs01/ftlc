// A null arm and one that never runs: the bounds of the other are known only if this one can't be the value.
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
void use(int); void touch(void); extern const int ro[8];

int f0(int c) { int s = 0; int *_Nullable v = s ? &c : 0; if (!v) return 0; use(*v); return c; } // refused
int f1(int c, int s) { int *_Nullable v = s ? &c : 0; if (!v) return 0; use(*v); return c; } // refused
int f2(int c, int s) { int *_Nullable v = 0; if (s) v = &c; if (!v) return 0; use(*v); return c; } // refused
int f3(int c) { int s = 0; int *_Nullable v = 0; if (s) v = &c; if (!v) return 0; use(*v); return c; } // refused
int f4(int c) { int *_Nullable v = 0 ? &c : 0; if (!v) return 0; use(*v); return c; } // refused
int f5(int c) { int s = 0; int *_Nullable v = s ? &c : 0; switch (s & 3) { default: if (!v) return 0; use(*v); } return c; } // refused
int f6(int c) { int s = 0; int *_Nullable v = s ? &c : 0; touch(); if (!v) return 0; use(*v); return c; } // refused
int f7(int c) { int s = 0; int *v = s ? &c : &c; use(*v); return c; }
int f8(int c, int *x) { int s = 0; int *_Nullable v = s ? x : 0; if (!v) return 0; use(*v); return c; }
int f9(int c) { int s = 1; int *_Nullable v = s ? 0 : &c; if (!v) return 0; use(*v); return c; } // refused
int f10(int c) { int s = 0; int *_Nullable v = s ? &c : 0; if (s) { use(*v); } return c; }
