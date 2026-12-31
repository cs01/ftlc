// A pointer that may be null, given to something that reads through it, and main's arguments, which end where argc says.
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
int read(const int *p) { return *p; }
int maybe(const int *_Nullable p) { return p ? *p : 0; }
int a1(int c) { std::string_view s(c > 5 ? "a" : nullptr); return s.size(); } // refused
int a2(int c) { return std::strlen(c > 5 ? "a" : nullptr); } // refused
int a3(int c) { std::puts(c > 5 ? "a" : nullptr); return 0; } // refused
int a4() { return read(nullptr); } // refused
int a5(const int *_Nullable p) { return read(p); } // refused
int b1(int c) { std::string_view s(c > 5 ? "a" : "b"); return s.size() + std::strlen(c > 5 ? "a" : "bc"); } // accepted
int b2(const int *_Nullable p) { return p ? read(p) : maybe(nullptr) + maybe(p); } // accepted
#include <vector>
__bounds_proven int c1(const std::vector<int> &v) { std::size_t i = 0; --i; if (i + 1 < v.size()) return v[i]; return 0; } // refused
__bounds_proven int c2(const std::vector<int> &v) { int n = 0; for (std::size_t i = 0; i + 1 < v.size(); ++i) n += v[i] + v[i + 1]; return n; } // accepted
