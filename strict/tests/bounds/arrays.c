// Arrays with a length in their type, trailing arrays, and memory from malloc.
#include <stdlib.h>
struct grid { int rows, cols; int cell[4][6]; };
struct ring { unsigned head; int slot[16]; };
struct bits { unsigned i : 3; unsigned j : 5; int a[8]; };
extern _Thread_local int known[4];
void g(const char *__counted_by(n) p, size_t n);

int arrays_1(int i) { return i >= 0 && i < 4 ? known[i] : 0; }
int arrays_2(void) { return known[3]; }
int arrays_3(void) { return known[4]; } // refused
int arrays_4(size_t n) { if (n == 0 || n > 100) return 0; int *_Nullable _Owned p = malloc(n * sizeof(int)); if (!p) return 0; p[n - 1] = 1; free(p); return 1; }
int arrays_5(size_t n) { if (n > 100) return 0; int *_Nullable _Owned p = malloc(n * sizeof(int)); if (!p) return 0; p[n] = 1; free(p); return 1; } // refused
int arrays_6(size_t n) { int *_Nullable _Owned p = malloc(n * sizeof(int)); if (!p) return 0; if (n) p[n - 1] = 1; free(p); return 1; } // refused
int arrays_7(void) { int *_Nullable _Owned p = malloc(10 * sizeof(int)); if (!p) return 0; for (int i = 0; i < 10; i++) p[i] = i; free(p); return 1; }
int arrays_8(void) { int *_Nullable _Owned p = malloc(10); if (!p) return 0; p[2] = 1; free(p); return 1; } // refused
int arrays_10(int n) { if (n < 1 || n > 9) return 0; int v[n]; v[n] = 1; return v[0]; } // refused
int arrays_11(int n) { if (n < 1 || n > 9) return 0; int v[n]; n = 20; v[0] = 1; return v[n - 1]; } // refused
int arrays_12(struct grid *g, int r, int c) { if (r < 0 || r >= 4 || c < 0 || c >= 6) return 0; return g->cell[r][c]; }
int arrays_13(struct grid *g, int r, int c) { if (r < 0 || r >= 6 || c < 0 || c >= 4) return 0; return g->cell[r][c]; } // refused
int arrays_14(struct ring *r) { return r->slot[r->head % 16]; }
int arrays_15(struct ring *r) { return r->slot[r->head++ % 16]; }
int arrays_16(struct ring *r) { return r->slot[r->head & 15]; }
int arrays_17(struct ring *r) { r->head = (r->head + 1) % 16; return r->slot[r->head]; }
int arrays_18(struct ring *r) { return r->slot[r->head]; } // refused
int arrays_19(struct bits *b) { return b->a[b->j]; } // refused
int arrays_20(struct bits *b) { b->i = 7; return b->a[b->i + 1]; } // refused
