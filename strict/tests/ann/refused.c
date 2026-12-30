int _Owned number(void);
void by_value(int _Unchecked x);
void sent(int p _Send);
typedef int _Owned oint;
int x __bounds_proven;
int f(int a _Pre(a > 0));
struct _Owned bad { int x; };
extern int *__counted_by(nowhere) p;
struct s { int *__counted_by(missing) p; };
int f2(int *__counted_by(m) p, int n);
int g(int *p) { return p[__unsafe 0]; }
void h(void) { int a; __bounds_proven a = 1; }
void h2(int a[_Nullable 4]);
int *_Nullable twice(void);
int *_Nonnull twice(void);
int old(p) int *_Nullable p; { return p != 0; }
_Static struct t { int x; } v;
void body(int *p) __unsafe { *p = 1; }
int *_Nullable fine;
int sized(int n) { return sizeof(int _Owned); }
