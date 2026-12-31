// The closing brace of a function that has to return a value.
#include <stdio.h>
enum E { A, B };
int f0(int n) { switch (n) { case 1: return 1; } } // refused
int f1(enum E e) { switch (e) { case A: return 1; } } // refused
int f2(int n) { switch (n) { case 1: break; default: return 2; } } // refused
static void fatal(void) { puts("x"); }
int f3(int n) { if (n) return 1; fatal(); } // refused
int f4(int n) { while (1) { if (n) break; n = 1; } } // refused
_Noreturn void f5(int n) { switch (n) { case 1: for (;;) {} } } // refused
int f6(enum E e) { switch (e) { case A: return 1; case B: return 2; } }
int f7(int n) { switch (n) { case 1: return 1; default: return 2; } }
int f8(int n) { for (;;) { if (n > 3) return n; n++; } }
int f9(int n) { do { if (n > 3) return n; n++; } while (1); }
