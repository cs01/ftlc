// -std=c++23
// An optional says in its type that it may be empty: reading it needs a check, wherever it came from.
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>
using O = std::optional<int>;
O make(int n) { return n ? O(n) : std::nullopt; }
void clear(O &o) { o.reset(); }
int size(const O &o) { return o ? *o : 0; }
int a1(O p) { return *p; } // refused
int a2(const O &p) { return *p; } // refused
int a3(O &p) { return *p; } // refused
int a4(O &&p) { return *p; } // refused
int a5(O p) { O q = p; return *q; } // refused
int a6() { O o = 3; clear(o); return *o; } // refused
int a7() { auto g = [](O o) { return *o; }; return g({}); } // refused
template <class T> T get(std::optional<T> o) { return *o; } // refused
int a8() { return get<int>({}); }
int a9(O p) { O o = 1; std::swap(o, p); return *o; } // refused
int b1(O p) { O o = 1; o.swap(p); return *o; } // refused
int b2(O p) { const O &q = p; return *q; } // refused
int b3(int n) { return *make(n); } // refused
int b4(O p) { return *std::move(p); } // refused
int b5(O a, O b, bool c) { return *(c ? a : b); } // refused
int b6(const std::vector<O> &v) { return *v.at(0); } // accepted
int b7(std::vector<O> &v) { int s = 0; for (auto &o : v) s += *o; return s; } // refused
int b8(O p, const std::function<void(O &)> &g) { if (!p) return 0; g(p); return *p; } // refused
int b9(const std::optional<std::string> &p) { return int(p->size()); } // refused
struct S { O o; int k() const { return *o; } }; // accepted
int c1(const std::optional<std::string> &p) { if (p) return int(p->size()); return 0; } // accepted
int c2(O p) { if (!p.has_value()) return 0; return *p; } // accepted
bool c3(const O &p) { return p && *p > 3; } // accepted
int c4(O p) { return p.value_or(1) + p.value(); } // accepted
int c5(O p) { if (p == std::nullopt) return 0; return *p; } // accepted
int c6(O p) { if (std::nullopt != p) return *p; return 0; } // accepted
void c7(O &p) { p = 3; int x = *p; p = x + 1; } // accepted
int c8(O &p) { p.emplace(4); return *p; } // accepted
int c9(O p) { if (!p) return 0; int n = size(p); return *p + n; } // accepted
std::string d1(std::optional<std::string> p) { if (!p) return ""; return std::move(*p); } // accepted
int d2(std::vector<O> &v) { int s = 0; for (auto &o : v) if (o) s += *o; return s; } // accepted
int d3(O p) { int s = 0; while (p) { s += *p; p = make(s); } return s; } // accepted
int d4() { return *std::make_optional(3); } // accepted
int d5(O p) { if (!p) return 0; return *std::move(p); } // accepted
struct T { O o; int k() const { return o ? *o : 0; } }; // accepted
int d6(O p, const std::function<void(const O &)> &g) { if (!p) return 0; g(p); return *p; } // accepted
int d7(O p, const std::function<void(O)> &g) { if (!p) return 0; g(p); return *p; } // accepted
int d8(std::unique_ptr<int> p, const std::function<void(const std::unique_ptr<int> &)> &g) { g(p); return *p; } // accepted
int d9(std::unique_ptr<int> p, const std::function<void(std::unique_ptr<int> &)> &g) { g(p); return *p; } // refused
int e1(O p) { O o = 1; std::swap(o, p); return *p; } // accepted
int e2(const std::function<void(std::unique_ptr<int> &)> &g) { std::unique_ptr<int> p; g(p); return 0; } // refused
void e3(std::unique_ptr<int> &p, const std::function<void(std::unique_ptr<int> &)> &g) { g(p); } // refused
struct V { std::unique_ptr<int> p = std::make_unique<int>(1); void go(const std::function<void(std::unique_ptr<int> &)> &g) { g(p); } }; // refused
int e4(std::vector<O> &v) { auto o = v[0]; return *o; } // refused
int e5(std::vector<O> &v) { auto &o = v[0]; return *o; } // refused
int e6(std::vector<O> &v) { return v[0] ? *v[0] : 0; } // accepted
int e7(std::vector<O> &v) { auto &o = v[0]; if (!o) return 0; return *o; } // accepted
int e8(const S &s) { O o = s.o; return *o; } // accepted
