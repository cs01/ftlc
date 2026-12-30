// A path that ends in a failed assert has nothing left to free.
#include <assert.h>
#include <stdlib.h>
int o1(void) { int *_Owned _Nullable p = malloc(sizeof(int)); assert(p); *p = 1; int r = *p; free(p); return r; }
int o2(void) { int *_Owned _Nullable p = malloc(sizeof(int)); assert(!p); return 0; }
int o3(int c) { int *_Owned _Nullable p = malloc(sizeof(int)); assert(c); return 0; } // refused
