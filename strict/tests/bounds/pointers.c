// Local pointers that move through a buffer, and strings.
typedef __SIZE_TYPE__ size_t;
static const int ro[4] = {1, 2, 3, 4};

void pointers_1(int *p) { p[0] = 1; *p = 2; }
void pointers_2(int *p, int i) { p[i] = 1; } // refused
void pointers_3(int *p) { int *q = p + 1; (void)q; } // refused
void pointers_4(int *p) { int *q = p; q[0] = 1; }
void pointers_5(int *p) { int *q = p; q[1] = 1; } // refused
void pointers_6(int *p) { int *q = p; q++; (void)q; } // refused
int pointers_7(const char *s) { return s[1]; } // refused
int pointers_8(const char *s) { return s[0]; }
int pointers_9(const char *s, int i) { return s[i]; } // refused
const char *pointers_10(const char *s) { return s + 2; } // refused
const char *pointers_11(const char *s) { s += 1; return s; } // refused
const char *pointers_12(const char *s) { s--; return s; } // refused
const char *pointers_13(const char *s) { if (*s) s++; return s; }
int pointers_14(const unsigned char *s) { return s[1]; } // refused
int pointers_15(char *s) { return s[1]; } // refused
char *__null_terminated pointers_16(char *__null_terminated s) { *s = 'a'; return s; } // refused
char *__null_terminated pointers_17(char *__null_terminated s) { if (*s) *s = 0; return s; } // refused
int pointers_18(const char *s, int i) { const char *q = __null_terminated_to_indexable(s); return q[i]; } // refused
void pointers_19(const char *__counted_by(n) p, size_t n) { const char *s = p; (void)s; }
const char *pointers_20(const char *__counted_by(n) p, size_t n) { return p; } // refused
const char *pointers_21(void) { return "abc"; }
int pointers_22(void) { const char *s = "abc"; return s[1]; }
int pointers_23(int i) { const char *s = "abc"; return s[i]; } // refused
int pointers_24(void) { char s[4] = "abc"; return s[1]; }
int pointers_25(int i) { static const int t[4] = {1,2,3,4}; return i >= 0 && i < 4 ? t[i] : 0; }
int pointers_26(int *__counted_by(n) p, int n) { int s = 0; for (int *q = p; q < p + n; q++) s += *q; return s; } // refused
int pointers_27(int *__counted_by(n) p, int n) { int s = 0; int *q = p; while (n > 0) { s += *q; q++; n--; } return s; } // refused
int pointers_28(int *__ended_by(e) p, int *e) { int s = 0; while (p < e) { s += *p; p++; } return s; } // refused
int pointers_29(int *__ended_by(e) p, int *e) { return p < e ? p[0] : 0; } // refused
int pointers_30(unsigned char *__sized_by(n) p, size_t n) { return n > 3 ? p[3] : 0; }
int *pointers_31(int *__counted_by(n) p, int n) { return p; } // refused
int *pointers_32(int *__counted_by(n) p, int n) { if (n < 1) return p; return p; } // refused
int *__counted_by(n) pointers_33(int *__counted_by(n) p, int n) { return p; }
int *__counted_by(n) pointers_34(int *__counted_by(m) p, int m, int n) { return p; } // refused
int *__counted_by(n) pointers_35(int *__counted_by(m) p, int m, int n) { if (n < 0 || n > m) return p; return p; } // refused
int pointers_36(int a[4]) { return a[3]; }
int pointers_37(int a[4]) { return a[4]; } // refused
int pointers_38(int n, int a[n]) { return n > 2 ? a[2] : 0; }
int pointers_39(const char *__counted_by(n) p, size_t n) { const char *e = p + n; return e - p; }
int pointers_40(const char *__counted_by(n) p, size_t n) { const char *q = p; size_t left = n; while (left) { if (*q == 'x') return 1; q++; left--; } return 0; } // refused
int pointers_41(const char *__counted_by(n) p, size_t n) { const char *q = p; if (n > 2) q += 2; return n > 2 ? *q : 0; }
int pointers_42(const char *__counted_by(n) p, size_t n) { const char *q = p; if (n > 2) { q += 2; return q[-2]; } return 0; }
int pointers_43(const char *__counted_by(n) p, size_t n) { const char *q = p; if (n > 2) { q += 2; return q[-3]; } return 0; } // refused
int pointers_44(const char *__counted_by(n) p, size_t n) { const char *q = p + 1; return n > 1 ? q[0] : 0; }
int pointers_45(const char *__counted_by(n) p, size_t n, const char *__counted_by(m) r, size_t m, int c) { const char *q = c ? p : r; return n > 1 && m > 1 ? q[1] : 0; } // refused
int pointers_46(const char *__counted_by(n) p, size_t n, const char *__counted_by(m) r, size_t m, int c) { const char *q = c ? p : r; return n > 1 ? q[1] : 0; } // refused
int pointers_47(int *_Nullable __counted_by_or_null(n) p, int n) { if (!p) return 0; return n > 0 ? p[0] : 0; }
int pointers_48(int *_Nullable __counted_by_or_null(n) p, int n) { return n > 0 && p ? p[n - 1] : 0; }
int pointers_49(char *__counted_by(4) b) { return b[0] | b[1] | b[2] | b[3]; }
int pointers_50(char *__counted_by(4) b) { return b[0] | b[4]; } // refused
int pointers_51(char (*b)[4]) { return (*b)[3]; }
int pointers_52(char (*b)[4]) { return (*b)[4]; } // refused
int pointers_53(char (*b)[4]) { return b[1][0]; } // refused
int pointers_54(char (*__counted_by(2) b)[4]) { return b[1][3]; }
int pointers_55(int i) { int k = i > 3 ? 3 : i; if (k < 0) k = 0; return ro[k]; }
int pointers_56(int i) { return (i >= 0 && i < 4) || i == 9 ? ro[i] : 0; } // refused
int pointers_57(int i) { if (!(i >= 0)) return 0; if (!(i < 4)) return 0; return ro[i]; }
int pointers_58(int i) { return i < 0 || i >= 4 ? 0 : ro[i]; }
int pointers_59(int i) { return i < 0 || ro[i] ? 0 : 1; } // refused
int pointers_60(int i) { return (i < 0 || i >= 4) || ro[i] ? 0 : 1; }
