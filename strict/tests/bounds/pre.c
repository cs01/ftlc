// _Pre: proven at each call, known inside the function.
typedef __SIZE_TYPE__ size_t;
int ext(void);
int need(int i) _Pre(0 <= i && i < 4);
int needn(int i, int n) _Pre(i < n);
size_t need_off(size_t off, size_t n) _Pre(off + 4 <= n);

int pre_1(int i) { return need(i); } // refused
int pre_2(int i) { return i >= 0 && i < 4 ? need(i) : 0; }
int pre_3(int i) { if (i < 0) return 0; return need(i); } // refused
int pre_4(void) { return need(3) + need(0); }
int pre_5(void) { return need(4); } // refused
int pre_6(int i, int n) { return i < n ? needn(i, n) : 0; }
int pre_7(int i, int n) { return i <= n ? needn(i, n) : 0; } // refused
int pre_8(int i, int n) { return i < n ? needn(i, n + 1) : 0; } // refused
int pre_9(int i, int n) { return i < n && n < 100 ? needn(i, n + 1) : 0; }
int pre_10(int i) _Pre(0 <= i && i < 3) { return need(i + 1); }
int pre_11(int i) _Pre(0 <= i && i < 4) { return need(i + 1); } // refused
int pre_12(int i) _Pre(0 <= i && i < 4) { i++; return need(i - 1); }
int pre_13(int i) _Pre(0 <= i && i < 4) { i = ext(); return need(i); } // refused
size_t pre_14(size_t off, size_t n) { return n >= 4 && off <= n - 4 ? need_off(off, n) : 0; }
size_t pre_15(size_t off, size_t n) { return off + 4 <= n ? need_off(off, n) : 0; } // refused
int pre_16(int i) { while (i > 3) i -= 1; return i >= 0 ? need(i) : 0; }
int pre_17(unsigned i) { return need(i % 4); }
int pre_18(int i) { int j = i & 3; return need(j); }
int pre_19(int i) { return need(i < 0 ? 0 : i > 3 ? 3 : i); }
int pre_20(int i) { return need(i < 0 ? 0 : i > 4 ? 3 : i); } // refused
int pre_21(int i) { return !(i < 0 || i > 3) ? need(i) : 0; }
int pre_22(int i) { int ok = i >= 0 && i < 4; return ok ? need(i) : 0; } // refused
int pre_23(int i) { if (i >= 0 && i < 4) { i = i + 0; return need(i); } return 0; }
