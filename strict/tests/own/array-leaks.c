// A local array that was given memory to own has something taken out of it
// before it ends. Its elements are not told apart: a loop that frees each one
// is accepted, and so is one that frees only some.
#include <stdlib.h>

struct owner {
  int tag;
  int *_Owned _Nullable p;
};
struct outer {
  int k;
  struct owner in[2];
};
static int count(const struct owner *__counted_by(n) a, int n) { return n; }
static void owner_free(struct owner *_Empties a) { free(_Take(a->p)); }
static void free_all(struct owner *__counted_by(n) a, int n) {
  for (int i = 0; i < n; i++)
    owner_free(&a[i]);
}

int braces(int *_Owned p) {
  struct owner a[1] = {{1, p}};
  return a[0].tag; // refused
}
int pointers(int *_Owned p) {
  int *_Owned _Nullable a[2] = {0};
  a[1] = p;
  return a[0] == NULL; // refused
}
int unnamed(int *_Owned p) {
  return count((struct owner[]){{1, p}}, 1); // refused
}
int in_struct(int *_Owned p) {
  struct outer x = {0};
  x.in[0].p = p;
  return x.k; // refused
}
int one_path(int *_Owned p, int c) {
  struct owner a[1] = {{1, p}};
  if (c)
    return 1; // refused
  owner_free(&a[0]);
  return 0;
}
int refilled(int *_Owned p, int *_Owned q) {
  struct owner a[1] = {{1, p}};
  owner_free(&a[0]);
  a[0].p = q;
  return a[0].tag; // refused
}
int each_time(void) {
  int r = 0;
  for (int i = 0; i < 3; i++) {
    struct owner a[1] = {{i, malloc(4)}}; // refused
    r += a[0].tag;
  }
  return r;
}

// The second allocation failed, and the first block is lost.
int second_failed(void) {
  int *_Owned _Nullable a[2] = {0};
  a[0] = malloc(4);
  a[1] = malloc(4);
  if (!a[1])
    return 1; // refused
  free(_Take(a[0]));
  free(_Take(a[1]));
  return 0;
}

// OK: the allocation failed, so the array is empty.
int failed(void) {
  int *_Owned _Nullable a[2] = {0};
  a[0] = malloc(4);
  if (!a[0])
    return 1;
  free(_Take(a[0]));
  return 0;
}
int failed_field(void) {
  struct owner a[2] = {0};
  a[1].p = malloc(4);
  struct owner *q = &a[1];
  if (!q->p)
    return 1;
  owner_free(q);
  return 0;
}
// OK: a loop frees the elements.
int filled_and_freed(int c) {
  int *_Owned _Nullable a[4] = {0};
  int r = 0;
  a[0] = malloc(4);
  if (!a[0]) {
    r = 1;
    goto out;
  }
  a[1] = malloc(4);
out:
  for (int i = 0; i < 4; i++)
    free(_Take(a[i]));
  return r;
}
// OK: a function that may change the array is given it.
void by_helper(int *_Owned p) {
  struct owner a[2] = {{1, p}, {2, NULL}};
  free_all(a, 2);
}
// OK: through a pointer into the array.
void by_pointer(int *_Owned p) {
  struct owner a[1] = {{1, p}};
  struct owner *q = &a[0];
  free(_Take(q->p));
}
// OK: moved out.
int *_Owned _Nullable moved(int *_Owned p) {
  int *_Owned _Nullable a[1] = {p};
  return _Take(a[0]);
}
// OK: never holds anything.
int empty(void) {
  struct owner a[2] = {{1, NULL}, {2, NULL}};
  return count(a, 2);
}
