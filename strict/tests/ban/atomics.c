// An atomic operation takes a pointer to one object.
#include <stdatomic.h>
struct s { _Atomic int n; _Atomic int *__single p; };
extern _Atomic int g;

void f0(_Atomic int *one) { _Atomic int *q = one; atomic_store(q, 1); } // refused
void f1(_Atomic int *one) { _Atomic int *__single q = one; atomic_store(q, 1); }
void f2(_Atomic int *one) { atomic_store(one, 1); }
void f3(void) { atomic_store(&g, 1); }
void f4(struct s *s) { atomic_store(&s->n, 1); }
void f5(struct s *s) { atomic_fetch_add(&s->n, 1); }
void f6(void) { _Atomic int a = 0; atomic_store(&a, 1); }
void f7(void) { _Atomic int a[3] = {0}; atomic_store(&a[1], 1); } // refused
void f8(void) { _Atomic int a[3] = {0}; atomic_store(a, 1); } // refused
void f9(_Atomic int *one) { _Atomic int *q = one; *q = 1; *q += 2; (*q)++; } // refused
void f10(struct s *s) { struct s *t = s; atomic_store(&t->n, 1); }
int f11(struct s *s) { int e = 0; return atomic_compare_exchange_strong(&s->n, &e, 1); }
int f12(struct s *s, int *e) { return atomic_compare_exchange_strong(&s->n, e, 1); }
