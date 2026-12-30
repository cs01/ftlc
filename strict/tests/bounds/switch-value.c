// A switch leaves nothing behind of the value it looked at.
struct bits { unsigned lo : 3; int whole; };
void use(int); void touch(void); void look(int *_Nullable p);
static const int ro[8] = {1};

int f0(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]);  i = i + 1; } while (i < n); return c; } // refused
int f1(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); switch (n) {} i = i + 1; } while (i < n); return c; } // refused
int f2(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); switch (n) { case 9: use(1); } i = i + 1; } while (i < n); return c; } // refused
int f3(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); switch (n + 0) {} i = i + 1; } while (i < n); return c; } // refused
int f4(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); if (n) {} i = i + 1; } while (i < n); return c; } // refused
int f5(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); use(n); i = i + 1; } while (i < n); return c; } // refused
int f6(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); int k = n; i = i + 1; } while (i < n); return c; }
int f7(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); unsigned k = n; i = i + 1; } while (i < n); return c; }
int f8(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); touch(); i = i + 1; } while (i < n); return c; } // refused
int f9(int *__counted_by(n) d, unsigned n, int c) { if (n >= 8) return 0; int i = 0; if (n > 0) do { use(d[i]); (void)n; i = i + 1; } while (i < n); return c; } // refused
int f10(int c) { switch (c) { case 1: c = 9; case 2: return ro[c]; } return 0; } // refused
int f11(int c) { switch (c) { case 1: case 2: return ro[c]; } return 0; }
int f12(int c) { switch (c) { case 1: c = 3; break; case 2: return ro[c]; } return 0; }
int f13(int c) { switch (c++) { case 1: return ro[c]; case 2: return ro[c]; } return 0; } // refused
int f14(int c) { switch (c & 7) { case 1: c = 3; break; default: return ro[c & 7]; } return ro[c]; }
int f15(int c) { switch (c + 1) { case 1: c = 4; case 2: return ro[c]; } return 0; } // refused
int f16(int c, int e) { switch (c + e) { case 1: c = 4; case 2: return ro[c + e]; } return 0; } // refused
int f17(int c, int e) { switch (c) { case 1: switch (e) { case 3: return ro[c + e]; } } return 0; }
int f18(int c, int e) { while (e--) switch (c) { case 1: c = 9; break; case 2: use(ro[c]); } return 0; }
