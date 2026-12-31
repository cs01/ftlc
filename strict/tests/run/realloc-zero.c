// A size of 0 does not free: null leaves the old block with its owner, who frees it.
#include <stdlib.h>
#include <stdio.h>
static size_t zero(void) { return 0; }
int main(void) {
  char *_Owned _Nullable p = malloc(200);
  char *_Owned _Nullable q = realloc(p, zero());
  if (!q) { puts("failed"); free(p); return 1; }
  free(q); puts("ok");
  return 0;
}
