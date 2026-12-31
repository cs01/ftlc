// -std=c++23
// However an object is made of nothing, a pointer in it that no code checks is given a value.
#include <array>
#include <expected>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>
struct R { std::unique_ptr<int> p; int n = 0; };
struct T { R r; int k = 0; };
struct P { std::pair<R, int> x; };
struct Ok { std::unique_ptr<int> p = std::make_unique<int>(1); int n = 0; };
struct May { std::unique_ptr<int> _Nullable p; int n = 0; };
void take(R r);
R m1() { return {}; } // refused
R m2() { return {.n = 1}; } // refused
T m3() { return {}; } // refused
std::array<R, 2> m4() { return {}; } // refused
int m5() { std::array<R, 2> a{}; return a.size(); } // refused
int m6() { std::pair<R, int> a; return a.second; } // refused
int m7() { std::tuple<int, R> a; return std::get<0>(a); } // refused
int m8() { std::variant<R, int> v; return v.index(); } // refused
int m9() { std::expected<R, int> v; return v.has_value(); } // refused
int n1() { std::optional<R> v(std::in_place); return v.has_value(); } // refused
int n2() { P p; return p.x.second; } // refused
int n3() { auto q = std::make_unique<P>(); return q->x.second; } // refused
int n4() { take({}); return 1; } // refused
int n5() { std::vector<R> w(3); return w.size(); } // refused
R k1() { return {std::make_unique<int>(1)}; } // accepted
Ok k2() { return {}; } // accepted
May k3() { return {}; } // accepted
std::array<Ok, 2> k4() { return {}; } // accepted
int k5() { std::pair<Ok, int> a; std::tuple<Ok, May> b; return a.second + std::get<1>(b).n; } // accepted
int k6() { std::variant<int, R> v; std::expected<int, R> e; return v.index() + e.has_value(); } // accepted
int k7() { std::optional<R> v; std::vector<R> w; std::map<int, R> m; std::pair<int, std::vector<R>> p; return v.has_value() + w.size() + m.size() + p.second.size(); } // accepted
int k8() { std::pair<R, int> a{R{std::make_unique<int>(1)}, 1}; return *a.first.p; } // accepted
int k9() { std::array<int, 4> a{}; std::pair<int, std::string> b; return a[0] + b.first; } // accepted
