typedef __SIZE_TYPE__ size_t;
typedef int num;
enum e { A, B };
int (*_Nullable rows(int *_Nullable z))[3];
unsigned long long int *_Nullable a1, a2;
enum e *_Nullable e1;
extern enum { C } *_Nonnull e2;
struct { int x; } *_Nullable anon;
extern struct tag { int x; } const *_Nonnull tagged, plain;
int const *const volatile _Nullable cv;
__extension__ int *_Nullable ext;
_Alignas(16) int *_Nullable al;
_Thread_local int *_Nullable tl;
int *_Nullable va(int n, int v[static n], int m[n][n], register int *_Nonnull r, const num *_Nullable);
void both(int (int *_Nullable), num (num), int (*)(num *_Nonnull), num num);
int proto(struct tag *_Nullable t, struct { int *_Nullable q; } *s, enum e, ...);
[[nodiscard]] int *_Nullable cc(void) __attribute__((noinline, nonnull));
__attribute__((unused)) static int *_Nullable at __attribute__((aligned(16)));
static inline __attribute__((always_inline)) int *_Nonnull sib(int *_Nonnull p) { return p; }
int *_Nullable _Atomic atom;
_Atomic(int *_Nullable) atom2;
extern typeof(int *_Nullable) ty, *_Nonnull typ;
signed _BitInt(24) *_Nullable bi;
_Complex double *_Nullable cplx;
int *restrict _Nullable rs;
size_t sz = sizeof(int *_Nullable[4]) + _Alignof(int *_Nonnull);
int uses(void *_Nullable v, size_t n) {
  auto *_Nullable x = &n;
  int (*fp)(int *_Nullable) = (int (*)(int *_Nullable))v;
  switch (n) { case 0:; int *_Nullable in_switch = 0; (void)in_switch; }
  int r = _Generic(v, void *: 1, default: 2);
  struct loc { int *__counted_by(k) p; int k; } l = {0};
  for (struct loc *_Nullable it = &l; it; it = 0) r++;
  int *_Nullable *_Nonnull deep = &(int *_Nullable){0};
  __auto_type y = (int *_Nullable)v;
  static_assert(sizeof(int *_Nonnull) == 8);
  if (({ int *_Nullable q = 0; q; })) r++;
  size_t num = 3; num * n;
  int *_Nullable z1 = 0, z2 = 0, *_Nonnull z3 = &r;
  extern int *_Nullable ext;
  extern int late(int *__counted_by(c) q, int c);
  goto end; end: ;
  __unsafe if (n) r = 1; else r = 2;
  __unsafe for (int i = 0; i < 3; i++) r += i;
  lab: __unsafe r = 3;
  __unsafe { __unsafe r = 2; }
  (void)deep, (void)x, (void)y, (void)fp, (void)z1, (void)z2, (void)z3;
  return r;
}
#pragma pack(push, 1)
struct pk { char c; int *_Nullable p; };
#pragma pack(pop)
union u { int *_Nullable a; struct { char *__counted_by(n) s; unsigned n : 5, m : 3; }; };
struct self { struct self *_Nullable next; int (*_Nonnull op)(struct self *_Nonnull me, int *__counted_by(n) d, int n); };
