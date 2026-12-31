// A local that is read before it is set is zero, not what an earlier call left on the stack.
#include <stdio.h>
struct pair { int a, b; };
__attribute__((noinline)) static void dirty(void) { volatile int a[256]; for (int i = 0; i < 256; i++) a[i] = 0x41414141; }
__attribute__((noinline)) static int element(int k) { int a[16]; if (k > 100) a[3] = 1; return a[k & 15]; }
__attribute__((noinline)) static int field(int k) { struct pair x; if (k > 100) x.a = 1; return x.b; }
static void maybe(int *p, int go) { if (go) *p = 1; }
__attribute__((noinline)) static int taken(int k) { int x; maybe(&x, k > 5); return x; }
// A jump may pass by the declaration.
__attribute__((noinline)) static int jumped(int k) { switch (k) { int a[8]; case 1: return a[3]; default: return 0; } }
__attribute__((noinline)) static int over(int k) { if (k) goto in; int a[8]; in: return a[k & 7]; }
__attribute__((noinline)) static int second(int k) { switch (k) { case 0:; int a[8]; a[2] = 1; return a[2]; case 1: return a[3]; default: return 0; } }
__attribute__((noinline)) static int back(int k) { if (k) goto M; int a[8]; L: return a[k & 7]; M: goto L; }
int main(int argc, char **argv) {
    dirty(); int a = element(argc);
    dirty(); int b = field(argc);
    dirty(); int c = taken(argc);
    dirty(); int d = jumped(argc);
    dirty(); int e = over(argc);
    dirty(); int f = second(argc);
    dirty(); int g = back(argc);
    printf("%d %d %d %d %d %d %d\n", a, b, c, d, e, f, g);
    return 0;
}
