// 'switch': an edge for each label, fallthrough, and a default anywhere.
int f(int);

int plain(int k) { switch (k) { case 1: return 1; case 2: return 2; } return 0; }
int falls_through(int k) { int n = 0; switch (k) { case 1: n = 1; case 2: n += 2; break; default: n = 9; } return n; }
int default_in_the_middle(int k) { switch (k) { case 1: f(1); break; default: f(0); case 2: f(2); } return 0; }
int shared_labels(int k) { switch (k) { case 1: case 2: case 3: return 1; default: return 0; } }
int ranges(int k) { switch (k) { case 1 ... 5: return 1; } return 0; }
int empty_switch(int k) { switch (k) { } return k; }
int only_default(int k) { switch (k) { default: f(k); } return k; }
int before_first_label(int k) { switch (k) { int x; f(1); case 1: x = k; return x; } return 0; }
// 'break' leaves the switch, 'continue' the loop round it.
int in_a_loop(int n) {
  while (n--) {
    int a = n;
    switch (a) { case 1: { int b = a; if (b) continue; break; } case 2: break; }
    f(a);
  }
  return 0;
}
// The loop's body starts in the middle.
int into_a_loop(int n) { switch (n & 1) { case 0: do { f(n); case 1: n--; } while (n > 0); } return n; }
int all_return(int k) { switch (k) { case 1: return 1; default: return 2; } }
