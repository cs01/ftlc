// The allocator that --strict gives a program (src/rt/runtime/malloc.c), for the builds made with GCC: new memory is zero,
// and a size of 0 doesn't free. Linked with --wrap, so the C library's own calls stay as they are.
#include <malloc.h>
#include <stdlib.h>
#include <string.h>
void *__real_realloc(void *p, size_t n);
void *__wrap_malloc(size_t n) { return calloc(1, n); }
void *__wrap_realloc(void *p, size_t n) {
    if (!p) return calloc(1, n);
    size_t had = malloc_usable_size(p);
    if (!n) n = 1;
    char *q = __real_realloc(p, n);
    if (q && n > had) memset(q + had, 0, n - had);
    return q;
}
