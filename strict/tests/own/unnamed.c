// Nothing can free what a struct with no name owns.
#include <stdlib.h>
struct owner { int n; char *_Owned _Nullable p; };
struct pair { struct owner a; int k; };
void look(const struct owner *o); int num(struct owner *o);

void f0(void) { (void)(struct owner){0, malloc(4)}; } // refused
void f1(void) { (struct owner){0, malloc(4)}; } // refused
void f2(void) { (void)(struct owner){0, 0}; }
void f3(void) { (void)(struct owner){0}; }
void f4(void) { look(&(struct owner){0, malloc(4)}); } // refused
void f5(void) { look(&(struct owner){0, 0}); }
int f6(void) { return (struct owner){0, malloc(4)}.n; } // refused
void f7(char *_Owned _Nullable q) { (void)(struct owner){0, q}; } // refused
void f8(int c) { c ? (void)(struct owner){0, malloc(4)} : (void)0; } // refused
void f9(void) { (void)(struct pair){{0, malloc(4)}, 1}; } // refused
int f10(void) { return num(&(struct owner){0, malloc(4)}); } // refused
void f11(void) { struct owner a = {0, malloc(4)}; free(_Take(a.p)); }
