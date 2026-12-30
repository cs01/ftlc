struct mutex { int v; };
void lock(struct mutex *);
void unlock(struct mutex *);
extern struct mutex a, b;

int balanced(int n) { lock(&a); int r = n; unlock(&a); return r; }
int early(int n) {
    lock(&a); // refused
    if (n) return 1;
    unlock(&a);
    return 0;
}
void loops(int n) {
    while (n--) {
        lock(&b); // refused
        if (n == 3) continue;
        unlock(&b);
    }
}
void loops_well(int n) {
    for (; n; n--) {
        lock(&b);
        if (n == 3) { unlock(&b); break; }
        unlock(&b);
    }
}
void twice(void) { lock(&a); lock(&a); unlock(&a); } // refused
void ends(void) { lock(&a); __builtin_trap(); }
