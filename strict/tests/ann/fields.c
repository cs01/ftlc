typedef __SIZE_TYPE__ size_t;
struct buf { char *__counted_by(cap) _Nullable p; size_t len; size_t cap; }; // cap is declared later
struct tail { int n; int data[] __counted_by(n); };
struct rows { int n; int *_Nullable data[] __counted_by(n); };
struct node { struct node *_Owned _Nullable next; const char *_Static name; int bits : 3; };
struct list { struct node *_Nonnull *_Nullable items; struct node *_Nullable last[4]; };
struct cb { void (*_Nullable run)(int *__counted_by(n) p, int n); int n; };
struct pooled { struct node *_Owned pool; struct node *_Nullable _In_pool_of(pool) data; int *_In_pool q; };
struct outer { struct { int *__counted_by(n) p; int own; }; union { int *_Nullable a; long b; }; int n; };
struct inner { struct { int *__counted_by(n) p; int n; } in; long n; };
struct two { int *a __counted_by(n), *_Nullable b, c; int n; };
struct _View span { const char *__counted_by(n) p; int n; };
struct late { int x; } _Private;
struct _Capability("mutex") mutex { int state; };
struct shape { union _Tagged_by(kind) { double r _When(0); double w _When(1, 2); }; int kind; };
struct guarded { struct mutex m; int hits _Guarded_by(m); int *_Nullable p _Pt_guarded_by(m); };
struct ends { char *_Nonnull end; char *__ended_by(end) at; };
int width(struct shape *s, struct outer *o) { return s->w > 0 && o->n > 0 && o->p[0]; }
