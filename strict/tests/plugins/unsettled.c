// For unsettled.cpp: only a loop can fail to settle.
int none(int n) { if (n) n = 1; else n = 2; return n; }
int loop(int n) { while (n > 0) --n; return n; } // refused
int first(int n) { do --n; while (n > 0); return n; } // refused
