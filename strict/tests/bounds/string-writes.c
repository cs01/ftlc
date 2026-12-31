// A store through a pointer whose value is a string may be over its terminator, whatever the pointer was declared as.
#include <string.h>
struct text { char *__null_terminated t; char b[8]; };
void w1(char *__null_terminated s) { char *p = s; *p = 'a'; } // refused
void w2(char *__null_terminated s) { char *p = s; p[0] = 'a'; } // refused
void w3(char *__null_terminated s) { char *p = s; ++*p; } // refused
void w4(char *__null_terminated s) { char *p = s; *p |= 1; } // refused
void w5(char *__null_terminated s) { char *p = strchr(s, 'a'); if (p) *p = 'b'; } // refused
void w6(char *__null_terminated s) { char *p = s; while (*p) p++; *p = 'a'; } // refused
void w7(char *__null_terminated s) { char *p = s; if (*p) *p = 'a'; } // refused
void w8(char *__null_terminated s) { *s = 'a'; } // refused
void w9(char *__null_terminated s) { (*s)--; } // refused
void w10(struct text *s) { char *p = s->t; *p = 'a'; } // refused
void w11(char *__null_terminated *s) { **s = 'a'; } // refused
void w12(char *__null_terminated s) { char *p = s; *p = 0; } // refused
void w13(int *__terminated_by(-1) s) { *s = 4; } // refused
int w14(char *__null_terminated s) { int n = 0; for (char *p = s; *p; ++p) n += *p; return n; }
void w15(struct text *s) { char *p = s->b; *p = 'a'; p[1] = 0; }
void w16(char *__null_terminated *s, char *__null_terminated t) { *s = t; }
void w17(char *__counted_by(n) s, int n) { char *p = s; if (n > 0) *p = 'a'; }
