// A 'case' or a 'goto' may pass a declaration by: the local has no value until the declaration is run.
int f1(int c) { switch (c) { int x; case 0: x = 1; return x; case 1: return x; } return 0; } // refused
int f2(int c) { switch (c) { case 0:; int x = 1; return x; case 1: return x; } return 0; } // refused
int f3(int c) { if (c) goto in; int x = 1; in: return x; } // refused
int f4(int c) { if (c) goto in; int x; in: x = 1; return x; }
int f5(int c) { switch (c) { int x; case 0: x = 1; return x; case 1: x = 2; return x; } return 0; }
int f6(int c) { switch (c) { int x; default: return x; } } // refused
int f7(int c) { int x; switch (c) { case 0: x = 1; break; default: x = 2; } return x; }
int f8(int c) { goto M; int x = 3; L: return x; M: goto L; } // refused
int f9(int c) { for (int i = 0; i < 2; i++) { switch (i) { int x; case 0: x = c; break; case 1: return x; } } return 0; } // refused
int g1(int c) { switch (c) { double x; case 0: x = 1; return x > 0; case 1: return x > 0; } return 0; } // refused
int g2(int c) { switch (c) { int x; case 0: x = 1; case 1: return x; } return 0; } // refused
int g3(int c) { switch (c) { { int x; case 0: x = 1; return x; case 1: return x; } } return 0; } // refused
int h3(int c) { if (c) goto in; int x; x = 1; in: return x; } // refused
int h4(int c) { int r = 0; switch (c) { case 0: { int x; x = 1; r = x; break; } case 1: { int x; x = 2; r = x; break; } } return r; }
int h5(int c) { int x; again: x = c; if (x > 3) { c--; goto again; } return x; }
int h6(int c) { switch (c) { case 0: for (int i = 0; i < 3; i++) c += i; break; default:; int y; y = 1; c = y; } return c; }
int h7(int c) { switch (c) { _Bool b; char d; case 0: b = 1; d = 2; return b + d; case 1: return b; case 2: return d; } return 0; } // refused
