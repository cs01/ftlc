// What the null checker proves and forgets, where Safe C's own tests do not say.
// Every line with 'refused' in its comment must get an error, and no other line may.
struct S { int x; struct S *_Nullable next; };
struct Named { const char *name; int v; };
struct Ops { int (*_Nullable cb)(int *_Nullable); };
struct U { int k; union { int *_Nullable p; long n; }; };
int use(int *p);
int *_Nullable get(void);
struct S *_Nullable find(int k);
void fill(int *_Nullable *out);
void fill_nonnull(int **out);
void set_named(struct Named *n);
int check(void);
_Noreturn void die(void);

int noreturn_call(int *_Nullable p) {
  if (!p) die();
  return *p;
}
int noreturn_one_arm(int *_Nullable p, int c) {
  if (!p) { if (c) die(); }
  return *p; // refused
}
int or_exit(int *_Nullable p, int *_Nullable q) {
  if (p == 0 || !q) return 0;
  return *p + *q;
}
int and_only(int *_Nullable p, int *_Nullable q) {
  if (p && q) return *p + *q;
  return *p; // refused
}
int loop_break(int *_Nullable p) {
  while (1) { if (p) break; p = get(); }
  return *p;
}
int loop_break_early(int *_Nullable p, int c) {
  while (1) { if (c) break; if (p) break; p = get(); }
  return *p; // refused
}
int loop_continue(int n) {
  int sum = 0;
  for (int i = 0; i < n; i++) { int *_Nullable p = get(); if (!p) continue; sum += *p; }
  return sum;
}
int list(struct S *_Nullable s) {
  int n = 0;
  for (struct S *_Nullable at = s; at; at = at->next) n += at->x;
  return n;
}
int list_two_steps(struct S *_Nullable at) {
  int n = 0;
  while (at) at = at->next->next; // refused
  return n;
}
int do_while(int *_Nullable p) {
  do { p = get(); } while (!p);
  return *p;
}
int do_while_body(int *_Nullable p) {
  int n = 0;
  do { n += *p; } while (p); // refused
  return n;
}
int switched(int *_Nullable p, int k) {
  switch (k) {
  case 1: if (!p) return 0; return *p;
  case 2: if (!p) return 0; // falls through
  case 3: return *p; // refused
  default: break;
  }
  return 0;
}
int switch_all_set(int k) {
  int x = 1; int *_Nullable p;
  switch (k) { case 1: p = &x; break; default: p = &x; }
  return *p;
}
int switch_no_default(int k) {
  int x = 1; int *_Nullable p = 0;
  switch (k) { case 1: p = &x; break; case 2: p = &x; break; }
  return *p; // refused
}
int into_loop(int *_Nullable p, int c) {
  if (c) goto in;
  if (!p) return 0;
  for (;;) {
in:
    if (*p) return 1; // refused
  }
}
int retry(void) {
  int *_Nullable p;
again:
  p = get();
  if (!p) goto again;
  return *p;
}
int flag(int *_Nullable p, int c) {
  int ok = p != 0 && c;
  if (ok) return *p;
  return *p; // refused
}
int flag_stale(int *_Nullable p) {
  int ok = p != 0;
  p = get();
  if (ok) return *p; // refused
  return 0;
}
int flag_changed(int *_Nullable p, int c) {
  int ok = p != 0;
  ok = ok || c;
  if (ok) return *p; // refused
  return 0;
}
int flag_cut(int *_Nullable p) {
  int big = p ? 256 : 0;
  if (!(char)big) return 0;
  return *p; // refused
}
int flag_cut_zero(int *_Nullable p) {
  int big = p ? 0 : 256;
  if ((char)big) return 0;
  return *p; // refused
}
int implied(struct S *_Nullable s) {
  int *_Nullable x = s ? &s->x : 0;
  if (x) return s->x + *x;
  return 0;
}
int guard_makes_it(int c) {
  int v = 1;
  int *_Nullable p = c ? &v : 0;
  if (c) return *p;
  return *p; // refused
}
int copy(int *_Nullable p) {
  int *_Nullable q = p;
  if (!q) return 0;
  return *p;
}
int copy_stale(int *_Nullable p) {
  int *_Nullable q = p;
  p = get();
  if (!q) return 0;
  return *p; // refused
}
int through(int *_Nullable p) {
  int *_Nullable *pp = &p;
  if (!p) return 0;
  *pp = 0;
  return *p; // refused
}
int through_unknown(int *_Nullable p, int *_Nullable q, int c) {
  int *_Nullable *pp = c ? &p : &q;
  if (!p) return 0;
  *pp = 0;
  return *p; // refused
}
int filled(void) {
  int *_Nullable __single p = 0;
  fill(&p);
  return *p; // refused
}
int emptied(int *_Nullable p) {
  if (!p) return 0;
  fill(&p);
  return *p; // refused
}
int filled_nonnull(void) {
  int *__single p;
  fill_nonnull(&p);
  return *p;
}
int never_set(int c) {
  int x = 1; int *p;
  if (c) p = &x;
  return *p; // refused
}
int zeroed(void) {
  struct Named n = {0};
  return *n.name; // refused
}
int zeroed_then_filled(void) {
  struct Named n = {0};
  set_named(&n);
  return *n.name;
}
int by_value(struct S s) {
  if (!s.next) return 0;
  s.next->x = 1;
  return s.next->next->x; // refused
}
int callback(struct Ops *o) {
  int r = 0;
  if (o->cb) r = o->cb(0);
  return r + o->cb(0); // refused
}
int gnu_or(int *_Nullable p, int *q) { return *(p ?: q); }
int gnu_or_null(int *_Nullable p, int *_Nullable q) { return *(p ?: q); } // refused
int element(int *_Nullable *__counted_by(4) a, int i) {
  if (i < 0 || i > 3) return 0;
  a[i] = 0;
  return use(a[i]); // refused
}
int arrow_address(struct S *_Nullable s) {
  int *p = &s->x; // refused
  return *p;
}
int move_null(int *_Nullable p) {
  p++; // refused
  return 0;
}
int cast_nonnull(int *_Nullable p) { return *(int *_Nonnull)p; }
int cast_other(int *_Nullable p) { return *(char *)p; } // refused
int in_sizeof(int *_Nullable p) { return (int)sizeof(*p); }
int dead_code(int *_Nullable p) {
  return 0;
  return *p;
}
static int *file_scope; // refused
static int *_Nullable file_scope_nullable;
extern int *elsewhere;
int block_static(void) {
  static _Thread_local int *kept; // refused
  static _Thread_local int *_Nullable kept_nullable;
  __unsafe { static int *trusted; (void)trusted; }
  return kept_nullable ? *kept_nullable : *kept;
}
int global_test(void) { return file_scope_nullable ? *file_scope_nullable : 0; }
int *result(struct S *_Nullable s) {
  if (s) return &s->x;
  return 0; // refused
}
struct Named pair[2] = {{"a", 1}, {.v = 2, .name = (void *)0}}; // refused
struct Named written_null = {(void *)0}; // refused
struct Named zero = {0};
int tested_twice(void) {
  struct S *_Nullable s = find(1);
  if (s && s->next && s->next->next) return s->next->next->x;
  return s->x; // refused
}
static int tests_it(int *p) { return p ? *p : 0; }
static int tests_late(int *p) { int v = *p; return p ? v : 0; }
static int tests_below(int *p);
int null_to_test(int *_Nullable p) { return tests_it(p) + tests_below(p); }
int null_to_late_test(int *_Nullable p) { return tests_late(p); } // refused
int null_to_no_test(int *_Nullable p) { return use(p); } // refused
static int tests_below(int *p) { if (!p) return 0; return *p; }
int atomic(int *_Nullable p) { return __atomic_load_n(p, __ATOMIC_SEQ_CST); } // refused
int union_member(struct U *u) {
  if (!u->p) return 0; // refused: the union rule, not a null rule
  u->n = 0;
  return *u->p; // refused
}
int as_bool(int *_Nullable p) { _Bool b = p; return b ? *p : 0; }
int as_bool_stale(int *_Nullable p) { _Bool b = p; p = get(); return b ? *p : 0; } // refused
long difference(int *_Nullable p, int *q) { return p - q; } // refused
long difference_tested(int *_Nullable p, int *q) { return p ? p - q : 0; }
void whole_struct(struct S *_Nullable s, struct S v) { *s = v; } // refused
int struct_replaced(struct S *s, struct S *t) {
  if (!s->next) return 0;
  *s = *t;
  return s->next->x; // refused
}
