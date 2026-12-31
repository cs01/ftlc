// What memcpy copies must not overlap: refused for two places in one buffer that nothing shows to be far enough apart.
#include <string.h>
#include <wchar.h>
void o1(void) { char b[16] = {0}; memcpy(b + 2, b, 8); } // refused
void o2(void) { char b[16] = {0}; memcpy(b + 8, b, 8); memcpy(b, b + 8, 8); memmove(b + 2, b, 8); }
void o3(char *__counted_by(n) b, size_t n, size_t k) { if (k <= n) memcpy(b, b + (n - k), k); } // refused
void o4(char *__counted_by(n) b, size_t n, size_t k) { if (n > 8 && k < 4) memcpy(b, b + 4, k); }
void o5(char *__counted_by(n) d, const char *__counted_by(n) s, size_t n) { memcpy(d, s, n); }
void o6(void) { char a[8] = {0}, b[8]; memcpy(b, a, sizeof b); }
void o7(void) { wchar_t w[8] = {0}; wmemcpy(w + 1, w, 4); } // refused
struct two { char a[4], b[4]; };
void o8(struct two *t) { memcpy(t->a, t->b, 4); }
