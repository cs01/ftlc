// The other side of strict/gen-c.ts's prelude, itself held to --strict: every function a generated program calls, each of
// which may change all that a program can reach, as a real one could. So a test that a call undoes is undone here.
#include <limits.h>
void rs_note(int v); // strict/run-sound/runner.c: mixes v into what this program printed, and ends one that runs too long

static _Thread_local unsigned rs_seed = 1;
static int rs_any(int n) {
    rs_seed = rs_seed * 1103515245u + 12345u;
    return n > 0 ? (int)((rs_seed >> 16) % (unsigned)n) : 0;
}
static int rs_int(void) {
    static const int edge[8] = {-1, INT_MAX, INT_MIN, 255, 256, -8, 1 << 30, 16};
    return rs_any(5) ? rs_any(10) : edge[rs_any(8) & 7];
}

static _Thread_local struct arr rs_arr;
static _Thread_local struct bits rs_bits;
static _Thread_local int rs_cell[4];
static const char rs_view[5] = {'v', 'i', 'e', 'w', 's'};

// What holds pointers can only belong to a caller, so each program gets its own.
static void rs_vec_new(struct vec *x) {
    free(_Take(x->data));
    x->data = 0, x->len = 0;
    if (rs_any(3)) {
        int *_Owned _Nullable __counted_by(4) d = calloc(4, sizeof(int));
        if (d) x->data = d, x->len = 4;
    } else {
        int *_Owned _Nullable __counted_by(1) d = calloc(1, sizeof(int));
        if (d) x->data = d, x->len = 1;
    }
}

static void rs_churn(void) {
    for (int k = rs_any(4); k > 0; k--) {
        switch (rs_any(4)) {
        case 0: rs_arr.n = rs_int(); break;
        case 1: rs_arr.u = (unsigned)rs_int(); rs_arr.in.x = rs_int(); break;
        case 2: rs_bits.lo = (unsigned)rs_any(8); rs_bits.hi = rs_any(16) - 8; rs_bits.whole = rs_int(); break;
        default: { int at = rs_any(4); rs_cell[at & 3] = rs_int(); break; }
        }
    }
}
static void rs_reset(unsigned seed) {
    rs_seed = seed * 7919u + 17u;
    for (int i = 0; i < 12; i++) rs_churn();
}
static void rs_node_new(struct node *t) {
    t->v = rs_int(), t->n = rs_int();
    struct node *_Owned _Nullable n = _Take(t->next);
    if (n) eat_node(n);
    free(_Take(t->name));
    t->next = make_node();
    t->name = make(rs_any(3));
}

void bump(void) { hits++; }
void use(int v) { rs_note(v); rs_churn(); }
void touch(void) { rs_note(1); rs_churn(); }
void fill(int *__counted_by(n) p, int n) { for (int i = 0; i < n; i++) p[i] = rs_int(); rs_churn(); }
void show(const char *__null_terminated s) { rs_note((int)strlen(s)); rs_churn(); }
void set(int *p) { rs_note(*p); *p = rs_int(); rs_churn(); }
void maybe(int *_Nullable p) { if (p) rs_note(*p); rs_churn(); }
void eat(char *_Owned p) { rs_note(*p); free(p); rs_churn(); }
void eat_node(struct node *_Owned p) {
    rs_note(p->v);
    struct node *_Owned _Nullable n = _Take(p->next);
    if (n) eat_node(n);
    free(_Take(p->name));
    free(p);
}
char *_Owned _Nullable make(int n) {
    if (n <= 0) return 0;
    char *_Owned _Nullable p = malloc(1);
    if (p) *p = (char)n;
    return p;
}
struct node *_Owned _Nullable make_node(void) {
    struct node *_Owned _Nullable t = calloc(1, sizeof(struct node));
    if (!t) return 0;
    t->v = rs_int(), t->n = rs_int();
    if (rs_any(3) == 0) t->next = make_node();
    if (rs_any(2)) t->name = make(2);
    return t;
}
void make_into(char *_Owned _Nullable *p) { free(_Take(*p)); *p = make(rs_any(3)); rs_churn(); }
int less(int a, int b) { return b - a; }
__unsafe int trust(int *_Nullable p) { return p != 0; }
