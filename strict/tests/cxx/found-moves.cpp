// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <string>
#include <vector>
#include <memory>
#include <utility>
#include <iostream>
#include <algorithm>
using S = std::string; using VS = std::vector<S>; using VI = std::vector<int>;
struct T { S s; int n = 0; }; struct I { int a = 0; }; struct Q { S s; int n = 0; const S &r() const { return s; } int &m() { return n; } };
void a1(std::vector<VI> &a) { a[0] = std::move(a[1]); } // refused
void a13(T &a) { a.s = std::move(a.s); } // refused
int b1(I t) { I u = std::move(t); return t.a; } // refused
int b3(T t) { int u = std::move(t).n; return t.n; } // refused
int b4(T t) { T u; u = std::move(t); return t.n; } // refused
int b6(T t) { T u = std::move(t); t.s = "a"; return t.n; } // refused
int b11(T t, bool c) { if (c) T u = std::move(t); return t.n; } // refused
int b16() { Q q; int &v = q.m(); q.s = "a"; return v; } // refused
int b18() { Q q; const S &v = q.r(); q.s += "a"; return (int)v.size(); } // refused
int c6() { return std::cin.get(); } // refused
void rd(std::istream &i) { int x = 0; i >> x; S s; i >> s; }
int c9() { rd(std::cin); return 0; } // refused
void d1(VI &v) { std::copy(v.begin(), v.end(), std::back_inserter(v)); } // refused
void d5(VI &v) { std::ranges::copy(v, std::back_inserter(v)); } // refused
struct M { int f(int x) { return x; } int v = 0; };
int e1(int (M::*m)(int), M &t) { return 0; } // refused
int e3(M &t) { int M::*m = &M::v; return t.*m; } // refused
