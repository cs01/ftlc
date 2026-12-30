typedef __SIZE_TYPE__ size_t;
int count;
extern int *__counted_by(count) table;
extern int *_Nullable first, *second, *_Nonnull *_Nullable third;
extern char *_Null_unspecified seen;
char *seen; // keeps the annotation above
int *_Nonnull elems[3] = {&count, &count, &count};
int (*_Nullable fp)(int *__counted_by(n), int n);
int (*_Nullable grid)[4];
char text[4] __null_terminated;
static const char *const names[] = {"a"};
struct _Capability("mutex") mutex { int state; } lock;
int hits _Guarded_by(lock);
int locals(int *_Nullable in, int n) {
  int *_Nullable p = in, *__single q = &n;
  int a[4] = {0};
  int *__indexable r = a;
  int *__bidi_indexable s __attribute__((unused)) = a;
  int *__unsafe_indexable t = a;
  int *u __counted_by(4) = a;
  const char *__terminated_by(0) v = "x";
  int *_Unchecked w;
  static int *_Nullable kept;
  extern int *__counted_by(count) table;
  for (int *_Nonnull i = a; i < a + 4; i++) n += i != a;
  int vla[n];
  int *_Nullable of_vla[n];
  __typeof__(p) x = p;
  __typeof__(int *_Nonnull) y = a;
  (void)kept, (void)r, (void)s, (void)t, (void)u, (void)v, (void)w, (void)vla, (void)of_vla, (void)x, (void)y, (void)q;
  return p ? *p : 0;
}
__unsafe void *casts(void *_Nullable p, int *q) {
  int *_Nullable *deep = (int *_Nullable *)p;
  int *same = (int *_Nonnull)q;
  int *one = __unsafe_forge_single(int *, p);
  int *_Nullable many = __unsafe_forge_bidi_indexable(int *, p, 4 * sizeof *q);
  const char *str = __unsafe_forge_null_terminated(const char *, p);
  const char *idx = __null_terminated_to_indexable(str);
  idx = __unsafe_null_terminated_to_indexable(str);
  idx = __unsafe_null_terminated_from_indexable(idx, 0);
  one = _Take(many);
  int *lit = (int *_Nonnull[]){q}[0];
  return deep ? same : (void)idx, (void)lit, (void)one, same;
}
void slice(const unsigned char *__counted_by(n) out, size_t n, size_t at) {
  if (n >= 4 && at <= n - 4) { _Slice(const unsigned char, from, out, at, 4); (void)from; }
}
