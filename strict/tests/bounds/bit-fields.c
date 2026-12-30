// What may not fit in a bit-field is not followed into it, and __builtin_expect is a call.
struct bits { unsigned lo : 3; int whole; };
static const int ro4[4] = {1};
void use(int); void look(int *_Nullable p);
static const int ro[8] = {1};

int f0(struct bits *b, int c) { b->whole = c & 7; while (b->whole >= 0 && (b->whole < 8 || c > 1)) { use(ro[b->whole]); break; } return c; }
int f1(struct bits *b, int c) { b->whole = c & 7; if (b->whole >= 0 && (b->whole < 8 || c > 1)) { use(ro[b->whole]); } return c; }
int f2(struct bits *b, int c) { b->whole = c & 7; if (b->whole < 8 || c > 1) { use(ro[b->whole]); } return c; }
int f3(struct bits *b, int c) { b->whole = c & 7; if (c > 1) use(1); use(ro[b->whole]); return c; } // refused
int f4(struct bits *b, int c) { b->whole = c & 7; use(ro[b->whole]); return c; }
int f5(struct bits *b, int c) { b->whole = c & 7; while (c > 1) { use(ro[b->whole]); break; } return c; }
int f6(struct bits *b, int c, int *_Nullable p) { b->whole = c & 7; if (p) {} use(ro[b->whole]); return c; }
int f7(struct bits *b, int c, int *_Nullable p) { b->whole = c & 7; if (__builtin_expect(!!p, 1)) {} use(ro[b->whole]); return c; } // refused
int f8(struct bits *b, int c, int *_Nullable p) { b->whole = c & 7; if (__builtin_expect(c, 1)) {} use(ro[b->whole]); return c; } // refused
int f9(struct bits *b, int c, int *_Nullable p) { b->whole = c & 7; if (__builtin_abs(c)) {} use(ro[b->whole]); return c; } // refused
int f10(int c, int *_Nullable p) { int w = c & 7; if (__builtin_expect(c, 1)) {} use(ro[w]); return c; }
int f11(struct bits *b, int c, int *_Nullable p) { b->whole = c & 7; int k = __builtin_expect(c, 1); use(ro[b->whole]); return c; } // refused
int f12(struct bits *b, int c, int *_Nullable p) { b->whole = c & 7; int k = __builtin_constant_p(c); use(ro[b->whole]); return c; } // refused
int f13(struct bits *b, int c, int *_Nullable p) { b->whole = c & 7; int k = __builtin_clz(8); use(ro[b->whole]); return c; } // refused
int f14(int *__counted_by(n) d, int n, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->lo = n - 1; i = i + 1; } while (i < n); return n; } // refused
int f15(int *__counted_by(n) d, int n, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->lo = 1; i = i + 1; } while (i < n); return n; } // refused
int f16(int *__counted_by(n) d, int n, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->whole = n - 1; i = i + 1; } while (i < n); return n; }
int f17(int *__counted_by(n) d, int n, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); int k = n - 1; i = i + 1; } while (i < n); return n; }
int f18(int *__counted_by(n) d, int n, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); i = i + 1; } while (i < n); return n; } // refused
int f19(int *__counted_by(n) d, int n, int c, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->lo = n; i++; } while (i < n); return n; } // refused
int f20(int *__counted_by(n) d, int n, int c, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->lo = n - 2; i++; } while (i < n); return n; } // refused
int f21(int *__counted_by(n) d, int n, int c, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->lo = n - 1; i++; } while (i < n); return n; } // refused
int f22(int *__counted_by(n) d, int n, int c, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->lo = c - 1; i++; } while (i < n); return n; } // refused
int f23(int *__counted_by(n) d, int n, int c, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->lo = (unsigned)(n - 1); i++; } while (i < n); return n; } // refused
int f24(int *__counted_by(n) d, int n, int c, struct bits *b) { int i = 0; if (n > 0) do { use(d[n - 1 - i]); b->lo = n + 1; i++; } while (i < n); return n; } // refused
int f25(struct bits *b, int c) { if (b->lo == 4 && look2()) return ro[b->lo]; return 0; } // refused
int f26(struct bits *b, int c) { if (b->whole == 4 && __builtin_expect(c, 1)) return ro[b->whole]; return 0; }
int f27(struct bits *b, int c) { if (__builtin_expect(b->whole == 4, 1)) return ro[b->whole]; return 0; }
int f28(struct bits *b, int c) { if (__builtin_expect(b->whole == 4, 1) && c) return ro[b->whole]; return 0; }
int f29(struct bits *b, int c) { if (c && b->whole == 4 && __builtin_expect(c, 1)) return ro[b->whole]; return 0; }
int f30(struct bits *b, int n) { if (n < 0) return 0; b->lo = n; return ro[n]; } // refused
int f31(struct bits *b, int n) { b->lo = n; if (b->lo < 8) return ro[b->lo]; return 0; } // refused
int f32(struct bits *b, unsigned n) { b->lo = n; return ro[n]; } // refused
int f33(struct bits *b, int n) { b->lo = n; return ro[n]; } // refused
int f34(int *__counted_by(n) d, int n, struct bits *b) { b->lo = n; if (n > 0 && b->lo > 0) return d[b->lo - 1]; return 0; } // refused
int f35(int *__counted_by(n) d, int n, struct bits *b) { if (n > 0) { b->lo = n; int i = b->lo; return d[n - 1]; } return 0; }
int f36(int *__counted_by(n) d, int n, struct bits *b) { if (n > 0) { b->lo = n - 1; int i = b->lo; return d[i]; } return 0; } // refused
int f37(struct bits *b, int n) { b->lo = 2; return ro4[b->lo]; }
int f38(struct bits *b, int n) { b->lo = n & 3; return ro4[b->lo]; }
int f39(struct bits *b, unsigned n) { if (n < 4) { b->lo = n; return ro4[b->lo]; } return 0; }
int f40(struct bits *b, unsigned n) { b->lo = 1; b->lo++; return ro4[b->lo]; }
int f41(struct bits *b, unsigned n) { b->lo = 1; b->lo += 2; return ro4[b->lo]; }
int f42(struct bits *b, unsigned n) { if (b->lo < 3) { b->lo++; return ro4[b->lo]; } return 0; } // refused
