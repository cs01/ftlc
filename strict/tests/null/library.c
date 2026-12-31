// A library function takes null where its row in strict_libc.h says so, and nowhere else. A '%s' reads a string.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
const char *_Nullable get(int);
__attribute__((format(printf, 1, 2))) void logit(const char *f, ...);
void p1(const char *_Nullable s) { printf("%s\n", s); } // refused
void p2(const char *_Nullable s) { if (s) printf("%s\n", s); }
void p3(const char *_Nullable s) { printf("%s\n", s ? s : "none"); }
void p4(const char *_Nullable s, int c) { printf("%s\n", c ? s : "none"); } // refused
void p5(int n) { printf("%d %s\n", n, get(n)); } // refused
void p6(const char *_Nullable s, int n) { printf("%.*s|%*s\n", n, "abc", n, s); } // refused
void p7(const char *_Nullable s) { fprintf(stderr, "%s", s); } // refused
void p8(const char *_Nullable s) { char b[8]; snprintf(b, sizeof b, "%s", s); } // refused
void p9(const char *_Nullable s) { logit("%d%% %s", 1, s); } // refused
void p10(const char *_Nullable s) { printf("%p\n", (const void *)s); }
void p11(const char *_Nullable s) { if (!s) return; logit("%s", s); printf("%s", s); }
void c1(const char *_Nullable s) { char b[8]; strlcpy(b, s, sizeof b); } // refused
void c2(const char *_Nullable s) { char b[8] = ""; strlcat(b, s, sizeof b); } // refused
void c3(const char *_Nullable s) { char b[8]; if (s) strlcpy(b, s, sizeof b); }
void c4(const char *_Nullable s) { puts(s); } // refused
void c5(struct tm *_Nullable t) { mktime(t); } // refused
void ok(void) {
  time(NULL);
  fflush(NULL);
  perror(NULL);
  free(NULL);
  snprintf(NULL, 0, "%d", 1);
  strtol("1", NULL, 10);
  system(NULL);
}
