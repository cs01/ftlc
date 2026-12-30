// Edges of the ownership flow analysis that Safe C's own tests leave out. The
// pass reports one error for each function, so each case has its own.
#include <stdlib.h>
#include <string.h>

struct node { int v; struct node *_Owned _Nullable next; };

// goto out of nested loops, with one owner alive at the label
int good_goto(int n) {
    int *_Owned _Nullable p = malloc(sizeof *p);
    if (!p) return 0;
    for (int i = 0; i < n; ++i)
        for (int j = 0; j < n; ++j)
            if (i * j > 7) goto out;
out:
    free(p);
    return n;
}

int bad_goto(int n) {
    int *_Owned _Nullable p = malloc(sizeof *p);
    if (!p) return 0;
    if (n > 3) goto done;
    free(p);
done:
    return n; // refused
}

// freed in one arm of a switch that falls through into another free
void bad_fallthrough(int n) {
    int *_Owned _Nullable p = malloc(sizeof *p);
    switch (n) {
        case 1: free(p); __attribute__((fallthrough));
        default: free(p); // refused
    }
}

void good_switch(int n) {
    int *_Owned _Nullable p = malloc(sizeof *p);
    switch (n) {
        case 1: free(p); break;
        default: free(p);
    }
}

// the second time round the loop the pointer is gone
void bad_loop(int n) {
    int *_Owned _Nullable p = malloc(sizeof *p);
    do free(p); // refused
    while (--n > 0);
}

// a new owner on every round, freed at the top of the next one
void good_loop(int n) {
    int *_Owned _Nullable p = NULL;
    while (n-- > 0) {
        free(p);
        p = malloc(sizeof *p);
    }
    free(p);
}

// noreturn ends a path, so nothing leaks there
void good_abort(int n) {
    int *_Owned _Nullable p = malloc(sizeof *p);
    if (n < 0) abort();
    free(p);
}
