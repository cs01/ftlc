#include <stdlib.h>
#include <stdio.h>
int main(void) {
    int *p = malloc(4 * sizeof(int));
    if (!p) return 1;
    p[2] = 5;
    free(p);
    printf("%d\n", p[2]);
    return 0;
}
