// Operations with no ownership rule.
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>

void f0(int *p) { __builtin_assume(p != 0); *p = 1; } // refused
void f2(int *_Nullable p) { if (!p) __builtin_unreachable(); *p = 1; } // refused
int f4(int *_Nullable p) { __unsafe { __builtin_unreachable(); } return *p; } // refused
__unsafe int f5(int *p) { __builtin_unreachable(); return *p; }
int f6(int *p) { unsigned long n; __unsafe { n = __builtin_object_size(p, 0); } return (int)n; } // refused
__unsafe int f7(int *p) { return (int)__builtin_object_size(p, 0); }
double _Complex f8(double _Complex z) { __imag__ z = 3; return z; } // refused
void f9(double _Complex z) { double *p = &__real__ z; *p = 1; } // refused
void f10(double _Complex *z) { __real__ *z += 1; } // refused
double f11(double _Complex z[2]) { return __real__ z[1]; }
double f12(double _Complex *__counted_by(2) z) { return __real__ z[1]; }
