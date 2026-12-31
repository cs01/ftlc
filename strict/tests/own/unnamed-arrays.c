// The elements of a braced list with no name are written one by one, as those of a variable are.
#include <stdlib.h>
#include <string.h>
struct attr { int tag; const void *_Unchecked _Nullable buffer; };
struct owner { int tag; int *_Owned _Nullable p; };
int attrs(const struct attr *__counted_by(n) a, int n);
int owners(const struct owner *__counted_by(n) a, int n);

int mixed(int e, int *p) { return attrs((struct attr[]){{1, NULL}, {2, "text"}, {e, p}}, 3); }
int constants(void) { return owners((struct owner[2]){{1, NULL}, {2, NULL}}, 2); }
int named(int *p) {
    const struct attr a[] = {{1, NULL}, {2, p}};
    return attrs(a, 2);
}
int leaks(int *_Owned p) { return owners((struct owner[]){{1, p}}, 1); } // refused
int freed(int *_Owned p) {
    free(p);
    return attrs((struct attr[]){{1, NULL}, {2, p}}, 2); // refused
}
