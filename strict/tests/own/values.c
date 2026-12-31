// Struct values, unnamed literals and blocks that start with a label. A line marked
// 'was accepted' or 'was refused' is where the rules were wrong while ownership
// still walked the tree by itself.
#include <stdlib.h>

struct big { int a[8]; };
struct owner { int count; int *_Owned _Nullable buf; };
void look(const struct big *b);
void take(struct owner *x);

// a struct parameter is a variable of the function: its address may be passed on
int good_param(struct big s) {
    int *p = s.a;
    look(&s); // was refused
    return *p;
}
__int128 good_wide(__int128 a, __int128 b) { return a * b; } // was refused

int *bad_param(struct big s) {
    int *p = s.a;
    return p; // refused
}

// the value of an assignment is a copy that ends with the statement
int bad_copy(struct big s) {
    struct big x;
    int *p = (x = s).a; // refused
    return *p;
}

// a borrow in an owner's place, through a pointer: '*s' and the caller would both free it (was accepted)
void bad_fill(struct owner *s, int *q) {
    free(_Take(s->buf));
    *s = (struct owner){0, q}; // refused
}

void bad_fill_arms(struct owner *s, int *q, int k) {
    free(_Take(s->buf));
    *s = k ? (struct owner){0, q} : (struct owner){1, 0}; // refused
}

// the compiler may build the list aside and copy its bytes over the owner
void whole_fill(struct owner *s, int *_Owned _Nullable q) {
    free(_Take(s->buf));
    *s = (struct owner){0, q}; // refused
}

void good_fill(struct owner *s, int *_Owned _Nullable q) {
    free(_Take(s->buf));
    s->buf = q;
}

// nothing could free what an array with no name owns
void bad_unnamed(void) {
    (void)(struct owner[1]){{0, malloc(4)}};
} // refused

void good_unnamed_arg(void) {
    take((struct owner[1]){{0, malloc(4)}}); // 'take' may free it (was refused)
}

// a variable of a block that starts with a label ends with the block (was accepted)
int bad_label(int n) {
    int k = 0;
    int *q = &k;
    {
    again:;
        int a = n;
        q = &a; // refused
        if (n-- > 0) goto again;
    }
    return *q;
}

int bad_switch(int n) {
    int k = 0;
    int *q = &k;
    switch (n) {
        int a;
        case 1:
            a = 1;
            q = &a; // refused
            break;
        default: break;
    }
    return *q;
}

// two reasons a pointer is gone: the message names one, and neither path may use it
void bad_both_arms(int c) {
    int *_Owned _Nullable p = malloc(4);
    if (c) free(p);
    else free(p);
    free(p); // refused
}
