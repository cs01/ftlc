// '&&', '||', '?:' and '!' as edges, as conditions and as values.
int f(int);
int use(int *);

int if_only(int c) { if (c) f(1); return 0; }
int if_else(int c) { if (c) f(1); else f(2); return 0; }
int and_condition(int *p, int c) { if (p && c) return *p; return 0; }
int or_not(int *p, int c) { if (!p || c == 1) return 0; return *p; }
int not_both(int a, int b) { if (!(a && b)) return 1; return 2; }
int compared_with_zero(int a, int b) { if ((a || b) == 0) return 1; return 2; }
int expected(int a, int b) { if (__builtin_expect(!!(a && b), 1)) return 1; return 2; }
int conditional_condition(int a, int b, int c) { if (a ? b : c) return 1; return 2; }
int conditional_in_and(int a, int b, int c, int d) { if (a && (b ? c : d) && f(a)) return 1; return 2; }
int nested_conditional(int a, int b, int c) { return a && (b ? c ? 1 : 2 : 3); }
int and_value(int a, int b) { int both = a && b; return both; }
int or_value(int a, int b) { return f(a || b); }
int not_value(int a) { return !a; }
int *conditional_value(int *p, int *q) { return p ? p : q; }
int gnu_conditional(int *p, int *q) { return *(p ?: q); }
void conditional_void(int c) { c ? (void)f(1) : (void)f(2); }
// The first argument is read before the branch and used after it.
int carried(int a, int b) { int two(int, int); return two(a, b ? 1 : 2); }
int comma_condition(int a) { if (f(1), a) return 1; return 2; }
int constant_condition(int a) { if (0) f(a); if (1) f(2); return a; }
int empty_arms(int c) { if (c) {} else {} return c; }
