// What the solver does with loops, choices and jumps.
#include <mutex.h>
#include <stdlib.h>

// The result is looked at with every 'return' in view, whichever comes first.
struct arena { int *_Owned _Nullable all; };
struct item { int value; struct item *_Nullable _In_pool next; };
void *_Nullable _In_pool _Zeroed arena_get(struct arena *a, size_t n) __attribute__((malloc, alloc_size(2)));
struct item *_Nullable _In_pool_of(a) good_pool(struct arena *a, struct item *_In_pool_of(a) next, int v) {
    struct item *_Nullable n = arena_get(a, sizeof *n);
    if (!n) return NULL;
    n->value = v;
    n->next = next;
    return n;
}

// The error is at the jump, not where the paths meet.
static struct mutex lock = MUTEX_INIT;
void bad_break(int n) {
    while (n-- > 0) {
        mutex_lock(&lock);
        if (n == 3)
            break; // refused
        mutex_unlock(&lock);
    }
}

// That 'q' may own something is known at the top only after two rounds.
void good_two_rounds(int n) {
    int *_Owned _Nullable p = NULL;
    int *_Owned _Nullable q = NULL;
    while (n-- > 0) {
        free(q);
        q = _Take(p);
        p = malloc(sizeof *p);
    }
    free(p);
    free(q);
}
void bad_two_rounds(int n) {
    int *_Owned _Nullable p = NULL;
    int *_Owned _Nullable q = NULL;
    while (n-- > 0) {
        q = _Take(p); // refused
        p = malloc(sizeof *p);
    }
    free(p);
    free(q);
}

// The paths of a '?:' are checked apart, each with the variable it chose.
void drop(int *_Owned _Nullable *p);
void good_either(int c) {
    int *_Owned _Nullable x = malloc(sizeof *x);
    int *_Owned _Nullable y = malloc(sizeof *y);
    drop(c ? &x : &y);
    free(x);
    free(y);
}
int bad_either(int c) {
    int *_Owned _Nullable x = malloc(sizeof *x);
    int *_Owned _Nullable y = malloc(sizeof *y);
    drop(c ? &x : &y); // refused
    free(x);
    return c;
}
