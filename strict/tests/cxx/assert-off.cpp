// With NDEBUG an assert tests nothing.
#define NDEBUG
#include <cassert>
int a1(int *_Nullable p) { assert(p); return *p; } // refused
int a2(int *_Nullable p) { return assert(p), *p; } // refused
