// Reading through an iterator, directly and by making a reference.
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using S = std::string; using V = std::vector<int>;
int d1(std::string_view w) { return (int)std::strlen(w.data()); } // refused
int d2(const S &w) { return (int)std::strlen(w.c_str()); } // accepted
int d3(const S &w) { return (int)std::strtol(w.c_str(), nullptr, 10); } // accepted
int d4(std::string_view w) { return std::atoi(w.data()); } // refused
int d5() { char b[2] = {'a', 'b'}; return (int)std::strlen(b); } // refused
int d6() { return (int)std::strlen("abc"); } // accepted
int d7(const V &v) { const int &r = *v.begin(); return r; } // refused, stricter than Safe C++
S d8(const std::vector<S> &v) { const S &r = *v.begin(); return r; } // refused, stricter than Safe C++
S d9(const std::vector<S> &v) { return *v.begin(); } // refused, stricter than Safe C++
const S &d10(const std::vector<S> &v) { return *v.begin(); } // refused, stricter than Safe C++
const S &d11(const std::vector<S> &v) { auto it = v.begin(); return *it; } // refused, stricter than Safe C++
int d12(const std::vector<S> &v) { auto it = v.begin(); return (int)it->size(); } // refused, stricter than Safe C++
const S &d13(const std::vector<S> &v) { return *std::find(v.begin(), v.end(), "x"); } // refused, stricter than Safe C++
int d14(const std::vector<S> &v) { auto it = v.begin(); auto &r = *it; return (int)r.size(); } // refused, stricter than Safe C++
void d15(std::vector<S> &v) { std::swap(*v.begin(), v[0]); } // refused, stricter than Safe C++
int d16(const S &w) { return std::atoi(w.data()); } // accepted, refused by Safe C++
int d17(std::array<int, 3> &a) { const int &r = *a.begin(); return r; } // refused, stricter than Safe C++
int d18(std::span<const int> a) { const int &r = *a.begin(); return r; } // refused, stricter than Safe C++
int d19(std::span<const int> a) { return *a.begin(); } // refused, stricter than Safe C++
int d20(const V &v) { auto it = v.begin(); if (it == v.end()) return 0; const int &r = *it; return r; } // accepted
const S &d21(const std::vector<S> &v, const S &d) { auto it = std::find(v.begin(), v.end(), "x"); return it == v.end() ? d : *it; } // accepted, refused by Safe C++
const S &d22(const std::vector<S> &v, const S &d) { auto it = std::find(v.begin(), v.end(), "x"); return it != v.end() ? d : *it; } // refused
void d23(V &v) { auto it = v.begin(); if (it != v.end()) *it = 3; } // accepted
void d24(std::vector<S> &v) { auto it = v.begin(); if (it != v.end()) { it->clear(); *it += "x"; S t = *it; t.clear(); } } // accepted
void d25(std::vector<S> &v) { auto it = v.begin(); *it += "x"; } // refused, stricter than Safe C++
void d26(std::vector<S> &v) { auto it = v.begin(); S t = *it; t.clear(); } // refused, stricter than Safe C++
