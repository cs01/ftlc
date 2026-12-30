// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <span>
#include <vector>
using SV = std::string_view; using S = std::string;
struct A3 { SV v; int n = 0; A3() = default; explicit A3(SV s) : v(s) {} SV get() const { return v; } bool same(const A3 &o) const { return v == o.v; } };
struct Opt { std::optional<SV> v; int n = 0; }; // refused
struct Vec { std::vector<SV> v; int n = 0; }; // refused
struct Rf { int &r; explicit Rf(int &x [[clang::lifetimebound]]) : r(x) {} };
struct Arr { std::array<SV, 2> v; }; // refused
struct In { A3 a; int n = 0; };
int m1(const A3 &a) { return (int)a.v.size(); } // refused
int m6(const Rf &a) { return a.r; } // refused
int m7(const Opt &o) { return o.v ? 1 : 0; } // refused
int m8(const Vec &o) { return (int)o.v.size(); } // refused
int m9(const In &o) { return o.a.n; } // refused
int m10(const Arr &o) { return (int)o.v[0].size(); } // refused
int m11(SV x) { Opt o{x, 1}; return o.n; } // refused
int m12(SV x) { Vec o{{x}, 1}; return o.n; } // refused
int m13() { Vec o{}; return o.n; } // refused
int m14() { Opt o{}; return o.n; } // refused
int m16() { In o{}; return o.n; } // refused
int m17(SV x) { In o{A3(x), 1}; return o.n; } // refused
int m18() { Arr o{}; return (int)sizeof(o); } // refused
int m21(int x) { Rf r(x); return r.r; } // refused
int m22(const std::vector<A3> &v) { int t = 0; for (const A3 &a : v) t += (int)a.v.size(); return t; } // refused
struct Fr { friend int m24(const Fr &); explicit Fr(SV s [[clang::lifetimebound]]) : v(s) {} private: SV v; };
int m24(const Fr &f) { return (int)f.v.size(); } // refused
struct Dv : A3 { using A3::A3; int d() const { return (int)v.size(); } };
int m25(const Dv &d) { return (int)d.v.size(); } // refused
int m26(A3 a) { auto [v, n] = a; return (int)v.size() + n; } // refused
int m27(const std::optional<A3> &a) { return a ? (int)a->v.size() : 0; } // refused
struct Nest { struct Inner { SV v; explicit Inner(SV s [[clang::lifetimebound]]) : v(s) {} }; int f(const Inner &i) { return (int)i.v.size(); } }; // refused
struct Row { SV name; int n; }; // refused
static constexpr Row rows[] = {{"a", 1}, {"b", 2}};
int m31() { int t = 0; for (const Row &r : rows) t += (int)r.name.size(); return t; } // refused
int m32() { static constexpr Row rs[] = {{"a", 1}}; return rs[0].n; } // refused
int m34() { std::array<Row, 1> rs{{{"a", 1}}}; return rs[0].n; } // refused
int m35() { std::vector<Row> rs{{"a", 1}}; return rs[0].n; } // refused
Row m36() { return {"a", 1}; } // refused
int m38() { std::vector<SV> a{"x", "y"}; return (int)a.size(); } // refused
class __unsafe Tr { public: int *p; int n; }; // refused
int m39(int *q) { Tr t{nullptr, 1}; return t.n; } // refused
