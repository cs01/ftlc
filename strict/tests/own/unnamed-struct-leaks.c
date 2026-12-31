// A compound literal is a struct with no name. It ends with its owning fields
// empty, as a named struct on the stack does.
#include <stdlib.h>

struct owner {
  int tag;
  int *_Owned _Nullable p;
};
struct outer {
  int k;
  struct owner in;
};
static int tag_of(const struct owner *a) { return a->tag; }
static void owner_free(struct owner *_Empties a) { free(_Take(a->p)); }

int dropped(void) {
  (void)(struct owner){0, malloc(4)};
  return 0; // refused
}
int lent(int *_Owned p) {
  return tag_of(&(struct owner){1, p}); // refused
}
int member(int *_Owned p) {
  return ((struct owner){1, p}).tag; // refused
}
int nested(int *_Owned p) {
  return ((struct outer){1, {1, p}}).k; // refused
}
int again(void) {
  int r = 0;
  for (int i = 0; i < 3; i++)
    r += tag_of(&(struct owner){i, malloc(4)}); // refused
  return r;
}

// OK: a name for the literal's value, which is then emptied.
int named(int *_Owned p) {
  struct owner a = (struct owner){1, p};
  owner_free(&a);
  return 0;
}
// OK: emptied by the call.
void emptied(int *_Owned p) { owner_free(&(struct owner){1, p}); }
// OK: holds nothing.
int null_field(void) { return tag_of(&(struct owner){1, NULL}); }
