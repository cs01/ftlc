// Builtins that touch memory with no check.
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

double f0(double x) { double e; double m = __builtin_modf(x, &e); return m + e; } // refused
float f1(float x) { int e; float m = __builtin_frexpf(x, &e); return m + e; } // refused
double f2(double x) { int e; double m = __builtin_remquo(x, x, &e); return m + e; } // refused
void f3(double x) { double s, c; __builtin_sincos(x, &s, &c); } // refused
double f5(void) { return __builtin_nan(""); }
double f6(void) { return __builtin_nans(""); }
double f7(void) { return __builtin_inf() + __builtin_huge_val(); }
void f8(void) { __builtin_puts("x"); } // refused
void f9(void) { __builtin_putchar(3); } // refused
void f10(void) { __builtin_printf("x"); } // refused
int f12(const char *s) { return (int)__builtin_strlen(s); } // refused
int f13(const char *__null_terminated s) { return __builtin_strcmp(s, s); } // refused
int f14(const char *__null_terminated s) { return __builtin_strncmp(s, s, 2); } // refused
void f15(int *p, int *q) { __builtin_memcpy(p, q, sizeof *p); }
void f16(int *p, int *q) { __builtin_memcpy_inline(p, q, 4); } // refused
void f17(int *p) { __builtin_memset(p, 0, sizeof *p); }
void f18(int *p) { __builtin_memset_inline(p, 0, 4); } // refused
void f19(int *p) { __builtin_bzero(p, sizeof *p); } // refused
int f20(int *p, int *q) { return __builtin_memcmp(p, q, sizeof *p); } // refused
int f21(int *p) { return __builtin_types_compatible_p(typeof(p), int *); }
int f22(int *p) { return __builtin_choose_expr(1, *p, 2); }
int f23(int *p) { return __builtin_classify_type(p); }
void f24(void) { __builtin_abort(); }
void *f25(void) { return __builtin_return_address(0); } // refused
void *f26(void) { return __builtin_frame_address(0); } // refused
void f27(void) { __sync_synchronize(); } // refused
int f28(int *p) { return __sync_fetch_and_add(p, 1); } // refused
int f29(int *p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); } // refused
void f30(int *p) { __atomic_store_n(p, 1, __ATOMIC_SEQ_CST); } // refused
_Bool f31(void) { return __atomic_always_lock_free(4, 0); } // refused
void f32(void) { __atomic_thread_fence(5); }
void f33(void) { __atomic_signal_fence(5); }
_Bool f34(int *p) { return __atomic_is_lock_free(4, p); } // refused
_Bool f35(int *p) { return __atomic_test_and_set(p, 5); } // refused
int f36(int *p) { return __builtin_is_aligned(p, 4); } // refused
int *f37(int *p) { return __builtin_align_up(p, 4); } // refused
unsigned long f38(void) { struct s { int a, b; }; return __builtin_offsetof(struct s, b); }
int f39(void) { return __builtin_LINE(); }
const char *_Static f40(void) { return __builtin_FILE(); }
int f41(unsigned a) { return __builtin_rotateleft32(a, 3) + __builtin_ffs(a) + __builtin_parity(a) + __builtin_ctz(a); }
int f42(int a, int b) { int r; return __builtin_sadd_overflow(a, b, &r) ? 0 : r; }
int f43(int a, int b, int *r) { return __builtin_sadd_overflow(a, b, r); } // refused
void f46(void) { __builtin_debugtrap(); } // refused
void f47(int n) { char *p = __builtin_alloca(16); p[0] = 1; (void)n; } // refused
void f48(int n) { if (n < 1 || n > 9) return; char *p = __builtin_alloca(n); p[0] = 1; } // refused
double f49(double a) { return __builtin_sqrt(a) + __builtin_fabs(a) + __builtin_isnan(a) + __builtin_signbit(a); }
int f50(double a) { return __builtin_fpclassify(1,2,3,4,5,a); }
int f51(void) { return __builtin_va_arg_pack_len(); } // refused
int f52(int a, int *p) { return __builtin_expect_with_probability(a, 1, 0.9) + *p; }
void f53(int *_Nullable p) { if (!p) __builtin_trap(); *p = 1; }
double f54(double x) { int e; double m; __unsafe { m = __builtin_frexp(x, &e); } return m + e; }
double _Complex f55(double _Complex z) { return ~z; }
// GCC has these, Clang does not.
void g1(void) { __builtin_exit(1); } // refused
int g2(int n) { return __builtin_add_overflow_p(n, 1, 0); } // refused
int g3(int c) { return __builtin_isdigit(c); } // refused
int g4(int c) { return __builtin_abs(c) + __builtin_popcount(3) + __builtin_ffs(c); }
unsigned g5(unsigned c) { return __builtin_stdc_leading_zeros(c); }
// Two attributes with 'unavailable' first used to write past an array in the compiler.
void g6(void) __attribute__((unavailable("x"))) __attribute__((unused));
void g7(void) { g6(); } // refused
void g8(void) __attribute__((unused)void); // refused
void g9(void) __attribute__((unused unused)); // refused
void g10(const char *f, ...) __attribute__((format(printf, 1, 2), unused));
[[deprecated("x")]] void g11(void);
