// What the prover reasons about: the operations, tests and loops Safe C's does, and no others.
typedef __SIZE_TYPE__ size_t;
struct _View buf { size_t len; char *__counted_by(len) data; };
struct arr { int a[8]; int n; };
struct bits { unsigned i : 3; int a[8]; };
static const int ro[4] = {1, 2, 3, 4};

int f0(int i) { return i > -4 && i <= 0 ? ro[-i] : 0; } // refused
int f1(int i) { return i >= 0 && i < 4 ? ro[i ^ 1] : 0; } // refused
int f2(int i) { return i >= 0 && i < 4 ? ro[i | 1] : 0; } // refused
int f3(unsigned k) { return ro[k >> 30]; } // refused
int f4(unsigned k) { return k < 8 ? ro[k >> 1] : 0; } // refused
int f5(unsigned k) { return k < 8 ? ro[k / 2] : 0; }
int f6(unsigned k) { return k < 2 ? ro[k << 1] : 0; } // refused
int f7(unsigned k) { return k < 2 ? ro[k * 2] : 0; }
int f8(unsigned k) { return ro[k % 4]; }
int f9(int k) { return k >= 0 ? ro[k % 4] : 0; }
int f10(int k) { return ro[k & 3]; }
int f11(int k) { return ro[3 - (k & 3)]; }
int f12(int k) { return ro[1 << 1]; }
int f13(int k) { return ro[1 | 2]; }
int f14(int k) { return ro[~-3]; }
int f15(int k) { return ro[!k]; } // refused
int f16(int k) { return ro[k > 3]; }
int f17(int k) { return ro[(k > 3) + 1]; }
int f18(int k) { return ro[(k > 3) * 2 + 1]; }
int f19(int k) { return ro[k ? 1 : 2]; }
int f20(int k) { int j = k ? 1 : 2; return ro[j]; }
int f21(int k) { return ro[(k ? 1 : 2) + 1]; }
int f22(unsigned char k) { return ro[k >> 6]; } // refused
int f23(unsigned char k) { return ro[k / 64]; }
int f24(int k) { switch (k) { case 0 ... 3: return ro[k]; } return 0; } // refused
int f25(int k) { switch (k) { case 0: case 3: return ro[k]; } return 0; }
int f26(int k) { switch (k) { case 3: return ro[k]; } return 0; }
int f27(struct bits *b) { return b->a[b->i]; } // refused
int f28(struct bits *b) { return b->i < 8 ? b->a[b->i] : 0; } // refused
int f29(struct bits *b) { int j = b->i; return b->a[j]; } // refused
int f30(int *__counted_by(n) p, int n) { int s = 0, i = 0; if (n > 0) do { s += p[i]; i++; } while (i < n); return s; } // refused
int f31(int *__counted_by(n) p, int n) { int s = 0, i = 0; if (n > 0) do { s += p[i]; } while (++i < n); return s; } // refused
int f32(int *__counted_by(n) p, int n) { int s = 0, i = 0; if (n <= 0) return 0; for (;;) { s += p[i]; i++; if (i >= n) break; } return s; } // refused
int f33(int *__counted_by(n) p, int n) { int s = 0; for (int i = n - 1; i >= 0; i--) s += p[i]; return s; }
int f34(int *__counted_by(n) p, int n) { int s = 0; for (int i = n; i > 0; i--) s += p[i - 1]; return s; }
int f35(int *__counted_by(n) p, int n) { int s = 0; while (n-- > 0) s++; return s; } // refused
int f36(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i < n; i += 2) s += p[i]; return s; } // refused
int f37(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i + 1 < n; i += 2) s += p[i] + p[i + 1]; return s; } // refused
int f38(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0, j = n - 1; i < j; i++, j--) s += p[i] + p[j]; return s; }
int f39(int *__counted_by(n) p, int n) { int lo = 0, hi = n; while (lo < hi) { int mid = lo + (hi - lo) / 2; if (p[mid]) lo = mid + 1; else hi = mid; } return lo; } // refused
int f40(int *__counted_by(n) p, unsigned n) { unsigned lo = 0, hi = n; while (lo < hi) { unsigned mid = lo + (hi - lo) / 2; if (p[mid]) lo = mid + 1; else hi = mid; } return lo; } // refused
int f41(int i) { int *p = &i; if (i >= 0 && i < 4) return ro[i] + *p; return 0; } // refused
int f42(int i) { if (i >= 0 && i < 4) return ro[i]; return 0; }
int f43(int *p) { if (*p >= 0 && *p < 4) return ro[*p]; return 0; }
int f44(int *p) { int i = *p; if (*p >= 0 && *p < 4) return ro[i]; return 0; }
int f45(struct arr *a) { if (a->n >= 0 && a->n < 8) return a->a[a->n]; return 0; }
int f46(struct arr *a) { int k = a->n; if (a->n >= 0 && a->n < 8) return a->a[k]; return 0; }
int f47(struct buf *b) { if (b->len > 2) { struct buf c = *b; return c.data[2]; } return 0; } // refused
int f49(struct arr *a) { struct arr b = *a; if (b.n < 0 || b.n > 7) return 0; a->n = 99; return b.a[b.n]; } // refused
int f50(const char *__counted_by(n) p, size_t n, int c) { const char *q = c ? p : p + 1; return n > 1 ? q[0] : 0; } // refused
int f51(const char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const char *q = c ? p : p + 1; return q[0]; } // refused
int f52(const char *__counted_by(n) p, size_t n, int c) { const char *q; if (n < 2) return 0; if (c) q = p; else q = p + 1; return q[0]; }
int f53(int i) { if ((i >= 0 && i < 4) == 1) return ro[i]; return 0; } // refused
int f54(int i) { if ((i >= 0) == 0) return 0; if (i < 4) return ro[i]; return 0; } // refused
int f55(int i) { if (i >= 0 ? i < 4 : 0) return ro[i]; return 0; } // refused
int f56(int i) { int ok = i >= 0 && i < 4; if (ok) return ro[i]; return 0; } // refused
int f57(unsigned i) { int ok = i < 4; if (ok) return ro[i]; return 0; } // refused
int f58(unsigned i) { if ((int)(i < 4)) return ro[i]; return 0; } // refused
int f59(unsigned i) { if (!(i >= 4)) return ro[i]; return 0; }
int f60(unsigned i) { if (!!(i < 4)) return ro[i]; return 0; }
int f61(unsigned i) { if ((i < 4) != 0) return ro[i]; return 0; } // refused
int f62(unsigned i) { if (__builtin_expect(i < 4, 1)) return ro[i]; return 0; }
int f63(int i) { if (i >= 0 & i < 4) return ro[i]; return 0; } // refused
int f64(int i, int j) { if (i >= 0 && j >= 0 && i + j < 4) return ro[i]; return 0; } // refused
int f65(int i, int j) { if (i >= 0 && j >= 0 && i < 4 && j < 4 && i + j < 4) return ro[i + j]; return 0; }
int f66(int i, int j) { if (i >= 0 && i <= j && j < 4) return ro[j - i]; return 0; }
int f67(int i) { if (i * 2 >= 0 && i * 2 < 8) return ro[i]; return 0; } // refused
int f68(int i) { if (i >= 0 && i * 4 <= 12) return ro[i]; return 0; } // refused
int f69(int i) { if (i <= 0 && i > -4) return ro[0 - i]; return 0; }
int f70(int i) { if (i <= 0 && i > -4) return ro[3 + i]; return 0; }
int f71(int i) { if (i <= 0 && i > -4) return ro[i * -1]; return 0; } // refused
int f72(unsigned long i) { if (i < 4) return ro[(int)i]; return 0; }
int f73(int i) { if ((unsigned)i < 4) return ro[i]; return 0; } // refused
int f74(int i) { if ((unsigned)i < 4u) return ro[(unsigned)i]; return 0; } // refused
int f75(int i) { if (i >= 0) if ((unsigned)i < 4u) return ro[i]; return 0; }
int f76(int i) { if (i - 1 >= 0 && i - 1 < 4) return ro[i - 1]; return 0; } // refused
int f77(int i) { if (i != 0 && i >= 0 && i <= 4) return ro[i - 1]; return 0; }
int f78(unsigned i) { if (i && i <= 4) return ro[i - 1]; return 0; }
int f79(unsigned i) { unsigned k = i; k &= 3; return ro[k]; }
int f80(unsigned i) { unsigned k = i; k %= 4; return ro[k]; }
int f81(unsigned i) { unsigned k = i & 7; k >>= 1; return ro[k]; } // refused
int f82(int i) { int k; return i >= 0 && i < 4 ? (k = i, ro[k]) : 0; }
int f83(int i) { int k; if ((k = i) >= 0 && k < 4) return ro[i]; return 0; }
int f84(int i) { int k; if ((k = i) >= 0 && k < 4) return ro[k]; return 0; }
int f85(int i) { if (i >= 0 && i < 4) { int k = i++; return ro[k]; } return 0; }
int f86(int i) { if (i >= 0 && i < 4) return ro[i++]; return 0; }
int f87(int i) { if (i >= 0 && i < 3) return ro[++i]; return 0; }
int f88(int i) { if (i >= 0 && i < 4) return ro[({ i; })]; return 0; } // refused
int f89(int i) { static int g; g = i; if (g >= 0 && g < 4) return ro[g]; return 0; } // refused
int f90(const int i) { if (i < 0 || i > 3) return 0; return ro[i]; }
int f91(int i) { int a[4] = {i}; if (a[0] >= 0 && a[0] < 4) return ro[a[0]]; return 0; } // refused
int f92(int i) { struct { int k; } s = {i}; if (i >= 0 && i < 4) return ro[s.k]; return 0; } // refused
int f93(int i) { struct { int k; } s; s.k = i; if (i >= 0 && i < 4) return ro[s.k]; return 0; }
int f94(int i) { struct { int k; } s = {2}; return ro[s.k]; } // refused
int f95(int i) { struct { int k; } s = {0}; return ro[s.k]; } // refused
int f96(int i) { struct { int k; } s; s.k = 2; return ro[s.k]; }
int f97(int i) { union { int k; } s; s.k = 2; return ro[s.k]; } // refused
int f98(_Bool b) { return ro[b]; }
int f99(_Bool b) { return ro[b + 1]; }
int f100(unsigned char b) { static const char t[256]; return t[b]; }
int f101(char b) { static const char t[256]; return t[(unsigned char)b]; }
int f102(const char *__null_terminated s) { static const char t[256]; return t[(unsigned char)*s]; }
int f103(int *__counted_by(n) p, int n) { if (n <= 0) return 0; int *e = p + n; int s = 0; for (int *q = p; q < e; q++) s += *q; return s; } // refused
int f104(int *__counted_by(n) p, int n) { if (n < 4) return 0; int *q = p; q += 3; return *q; }
int f105(int *__counted_by(n) p, int n) { if (n < 4) return 0; int *q = p + 2; int k = q - p; return p[k]; } // refused
int f106(int *__counted_by(n) p, int n) { if (n < 4) return 0; int *q = p + n; return q[-1]; }
int f107(int *__counted_by(n) p, int n) { if (n < 4) return 0; return p[n / 2]; } // refused
int f108(int *__counted_by(n) p, int n) { if (n < 4) return 0; return p[n >> 1]; } // refused
int f109(int *__counted_by(n) p, int n, int k) { if (n < 4 || k < 0) return 0; return p[k % n]; }
int f110(int *__counted_by(n * 2) p, int n) { if (n < 4) return 0; return p[n]; } // refused
int f111(int *__counted_by(n * 2) p, int n) { if (n < 4) return 0; return p[n + 1]; } // refused
int f112(int *__counted_by(w * h) p, int w, int h, int x, int y) { if (x < 0 || y < 0 || x >= w || y >= h) return 0; return p[y * w + x]; } // refused
