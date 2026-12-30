// Pointers whose bounds nothing checks: atomics, '%ls', terminators in function types.
#include <fcntl.h>
#include <stdarg.h>
#include <stdatomic.h>
#include <stdio.h>
#include <wchar.h>
struct a { _Atomic int n; };
int plain(struct a *s, _Atomic int *one) { return atomic_load(&s->n) + atomic_load(one); }
void atomics(_Atomic int *__counted_by(n) p, int n) {
  _Atomic int x = 0;
  int want = 0;
  atomic_store(p + 2, 1);  // refused
  atomic_store(&p[n], 1);  // refused
  atomic_compare_exchange_strong(&x, &want, 1);
}
int slash(const char *__terminated_by('/') p) { return *p; }
typedef int (*fn)(const char *);
fn convert(void) { return slash; } // refused
void wide(wchar_t *__counted_by(2) w) { printf("%ls", w); } // refused
void literal(void) { printf("%ls", L"ok"); }
int first(va_list ap) { int v; __unsafe { v = va_arg(ap, int); } return v; }
