// Which conditions are null tests: the forms Safe C reads, and no others.
struct s { int a; int b[4]; struct s *_Owned _Nullable n; int *_Owned _Nullable q; };
int *_Nullable get(void);

int f0(int *_Nullable p) { return (p != 0) == 1 ? *p : 0; } // refused
int f1(int *_Nullable p) { if ((p != 0) == 1) return *p; return 0; } // refused
int f2(int *_Nullable p) { if ((p != 0) == 0) return 0; return *p; } // refused
int f3(int *_Nullable p) { if ((p != 0) != 0) return *p; return 0; } // refused
int f4(int *_Nullable p) { if ((p == 0) != 1) return *p; return 0; } // refused
int f5(int *_Nullable p) { if (!!p) return *p; return 0; }
int f6(int *_Nullable p) { if (!(p == 0)) return *p; return 0; }
int f7(int *_Nullable p) { _Bool ok = p != 0; if (ok) return *p; return 0; }
int f8(int *_Nullable p) { _Bool ok = p; if (ok) return *p; return 0; }
int f9(int *_Nullable p) { int ok = p != 0; if (ok) return *p; return 0; }
int f10(int *_Nullable p) { int ok = p != 0; if (ok == 1) return *p; return 0; }
int f11(int *_Nullable p) { int ok = p != 0; if (ok != 0) return *p; return 0; }
int f12(int *_Nullable p) { int ok = p != 0; if (ok > 0) return *p; return 0; } // refused
int f13(int *_Nullable p) { int ok = !p; if (!ok) return *p; return 0; }
int f14(int *_Nullable p, int x) { _Bool ok = p && x; if (ok) return *p; return 0; }
int f15(int *_Nullable p, int x) { _Bool bad = !p || x; if (!bad) return *p; return 0; }
int f16(int *_Nullable p) { if ((_Bool)p) return *p; return 0; }
int f17(int *_Nullable p) { if ((p != 0) & 1) return *p; return 0; } // refused
int f18(int *_Nullable p, int x) { if ((p != 0) & (x > 0)) return *p; return 0; } // refused
int f19(int *_Nullable p, int x) { if ((p != 0) * x) return *p; return 0; } // refused
int f20(int *_Nullable p, int x) { if (!((p == 0) | x)) return *p; return 0; } // refused
int f21(int *_Nullable p) { if ((p ? 1 : 0)) return *p; return 0; } // refused
int f22(int *_Nullable p) { switch (p != 0) { case 1: return *p; } return 0; } // refused
int f23(int *_Nullable p) { switch (p != 0) { case 0: return 0; } return *p; } // refused
int f24(int *_Nullable p) { if (__builtin_expect(p != 0, 1)) return *p; return 0; }
int f25(int *_Nullable p) { if (__builtin_expect(!!p, 1)) return *p; return 0; }
int f26(int *_Nullable p) { int *q = &*p; (void)q; return 0; } // refused
int f27(int *_Nullable p) { int *_Nullable q = &*p; return q ? *q : 0; } // refused
int f28(int *_Nullable p) { int *_Nullable q = &p[0]; return q ? *q : 0; } // refused
int f29(int *_Nullable __counted_by(4) p) { int *_Nullable q = &p[1]; return q ? *q : 0; } // refused
int f30(int *_Nullable __counted_by(4) p) { int *_Nullable q = p + 1; return q ? *q : 0; } // refused
int f31(int *_Nullable __counted_by(4) p) { int *_Nullable q = p + 0; return q ? *q : 0; }
int f32(int *_Nullable __counted_by(4) p, int i) { return p - p; } // refused
int f33(struct s *_Nullable p) { int *_Nullable q = &p->a; return q ? *q : 0; } // refused
int f34(struct s *_Nullable p) { int *_Nullable q = p->b; return q ? *q : 0; } // refused
int f35(struct s *_Nullable p) { return &p->a != 0; } // refused
int f36(struct s *_Nullable p) { return sizeof(p->b) + sizeof(*p); }
int f37(int *_Nullable p, int *_Nullable q) { if (p == q && q) return *p; return 0; } // refused
int f38(int *_Nullable p, int *q) { if (p == q) return *p; return 0; } // refused
int f39(int *_Nullable p) { int *_Nullable q = p; if (p) return *q; return 0; }
int f40(int *_Nullable p) { int *_Nullable q = p; if (q) return *p; return 0; }
int f41(int *_Nullable p) { int *_Nullable q; if ((q = p)) return *q; return 0; }
int f42(int *_Nullable p) { int *_Nullable q; if ((q = p) != 0) return *p; return 0; }
int f43(struct s *p) { if (p->q) return *p->q; return 0; }
int f44(struct s *p) { if (p->q) { p->a = 1; return *p->q; } return 0; }
int f45(struct s *p, int *z) { if (p->q) { *z = 1; return *p->q; } return 0; }
int f46(struct s *p, struct s *z) { if (p->n && p->n->n) return p->n->n->a + z->a; return 0; }
int f47(struct s *p) { if (!p->n || !p->n->n) return 0; return p->n->n->a; }
int f48(int *_Nullable p) { if (p > (int *)0) return *p; return 0; } // refused
int f49(int *_Nullable p) { int x = 0; if (p) x = 1; if (x) return *p; return 0; } // refused
int f50(int *_Nullable p, int c) { if (!p) goto out; c = *p; out: return c; }
int f51(int *_Nullable p, int c) { if (!p && c) return 0; return *p; } // refused
int f52(int *_Nullable p, int c) { if (c && !p) return 0; if (!c) return 0; return *p; } // refused
int f53(int *_Nullable p, int c) { return p ? *p : c; }
int f54(int *_Nullable p, int c) { return c ? (p ? *p : 1) : 2; }
int f55(int *_Nullable p, int c) { int *q = p ? p : &c; return *q; }
int f56(int *_Nullable p, int c) { int *q = &c; if (p) q = p; return *q; }
int f57(int *_Nullable p) { return (p && *p) || !p; }
int f58(int *_Nullable p) { return (long)p ? *p : 0; } // refused
int f59(int *_Nullable p) { return (unsigned char)(p != 0) ? *p : 0; } // refused
int f60(int *_Nullable p) { return (p, p) ? *p : 0; }
int f61(int *_Nullable p) { return (p != 0) - 1 ? 0 : *p; } // refused
int f62(int *_Nullable p) { return -(p != 0) ? *p : 0; } // refused
int f63(int *_Nullable p) { return +(p != 0) ? *p : 0; } // refused
int f64(int *_Nullable p) { return ~(p != 0) + 1 ? *p : 0; } // refused
int f65(int *_Nullable p) { char ok = p != 0; if (ok) return *p; return 0; }
int f66(int *_Nullable p) { unsigned long ok = p != 0; if (ok) return *p; return 0; }
int f67(int *_Nullable p) { int ok = p ? 1 : 0; if (ok) return *p; return 0; }
int f68(int *_Nullable p) { _Bool ok = p ? 1 : 0; if (ok) return *p; return 0; }
int f69(int *_Nullable p) { _Bool ok = p ? 1 : 0; if (ok == 1) return *p; return 0; }
int f70(int *_Nullable p, int x) { int ok = p && x; if (ok == 1) return *p; return 0; }
int f71(int *_Nullable p) { int ok = (p != 0) == 1; if (ok) return *p; return 0; } // refused
int f72(int *_Nullable p) { int ok = p != 0; if ((long)ok) return *p; return 0; } // refused
int f73(int *_Nullable p) { int ok = p != 0; if (ok != 1) return 0; return *p; }
int f74(int *_Nullable p) { int ok = p != 0; if (1 == ok) return *p; return 0; }
int f75(int *_Nullable p) { int ok = p != 0; int ok2 = ok; if (ok2) return *p; return 0; }
int f76(int *_Nullable p) { int ok = p != 0; int ok2 = !ok; if (!ok2) return *p; return 0; }
int f77(int *_Nullable p) { int ok = 0; if (p) ok = 1; if (ok) return *p; return 0; } // refused
int f78(int *_Nullable p) { int ok; ok = p != 0; if (ok) return *p; return 0; }
int f79(int *_Nullable p, struct s *s) { s->f = p != 0; if (s->f) return *p; return 0; } // refused
int f80(int *_Nullable p) { int ok = p != 0; if (ok >= 1) return *p; return 0; } // refused
int f81(int *_Nullable p) { int ok = p != 0; ok = ok; if (ok) return *p; return 0; } // refused
int f82(int *_Nullable p) { int bad = 1; if (p) bad = 0; if (bad) return 0; return *p; } // refused
int f83(int *_Nullable p) { int *_Nullable q = 0; if (p) q = p; if (q) return *p; return 0; } // refused
int f84(int *_Nullable p) { int *_Nullable q = p ? p : 0; if (q) return *p; return 0; }
int f85(int *_Nullable p, int *_Nullable z) { int *_Nullable q = p ? z : 0; if (q) return *p; return 0; }
int f86(int *_Nullable p, int *_Nullable z) { if (p != 0 && z != 0) return *p + *z; return 0; }
int f87(int *_Nullable p, int *_Nullable z) { if ((p != 0 && z != 0) == 1) return *p + *z; return 0; } // refused
int f88(int *_Nullable p, int *_Nullable z) { if (!(p != 0 && z != 0)) return 0; return *p + *z; }
int f89(int *_Nullable p, int *_Nullable z) { if (!p + !z) return 0; return *p + *z; } // refused
int f90(int *_Nullable p, int c) { if (c ? !p : 1) return 0; return *p; } // refused
int f91(int *_Nullable p, int c) { if (c ? p != 0 : 0) return *p; return 0; } // refused
int f92(int *_Nullable p) { if (({ p != 0; })) return *p; return 0; }
int f93(int *_Nullable p) { if ((1, p != 0)) return *p; return 0; }
int f94(int *_Nullable p) { if ((p) != ((void *)0)) return *p; return 0; }
int f95(int *_Nullable p) { if (p != (int *)0) return *p; return 0; }
int f96(int *_Nullable p) { if (p != (int *)(void *)0) return *p; return 0; }
int f97(int *_Nullable p) { if ((void *)p != 0) return *p; return 0; }
int f98(int *_Nullable p) { if ((unsigned long)p != 0) return *p; return 0; } // refused
int f99(int *_Nullable p) { int *_Nullable z = 0; if (p != z) return *p; return 0; } // refused
int f100(int *_Nullable p, int i) { if (p && i++) return *p; return i; }
int f101(int *_Nullable p) { if ((_Bool)(p != 0)) return *p; return 0; }
int f102(int *_Nullable p) { if ((_Bool)p == 1) return *p; return 0; } // refused
int f103(int *_Nullable p) { if ((int)(p != 0)) return *p; return 0; } // refused
int f104(int *_Nullable p) { if ((_Bool)(p ? 5 : 0)) return *p; return 0; } // refused
int f105(int *_Nullable p) { while (1) { if (!p) break; return *p; } return 0; }
int f106(int *_Nullable p) { int i = 0; for (i = 0; i < 3 && p; i++) (void)*p; return *p; } // refused
