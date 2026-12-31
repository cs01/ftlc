#include <stdio.h>
#include <stdlib.h>
int sum(const int *p, int n) {
    int s = 0;
    for (int i = 0; i <= n; i++) s += p[i];
    return s;
}
int main(void) {
    int *p = calloc(6, sizeof(int));
    if (!p) return 1;
    printf("%d\n", sum(p, 6));
    free(p);
    return 0;
}
