// What the null rules know only after a loop was gone round often enough, and what a call stores.
int *_Nullable __single next(void);
void set(int *_Nullable __single *_Nonnull __single out, int *_Nonnull __single p);

// Null needs three rounds to get from a to d.
int chain(int n, int *_Nonnull __single p) {
  int *__single a = p, *__single b = p, *__single c = p, *__single d = p;
  int s = 0;
  while (n--) {
    s += *d; // refused
    d = c;
    c = b;
    b = a;
    a = next();
  }
  return s;
}

// Each round has a new variable: what the last round proved is gone.
int again(int n, int *_Nonnull __single p) {
  int s = 0;
  for (int i = 0; i < n; i++) {
    int *__single q;
    if (i) s += *q; // refused
    q = p;
    s += *q;
  }
  return s;
}

// The argument was not null, and the call may still have stored null in it.
int stored_by_the_call(int *_Nullable __single q) {
  int *__single p = q;
  if (!p) return 0;
  set(&p, p);
  return *p; // refused
}
