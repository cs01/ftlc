// Borrows, locks and callbacks in shapes Safe C's own tests leave out.
#include <mutex.h>
#include <stdlib.h>
#include <string.h>


static struct mutex lock = MUTEX_INIT;
static int total _Guarded_by(&lock);

struct plain { int v; };

// a borrow of a field, used after its owner went away in one branch only
int bad_branch(struct plain *_Owned n, int c) {
    int *v = &n->v;
    if (c) {
        free(n);
        return *v; // refused
    }
    free(n);
    return 0;
}

int bad_after(int c) {
    char *_Owned __null_terminated _Nullable s = strdup("abc");
    if (!s) return 0;
    const char *__null_terminated _Nullable at = s;
    free(s);
    return at != NULL; // refused
}

// a local's address that leaves through one arm of '?:'
int *bad_pick(int *p, int c) {
    int x = 3;
    return c ? p : &x; // refused
}

int *good_pick(int *p, int c) { return c ? p : &p[0]; }

// the loop leaves a pointer to a variable of its last round
int bad_round(int n) {
    int first = 0, *p = &first;
    for (int i = 0; i < n; ++i) {
        int x = i;
        p = &x; // refused
    }
    return *p;
}

int good_lock(int n) {
    mutex_lock(&lock);
    total += n;
    int t = total;
    mutex_unlock(&lock);
    return t;
}

int bad_one_path(int n) {
    mutex_lock(&lock);
    if (n > 3) mutex_unlock(&lock); // refused
    return n;
}

int bad_late_read(void) {
    mutex_lock(&lock);
    mutex_unlock(&lock);
    return total; // refused
}

int bad_loop_lock(int n) {
    while (n-- > 0) mutex_lock(&lock); // refused
    return n;
}
