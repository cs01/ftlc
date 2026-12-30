// What a store, a step or a call leaves known, and how far a string may be stepped through.
typedef __SIZE_TYPE__ size_t;
struct s { int a; int n; int *_Nullable _Static q; };
static const int ro[4] = {1, 2, 3, 4};

int f0(const char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const char *a = p, *b = p + 1; const char *q = c ? a : b; return q[0]; }
int f1(const char *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const char *q = c ? p : p; return q[0]; } // refused
int f2(const int *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const int *q = c ? p : p; return q[0]; } // refused
int f3(const int *__counted_by(n) p, size_t n, int c) { if (n < 2) return 0; const int *a = p, *b = p + 1; const int *q = c ? a : b; return q[0]; }
int f4(int c) { const char *q = c ? "abc" : "de"; return q[1]; }
int f5(int c) { const char *__bidi_indexable q = c ? "abc" : "de"; return q[1]; }
int f6(int c) { int a[4] = {0}, b[8] = {0}; int *q = c ? a : b; return q[1]; }
int f7(int c) { int a[4] = {0}, b[8] = {0}; int *q = c ? a : b + 1; return q[1]; }
int f8(int c) { int a[4] = {0}, b[8] = {0}; int *q = c ? &a[1] : &b[0]; return q[1]; }
int f9(int c) { int a = 1, b = 2; int *q = c ? &a : &b; return *q; }
int f10(int c, int *__single p) { int b = 2; int *q = c ? p : &b; return *q; }
int f11(int c, int *_Nullable p) { int b = 2; int *q = p ? p : &b; return *q; }
int f12(int c, int *_Nullable p) { int *_Nullable q = c ? p : 0; if (q) return *q; return 0; }
int f13(int c, int *p) { int *_Nullable q = c ? p : 0; if (q) return *q; return 0; }
int f14(int c, struct s *p) { int *_Nullable q = p ? &p->a : 0; if (q) return *q; return 0; } // refused
int f15(int c) { int a[4] = {0}; int *_Nullable q = c ? a : 0; if (q) return q[1]; return 0; } // refused
int f16(int c) { int a = 0; int *_Nullable q = c ? &a : 0; if (q) return *q; return 0; } // refused
int f17(int c, struct s *_Nullable p) { struct s *_Nullable q = p ? p : 0; if (q) return q->a; return 0; }
int f18(int c, int *p) { int *q = p; return *q; }
int f19(int c, int *p) { int *q; if (c) q = p; else q = p; return *q; }
int f20(int c, int *p) { int *_Nullable q = 0; if (c) q = p; if (q) return *q; return 0; } // refused
int f21(int *p) { *p = 2; return ro[*p]; } // refused
int f22(int *p) { if (*p < 0 || *p > 2) return 0; (*p)++; return ro[*p]; } // refused
int f23(struct s *p) { p->n = 2; return ro[p->n]; }
int f24(struct s *p) { p->n = 2; p->a = 7; return ro[p->n]; }
int f25(struct s *p, struct s *r) { p->n = 2; r->a = 7; return ro[p->n]; } // refused
int f26(struct s *p, int *r) { p->n = 2; *r = 7; return ro[p->n]; } // refused
int f27(struct s *p, int *r) { p->n = 2; r = 0; return ro[p->n]; }
int f28(struct s *p) { p->n = 2; p->q = 0; return ro[p->n]; }
int f29(struct s *p) { int a[2]; p->n = 2; a[0] = 7; return ro[p->n]; } // refused
int f30(struct s *p) { struct s a; p->n = 2; a.a = 7; return ro[p->n]; } // refused
int f31(struct s *p) { struct s a; a.n = 2; p->n = 7; return ro[a.n]; } // refused
int f32(struct s *p) { struct s a; a.n = 2; p->n += 7; return ro[a.n]; } // refused
int f33(struct s *p) { p->n = 1; p->n++; return ro[p->n]; }
int f34(struct s *p) { p->n = 1; p->n += 2; return ro[p->n]; }
int f35(struct s *p) { if (p->n < 0 || p->n > 2) return 0; p->n++; return ro[p->n]; }
int f36(struct s *p) { if (p->n < 0 || p->n > 2) return 0; p->n += 1; return ro[p->n]; }
int f37(int i) { if (i < 0 || i > 2) return 0; i += 1; return ro[i]; }
int f38(int i) { if (i < 0 || i > 2) return 0; i = i + 1; return ro[i]; }
int f39(int i) { if (i < 0 || i > 2) return 0; i++; return ro[i]; }
int f40(int *__counted_by(n) p, int n) { int s = 0, i = 0; while (1) { if (i >= n) break; s += p[i]; i += 1; } return s; }
int f41(int *__counted_by(n) p, int n) { int s = 0, i = 0; while (1) { if (i >= n) break; s += p[i]; i = i + 1; } return s; }
int f42(int *__counted_by(n) p, int n) { int s = 0, i = 0; if (n > 0) do { s += p[i]; i += 1; } while (i < n); return s; } // refused
int f43(int *__counted_by(n) p, int n) { int s = 0, i = 0; if (n > 0) do { s += p[i]; i = i + 1; } while (i < n); return s; } // refused
int f44(int *__counted_by(n) p, int n) { int s = 0, i = 0; if (n > 0) do { s += p[i]; s += i; i++; } while (i < n); return s; } // refused
int f45(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i < n; i++) for (int j = 0; j < n; j++) s += p[i] + p[j]; return s; }
int f46(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i < n; i++) for (int j = i; j < n; j++) s += p[i] + p[j]; return s; }
int f47(int *__counted_by(n) p, int n) { for (int i = 1; i < n; i++) for (int j = i; j > 0 && p[j - 1] > p[j]; j--) { int t = p[j]; p[j] = p[j - 1]; p[j - 1] = t; } return 0; }
int f48(int k) { if (!(k == 1 || k == 2)) return 0; return ro[k]; } // refused
int f49(int k) { if (k == 1 || k == 2) return ro[k]; return 0; }
int f50(int k) { if (k != 1 && k != 2) return 0; return ro[k]; }
int f51(int k) { if (!(k >= 0 && k < 4)) return 0; return ro[k]; }
int f52(int k) { if (!(k < 0 || k >= 4)) return ro[k]; return 0; }
int f53(const char *__null_terminated s) { while (*s > 32) s++; return *s; } // refused
int f54(const char *__null_terminated s) { while (*s == 32) s++; return *s; }
int f55(const char *__null_terminated s) { while (*s) s++; return *s; }
int f56(const char *__null_terminated s) { while (s[0]) s++; return *s; }
int f57(const char *__null_terminated s) { while (*s != 0) ++s; return *s; }
int f58(const char *__null_terminated s) { while (*s && *s != ':') s++; return *s; }
int f59(const char *__null_terminated s) { while (*s == ' ' || *s == '-') s++; return *s; }
int f60(const char *__null_terminated s) { char c = *s; if (c) s++; return *s; } // refused
int f61(const char *__null_terminated s) { if (*s) { const char *t = s; s++; return *t; } return 0; }
int f62(const char *__null_terminated s) { if (*s) { const char *t = s; t++; return *t; } return 0; } // refused
int f63(const char *__null_terminated s, int *p) { if (*s) { *p = 1; s++; } return 0; } // refused
int f64(const char *__null_terminated s, struct s *p) { if (*s) { p->n = 1; s++; } return 0; } // refused
int f65(const char *__null_terminated s) { int n = 0; for (; *s; s++) n++; return n; }
int f66(const char *__null_terminated s) { int n = 0; for (; *s; s += 1) n++; return n; }
int f67(const char *__null_terminated s) { if (*s == 'a' && s[1] == 'b') return 1; return 0; } // refused
int f68(const char *__null_terminated s) { if (!*s) return 0; s++; return *s; }
int f69(const char *__null_terminated s) { if (!(*s)) return 0; s = s + 1; return *s; }
int f70(const char *__null_terminated s) { switch (*s) { case 'a': s++; } return 0; } // refused
int f71(const char *__null_terminated s) { do { if (!*s) break; s++; } while (1); return 0; }
