// A case constant is converted to the promoted type of what the switch is on before it is compared.
int s1(unsigned x) { int a[4] = {0}; switch (x) { case -1: return a[x & 1023]; default: return 0; } } // refused
int s2(int n) { int a[4] = {0}; switch (n) { case 0xffffffff: return a[n]; default: return 0; } } // refused
int s3(int n) { int a[4] = {0}; switch (n) { case 3: return a[n]; case 0x100000002: return a[n]; default: return 0; } }
int s4(unsigned long n) { int a[4] = {0}; switch (n) { case -1: return a[n & 1023]; default: return 0; } } // refused
int s5(unsigned long n) { int a[4] = {0}; switch (n) { case 2: return a[n]; default: return 0; } }
int s6(unsigned char n) { int a[4] = {0}; switch (n) { case 258: return a[n]; case 3: return a[n]; default: return 0; } }
int s7(unsigned x) { int a[4] = {0}; switch (x) { case 3u: return a[x]; default: return 0; } }
int s8(unsigned x) { int a[4] = {0}; switch (x) { case 4: return a[x]; default: return 0; } } // refused
