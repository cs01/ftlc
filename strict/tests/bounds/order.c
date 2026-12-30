// An operand that changes what another one reads.
int touchi(int *i);

int order_1(int *__counted_by(4) p, int i) { return i >= 0 && i < 4 ? p[i] + i++ : 0; } // refused
int order_2(int *__counted_by(4) p, int i) { return i >= 0 && i < 4 ? i++ + p[i] : 0; } // refused
int order_3(int *__counted_by(4) p, int i) { return i >= 0 && i < 3 ? p[i++] : 0; }
int order_4(int *__counted_by(4) p, int i) { return i >= 0 && i < 4 ? p[i++] : 0; }
int order_5(int *__counted_by(4) p, int i) { return i >= 0 && i < 4 ? p[++i] : 0; } // refused
int order_6(int *__counted_by(4) p, int i) { return i >= 0 && i < 3 ? p[++i] : 0; }
int order_7(int *__counted_by(4) p, int i) { return i >= 0 && i < 4 && touchi(&i) ? p[i] : 0; } // refused
void order_8(int *__counted_by(4) p, int i) { if (i >= 0 && i < 4) p[i] = touchi(&i); } // refused
void order_9(int *__counted_by(4) p, int i) { if (i >= 0 && i < 4) p[i] = i = 3; } // refused
int order_10(int *__counted_by(4) p, int i) { return i >= 0 && i < 4 ? (i++, p[i]) : 0; } // refused
