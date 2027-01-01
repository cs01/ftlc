// A function whose every 'return' is known to be nonnull gives a pointer that needs no test, also when it is '__unsafe'.
#include <stddef.h>
struct item { int k; };
extern const struct item one;
const struct item *_Static _Nullable get(int n);
const struct item *_Static outside(void);
int use(const struct item *p);

static const struct item *_Static always(void) { return &one; }
static const struct item *_Static picked(int n) { const struct item *_Static _Nullable p = get(n); return p ? p : &one; }
static const struct item *_Static through(void) { return always(); }
__unsafe static const struct item *_Static unsafe_always(void) { return &one; }
static const struct item *_Static passed_on(void) { return outside(); }
static const struct item *_Static same(const struct item *_Static p) { return p; }
static const struct item *_Static again(int n) { if (n) return &one; return again(n + 1); }
static const struct item *_Static _Nullable says_so(void) { return &one; }
__unsafe static const struct item *_Static unsafe_null(int n) { return n ? &one : NULL; }

int f0(int n) { const struct item *_Static _Nullable t = get(n); if (!t) t = always(); return use(t); }
int f1(int n) { const struct item *_Static _Nullable t = get(n); if (!t) t = picked(n); return use(t); }
int f2(int n) { const struct item *_Static _Nullable t = get(n); if (!t) t = through(); return use(t); }
int f3(int n) { const struct item *_Static _Nullable t = get(n); if (!t) t = unsafe_always(); return use(t); }
int f4(int n) { const struct item *_Static _Nullable t = get(n); if (!t) t = passed_on(); return use(t); } // refused
int f5(int n) { const struct item *_Static _Nullable t = get(n); if (!t) t = same(&one); return use(t); } // refused
int f6(int n) { const struct item *_Static _Nullable t = get(n); if (!t) t = again(n); return use(t); } // refused
int f7(void) { return use(says_so()); } // refused
int f8(int n) { const struct item *_Static _Nullable t = get(n); if (!t) t = unsafe_null(n); return use(t); } // refused

// A list written in place has the annotations of its type.
int g0(const char *__null_terminated a) { return ((const char *__null_terminated _Nullable[]){"git", a, NULL})[0] != NULL; }
int g1(const char *__null_terminated a) { return ((const char *__null_terminated[]){"git", a, NULL})[0] != NULL; } // refused
