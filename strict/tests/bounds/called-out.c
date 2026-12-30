// What is known of '*p' ends with every call, as any of them may write errno, and a 'const' function is believed no more than others.
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
void use(int); void touch(void); extern const int ro[8]; struct bits { int whole; int len; };

int f0(int *_Nonnull p, int c) { if (*p != 3) return 1; c = (int)strlen("a"); return ro[*p]; } // refused
int f1(int *_Nonnull p, char *_Owned _Nullable o, int c) { if (*p != 3) { free(o); return 1; } free(o); return ro[*p]; } // refused
int f2(struct bits *b, int c) { if (b->whole != 3) return 1; c = (int)strlen("a"); return ro[b->whole]; }
int f3(int *_Nonnull p, int c) { if (*p != 3) return 1; use(1); return ro[*p]; } // refused
int f4(int *_Nonnull p, int c) { if (*p != 3) return 1; return ro[*p]; }
int f5(int *__counted_by(4) p, int c) { if (p[1] != 3) return 1; c = (int)strlen("a"); return ro[p[1]]; } // refused
int f6(int *__counted_by(4) p, int c) { if (p[1] != 3) return 1; return ro[p[1]]; } // refused
int f7(const char *s, int c) { while (*s) { } c = (int)strlen(s); if (*s == ' ') { use(1); s++; } return c; } // refused
int f8(const char *s, int c) { if (!*s) return 0; c = (int)strlen("a"); s++; return c; }
int f9(const char *s, int c) { if (!*s) return 0; free(0); s++; return c; }
__attribute__((const)) int cc10(int); int f10(struct bits *b) { if (b->whole != 3) return 1; int c = cc10(2); return ro[b->whole] + c; } // refused
__attribute__((const)) int cc11(int); int f11(int *_Nonnull p) { if (*p != 3) return 1; int c = cc11(2); return ro[*p] + c; } // refused
__attribute__((pure)) int cc12(int); int f12(struct bits *b) { if (b->whole != 3) return 1; int c = cc12(2); return ro[b->whole] + c; } // refused
int f13(struct bits *b, int c) { if (b->whole != 3) return 1; __unsafe { c = (int)strlen("a"); } return ro[b->whole]; } // refused
int f14(struct bits *b, int c) { if (b->whole != 3) return 1; __unsafe { c = 4; } return ro[b->whole]; }
