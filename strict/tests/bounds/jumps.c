// goto and switch.
static const int ro[4] = {1, 2, 3, 4};

int jumps_1(int i) { if (i < 0) goto bad; if (i >= 4) goto bad; return ro[i]; bad: return 0; }
int jumps_2(int i) { if (i < 0) goto next; return 0; next: return ro[i]; } // refused
int jumps_3(int *__counted_by(n) p, int n) { int i = 0; again: if (i < n) { p[i] = 0; i++; goto again; } return 0; }
int jumps_4(int k) { switch (k) { case 0: case 1: case 2: return ro[k]; default: return 0; } }
int jumps_5(int k) { switch (k) { case 0: k = 9; case 1: return ro[k]; default: return 0; } } // refused
int jumps_6(int k) { switch (k & 3) { case 1: return ro[k & 3]; } return ro[k & 3]; }
int jumps_7(unsigned k) { return ro[k % 4]; }
int jumps_8(int k) { return ro[k % 4]; } // refused
int jumps_9(unsigned char c) { static const int t[256] = {0}; return t[c]; }
int jumps_10(char c) { static const int t[256] = {0}; return t[(unsigned char)c]; }
int jumps_11(unsigned k) { return ro[k >> 29]; } // refused
