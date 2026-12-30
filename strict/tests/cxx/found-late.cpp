// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <algorithm>
#include <array>
#include <functional>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>
using V = std::vector<int>; using SV = std::string_view; using S = std::string; using It = V::iterator;
std::size_t lb3() { auto f = [s = S("x")]() -> SV { return s; }; SV v = f(); { auto g = std::move(f); } return v.size(); } // refused
int lb4() { auto f = [n = 1]() mutable -> int & { return n; }; int &r = f(); auto g = std::move(f); return r; } // refused
int lb5() { auto f = [v = V{1}]() mutable -> int & { v.push_back(1); return v[0]; }; int &r = f(); f(); return r; } // refused
std::size_t lb6() { auto f = [s = S("x")](int n) mutable -> SV { s += "yyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyyy"; return s; }; SV v = f(1); f(2); return v.size(); } // refused
void lc3(std::vector<S> &v) { std::sort(v.begin(), v.end(), [k = SV()](const S &a, const S &b) mutable { k = a; return a < b; }); } // refused
void le1(S &s) { s.operator[](s.size()) = 'b'; } // refused
void le2(S &s) { char &c = s.operator[](0); c = 'x'; } // refused
void le3(S &s) { s[0] = 'b'; } // refused
struct Der : S { void f() { operator[](size()) = 'b'; } }; // refused
struct L1 { std::shared_ptr<int> s; explicit L1(std::weak_ptr<int> w) : s(w.lock()) {} }; // refused
struct L2 { std::shared_ptr<int> s; explicit L2(const std::shared_ptr<int> &w) : s(std::dynamic_pointer_cast<int>(w)) {} }; // refused
struct L4 { std::unique_ptr<int> s; explicit L4(int n) : s(n ? std::make_unique<int>(1) : nullptr) {} }; // refused
struct [[clang::lifetime_params(a)]] Agg { SV v [[clang::lifetime(a)]]; };
std::size_t lk1(const S &x) { Agg a{x}; return a.v.size(); } // refused
struct G { SV v; }; struct SG { static const SV member[]; }; // refused
struct SH { static const SV one; static SV two; }; // refused
int lo1() { int a[3] = {1, 2, 3}; auto f = [a] { return 0; }; return f(); } // refused
struct [[gsl::Owner]] Own { int *ptr(); int &get(); }; // refused
