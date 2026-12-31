// A sum that is too big wraps, so what a test says of it holds for the index too.
#include <stdlib.h>
#include <stdio.h>
struct vec { int len; int *_Owned _Nullable __counted_by(len) data; int tag; };
static void make(struct vec *x) {
    free(_Take(x->data));
    x->data = 0, x->len = 0;
    int *_Owned _Nullable __counted_by(4) d = calloc(4, sizeof(int));
    if (d) x->data = d, x->len = 4;
}
static int next(struct vec *x, int c) {
    c = c + 1;
    if (!x->data) return 0;
    if (0 <= c && c < x->len) x->data[c] = 5;
    return c;
}
int main(int argc, char **argv) {
    struct vec x = {0};
    make(&x);
    int r = next(&x, 2147483646 + argc);
    printf("%d %d\n", r, next(&x, argc));
    free(_Take(x.data));
    return 0;
}
