// '_Take' forgets that the place was tested.
#include <stdlib.h>
struct vec { int len; int *_Owned _Nullable __counted_by(len) data; int tag; };
struct bits { unsigned lo : 3; int hi : 5; int whole; };
struct node { int v; struct node *_Owned _Nullable next; };
struct _View view { const char *__counted_by(len) p; size_t len; };
static const int ro[8] = {1, 2, 3, 4, 5, 6, 7, 8};
void use(int); void eat(char *_Owned p); void eat_node(struct node *_Owned p);

int f0(struct node *t) { if (!t->next) return 0; struct node *_Owned _Nullable o = _Take(t->next); eat_node(o); return 0; } // refused
int f1(struct node *t) { if (!t->next) return 0; struct node *_Owned o = _Take(t->next); eat_node(o); return 0; } // refused
int f2(struct node *t) { if (!t->next) return 0; eat_node(_Take(t->next)); return 0; } // refused
int f3(char *_Owned _Nullable o) { if (!o) return 0; eat(_Take(o)); return 0; } // refused
int f4(char *_Owned _Nullable o) { if (!o) return 0; char *_Owned _Nullable q = _Take(o); eat(q); return 0; } // refused
int f5(char *_Owned _Nullable o) { if (!o) return 0; char *_Owned _Nullable q = _Take(o); if (!q) return 0; eat(q); return 0; }
int f6(char *_Owned _Nullable o) { char *_Owned _Nullable q = _Take(o); if (q) { *q = 1; } free(q); return 0; }
