// More shapes of what array-leaks.c is about, one to a line. The last ones are stricter than Safe C, which joins the
// paths out of a block before it looks at the array.
#include <stdlib.h>
struct owner { int tag; int *_Owned _Nullable p; };
struct outer { int k; struct owner in[2]; };
struct both { int *_Owned _Nullable q; int *_Owned _Nullable a[2]; };
struct deep { struct outer o[2]; };
int *_Owned make(void);
int *_Owned _Nullable maybe(void);
int look(const int *_Nullable p);
int bump(int *_Nullable p);
int coin(void);
static void owner_free(struct owner *_Empties a) { free(_Take(a->p)); }
static void change(struct outer *x) { free(_Take(x->in[0].p)); }

int init_calls(void) { int *_Owned a[2] = {make(), make()}; return look(a[0]); } // refused
int init_calls_ok(void) { int *_Owned _Nullable a[2] = {make(), make()}; free(_Take(a[0])); free(_Take(a[1])); return 0; }
int init_desig(void) { int *_Owned _Nullable a[4] = {[2] = maybe()}; return look(a[0]); } // refused
int two_d(int *_Owned p) { int *_Owned _Nullable a[2][2] = {0}; a[1][0] = p; return look(a[0][0]); } // refused
int two_d_init(int *_Owned p) { int *_Owned _Nullable a[2][2] = {{0, p}, {0, 0}}; return look(a[0][0]); } // refused
int two_d_ok(int *_Owned p) { int *_Owned _Nullable a[2][2] = {{0, p}, {0, 0}}; free(_Take(a[0][1])); return 0; }
int deep_(int *_Owned p) { struct deep d = {0}; d.o[1].in[0].p = p; return d.o[0].k; } // refused
int deep_init(int *_Owned p) { struct deep d = {{{1, {{1, p}}}}}; return d.o[0].k; } // refused
int both_a(int *_Owned p) { struct both b = {0}; b.a[0] = p; return look(b.q); } // refused
int both_q(int *_Owned p) { struct both b = {0}; b.q = p; return look(b.a[0]); } // refused
int both_ok(int *_Owned p, int *_Owned r) { struct both b = {0}; b.q = p; b.a[0] = r; free(_Take(b.q)); free(_Take(b.a[0])); return 0; }
int both_half(int *_Owned p, int *_Owned r) { struct both b = {0}; b.q = p; b.a[0] = r; free(_Take(b.q)); return 0; } // refused
int by_ptr(int *_Owned p) { struct owner a[1] = {0}; struct owner *q = &a[0]; free(_Take(q->p)); q->p = p; return a[0].tag; } // refused
int by_ptr_null(void) { struct owner a[1] = {0}; struct owner *q = &a[0]; free(_Take(q->p)); q->p = malloc(4); if (!q->p) return 1; owner_free(q); return 0; }
int lend(int *_Owned p) { int *_Owned _Nullable a[2] = {0}; a[0] = p; return bump(a[0]); } // refused
int lend_ok(int *_Owned p) { int *_Owned _Nullable a[2] = {0}; a[0] = p; int r = bump(a[0]); free(_Take(a[0])); return r; }
int brk(int *_Owned p) { while (coin()) { int *_Owned _Nullable a[1] = {p}; if (coin()) break; return look(a[0]); } return 0; } // refused
int brk2(void) { for (;;) { int *_Owned _Nullable a[1] = {make()}; if (coin()) break; free(_Take(a[0])); } return 0; } // refused
int go(int *_Owned p) { { int *_Owned _Nullable a[1] = {p}; if (coin()) goto out; free(_Take(a[0])); } out: return 0; } // refused
int go2(int *_Owned p) { int *_Owned _Nullable a[1] = {p}; if (coin()) goto out; return look(a[0]); out: free(_Take(a[0])); return 0; } // refused
int block(int *_Owned p) { { int *_Owned _Nullable a[1] = {p}; } return 0; } // refused
int cont(void) { for (int i = 0; i < 3; i++) { int *_Owned _Nullable a[1] = {make()}; if (i == 1) continue; free(_Take(a[0])); } return 0; } // refused
int fill_loop(void) { int *_Owned _Nullable a[3] = {0}; for (int i = 0; i < 3; i++) a[i] = make(); return look(a[0]); } // refused
int fill_loop_ok(void) { int *_Owned _Nullable a[3] = {0}; for (int i = 0; i < 3; i++) a[i] = malloc(4); for (int i = 0; i < 3; i++) free(_Take(a[i])); return 0; }
int fill_loop_null(void) { int *_Owned _Nullable a[3] = {0}; for (int i = 0; i < 3; i++) { a[i] = malloc(4); if (!a[i]) return 1; } for (int i = 0; i < 3; i++) free(_Take(a[i])); return 0; } // refused
int in_other(int *_Owned p) { struct outer x = {0}; x.in[0].p = p; change(&x); return 0; }
int named_loop(void) { for (;;) { struct owner a = {0, malloc(4)}; if (coin()) { owner_free(&a); return 0; } } } // refused
int over(int *_Owned p) { struct owner a = {1, p}; a = (struct owner){0}; return a.tag; } // refused
int over_empty(void) { struct owner a = {1, NULL}; a = (struct owner){0}; return a.tag; } // refused
int over_part(void) { struct outer x = {0}; x.in[1] = (struct owner){0}; return x.k; } // refused
struct _View slice { int n; int *_Nullable at; };
int over_view(int *_Nullable p) { struct slice s = {1, p}; s = (struct slice){0, p}; return s.n; }
int over_loop(void) { for (int i = 0; i < 2; i++) { struct owner a = {0}; if (a.tag) return 1; } return 0; }
int nulls(void) { int *_Owned _Nullable a[2] = {NULL, NULL}; a[0] = NULL; return look(a[0]); }
int ptr_null(int *_Owned p, int c) { struct owner a[1] = {{1, p}}; struct owner *_Nullable q = c ? &a[0] : NULL; if (!q) return 1; owner_free(&a[0]); return 0; } // refused
int second(int *_Owned p) { int *_Owned _Nullable a[2] = {0}; a[0] = p; a[1] = maybe(); return look(a[1]); } // refused
int sw(int *_Owned p, int c) { int *_Owned _Nullable a[1] = {p}; switch (c) { case 0: return 0; default: break; } free(_Take(a[0])); return 0; } // refused
int unnamed_ok(int *_Owned p) { change(&(struct outer){1, {{1, p}}}); return 0; }
int unnamed_bad(int *_Owned p) { return (struct outer){1, {{1, p}}}.k; } // refused
int cond(int *_Owned p, int c) { int *_Owned _Nullable a[1] = {0}; if (c) a[0] = p; else free(p); return look(a[0]); } // refused
int exits(int *_Owned p) { int *_Owned _Nullable a[1] = {p}; exit(look(a[0])); }
