// What a callable or a method returned from an object that is then moved, and callables that a const call can change.
#include <algorithm>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
struct Self { std::function<int(const Self &, int)> f; };
struct SharedGrow { std::shared_ptr<std::vector<int>> v = std::make_shared<std::vector<int>>(); int operator()(const Self &, int) const; };
struct UniqueGrow { std::unique_ptr<std::vector<int>> v = std::make_unique<std::vector<int>>(); UniqueGrow(); UniqueGrow(const UniqueGrow &); int operator()(const Self &, int) const; };
struct Nested { SharedGrow g; int operator()(const Self &, int) const; };
struct Node; struct HoldsN { std::shared_ptr<const Node> v; int operator()(const Self &, int) const; }; struct Node { std::shared_ptr<int> p; };
void s1() { Self s{SharedGrow()}; (void)s; } // refused
void s2() { Self s{UniqueGrow()}; (void)s; } // refused
void s4() { Self s{Nested()}; (void)s; } // refused
void s8() { Self s; s.f = SharedGrow(); } // refused
void s13() { Self s{HoldsN()}; (void)s; } // refused
int c1(const std::string &s) { return std::function<std::string_view(const std::string &)>([](const std::string &x) -> std::string_view { return x; })(s).size(); } // refused
int c2(int n) { return std::function<int(int)>([](int x) { return x; })(n); } // accepted
int c3(const std::string &s) { return std::function<const std::string &(const std::string &)>([](const std::string &x) -> const std::string & { return x; })(s).size(); } // refused
struct Get { std::string s; std::string_view operator()() const { return s; } int &operator()(int k); int n = 0; };
int m1() { Get g; std::string_view v = g(); { Get d = std::move(g); } return v.size(); } // refused
int m2() { Get g; std::string_view v = g(); int n = v.size(); { Get d = std::move(g); } return n; } // accepted
struct Nam { std::string s; std::string_view name() const { return s; } };
int m3() { Nam g; std::string_view v = g.name(); { Nam d = std::move(g); } return v.size(); } // refused
int m4() { Nam g; std::string_view v = g.name(); Nam d; d = std::move(g); return v.size(); } // refused
int m5() { Nam g; std::string_view v = g.name(); std::vector<Nam> d; d.push_back(std::move(g)); return v.size(); } // refused
void take(Nam n); void takeref(Nam &&n);
int m6() { Nam g; std::string_view v = g.name(); take(std::move(g)); return v.size(); } // refused
int m7() { Nam g; std::string_view v = g.name(); takeref(std::move(g)); return v.size(); } // refused
int m9() { std::vector<int> g(3, 1); int &v = g[0]; { auto d = std::move(g); } return v; } // refused
struct Num { int n = 0; int &at() [[clang::lifetimebound]] { return n; } };
int m10() { Num g; int &v = g.at(); { Num d = std::move(g); } return v; } // refused
struct Outer { Nam in; }; 
int m11() { Outer g; std::string_view v = g.in.name(); { Outer d = std::move(g); } return v.size(); } // refused
int m12() { auto f = [s = std::string("x")]() -> std::string_view { return s; }; std::string_view v = f(); { auto d = std::move(f); } return v.size(); } // refused
int m13() { auto f = [s = std::string("x")]() -> std::string_view { return s; }; std::string_view v = f(); { auto d = f; } return v.size(); } // accepted
int m14() { std::function<int()> f = [] { return 1; }; auto g = std::move(f); return g(); } // accepted
int m15() { auto g = std::make_unique<Nam>(); std::string_view v = g->name(); { auto d = std::move(g); } return v.size(); } // refused
struct Holds { std::vector<std::string_view> v; }; // refused
int h1() { Holds h; return (int)h.v.size(); } // refused
int h2(const Holds &h);
Holds h3();
struct HoldsRef { const int &r; explicit HoldsRef(const int &x [[clang::lifetimebound]]) : r(x) {} };
int h4(const HoldsRef &h) { return 1; } // accepted
int h5(int n) { HoldsRef h(n); return h4(h); } // accepted
template <class T> struct Box { T t; explicit Box(T x) : t(x) {} };
int h6(std::string_view s) { Box<std::string_view> b(s); return 1; } // accepted
int h7(const std::string &s) { Box<std::string> b(s); return 1; } // accepted
int h8(Box<std::vector<std::string_view>> b);
