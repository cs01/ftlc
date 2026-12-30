// A counted pointer picked by its name has no known bounds, also when the other arm can't run.
struct bits { unsigned lo : 3; int whole; };
void use(int); void look(int *_Nullable p);
static const int ro[8] = {1};

int f0(int *__counted_by(n) d, int n, int k) { int s = 0; int *q = s > 1 ? d : d; if (k >= 0 && k < n) use(q[k]); return k; } // refused
int f1(int *__counted_by(n) d, int n, int k) { int s = 0; int *q = s > 1 ? 0 : d; if (k >= 0 && k < n) use(q[k]); return k; } // refused
int f2(int *__counted_by(n) d, int n, int k) { int *q = k > 1 ? d : d; if (k >= 0 && k < n) use(q[k]); return k; } // refused
int f3(int *__counted_by(n) d, int n, int k) { int s = 0; int *q = d; if (s > 1) q = d; if (k >= 0 && k < n) use(q[k]); return k; }
int f4(int *__counted_by(n) d, int n, int k) { int *q = 0 ? d : d; if (k >= 0 && k < n) use(q[k]); return k; } // refused
int f5(int *__counted_by(n) d, int n, int k) { int s = 0; int *q; if (s > 1) q = d; else q = d; if (k >= 0 && k < n) use(q[k]); return k; }
int f6(int *__counted_by(n) d, int n, int k) { int s = 0; int j = s > 1 ? 9 : 1; return ro[j]; }
int f7(int *__counted_by(n) d, int n, int k) { int s = 0; int j = s > 1 ? 2 : 1; return ro[j]; }
int f8(int *__counted_by(n) d, int n, int k) { int s = 0; int j = s < 1 ? 2 : 9; return ro[j]; }
int f9(int *__counted_by(n) d, int n, int k) { int s = 0; int j; if (s < 1) j = 2; else j = 9; return ro[j]; }
int f10(int *__counted_by(n) d, int n, int *x) { int *q = 1 ? x : d; return *q; }
int f11(int *__counted_by(n) d, int n, int *x) { return *(n ? x : x); }
int f12(int *__counted_by(n) d, int n, int *x) { return *(1 ? x : x); }
int f13(int *__counted_by(n) d, int n, int *x) { int y = 1; return *(y ? &y : x); }
int f14(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = x; return *(1 ? p : x); }
int f15(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = x; int s = 0; return *(s ? p : x); }
int f16(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = x; int s = 0; return *(s ? x : p); }
int f17(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = &y; int s = 0; return *(s ? x : p); }
int f18(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = &y; int s = 0; int *q = s ? &y : p; return *q; }
int f19(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = &y; int s = 0; int *q = s ? p : p; return *q; }
int f20(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = &y; int s = 0; int *q = s ? &y : &y; return *q; }
int f21(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = &y; int s = 0; int *q = s ? x : x; return *q; }
int f22(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = &y; int s = 0; int *q = s ? d : x; return *q; }
int f23(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = &y; int s = 0; int *q = s ? d + 0 : x; return *q; }
int f24(int *__counted_by(n) d, int n, int *x) { int y = 1; int *p = &y; int s = 0; int *q = s ? x : d; if (n > 0) return *q; return 1; } // refused
