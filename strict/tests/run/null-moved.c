// A pointer moved away from a field that is still null: see null-field.c.
#include <stdlib.h>
#include <stdio.h>
struct h { unsigned *_Static __counted_by(0x200000) b; };
int main(int argc, char **argv) {
  struct h *_Owned _Nullable h = calloc(1, sizeof *h);
  if (!h) return 1;
  unsigned *q = h->b;
  q += 0x100000;
  printf("%x\n", *q);
  free(h);
  return 0;
}
