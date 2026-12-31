// New memory is null: a pointer read before it is set is not what an earlier block left there.
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
struct s { long tag; int *_Static _Nullable at; };
int main(void) {
  long *_Owned _Nullable __counted_by(2) q = malloc(2 * sizeof(long));
  if (q) q[0] = 1, q[1] = 0x4141414141;
  free(q);
  struct s *_Owned _Nullable p = malloc(sizeof *p);
  if (p) { if (p->at) printf("%d\n", *p->at); else puts("null"); }
  free(p);
  return 0;
}
