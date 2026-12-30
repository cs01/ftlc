int pick(void *p) { return _Generic(p, int *_Nullable: 1, default: ({ int *_Owned q = 0; q != 0; })); }
struct twice { int *_Nullable p; int n; };
struct twice { int *_Nullable p; int n; };
struct differ { int *_Nullable p; };
struct differ { int *_Nonnull p; };
struct counts { int n, m; int *__counted_by(n) p; };
struct counts { int n, m; int *__counted_by(m) p; };
int a[3 __single];
enum color { RED _Nullable };
int call(int *p) { return call(p _Nullable); }
int ret(int *p) { return *p _Unchecked; }
extern int *__counted_by(1 +) half;
extern int *__counted_by() none;
_Tagged_by(k) union outside { int x; };
union alone { int x; } _Tagged_by(k);
extern int *p2 _When(1) _Guarded_by(nolock);
struct _View fwd;
int (_Nullable paren);
int f3(int n) { if (n) _Nullable n = 1; return n; }
int fine;
__unsafe
