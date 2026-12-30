// Where scopes start: the variables of braces that a jump enters start with the scope around them.
int f(int);

int in_a_loop(int n) { while (n--) { int a = n; f(a); } return 0; }
int only_uninitialized(void) { { int a; int b; } return 0; }
int before_any_case(int n) { switch (n) { int a; case 1: a = 1; return a; } return 0; }
int after_a_case(int n) { switch (n) { case 1: f(n); int a = 1; break; default: a = 2; return f(a); } return 0; }
int braces_in_a_case(int n) { switch (n) { case 1: { int a = 1; f(a); } } return 0; }
int braces_with_a_label(int n) { { again:; int a = f(n); if (a) goto again; } return 0; }
int jumps_past_a_start(int n) { if (n) goto in; { int a = 1; in: a = 2; f(a); } return 0; }
int for_scope(int n) { for (int i = 0; i < n; i++) { int a = i; if (a) break; } return 0; }

// A way out through blocks that only jump on keeps the first statement that jumps.
int jumps(int n, int c) {
    while (n-- > 0) {
        if (n == 3) break;
        if (n == 4) continue;
        switch (c) {
            case 1: break;
            case 2: goto out;
            default: n--;
        }
        if (n == 5) { if (c) { break; } }
    }
    for (;;) { if (c) ; else break; }
out:
    return n;
}
void ring(int c) { if (c) { a: goto b; b: goto a; } }
