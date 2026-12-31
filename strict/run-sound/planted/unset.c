#include <stdio.h>
void maybe(int *p, int go) { if (go) *p = 1; }
int main(int argc, char **argv) {
    int x;
    maybe(&x, argc > 5);
    printf("%d\n", x);
    return 0;
}
