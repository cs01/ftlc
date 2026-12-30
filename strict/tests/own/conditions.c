// What one side of a '&&' or '||' says of an owner is gone where the two ways out meet.
#include <stdlib.h>
#include <string.h>
struct node { int v; struct node *_Owned _Nullable next; char *_Owned _Nullable name; };
struct vec { int len; int *_Owned _Nullable __counted_by(len) data; int tag; };
void use(int); void eat(char *_Owned p);
char *_Owned _Nullable make(int n);
void setc(char *p); void fillc(char *__counted_by(n) p, int n);

int f0(char *_Owned _Nullable o, int c) { if (o || c > 1) { free(o); } else { o = make(2); free(o); } return 0; } // refused
int f1(char *_Owned _Nullable o, int c) { if (!o) { o = make(2); } free(o); return 0; }
int f2(char *_Owned _Nullable o, int c) { if (o) { free(o); } else { o = make(2); free(o); } return 0; }
int f3(char *_Owned _Nullable o, int c) { if (o == 0) { o = make(2); } free(o); return 0; }
int f4(char *_Owned _Nullable o, int c) { if (!o && c) { o = make(2); } free(o); return 0; } // refused
int f5(char *_Owned _Nullable o, int c) { if (c && !o) { o = make(2); } free(o); return 0; } // refused
int f6(char *_Owned _Nullable o, int c) { if (c || !o) { free(o); o = make(2); } free(o); return 0; }
int f7(char *_Owned _Nullable o, int c) { if (!o || c) return 0; free(o); return 0; } // refused
int f8(char *_Owned _Nullable o, int c) { if (!o && c) return 0; free(o); return 0; } // refused
int f9(char *_Owned _Nullable o, int c) { if (c && !o) return 0; free(o); return 0; } // refused
int f10(char *_Owned _Nullable o, int c) { if (o && c) { free(o); return 0; } free(o); return 0; }
int f11(char *_Owned _Nullable o, int c) { if (o || c) { free(o); return 0; } return 0; } // refused
int f12(char *_Owned _Nullable o, int c) { if (c || o) { free(o); return 0; } return 0; } // refused
int f13(char *_Owned _Nullable o, int c) { if (!(o || c)) return 0; free(o); return 0; } // refused
int f14(char *_Owned _Nullable o, int c) { if (!o) return 0; free(o); return 0; }
int f15(char *_Owned _Nullable o, int c) { int ok = o != 0; if (!ok) return 0; free(o); return 0; } // refused
int f16(char *_Owned _Nullable o, int c) { if ((c, !o)) return 0; free(o); return 0; }
int f17(char *_Owned _Nullable o, int c) { if (!o ? 1 : 0) return 0; free(o); return 0; } // refused
int f18(char *_Owned _Nullable o, int c) { if ((o != 0) == 0) return 0; free(o); return 0; } // refused
int f19(char *_Owned _Nullable o, int c) { while (o) { free(o); o = 0; } return 0; }
int f20(char *_Owned _Nullable o, int c) { while (o || c) { free(o); o = 0; c = 0; } return 0; } // refused
int f21(char *_Owned _Nullable o, int c) { if (o) goto out; return 0; out: free(o); return 0; }
int f22(char *_Owned _Nullable o, int c) { if (!o) goto out; free(o); out: return 0; }
int f23(char *_Owned _Nullable o, char *_Owned _Nullable q) { if (!o || !q) { free(o); free(q); return 0; } free(o); free(q); return 0; }
int f24(char *_Owned _Nullable o, char *_Owned _Nullable q) { if (!o && !q) return 0; free(o); free(q); return 0; } // refused
int f25(int c) { __unsafe { char *_Owned _Nullable v = strdup("hi"); free(v); } return c; } // refused
__unsafe int f26(int c) { char *_Owned _Nullable v = strdup("hi"); free(v); return c; }
int f27(int c) { char *_Owned _Nullable v = strdup("hi"); free(v); return c; } // refused
int f30(int c) { __unsafe { char *v = strdup("hi"); free(v); } return c; }
int f31(int c) { __unsafe { char *_Owned _Nullable v = realpath("hi", 0); free(v); } return c; } // refused
int f32(int c) { __unsafe { char *_Owned _Nullable v = strndup("hi", 2); free(v); } return c; } // refused
