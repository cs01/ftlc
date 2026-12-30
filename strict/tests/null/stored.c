// A pointer nobody annotated is taken to be nonnull, but stored in a '_Nullable' variable that is no proof; '_Take' and 'v = p' go by the declared type.
#include <stdlib.h>
#include <string.h>
int *_Static _Nullable get(void);
int *_Static getn(void);
void use(int);
struct P { int *_Static _Nullable a; int *_Static b; };
extern _Thread_local int hh;

int f0(int *w) { int *_Nullable v = w; return *v; } // refused
int f1(int *w) { int *_Nullable v; v = w; return *v; } // refused
int f2(int *w) { int *_Nullable v = 0; v = w; return *v; } // refused
int f3(int *_Nonnull w) { int *_Nullable v = w; return *v; }
int f4(int *w) { int *v = w; int *_Nullable z = v; return *z; } // refused
int f5(int *__single w) { int *__single _Nullable v = w; return *v; } // refused
int f6(int *w) { int *__single _Nullable v = w; return *v; } // refused
int f7(void) { int x = 1; int *_Nullable v = &x; return *v; }
int f8(void) { int x[3] = {1}; int *_Nullable v = x; return *v; } // refused
int f9(void) { int x[3] = {1}; int *_Nullable v = x + 1; return *v; } // refused
int f10(void) { int x[3] = {1}; int *_Nullable v = &x[1]; return *v; }
int f11(void) { int *_Nullable v = getn(); return *v; } // refused
int f12(struct P *g) { int *_Nullable v = g->b; return *v; } // refused
int f13(char *s) { char *_Nullable v = s; return *v; } // refused
int f14(const char *s) { const char *_Nullable v = s; return *v; } // refused
int f15(int *__counted_by(n) d, int n) { if (n < 1) return 0; int *_Nullable v = d; return *v; } // refused
int f16(int *_Nullable w) { if (!w) return 0; int *_Nullable v = w; return *v; }
int f17(int *_Nullable w) { if (!w) return 0; int *_Nullable v; v = w; return *v; }
int f18(int *w, int c) { int *_Nullable v = c ? w : w; return *v; } // refused
int f19(int *w, int c) { int *_Nullable v = 0; if (c) v = w; else v = w; return *v; } // refused
int f20(int *w) { int *v = w; return *v; }
int f21(int *_Nullable w) { int *v = w; return *v; } // refused
int f22(int *_Nullable w) { int *v = w; if (!w) return 0; return *v; }
int f23(int *_Nullable w) { int *v = w; if (!v) return 0; return *w; }
int f24(void) { const char *_Nullable v = "abc"; return *v; } // refused
int f27(struct P *g, int *w) { g->a = w; return *g->a; } // refused
int f29(int *w) { int *_Nullable v = w; int *z = v; return *z; } // refused
int f30(int *w) { int *_Nullable v = w; v++; return 0; } // refused
int f31(int *w) { int *_Nullable v = &*w; return *v; }
int f32(int *w, int c) { int *_Nullable v = c ? w : 0; if (c) return *v; return 0; } // refused
int f33(int c) { int x = 1; int *_Nullable v = c ? &x : 0; if (c) return *v; return 0; }
int f34(int c, int *w) { int *_Nullable v = (int *_Nonnull)w; return *v; } // refused
int f35(int c, int *w) { int *_Nullable v = (int *)w; return *v; } // refused
int f36(int *w) { *w = 1; int *_Nullable v = w; return *v; } // refused
int f37(int *w) { if (!w) return 0; int *_Nullable v = w; return *v; }
int f38(int *w) { int *_Nullable v = ({ w; }); return *v; } // refused
int f39(int *w) { int *_Nullable v = (0, w); return *v; } // refused
int f40(int *w) { int *_Nullable v; int *z = v = w; return *z; } // refused
int f41(int *w) { int *_Nullable v; return *(v = w); } // refused
int f42(int *w) { struct P v = {w, w}; return *v.a; } // refused
int f43(int *w) { struct P v = {.b = w}; v.a = w; return *v.a; } // refused
int f44(int *w) { int x = 1; int *_Nullable v; return *(v = &x); } // refused
int f45(int *w) { int x = 1; int *_Nullable v; int *z = v = &x; return *z; } // refused
int f46(int *w) { int *v; return *(v = w); }
int f47(int *w) { int *v = 0; return *(v = w); }
int f48(int *_Nullable w) { if (!w) return 0; int *_Nullable v; return *(v = w); } // refused
int f49(int *_Nullable w) { int *v; if ((v = w)) return *v; return 0; }
int f50(int *_Nullable w) { int *_Nullable v; if ((v = w) != 0) return *v; return 0; }
int f51(int *_Nullable w) { int *_Nullable v; if ((v = w) != 0) return *w; return 0; }
int f52(struct P *g) { int x = 1; return *(g->a = &hh); } // refused
int f53(int *_Nullable w) { int *_Nullable v; use(!(v = w)); return *w; } // refused
int f54(int *_Nullable w) { if (!w) return 0; int *_Nullable v = w++; return *v; } // refused
int f55(int *_Nullable w) { if (!w) return 0; int *_Nullable v = ++w; return *v; } // refused
int f56(int *_Nullable w) { if (!w) return 0; return *w++; } // refused
int f57(int *_Nullable w) { if (!w) return 0; return *++w; } // refused
int f58(int *_Nullable w) { if (!w) return 0; w++; return *w; } // refused
int f59(int *_Nullable w) { if (!w) return 0; w += 1; return *w; } // refused
int f60(int *_Nullable w) { if (!w) return 0; return *(w += 1); } // refused
int f61(int *_Nullable w) { if (!w) return 0; w = w + 1; return *w; } // refused
int f62(int *_Nullable w) { if (!w) return 0; int *_Nullable v = w + 1; return *v; } // refused
