// An assert is a test: the index is known after it.
#include <assert.h>
#include <stdlib.h>
_Noreturn void die(void);
#define CHECK(c) do { if (!(c)) die(); } while (0)
#define CHECK2(c) ((c) ? (void)0 : die())
int b1(int *__counted_by(n) p, int n, int i) { assert(i >= 0 && i < n); return p[i]; }
int b2(int *__counted_by(n) p, int n, int i) { assert(i < n); return p[i]; } // refused
int b3(int *__counted_by(n) p, int n, int i) { assert(i >= 0); assert(i < n); return p[i]; }
int b4(int *__counted_by(n) p, int n, int i) { return assert(i >= 0 && i < n), p[i]; }
int b5(int *__counted_by(n) p, int n, int i) { CHECK2(i >= 0 && i < n); return p[i]; }
int b6(int *__counted_by(n) p, int n, int i) { assert(i >= 0 && i <= n); return p[i]; } // refused
