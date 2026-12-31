// __bounds_proven on C++ functions: an index has to be shown to be inside by a test before it.
// Every line Safe C++ 0.5.32 refuses is refused here; some it can prove are not proven yet ('not proven').
#include <array>
#include <deque>
#include <queue>
#include <span>
#include <stack>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
using std::size_t; using V = std::vector<int>; using SP = std::span<const int>; using SV = std::string_view;
__bounds_proven int p1(SP s, size_t i) { if (i + 1 < s.size()) return s[i]; return 0; } // refused
__bounds_proven int p2(const V &v, size_t i) { if (i >= v.size()) return 0; return v[0]; } // accepted
__bounds_proven char p3(SV s, size_t i) { if (i >= s.size()) return 0; s.remove_prefix(1); return 'a'; } // accepted
__bounds_proven int p4(const V &v, size_t i) { if (i >= v.size()) return 0; return v.front(); } // refused
__bounds_proven int p5(const V &v) { if (v.size() == 3) return v[2]; return 0; } // accepted
__bounds_proven int p6(const V &v) { if (v.size() != 3) return 0; return v[2]; } // accepted
__bounds_proven int p7(const V &v, size_t i) { if (i < v.size() && v[i] > 0) return v[i]; return 0; } // accepted
__bounds_proven int p8(const V &v, unsigned i) { if (i < v.size()) return v[i]; return 0; } // accepted
__bounds_proven int p9(const V &v, unsigned char i) { if (i < v.size()) return v[i]; return 0; } // accepted
__bounds_proven int p10(const V &v, int i) { if (i >= 0 && i < (int)v.size()) return v[i]; return 0; } // refused
__bounds_proven int p11(const V &v, size_t i, size_t j) { if (i < j && j < v.size()) return v[i]; return 0; } // refused, not proven
__bounds_proven int p12(const V &v, size_t i, size_t j) { if (i <= j && j < v.size()) return v[i]; return 0; } // refused, not proven
__bounds_proven int p13(const V &v, size_t i) { size_t n = v.size(); if (i < n) return v[i]; return 0; } // refused, not proven
__bounds_proven int p14(const V &v, const V &w, size_t i) { if (i < w.size()) return v[i]; return 0; } // refused
__bounds_proven int p15(const V &v, size_t i) { if (i < v.size()) return v[i / 2]; return 0; } // refused, not proven
__bounds_proven int p16(const V &v, size_t i) { if (i < v.size()) return v[i - 1]; return 0; } // refused
__bounds_proven int p17(const V &v, size_t i) { if (i && i < v.size()) return v[i - 1]; return 0; } // refused, not proven
__bounds_proven int p18(std::array<int, 4> &a, size_t i) { return a[i & 3]; } // refused, not proven
__bounds_proven int p19(std::array<int, 4> &a, size_t i) { return a[i % 4]; } // refused, not proven
__bounds_proven int p20(std::array<int, 4> &a, size_t i) { if (i < a.size()) return a[i]; return 0; } // refused, not proven
__bounds_proven int p21(const V &v) { int t = 0; for (int x : v) t += x; return t; } // accepted
__bounds_proven int p22(const std::string &s) { if (s.empty()) return 0; return s[0]; } // refused, not proven
__bounds_proven int p23(const std::string &s) { return s[0]; } // refused
__bounds_proven int p24(const V &v) { return v.at(0); } // accepted
__bounds_proven int p25(std::deque<int> &d) { if (d.empty()) return 0; int x = d.front(); d.pop_front(); return x; } // refused
__bounds_proven int p26(std::deque<int> &d) { return d[0]; } // refused
__bounds_proven int p27(V &v) { v.push_back(1); return v.back(); } // refused
__bounds_proven int p28(V &v) { v.push_back(1); return v[0]; } // refused
__bounds_proven int p29(const V &v) { if (!v.size()) return 0; return v[0]; } // accepted
__bounds_proven int p30(const V &v) { if (v.size()) return v[0]; return 0; } // refused, not proven
__bounds_proven int p31(const V &v) { if (v.size() > 2) return v[2]; return 0; } // accepted
__bounds_proven int p32(const V &v) { if (v.size() > 2) return v[3]; return 0; } // refused
__bounds_proven int p33(const V &v) { if (v.size() > 2) return v.back(); return 0; } // refused
__bounds_proven int p34(const V &v, size_t i) { if (v.size() > i) { ++i; return v[i]; } return 0; } // refused
__bounds_proven int p35(const V &v, size_t i) { while (i < v.size()) { i += 2; if (v[i]) break; } return 0; } // refused
__bounds_proven int p36(const V &v, size_t i) { if (i < v.size()) { auto f = [&] { i = 9; }; f(); return v[i]; } return 0; } // refused
__bounds_proven int p37(const V &v, const std::vector<size_t> &x) { if (x.empty()) return 0; if (x[0] < v.size()) return v[x[0]]; return 0; } // refused
__bounds_proven int p38(std::vector<V> &v) { if (v.empty()) return 0; if (v[0].empty()) return 0; return 1; } // refused
__bounds_proven int p39(std::vector<V> &v) { if (v.empty()) return 0; V &r = v[0]; if (r.empty()) return 0; return r.front(); } // refused
__bounds_proven int p40(SP s, size_t a, size_t b) { if (a <= s.size() && b <= s.size() - a) return (int)s.subspan(a, b).size(); return 0; } // refused, not proven
__bounds_proven int p41(SP s, size_t n) { if (n > s.size()) return 0; return (int)s.first(n).size(); } // refused, not proven
__bounds_proven int p42(SV s, size_t n) { if (n > s.size()) return 0; return (int)s.substr(n).size(); } // accepted
__bounds_proven int p43(const V &v, size_t i) { return i < v.size() ? v[i] : 0; } // accepted
__bounds_proven bool p44(const V &v, size_t i) { return i < v.size() && v[i] == 1; } // accepted
__bounds_proven bool p45(const V &v, size_t i) { return i >= v.size() || v[i] == 1; } // accepted
__bounds_proven bool p46(const V &v, size_t i) { return i >= v.size() && v[i] == 1; } // refused
__bounds_proven int p47(SP s) { if (s.size() < 3) return 0; auto t = s.subspan(1, 2); return t[2]; } // refused
__bounds_proven int p48(SP s) { if (s.size() < 3) return 0; auto t = s.first(2); s = t; return s[2]; } // refused
__bounds_proven int p49(V v) { if (v.size() < 3) return 0; V w = v; return w[2]; } // refused
__bounds_proven int p50(V v) { if (v.size() < 3) return 0; v = V{}; return v[2]; } // refused
__bounds_proven int p51(V v) { v.resize(3); return v[2]; } // refused
__bounds_proven int p52(V v) { if (v.size() < 3) return 0; v.erase(v.begin()); return v[2]; } // refused
__bounds_proven int p53(V &v, V &w) { if (v.size() < 3) return 0; w.clear(); return v[2]; } // accepted
struct H { V v; int g(size_t i); __bounds_proven int h(size_t i) const { if (i < v.size()) return v[i]; return 0; } __bounds_proven int k(size_t i) { if (i < v.size()) { v.clear(); return v[i]; } return 0; } }; // refused
__bounds_proven int H::g(size_t i) { return v[i]; } // refused
__bounds_proven int p54(H &h, size_t i) { if (i < h.v.size()) return h.v[i]; return 0; } // refused
__bounds_proven int p55(H &h, size_t i) { if (i < h.v.size()) { h.g(0); return h.v[i]; } return 0; } // refused
__bounds_proven auto p56(const V &v) { return [&v](size_t i) { return v[i]; }; } // refused
__bounds_proven int p57(const V &v) { auto f = [&v](size_t i) { return v[i]; }; return f(1); } // accepted
template <class T> __bounds_proven int p58(const T &v, size_t i) { return v[i]; } // refused
int p59(const V &v) { return p58(v, 1); }
int plain[4]; // refused
__bounds_proven int p60(int i) { return plain[i]; } // refused
__bounds_proven int p61(const char *_Nonnull p) { return p[0]; } // refused
__bounds_proven int p62(const std::string &s) { if (s.size() < 2) return 0; return s.c_str()[1]; } // refused
__bounds_proven int p63(size_t i) { static const int t[2][3] = {{1, 2, 3}, {4, 5, 6}}; if (i < 3) return t[i][0]; return 0; } // refused
__bounds_proven int p64(size_t i) { static const int t[2][3] = {{1, 2, 3}, {4, 5, 6}}; if (i < 3) return t[1][i]; return 0; } // refused
__bounds_proven int p65(size_t i, size_t j) { static const char t[2][4] = {"abc", "def"}; if (i < 2 && j < 5) return t[i][j]; return 0; } // refused
__bounds_proven int p66(const V &v, size_t i) { if (i < v.size()) return *(v.begin() + 1); return 0; } // refused
__bounds_proven int p67(const std::vector<bool> &v, size_t i) { return v[i]; } // refused
__bounds_proven int p68(std::initializer_list<int> l) { return *l.begin(); } // refused
__bounds_proven int p69(const V &v, size_t i) { do { if (v[i]) break; } while (++i < v.size()); return 0; } // refused
__bounds_proven int p70(const V &v, size_t i) { if (i < v.size()) { size_t &r = i; r = 7; return v[i]; } return 0; } // refused
__bounds_proven int a1(std::vector<V> &v) { if (v.empty()) return 0; return v[0].empty(); } // refused
__bounds_proven int a2(std::vector<V> &v) { return v[0].empty(); } // refused
__bounds_proven int a3(std::vector<V> &v) { if (v[0].empty()) return 1; return 0; } // refused
__bounds_proven int a4(std::vector<V> &v) { return v[0].size(); } // refused
__bounds_proven int a5(std::vector<V> &v) { return v[0].front(); } // refused
__bounds_proven int a6(std::vector<V> &v) { v[0].clear(); return 0; } // refused
__bounds_proven int a7(std::vector<V> &v) { v[0] = V{}; return 0; } // refused
__bounds_proven int a8(std::vector<V> &v) { V &r = v[0]; r.clear(); return 0; } // refused
__bounds_proven int a9(std::vector<V> &v) { for (int x : v[0]) if (x) return 1; return 0; } // refused
__bounds_proven int a10(std::vector<V> &v) { return v[0][0]; } // refused
__bounds_proven int a11(std::vector<std::string> &v) { v[0] += "x"; return 0; } // refused
__bounds_proven int a12(std::vector<std::string> &v) { return v[0].size() > 3; } // refused
__bounds_proven int a13(std::vector<int> &v) { v[0]++; return 0; } // refused
__bounds_proven int a14(std::vector<int> &v) { v[0] += 2; return 0; } // refused
__bounds_proven int a15(std::vector<int> &v) { int a = 0; a = v[0]; return a; } // refused
__bounds_proven int a16(std::vector<int> &v, bool b) { return b ? v[0] : 1; } // refused
__bounds_proven int a17(std::vector<int> &v, bool b) { return b && v[0]; } // refused
__bounds_proven int a18(std::vector<int> &v) { return sizeof(v[0]); } // accepted
__bounds_proven int a19(std::vector<int> &v) { switch (v[0]) { case 1: return 2; default: return 3; } } // refused
__bounds_proven int a20(std::vector<V> &v) { std::swap(v[0], v[1]); return 0; } // refused
struct Pt { int x = 0, y = 0; };
__bounds_proven int a21(std::vector<Pt> &v) { return v[0].x; } // refused
__bounds_proven int a22(std::vector<Pt> &v) { v[0].x = 3; return 0; } // refused
__bounds_proven int a23(std::vector<Pt> &v) { auto &[a, b] = v[0]; return a + b; } // refused
__bounds_proven int a24(std::vector<Pt> &v) { Pt p = v[0]; return p.x; } // refused
__bounds_proven int a25(std::vector<Pt> &v) { while (v[0].x) return 1; return 0; } // refused
__bounds_proven int a26(std::array<int, 3> &v, unsigned i) { v[i] = 3; return 0; } // refused
__bounds_proven int a27(std::array<int, 3> &v, unsigned i) { v[i]++; return 0; } // refused
__bounds_proven int a28(unsigned i) { int v[3] = {}; v[i]++; return 0; } // refused
__bounds_proven int a29(unsigned i) { Pt v[3] = {}; v[i].x = 2; return v[i].y; } // refused
__bounds_proven int a30(unsigned i) { Pt v[3] = {}; if (v[i].x) return 1; return 0; } // refused
__bounds_proven void a31(std::vector<int> &v) { [&] { v[0] = 1; }(); } // refused
__bounds_proven int a32(std::vector<std::vector<Pt>> &v) { return v[0][1].x; } // refused
__bounds_proven int a33(std::vector<int> &v) { std::vector<int> w(v.size()); return w[0]; } // refused
__bounds_proven int a34() { std::vector<int> w{1, 2, 3}; return w[1]; } // refused, not proven
__bounds_proven int a35(std::vector<int> v) { return std::move(v)[0]; } // refused
__bounds_proven int a36(std::vector<int> &v) { return (v)[0] + (&v == &v); } // refused
__bounds_proven char a37(const std::string &s) { return s.front(); } // refused
__bounds_proven int a38(std::span<Pt> v) { return v[0].x; } // refused
__bounds_proven int a39(std::span<Pt> v) { if (v[0].x) return 1; return 0; } // refused
__bounds_proven int a40(std::span<Pt> v) { v[0].x = 1; v.front().y = 1; return 0; } // refused
__bounds_proven int c1(V &v) { if (v.size() == 0) return 0; return v[0]; } // accepted
__bounds_proven int c2(V &v) { if (v.size() == 0) return 0; return v.back(); } // refused
__bounds_proven int c3(V &v) { if (v.size() != 0) return v[0]; return 0; } // accepted
__bounds_proven int c4(V &v) { if (v.size() != 0) return v.back(); return 0; } // refused
__bounds_proven int c5(V &v) { if (0 == v.size()) return 0; return v[0]; } // refused, not proven
__bounds_proven int c6(V &v) { if (0 == v.size()) return 0; return v.back(); } // refused
__bounds_proven int c7(V &v) { if (!v.size()) return 0; return v.back(); } // refused
__bounds_proven int c8(V &v) { if (!v.empty()) return v.back(); return 0; } // accepted
__bounds_proven int c9(V &v) { if (!v.empty()) return v[0]; return 0; } // refused
__bounds_proven int c10(V &v) { if (v.size()) return v.back(); return 0; } // refused
__bounds_proven int c11(std::string &v) { if (v.empty()) return 0; return v.back(); } // refused, not proven
__bounds_proven int c12(V &v) { if ((v.empty())) return 0; return v.back(); } // accepted
__bounds_proven int c13(V &v) { if (v.empty() == true) return 0; return v.back(); } // refused
__bounds_proven int c14(V &v) { if (v.empty() || v[0] == 1) return 0; return v.back(); } // refused
__bounds_proven int c15(V &v) { return v.empty() ? 0 : v.back(); } // accepted
// Written out as the attribute the macro stands for, and a container with one way in.
[[clang::annotate("safec_bounds_proven")]] int w1(const V &v, size_t i) { return v[i]; } // refused
__attribute__((annotate("safec_bounds_proven"))) static int w2(const V &v, size_t i) { return v[i]; } // refused
[[clang::annotate("safec_bounds_proven")]] int w3(const V &v, size_t i) { return i < v.size() ? v[i] : 0; } // accepted
__bounds_proven int w4(const std::stack<int> &s) { return s.top(); } // refused
__bounds_proven int w5(const std::queue<int> &s) { return s.front(); } // refused
[[clang::annotate("safec_unsafe")]] int w6(int *p) { return p[1]; } // accepted
