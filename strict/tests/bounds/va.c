// Variable arguments.
#include <stdarg.h>

__unsafe void f0(int *__unsafe_indexable p) { int *q = p; (void)q; } // refused
void f1(int *__unsafe_indexable p) { int *q = p; (void)q; } // refused
__unsafe int *f2(int *__unsafe_indexable p) { return p; } // refused
__unsafe void f3(int *__unsafe_indexable p) { int *__single q = p; (void)q; } // refused
void g4(int *p); __unsafe void f4(int *__unsafe_indexable p) { g4(p); } // refused
__unsafe void f5(int *__unsafe_indexable p) { p[0] = 1; }
__unsafe void f6(int *__unsafe_indexable p) { int *__unsafe_indexable q = p; (void)q; }
__unsafe void f7(va_list ap) { char *__unsafe_indexable p = va_arg(ap, char *); (void)p; }
__unsafe void f8(va_list ap) { char *p = __unsafe_forge_single(char *, va_arg(ap, char *)); (void)p; }
__unsafe void f9(va_list ap) { (void)va_arg(ap, char *); }
__unsafe int f10(va_list ap) { return va_arg(ap, char *) != 0; }
__unsafe void f11(va_list ap) { int *p; p = va_arg(ap, int *); (void)p; } // refused
void g13(int *p); __unsafe void f13(va_list ap) { g13(va_arg(ap, int *)); } // refused
