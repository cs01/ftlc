// Proofs through integer arithmetic, conversions and wrapping.
typedef __SIZE_TYPE__ size_t;
enum color { RED, GREEN, BLUE };
static const int ro[4] = {1, 2, 3, 4};
static const int big[256] = {0};

int arithmetic_1(int i, int j) { if (i >= 0 && j >= 0 && i + j < 4) return ro[i]; return 0; } // refused
int arithmetic_2(unsigned i, unsigned j) { if (i + j < 4) return ro[i]; return 0; } // refused
int arithmetic_3(unsigned i) { if (i - 1 < 4) return ro[i - 1]; return 0; } // refused
int arithmetic_4(unsigned i) { if (i - 1 < 3) return ro[i]; return 0; } // refused
int arithmetic_5(unsigned i) { if (i + 1 < 5) return ro[i]; return 0; } // refused
int arithmetic_6(int i) { if (i + 1 < 5 && i >= 0) return ro[i]; return 0; } // refused
int arithmetic_7(long i) { int j = (int)i; if (i >= 0 && i < 4) return ro[j]; return 0; } // refused
int arithmetic_8(long i) { int j = (int)i; if (j >= 0 && j < 4) return ro[i]; return 0; } // refused
int arithmetic_9(int i) { unsigned char c = (unsigned char)i; return i < 4 ? big[c] : 0; }
int arithmetic_10(int i) { if ((unsigned)i < 4) return ro[i]; return 0; } // refused
int arithmetic_11(int i) { if ((unsigned)i <= 4) return ro[i]; return 0; } // refused
int arithmetic_12(int i) { if ((size_t)i < 4) return ro[i]; return 0; } // refused
int arithmetic_13(size_t n, int *__counted_by(n) p, int i) { return i < n ? p[i] : 0; } // refused
int arithmetic_14(size_t n, int *__counted_by(n) p, int i) { return i >= 0 && (size_t)i < n ? p[i] : 0; }
int arithmetic_15(int i) { return ro[i * 0]; }
int arithmetic_16(int i) { return i >= 0 && i < 2 ? ro[i * 2] : 0; }
int arithmetic_17(int i) { return i >= 0 && i < 2 ? ro[i * 2 + 1] : 0; }
int arithmetic_18(int i) { return i >= 0 && i < 2 ? ro[i * 2 + 2] : 0; } // refused
int arithmetic_19(int i) { return i >= 0 && i < 8 ? ro[i / 2] : 0; }
int arithmetic_20(int i) { return i >= 0 && i < 9 ? ro[i / 2] : 0; } // refused
int arithmetic_21(int i) { return ro[-i]; } // refused
int arithmetic_22(int i) { return ro[3 - (i & 3)]; }
int arithmetic_23(int i) { return ro[~i & 3]; }
int arithmetic_24(enum color c) { return ro[c]; } // refused
int arithmetic_25(enum color c) { return c >= RED && c <= BLUE ? ro[c] : 0; }
int arithmetic_26(enum color c) { switch (c) { case RED: case BLUE: return ro[c]; case GREEN: return ro[c + 1]; } return 0; }
int arithmetic_27(void) { return ro[BLUE]; }
int arithmetic_28(void) { return ro[BLUE + 2]; } // refused
