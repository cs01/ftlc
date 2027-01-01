// A check of an optional or _Nullable pointer stops counting when a call may have emptied it through another name.
// -std=c++23
#include <map>
#include <memory>
#include <optional>
#include <vector>
struct S { std::optional<int> o; int k = 0; };
void g(); // accepted
struct [[clang::lifetime_params(a)]] Keep {
  std::optional<int> &r [[clang::lifetime(a)]];
  explicit Keep(std::optional<int> &o [[clang::lifetimebound]]) : r(o) {}
  void clear() { r.reset(); } // accepted
};
int a1() { std::optional<int> o = 4; Keep k(o); if (!o) return 0; k.clear(); return *o; } // refused
int a2() { std::optional<int> o = 4; Keep k(o); if (!o) return 0; return *o; } // accepted
int a3() { std::optional<int> o = 4; std::optional<Keep> k; k.emplace(o); if (!o) return 0; k->clear(); return *o; } // refused
int a4() { std::optional<int> o = 4; std::vector<Keep> v; v.emplace_back(o); if (!o) return 0; v[0].clear(); return *o; } // refused
// Only code that is given the object can reach a member stored in it.
int b1(S &s) { if (s.o) { g(); return *s.o; } return 0; } // accepted
int b2(S &s, S &t) { if (s.o) { t.o.reset(); return *s.o; } return 0; } // refused
int b3(const S &s) { return *s.o; } // refused
int b4(std::vector<S> &v) { for (S &s : v) if (s.o) return *s.o; return 0; } // accepted
int b5(std::optional<int> o) { auto h = [&] { return o ? *o : 0; }; if (o) { h(); return *o; } return 0; } // accepted
int b6(std::optional<int> o) { auto h = [&] { o.reset(); return 0; }; if (o) { h(); return *o; } return 0; } // refused
// Elements are read unchecked, so none may be emptied, under any name.
using M = std::map<int, std::unique_ptr<int>>;
void c1(M &m) { for (auto &[k, p] : m) p.reset(); } // refused
void c2(M &m) { for (auto &x : m) x.second.reset(); } // refused
void c3(M &m) { for (auto &[k, p] : m) p = std::make_unique<int>(k); } // accepted
struct A { std::unique_ptr<int> p = std::make_unique<int>(1); };
void c4(std::vector<A> &v) { for (auto &[p] : v) p.reset(); } // refused
struct B { std::unique_ptr<int> _Nullable p; };
void c5(std::vector<B> &v) { for (auto &[p] : v) p.reset(); } // accepted
struct C { int a = 0; explicit C(int n) : a(n) {} };
int mk(); // accepted
int d1() { std::optional<C> o{std::in_place, 1}; try { o.emplace(mk()); } catch (...) {} return o->a; } // refused
int d2() { std::optional<C> o{std::in_place, 1}; o.emplace(mk()); return o->a; } // accepted
