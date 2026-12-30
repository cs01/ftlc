// A builtin, puts and the like are calls: what was known of memory others can reach is gone after one.
#include <string.h>
#include <math.h>
#include <strings.h>
#include <ctype.h>
#include <unistd.h>
#include <assert.h>
#include <stdatomic.h>
#include <arpa/inet.h>
#include <stdlib.h>
#include <stdio.h>
struct bits { unsigned lo : 3; int whole; };
void use(int); void look(int *_Nullable p);
static const int ro[8] = {1};

int f0(struct bits *b) { if (__builtin_expect(b->whole >= 0 && b->whole < 8, 1)) use(ro[b->whole]); return 0; }
int f1(struct bits *b) { if (__builtin_expect(b->whole >= 0, 1) && __builtin_expect(b->whole < 8, 1)) use(ro[b->whole]); return 0; }
int f2(struct bits *b) { if (b->whole >= 0 && b->whole < 8) if (__builtin_expect(b->lo, 1)) use(ro[b->whole]); return 0; } // refused
int f3(int w) { if (__builtin_expect(w >= 0 && w < 8, 1)) use(ro[w]); return 0; }
int f4(int w) { if (__builtin_expect(w >= 0, 1) && __builtin_expect(w < 8, 1)) use(ro[w]); return 0; }
int f5(struct bits *b, char *a, char *q) { if (b->whole >= 0 && b->whole < 8) { __builtin_memcpy(a, q, 1); use(ro[b->whole]); } return 0; } // refused
int f6(struct bits *b, char *a, char *q) { if (b->whole >= 0 && b->whole < 8) { memcpy(a, q, 1); use(ro[b->whole]); } return 0; } // refused
int f7(struct bits *b, char *a, char *q) { if (b->whole >= 0 && b->whole < 8) { __builtin_abort(); use(ro[b->whole]); } return 0; }
int f8(struct bits *b, char *__null_terminated q) { if (b->whole >= 0 && b->whole < 8) { use(__builtin_strlen(q)); use(ro[b->whole]); } return 0; } // refused
int f9(struct bits *b, char *__null_terminated q) { if (b->whole >= 0 && b->whole < 8) { int k = strlen(q); use(ro[b->whole]); } return 0; }
int f10(struct bits *b, char *__null_terminated q) { if (b->whole >= 0 && b->whole < 8) { int k = __builtin_strlen(q); use(ro[b->whole]); } return 0; } // refused
int f11(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { int k = abs(c); use(ro[b->whole]); } return 0; }
int f12(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { if (!c) __builtin_trap(); use(ro[b->whole]); } return 0; }
int f13(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { int k = __builtin_popcount(c); return ro[b->whole]; } return 0; } // refused
int f14(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { int k; if (__builtin_add_overflow(c, c, &k)) return 1; return ro[b->whole]; } return 0; } // refused
int f15(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { int k = sizeof(__builtin_popcount(c)); return ro[b->whole]; } return 0; }
int f16(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { int k = __atomic_load_n(&c, 5); return ro[b->whole]; } return 0; } // refused
int f17(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { int k = __builtin_bswap32(c); return ro[b->whole]; } return 0; } // refused
int f18(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { __builtin_prefetch(b); return ro[b->whole]; } return 0; } // refused
int f19(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { int k = __builtin_offsetof(struct bits, whole); return ro[b->whole]; } return 0; }
int f20(struct bits *b, int c) { if (b->whole >= 0 && b->whole < 8) { int k = __builtin_choose_expr(1, 2, 3); return ro[b->whole]; } return 0; }
int f21(struct bits *b, double c) { if (b->whole >= 0 && b->whole < 8) { double k = __builtin_inf(); return ro[b->whole]; } return 0; } // refused
int f22(struct bits *b, char *a) { if (b->whole >= 0 && b->whole < 8) { memset(a, 0, 1); return ro[b->whole]; } return 0; } // refused
int f23(struct bits *b, char *__null_terminated a) { if (b->whole >= 0 && b->whole < 8) { int k = strcmp(a, a); return ro[b->whole]; } return 0; }
int f24(struct bits *b, char *__null_terminated a) { if (b->whole >= 0 && b->whole < 8) { int k = printf("%d", 1); return ro[b->whole]; } return 0; } // refused
int f25(struct bits *b, char *__null_terminated a) { if (b->whole >= 0 && b->whole < 8) { int k = puts(a); return ro[b->whole]; } return 0; } // refused
int f26(struct bits *b, char *__null_terminated a) { if (b->whole >= 0 && b->whole < 8) { int k = atoi(a); return ro[b->whole]; } return 0; } // refused
int f27(struct bits *b, char *__null_terminated a) { if (b->whole >= 0 && b->whole < 8) { void *_Owned _Nullable k = malloc(4); free(k); return ro[b->whole]; } return 0; }
int f28(struct bits *b, float x) { if (b->whole >= 0 && b->whole < 8) { x = INFINITY; return ro[b->whole]; } return 0; } // refused
int f29(struct bits *b, float x) { if (b->whole >= 0 && b->whole < 8) { x = NAN; return ro[b->whole]; } return 0; } // refused
int f30(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { x = HUGE_VAL; return ro[b->whole]; } return 0; } // refused
int f31(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { x = sqrt(x); return ro[b->whole]; } return 0; } // refused
int f32(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { if (isnan(x)) return 1; return ro[b->whole]; } return 0; } // refused
int f33(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { if (isinf(x)) return 1; return ro[b->whole]; } return 0; } // refused
int f34(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { if (isfinite(x)) return 1; return ro[b->whole]; } return 0; } // refused
int f35(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { if (signbit(x)) return 1; return ro[b->whole]; } return 0; } // refused
int f36(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { x = fabs(x); return ro[b->whole]; } return 0; } // refused
int f37(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { putchar(65); return ro[b->whole]; } return 0; } // refused
int f38(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { puts("a"); return ro[b->whole]; } return 0; } // refused
int f39(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { printf("a"); return ro[b->whole]; } return 0; } // refused
int f40(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { fputs("a", stdout); return ro[b->whole]; } return 0; } // refused
int f41(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { fputc(65, stdout); return ro[b->whole]; } return 0; } // refused
int f42(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { fprintf(stdout, "a"); return ro[b->whole]; } return 0; } // refused
int f43(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { int k = strcspn("a", "b"); return ro[b->whole]; } return 0; } // refused
int f44(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { int k = strcasecmp("a", "b"); return ro[b->whole]; } return 0; } // refused
int f45(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { int k = strlen("abc"); return ro[b->whole]; } return 0; }
int f46(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { int k = isdigit(4); return ro[b->whole]; } return 0; }
int f47(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { int k = getpid(); return ro[b->whole]; } return 0; } // refused
int f48(struct bits *b, double x) { if (b->whole >= 0 && b->whole < 8) { assert(x > 1); return ro[b->whole]; } return 0; } // refused
int f49(struct bits *b, unsigned x) { if (b->whole >= 0 && b->whole < 8) { x = ntohl(x); return ro[b->whole]; } return 0; } // refused
int f50(struct bits *b, _Atomic int *x) { if (b->whole >= 0 && b->whole < 8) { *x = 3; return ro[b->whole]; } return 0; } // refused
int f51(struct bits *b, _Atomic int *x) { if (b->whole >= 0 && b->whole < 8) { atomic_thread_fence(memory_order_seq_cst); return ro[b->whole]; } return 0; } // refused
