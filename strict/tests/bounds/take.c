// '_Take' of a pointer that keeps its bounds next to it: they are not known after.
#include <stdlib.h>
#include <string.h>
struct node { int v; struct node *_Owned _Nullable next; char *_Owned _Nullable name; };
struct vec { int len; int *_Owned _Nullable __counted_by(len) data; int tag; };
void use(int); void eat(char *_Owned p);
char *_Owned _Nullable make(int n);
void setc(char *p); void fillc(char *__counted_by(n) p, int n);

int f0(void) { char *_Owned _Nullable v = make(4); char *_Owned _Nullable t = _Take(v); if (t) *t = 1; free(t); return 0; } // refused
int f1(void) { char *_Owned _Nullable v = make(4); char *_Owned _Nullable t = _Take(v); if (t) setc(t); free(t); return 0; } // refused
int f2(void) { char *_Owned _Nullable v = malloc(4); char *_Owned _Nullable t = _Take(v); if (t) t[2] = 1; free(t); return 0; } // refused
int f3(void) { char *__single _Owned _Nullable v = make(4); char *_Owned _Nullable t = _Take(v); if (t) *t = 1; free(t); return 0; }
int f4(char *_Owned _Nullable v) { char *_Owned _Nullable t = _Take(v); if (t) *t = 1; free(t); return 0; }
int f5(char *_Owned _Nullable __counted_by(4) v) { char *_Owned _Nullable t = _Take(v); if (t) t[1] = 1; free(t); return 0; } // refused
int f6(void) { char *_Owned _Nullable __counted_by(4) v = malloc(4); char *_Owned _Nullable t = _Take(v); if (t) t[1] = 1; free(t); return 0; } // refused
int f7(struct node *n) { char *_Owned _Nullable t = _Take(n->name); if (t) *t = 1; free(t); return 0; }
int f8(struct vec *n) { int k = n->len; int *_Owned _Nullable t = _Take(n->data); if (t && k > 0) *t = 1; free(t); return 0; } // refused
int f10(void) { char *_Owned _Nullable v = make(4); char *_Owned _Nullable __single t = _Take(v); if (t) *t = 1; free(t); return 0; } // refused
int f11(void) { char *_Owned _Nullable v = make(4); char *_Owned _Nullable t = 0; t = _Take(v); if (t) *t = 1; free(t); return 0; } // refused
