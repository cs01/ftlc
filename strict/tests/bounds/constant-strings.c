// A constant array that ends in zero is a string, as a literal is. One that could change, or has no zero, isn't.
#include <string.h>
static int skip(const char *__null_terminated s) { return *s == 'a'; }
static const char whole[] = "ab", longer[8] = "ab", chars[3] = {'a', 'b', 0};
static const char cut[2] = "ab", bare2[2] = {'a', 'b'};
static const volatile char device[3] = "ab";
extern const char elsewhere[3];
struct view { const char *__null_terminated _Static t; };

int f0(void) { return skip(whole) + skip(longer) + skip(chars); }
int f1(void) { static const char blank[] = " \t"; return skip(blank); }
int f2(void) { return skip(whole + 1); }
int f3(void) { return skip(whole + 3); } // refused
int f4(void) { return skip(cut); } // refused
int f5(void) { return skip(bare2); } // refused
int f6(void) { return skip((const char *)device); } // refused
int f7(void) { return skip(elsewhere); } // refused
const char *_Static f8(void) { return whole; }
void f9(struct view *v) { v->t = whole; }
int f11(void) { return strchr(whole, 'b') != NULL; }

// 'strncmp' on a buffer is what '__unsafe' is there to allow.
int g0(const char *__counted_by(n) s, size_t n) { return strncmp(s, "file:", n); } // refused
__unsafe int g1(const char *__counted_by(n) s, size_t n) { return strncmp(s, "file:", n); }
int g2(const char *__counted_by(n) s, size_t n) { __unsafe { return strncmp(s, "file:", n); } }
