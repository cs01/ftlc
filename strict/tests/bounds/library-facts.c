// What strict_libc.h says of a function holds for that function only: 'free' takes memory of any size, 'fclose' does not.
#include <stdio.h>
#include <stdlib.h>
void f0(char *_Owned __counted_by(n) all, int n) { free(all); }
int f1(FILE *__counted_by(n) all, int n) { return fclose(all); } // refused, stricter
int f2(void) { int n = 0; return scanf("%d", &n) == 1 ? n : 0; }
int f3(void) {
  char *p = 0;
  return scanf("%ms", // refused
               &p); // refused
}
