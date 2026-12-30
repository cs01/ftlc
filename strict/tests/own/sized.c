// A variable-length array has no ownership rule, and an array sized by a 'const' variable is one.
void use(int);

int f32(int n) { if (n < 1 || n > 8) return 0; int a[n]; a[0] = 1; return 0; } // refused
int f33(int n) { if (n < 1 || n > 8) return 0; char a[n]; a[0] = 1; use(a[0]); return 0; } // refused
int f34(int n) { if (n < 1 || n > 8) return 0; int a[n]; int *p = a; p[0] = 1; return 0; } // refused
int f35(int n) { const int s = 2; int a[s]; a[0] = 1; return 0; } // refused
int f36(int n) { const int s = 2; int a[s]; a[1] = 1; use(a[1]); return a[1]; } // refused
int f11(void) { const int s = 2; int a[s + 1]; a[0] = 1; return a[0]; } // refused
int f24(int *_Nullable c) { const int s = 0; return c == s; } // refused
int f29(int n) { if (n < 1 || n > 8) return 0; int a[n]; a[0] = 1; return a[0]; } // refused
int f30(int n) { if (n < 1 || n > 8) return 0; int a[n]; use(1); return 0; } // refused
int f31(int n) { if (n < 1 || n > 8) return 0; int a[n]; for (int i = 0; i < n; i++) a[i] = i; return 0; } // refused
int f10(void) { const int s = 2; int a[s]; a[0] = 1; return a[0]; } // refused
