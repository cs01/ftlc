// An index from a field that is still null: see null-field.c.
#include <stdlib.h>
#include <stdio.h>
struct h { unsigned *_Static __counted_by(0x200000) b; int n; };
int main(int argc, char **argv) {
  struct h *_Owned _Nullable h = calloc(1, sizeof *h);
  if (!h) return 1;
  unsigned i = (unsigned)argc + 0xfffff;
  if (i < 0x200000) printf("%x\n", h->b[i]);
  free(h);
  return 0;
}
