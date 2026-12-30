// Loops: what holds on every round.
typedef __SIZE_TYPE__ size_t;
static const int ro[4] = {1, 2, 3, 4};

int loops_1(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i < n; i++) s += p[i]; return s; }
int loops_2(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i <= n; i++) s += p[i]; return s; } // refused
int loops_3(int *__counted_by(n) p, int n) { int s = 0; for (int i = n - 1; i >= 0; i--) s += p[i]; return s; }
int loops_4(int *__counted_by(n) p, int n) { int s = 0; int i = 0; while (i < n) { s += p[i]; i++; } return s; }
int loops_5(int *__counted_by(n) p, int n) { int s = 0; int i = 0; while (i < n) { i++; s += p[i]; } return s; } // refused
int loops_6(int *__counted_by(n) p, int n) { int s = 0; int i = 0; while (i < n) { i++; s += p[i - 1]; } return s; }
int loops_7(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i < n; i += 2) s += p[i]; return s; } // refused
int loops_8(int *__counted_by(n) p, size_t n) { int s = 0; for (size_t i = 0; i + 1 < n; i += 2) s += p[i] + p[i + 1]; return s; } // refused
int loops_9(int *__counted_by(n) p, size_t n) { int s = 0; for (size_t i = n; i > 0; i--) s += p[i - 1]; return s; }
int loops_10(int *__counted_by(n) p, size_t n) { int s = 0; for (size_t i = n; i-- > 0;) s += p[i]; return s; } // refused
int loops_11(int *__counted_by(n) p, size_t n) { size_t lo = 0, hi = n; while (lo < hi) { size_t mid = lo + (hi - lo) / 2; if (p[mid] < 5) lo = mid + 1; else hi = mid; } return (int)lo; } // refused
int loops_12(int *__counted_by(n) p, size_t n) { size_t lo = 0, hi = n; while (lo < hi) { size_t mid = (lo + hi) / 2; if (p[mid] < 5) lo = mid + 1; else hi = mid; } return (int)lo; } // refused
int loops_13(int *__counted_by(n) p, int n) { int s = 0; int i = 0; do { s += p[i]; i++; } while (i < n); return s; } // refused
int loops_14(int *__counted_by(n) p, int n) { for (int i = 0; i < n; i++) if (p[i] == 3) return p[i]; else if (i == 5) break; return 0; }
int loops_15(int *__counted_by(n) p, int n) { int i; for (i = 0; i < n; i++) if (p[i] == 3) break; return i < n ? p[i] : 0; }
int loops_16(int *__counted_by(n) p, int n) { int i; for (i = 0; i < n; i++) if (p[i] == 3) break; return p[i]; } // refused
void loops_17(int *__counted_by(n) p, size_t n) { size_t w = 0; for (size_t r = 0; r < n; r++) if (p[r]) p[w++] = p[r]; }
void loops_18(int *__counted_by(n) p, size_t n) { size_t w = 0; for (size_t r = 0; r < n; r++) { if (p[r]) w++; p[w] = p[r]; } } // refused
void loops_19(int *__counted_by(n) a, int n) { for (int i = 1; i < n; i++) { int v = a[i], j = i; while (j > 0 && a[j - 1] > v) { a[j] = a[j - 1]; j--; } a[j] = v; } } // refused
void loops_20(int *__counted_by(n) d, const int *__counted_by(m) s, int n, int m) { int k = n < m ? n : m; for (int i = 0; i < k; i++) d[i] = s[i]; }
void loops_21(int *__counted_by(n) d, const int *__counted_by(m) s, int n, int m) { for (int i = 0; i < n && i < m; i++) d[i] = s[i]; }
void loops_22(int *__counted_by(n) d, const int *__counted_by(m) s, int n, int m) { for (int i = 0; i < n || i < m; i++) d[i] = s[i]; } // refused
int loops_23(void) { int a[10]; for (int i = 0; i < 10; i++) a[i] = i; return a[9]; }
int loops_24(void) { int a[10]; for (int i = 0; i <= 10; i++) a[i] = i; return a[9]; } // refused
int loops_25(void) { int a[4][5] = {0}; int s = 0; for (int i = 0; i < 4; i++) for (int j = 0; j < 5; j++) s += a[i][j]; return s; }
int loops_26(void) { int a[4][5] = {0}; int s = 0; for (int i = 0; i < 4; i++) for (int j = 0; j < 5; j++) s += a[j][i]; return s; } // refused
int loops_27(int i) { for (;;) { if (i < 0) break; if (i < 4) return ro[i]; i -= 4; } return 0; }
int loops_28(int i) { while (1) { if (i >= 4) { i--; continue; } break; } return i >= 0 ? ro[i] : 0; }
int loops_29(int n) { int k = 0; for (int i = 0; i < n; i++) { if (k == 3) k = 0; else k++; } return ro[k]; } // refused
int loops_30(int n) { int k = 0; for (int i = 0; i < n; i++) k++; return ro[k]; } // refused
int loops_31(int n) { int k = 0; for (int i = 0; i < n; i++) { if (k < 3) k++; } return ro[k]; } // refused
int loops_32(int n) { int k = 3; while (n-- > 0 && k > 0) k--; return ro[k]; } // refused
int loops_33(int n) { int k = 3; while (n-- > 0) k--; return ro[k]; } // refused
int loops_34(void) { int s = 0; for (int i = 3; i; i--) s += ro[i]; return s; } // refused
int loops_35(void) { int s = 0; for (int i = 0; i != 4; i++) s += ro[i]; return s; } // refused
int loops_36(void) { int s = 0; for (int i = 0; i != 4; i += 3) s += ro[i]; return s; } // refused
int loops_37(int n) { int s = 0; for (int i = 0, j = 3; i < j; i++, j--) s += ro[i] - ro[j]; return s + n; }
int loops_38(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) s += p[i] * p[j]; return s; }
int loops_39(int *__counted_by(n) p, int n) { int s = 0; for (int i = 0; i < n; i++) for (int j = i; j <= n; j++) s += p[j]; return s; } // refused
int loops_40(int *__counted_by(n) p, int n) { int i = 0; while (i < n && p[i]) i++; return i; }
int loops_41(int *__counted_by(n) p, int n) { int i = 0; while (p[i] && i < n) i++; return i; } // refused
int loops_42(int *__counted_by(n) p, int n) { int lo = 0, hi = n - 1; while (lo <= hi) { int m = lo + (hi - lo) / 2; if (p[m] == 1) return m; if (p[m] < 1) lo = m + 1; else hi = m - 1; } return -1; } // refused
int loops_43(int *__counted_by(n) p, int n) { int a = 0, b = n - 1; while (a < b) { int t = p[a]; p[a] = p[b]; p[b] = t; a++; b--; } return 0; }
int loops_44(int *__counted_by(n) p, int n) { int *e = p + n; int s = 0; for (int *q = p; q != e; q++) s += *q; return s; } // refused
int loops_45(int *__counted_by(w * h) p, int w, int h) { return w > 0 && h > 0 ? p[0] : 0; } // refused
int loops_46(int *__counted_by(w * h) p, int w, int h, int x, int y) { return x >= 0 && x < w && y >= 0 && y < h ? p[y * w + x] : 0; } // refused
