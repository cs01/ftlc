// In which order the steps of an expression run, and what the front end made of what was written.
struct S { int x; struct S *next; int a[4]; };
struct P { int x, y; };
int f(int, int);
int *g(void);
struct P make(int);
void take_struct(struct P);
void bump(int *);

int constant(void) { return 1; }
int arithmetic(int a, int b) { return a * b + 2; }
// The value first, then the place it goes to.
void assign(int *p) { *g() = *p; }
void assign_chain(int a, int b) { a = b = 3; }
void compound(int *p, int i) { p[i++] += 2; }
int members(struct S *s) { return s->next->x + s->a[1]; }
int written(int *p, int i) { return p[i] + *(p + i); }
long casts(int i, char c) { return (long)i + c; }
int step(int i) { return i++ + --i; }
int arguments(int a, int b) { return f(a++, f(b, a)); }
int comma(int a, int b) { return a++, bump(&b), b; }
int address(void) { int x = 1; bump(&x); return x; }
int decays(void) { int a[3]; bump(a); return *a; }
int text(void) { return "abc"[1]; }
struct P copies(struct P a) { struct P b = a; take_struct(b); return b; }
int from_call(void) { return make(2).y; }
int through_pointer(int (*fp)(int, int), int a) { return fp(a, 1); }
int dereferenced_twice(int **pp) { return **pp; }
