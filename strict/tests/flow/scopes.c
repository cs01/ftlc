// Where locals and temporaries start and end, initializers, and calls that do not come back.
struct S { int x; struct { int y, z; } in; int a[2]; };
int f(int);
int use(const int *);
struct S make(void);
_Noreturn void die(void);
void done(int *);

int two_scopes(void) { int a = 1; { int b = 2; f(b); } { int c = 3; f(c); } return a; }
int early_return(int n) { int a = n; { int b = a; if (b) return b; int c = b; f(c); } return a; }
int side_effect_initializer(int n) { int a = n++, b = f(a) + n; return b; }
int names_itself(void) { int *p = (int *)&p; return p != 0; }
int lists(int n) { struct S s = {n, {f(1), 2}, {3}}; int a[2] = {n ? 1 : 2, n}; return s.x + a[0]; }
int text(void) { char s[] = "ab"; return s[0]; }
int variable_length(int n) { int a[n]; a[0] = 1; return a[0]; }
// A compound literal lives until its block ends, a struct that a call returned until the statement does.
int compound_literal(int n) { const int *p = (const int[]){n, 2}; int k = use(&(int){3}); return p[0] + k; }
int returned_struct(void) { int y = make().in.y; return y; }
int statement_expression(int n) { return f(({ int t = n; f(t); t + 1; })); }
int leaves_statement_expression(int n) { int k = f(({ if (n) goto out; n; })); return k; out: return 0; }
int does_not_return(int *p) { if (!p) die(); return *p; }
int one_arm_does_not_return(int c) { return c ? f(1) : (die(), 0); }
int dead_after_call(void) { __builtin_unreachable(); return f(1); }
int dead_code(int n) { return n; f(n); }
int static_local(void) { static int n = 3; return ++n; }
int extern_local(void) { extern int e; return e; }
int cleaned_up(int n) { __attribute__((cleanup(done))) int a = n; if (n) return 1; return a; }
int assembly(int n) { __asm__("" : "+r"(n)); return n; }
int atomic(int *p) { return __atomic_fetch_add(p, 1, __ATOMIC_SEQ_CST); }
void no_return_statement(int n) { int a = n; f(a); }
int unevaluated(int *p) { return sizeof(*p) + sizeof(f(1)); }
