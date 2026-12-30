// Both arms of a '?:' count, whatever the condition is, and a flag says nothing once something else can reach it.
struct bits { unsigned lo : 3; int whole; };
void use(int); void look(int *_Nullable p);
static const int ro[8] = {1};

int f0(int *x) { return *(1 ? x : (int *)0); } // refused
int f1(int *x) { return *(0 ? (int *)0 : x); } // refused
int f2(int *x) { return *(1 ? x : 0); } // refused
int f3(int *x, int *_Nullable v) { return *(1 ? x : v); } // refused
int f4(int *x, int *_Nullable v) { return *(0 ? v : x); } // refused
int f5(int *x, int *_Nullable v) { return *(1 ? v : x); } // refused
int f6(int *x, int *_Nullable v) { int *_Nullable w = 1 ? x : 0; return *w; } // refused
int f7(int *x, int *_Nullable v) { int *w = 1 ? x : 0; return *w; } // refused
int f8(int *x, int *_Nullable v) { if (1 || v) return 1; return *v; }
int f9(int *x, int *_Nullable v) { look(1 ? x : 0); return 1; }
int *f10(int *x, int *_Nullable v) { return 1 ? x : 0; } // refused
int *f11(int *x, int *_Nullable v) { return sizeof(int) == 4 ? x : 0; } // refused
int f12(int *x, int *_Nullable v) { return sizeof(int) == 4 ? *x : 0; }
int f13(int *x) { typeof(x) q = x; return *(1 ? &q : 0) != 0; } // refused
int f14(int c) { int *_Nullable v = c ? &c : 0; if (v || c) use(*v); return 0; } // refused
int f15(int c, int d) { int *_Nullable v = c ? &c : 0; if (v || d) use(*v); return 0; } // refused
int f16(int c, int *w) { int *_Nullable v = c ? w : 0; if (v || c) use(*v); return 0; } // refused
int f17(int c, int *_Nonnull w) { int *_Nullable v = c ? w : 0; if (v || c) use(*v); return 0; }
int f18(int c, int d) { int *_Nullable v = c ? &d : 0; if (v || c) use(*v); return 0; }
int f19(int c, int d) { int *_Nullable v = 0; if (d) v = &c; if (v || d) use(*v); return 0; } // refused
int f20(int c, int d) { int *_Nullable v = 0; if (d) v = &c; if (v || c) use(*v); return 0; } // refused
int f21(int c, int *_Nullable v) { if (v || c) use(*v); return 0; } // refused
int f22(int c, int *_Nullable v, int *_Nullable w) { if (v || w) use(*v); return 0; } // refused
int f23(int c, int *_Nullable v) { int *_Nullable w = v; if (w || c) use(*w); return 0; } // refused
int f24(int c, int d) { int *p = &c; int *_Nullable v = c ? &d : 0; if (v || c) use(*v); return 0; }
int f25(int c, int d) { int *_Nullable v = c ? &d : 0; int *p = &c; if (v || c) use(*v); return 0; }
int f26(int c, int d) { int *_Nullable v = c ? &d : 0; int *p = &c; *p = 3; if (c) use(*v); return 0; } // refused
int f27(int c, int d) { int *_Nullable v = c ? &d : 0; if (c) use(*v); int *p = &c; return 0; }
int f28(int d, int *_Nullable v) { int c = v != 0; if (c) use(*v); int *p = &c; return 0; }
int f29(int d, int *_Nullable v) { int c = v != 0; int *p = &c; if (c) use(*v); return 0; }
int f30(int d, int *_Nullable v) { int c = v != 0; int *p = &c; *p = 1; if (c) use(*v); return 0; } // refused
int f31(int d, int *_Nullable v) { int c; int *p = &c; c = v != 0; if (c) use(*v); return 0; }
int f32(int d, int *_Nullable v) { int c; int *p = &c; c = v != 0; *p = 1; if (c) use(*v); return 0; } // refused
