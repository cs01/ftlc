// A field the rules call nonnull is null in new memory: the program stops instead of reading what lies at its offset.
#include <stdlib.h>
#include <stdio.h>
struct big { char pad[0x400000]; unsigned x[4]; };
struct h { struct big *_Static b; int n; };
int main(int argc, char **argv) {
  struct h *_Owned _Nullable h = calloc(1, sizeof *h);
  if (!h) return 1;
  printf("%x\n", h->b->x[0]);
  free(h);
  return 0;
}
