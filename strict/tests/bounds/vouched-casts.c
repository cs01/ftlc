// What '__unsafe' code may say of a pointer, and what it may not lose without a cast.
#include <stddef.h>
static int strings(const char *__null_terminated *at) { return **at; }
static int plain(char **at) { return at[0] != NULL; }
__unsafe static int a0(int *__single s) { int *p = s; return p[1]; }
static int a1(int *__single s) { int *p = s; return p[1]; } // refused
int a2(int *__single s) { __unsafe { int *p = s; p++; return *p; } }
__unsafe static int a3(int *__single s) { return s[1]; } // refused
int b0(const char *__null_terminated s) { __unsafe { char *__null_terminated t = (char *)s; return plain(&t); } } // refused
int b1(const char *__null_terminated s) { __unsafe { char *__null_terminated t = (char *)s; return plain((void *)&t); } }
int b2(const char *__single s) { __unsafe { const char *__single t = s; return strings(&t); } }
int b3(const char *__single s) { const char *__single t = s; return strings(&t); } // refused
int b4(const char *__null_terminated s) { __unsafe { const char *__single t = s; return t != NULL; } } // refused
int c0(int *p) { return a0(p) + a1(p) + a3(p); }
