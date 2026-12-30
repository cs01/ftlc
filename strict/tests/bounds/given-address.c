// The address of a pointer to a string given to a 'char **' that does not say string, and the other way.
#include <stdlib.h>
#include <string.h>
void use(int); void eat(char *_Owned p);
void make_into(char *_Owned _Nullable *p); void plain_into(char **p); void str_into(char *__null_terminated *p); void cinto(const char **p);
char *_Owned _Nullable make(int n);

__unsafe int f0(void) { char *_Owned _Nullable __null_terminated v = strdup("a"); make_into(&v); free(v); return 0; } // refused
__unsafe int f1(void) { char *_Owned _Nullable v = strdup("a"); make_into(&v); free(v); return 0; } // refused
__unsafe int f2(void) { char *v = strdup("a"); plain_into(&v); free(v); return 0; } // refused
__unsafe int f3(void) { char *v = strdup("a"); str_into(&v); free(v); return 0; }
int f4(void) { __unsafe { char *v = strdup("a"); plain_into(&v); free(v); } return 0; } // refused
int f5(void) { char *__single v = 0; plain_into(&v); return 0; } // refused
int f6(void) { char *_Owned _Nullable __null_terminated v = strdup("a"); make_into(&v); free(v); return 0; } // refused
int f7(void) { char *_Owned _Nullable v = 0; v = strdup("a"); make_into(&v); free(v); return 0; } // refused
int f8(void) { char *_Owned _Nullable v = make(1); make_into(&v); free(v); return 0; } // refused
int f9(void) { char *_Owned _Nullable v = strdup("hi"); make_into(&v); free(v); return 0; } // refused
int f10(void) { char *v = 0; plain_into(&v); return 0; } // refused
int f11(void) { char *v = strdup("a"); str_into(&v); free(v); return 0; } // refused
int f12(void) { char *v = strdup("hi"); if (!v) return 0; make_into(&v); free(v); return 0; } // refused
int f13(void) { const char *__single v = "a"; cinto(&v); return 0; } // refused
int f14(void) { const char *v = "a"; cinto(&v); return 0; } // refused
