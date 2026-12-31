// What realloc adds is set too, whether the block grew where it was or was copied.
#include <stdlib.h>
#include <stdio.h>
int main(void) {
  int *_Owned _Nullable __counted_by(4) o = malloc(4 * sizeof(int));
  if (o) for (int i = 0; i < 4; i++) o[i] = 77;
  free(o);
  int *_Owned _Nullable __counted_by(1) p = calloc(1, sizeof(int));
  int *_Owned _Nullable __counted_by(4) q = realloc(p, 4 * sizeof(int));
  if (!q) { free(p); return 1; }
  printf("%d %d\n", q[0], q[3]);
  free(q);
  return 0;
}
