// An assert is a test, and nothing follows a failed one.
#include <cassert>
int a1(int *_Nullable p) { assert(p); return *p; }
int a2(int *_Nullable p) { assert(p && "text"); return *p; }
int a3(int *_Nullable p) { return assert(p), *p; }
int a4(int *_Nullable p, bool c) { assert(c || p); return *p; } // refused
int a6(int c) { int v; if (c) v = 1; else assert(false); return v; }
[[noreturn]] void fail();
int a7(int *_Nullable p) { if (!p) fail(); return *p; }
int a8(int *_Nullable p) { try { if (!p) fail(); } catch (...) { return *p; } return 0; } // refused
int a9(int *_Nullable p) { try { if (!p) fail(); } catch (...) { return 0; } return *p; }
