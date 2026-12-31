// An 'else' belongs to an __unsafe only when its 'if' does. Attributes are asked about while the tokens are still read,
// calls once they all are, and both have to give one answer.
#include <string.h>
#include <stdio.h>
void e1(int c) {
  char w[4] = "";
  if (c) __unsafe { puts("a"); }
  else strcpy(w, "abcdefghijkl"); // refused
}
void e2(int c) {
  char w[4] = "";
  if (c) __unsafe puts("a");
  else { strcpy(w, "abcdefghijkl"); } // refused
}
void e3(int c) {
  char w[4] = "";
  __unsafe if (c) puts("a");
  else strcpy(w, "ab");
}
void e4(int c) {
  char w[4] = "";
  if (c) __unsafe if (c > 1) puts("a");
  else strcpy(w, "ab");
  else strcpy(w, "ab"); // refused
}
void e5(int c) {
  char w[4] = "";
  __unsafe if (c) puts("a");
  else if (c > 1) strcpy(w, "ab");
  else { strcpy(w, "ab"); }
  strcpy(w, "ab"); // refused
}
void e6(int c) {
  if (c) __unsafe { puts("a"); }
  else { int x __attribute__((section("s"))) = 0; (void)x; } // refused
}
void e7(int c) {
  __unsafe if (c) { puts("a"); }
  else { int x __attribute__((section("s"))) = 0; (void)x; }
}
void e8(int c) {
  if (c) __unsafe { puts("a"); }
  else __unsafe { int x __attribute__((section("s"))) = 0; (void)x; }
}
