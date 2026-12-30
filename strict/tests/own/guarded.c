// The address of guarded data goes to a call and is not kept.
#include <pthread.h>
#include <string.h>
struct node { int v; int w[3]; struct { int z; } in; };
struct _Capability("mutex") mutex { pthread_mutex_t m; };
void mutex_lock(struct mutex *l) _Acquires(*l);
void mutex_unlock(struct mutex *l) _Releases(*l);
extern struct mutex m;
extern int hits _Guarded_by(m);
extern struct node table[4] _Guarded_by(m);
extern struct node one _Guarded_by(m);
struct g { struct mutex mu; int n _Guarded_by(mu); int arr[4] _Guarded_by(mu); };
int get(void); void use(int *p); void usen(struct node *p); void usea(int *__counted_by(4) p);

void f0(void) { mutex_lock(&m); int *p = &hits; *p = 1; mutex_unlock(&m); } // refused
void f1(void) { mutex_lock(&m); use(&hits); mutex_unlock(&m); }
void f2(void) { mutex_lock(&m); struct node *p = table; p->v = 1; mutex_unlock(&m); } // refused
void f3(void) { mutex_lock(&m); usen(&table[1]); mutex_unlock(&m); }
void f4(void) { mutex_lock(&m); usen(table + 1); mutex_unlock(&m); } // refused
void f5(void) { mutex_lock(&m); usen(table); mutex_unlock(&m); }
void f7(void) { mutex_lock(&m); table[1].w[2]++; mutex_unlock(&m); }
void f8(void) { mutex_lock(&m); (&table[1])->v = 2; mutex_unlock(&m); } // refused
void f9(void) { mutex_lock(&m); (*table).v = 2; mutex_unlock(&m); } // refused
void f10(void) { mutex_lock(&m); table->v = 2; mutex_unlock(&m); } // refused
void f11(void) { mutex_lock(&m); (table + 1)->v = 2; mutex_unlock(&m); } // refused
void f12(void) { mutex_lock(&m); memset(&one, 0, sizeof one); mutex_unlock(&m); } // refused
void f13(void) { mutex_lock(&m); int *p = one.w; p[0] = 1; mutex_unlock(&m); } // refused
void f14(void) { mutex_lock(&m); int *p = &one.in.z; p[0] = 1; mutex_unlock(&m); } // refused
void f15(struct g *g) { mutex_lock(&g->mu); int *p = g->arr; p[0] = 1; mutex_unlock(&g->mu); } // refused
int f16(void) { return sizeof(table) + sizeof *table; } // refused
void f17(void) { mutex_lock(&m); use(get() ? &hits : &one.v); mutex_unlock(&m); } // refused
void f18(void) { mutex_lock(&m); use((int *){&hits}); mutex_unlock(&m); } // refused
void f19(void (*q)(int *)) { mutex_lock(&m); q(&hits); mutex_unlock(&m); } // refused
int *f20(void) { return &hits; } // refused
void f21(void) { mutex_lock(&m); (void)&hits; mutex_unlock(&m); } // refused
void f22(void) { mutex_lock(&m); hits += get(); one = table[2]; mutex_unlock(&m); }
void f23(void) { mutex_lock(&m); for (int i = 0; i < 4; i++) table[i].w[1] = table[i].v; mutex_unlock(&m); }
void f24(void) { int *p; mutex_lock(&m); __unsafe { p = &hits; } *p = 1; mutex_unlock(&m); }
void f25(void) { mutex_lock(&m); if (!&hits) hits = 1; mutex_unlock(&m); } // refused
void f26(void) { mutex_lock(&m); use(&*&hits); mutex_unlock(&m); } // refused
void f27(void) { mutex_lock(&m); use(({ &hits; })); mutex_unlock(&m); } // refused
void f28(void) { mutex_lock(&m); use(&(&one)->v); mutex_unlock(&m); } // refused
