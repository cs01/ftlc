// Which writes a number read through a pointer survives.
#include <stdlib.h>
struct bits { unsigned lo : 3; int hi : 5; int whole; };
static const int ro[8] = {1, 2, 3, 4, 5, 6, 7, 8};
void use(int);

int f0(struct bits *b) { int *v = malloc(16); if (!v) return 0; b->whole = 3; v[0] = 1; free(v); return ro[b->whole]; }
int f1(struct bits *b) { int *_Owned _Nullable v = malloc(16); if (!v) return 0; b->whole = 3; v[0] = 1; free(v); return ro[b->whole]; }
int f2(struct bits *b) { int *_Owned _Nullable __counted_by(4) v = malloc(16); if (!v) return 0; b->whole = 3; v[0] = 1; free(v); return ro[b->whole]; } // refused
int f3(struct bits *b) { int *_Owned _Nullable __counted_by(4) v = malloc(16); if (!v) return 0; b->whole = 3; v[0] += 1; free(v); return ro[b->whole]; } // refused
int f4(struct bits *b) { int *v = malloc(16); if (!v) return 0; b->whole = 3; v[0] += 1; free(v); return ro[b->whole]; }
int f5(struct bits *b) { int *v = malloc(16); if (!v) return 0; b->lo = 3; v[0] = 1; free(v); return ro[b->lo]; }
int f6(struct bits *b) { int *v = malloc(16); if (!v) return 0; b->whole = 3; *v = 1; free(v); return ro[b->whole]; }
int f7(struct bits *b) { int *v = malloc(16); if (!v) return 0; b->whole = 3; v[0]++; free(v); return ro[b->whole]; }
int f8(struct bits *b) { int *v = malloc(16); if (!v) return 0; int *q = v; b->whole = 3; v[0] = 1; free(v); return ro[b->whole]; }
int f9(struct bits *b) { int *v = malloc(16); if (!v) return 0; int *q = v; b->whole = 3; q[0] = 1; free(v); return ro[b->whole]; } // refused
int f10(struct bits *b) { int *v = malloc(16); if (!v) return 0; int s = 2; b->whole = 3; v[s] = 1; free(v); return ro[b->whole]; }
int f11(struct bits *b) { struct bits *v = malloc(16); if (!v) return 0; b->whole = 3; v->whole = 1; free(v); return ro[b->whole]; }
int f12(struct bits *b) { int *v = calloc(4, 4); if (!v) return 0; b->whole = 3; v[0] = 1; free(v); return ro[b->whole]; }
int f13(struct bits *b) { b->whole = 3; int *v = malloc(16); if (!v) return 0; v[0] = 1; free(v); return ro[b->whole]; }
int f14(struct bits *b) { b->whole = 3; int *v = malloc(16); if (!v) return 0; free(v); return ro[b->whole]; }
int f15(struct bits *b) { b->whole = 3; use(1); return ro[b->whole]; } // refused
int f16(struct bits b) { b.whole = 3; use(1); return ro[b.whole]; }
int f17(struct bits *b, int k) { b->whole = 3; int v[4] = {0}; v[0] = 1; v[k & 1] = 2; return ro[b->whole]; } // refused
int f18(struct bits *b, int k) { b->whole = 3; int v[4] = {0}; int *q = v; *q = 2; return ro[b->whole]; } // refused
int f19(struct bits *b, struct bits *c) { b->whole = 3; c->lo = 2; return ro[b->whole]; } // refused
int f20(struct bits *b, struct bits *c) { b->whole = 3; c->whole = 2; return ro[b->whole]; } // refused
int f21(struct bits *b, struct bits *c) { b->whole = 3; b->lo = 2; return ro[b->whole]; }
int f22(struct bits *b, struct bits *c) { b->lo = 3; b->hi = 2; return ro[b->lo]; }
int f23(struct bits *b, struct bits *c) { b->lo = 3; b->whole = 2; return ro[b->lo]; }
int f24(struct bits *b, struct bits *c) { b->lo = 3; c->hi = 2; return ro[b->lo]; } // refused
int f25(struct bits *b, long *c) { b->whole = 3; *c = 2; return ro[b->whole]; } // refused
int f26(struct bits *b, char *c) { b->whole = 3; *c = 2; return ro[b->whole]; } // refused
int f27(struct bits *b, short *c) { b->whole = 3; *c = 2; return ro[b->whole]; } // refused
int f28(struct bits *b, float *c) { b->whole = 3; *c = 2; return ro[b->whole]; } // refused
