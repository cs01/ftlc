// Members of a union share an offset and not a type: a pointer after a number, and one set to null by '{0}'.
struct node { int k; union _Tagged_by(k) { int v _When(0); int *_Nullable b _When(1); }; }; // refused
void use(int);

int f0(void) { struct node e = {0}; if (e.k == 0) use(e.v); return 0; }
int f1(int *p) { struct node e = {0}; e.k = 0; e.v = 1; e.k = 1; e.b = p; if (e.b) use(e.b[1]); return 0; } // refused
int f2(int i) { struct { int k; union { int n; unsigned u; }; int a[4]; } e = {0}; e.n = i; if (e.u < 4) use(e.a[e.n]); return 0; } // refused
int f3(int i) { struct { int k; union { int n; unsigned u; }; int a[4]; } e = {0}; e.n = 1; e.u = i; use(e.a[e.n]); return 0; } // refused
