// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <list>
#include <array>
#include <map>
#include <optional>
#include <memory>
#include <memory_resource>
#include <string>
#include <vector>
using V = std::pmr::vector<int>; using A = std::pmr::monotonic_buffer_resource;
V a1() { A arena; V v(&arena); return v; } // refused
V a2() { A arena; return V(&arena); } // refused
V a3() { A arena; V v(&arena); return std::move(v); } // refused
struct H { V v; };
void b1() { A arena; H h{V(&arena)}; } // refused
void b2(V x); void b3() { A arena; b2(V(&arena)); } // refused
std::pmr::string b6() { A arena; std::pmr::vector<std::pmr::string> v(&arena); v.emplace_back("x"); auto &r = v[0]; std::pmr::string s = std::move(r); return s; } // refused
V b8() { A arena; V v(&arena); auto f = [&] { return std::move(v); }; return f(); } // refused
V b9() { A arena; V v(&arena); auto f = [w = std::move(v)] { return w; }; return f(); } // refused
std::unique_ptr<V> c1() { A arena; return std::make_unique<V>(&arena); } // refused
std::optional<V> c2() { A arena; V v(&arena); return std::optional<V>(std::move(v)); } // refused
std::pair<V, int> c3() { A arena; V v(&arena); return {std::move(v), 1}; } // refused
void c4() { A arena; V v(&arena); { arena.release(); } } // refused
int c6() { A o; A arena(&o); V v(&arena); o.release(); return 1; } // refused
V d1(bool b) { A arena; V v(&arena), w; return b ? std::move(v) : std::move(w); } // refused
V d2() { A arena; V v = V(V(&arena)); return v; } // refused
V d3(std::pmr::memory_resource *r [[clang::lifetimebound]]) { return V(r); }
V d4() { A arena; return d3(&arena); } // refused
struct G { V v; G(V x) : v(std::move(x)) {} };
G d6() { A arena; V v(&arena); return G(std::move(v)); } // refused
V d8() { A arena; V v(&arena); return V(std::move(v), std::pmr::get_default_resource()); } // refused
struct M1 { V v; std::pmr::memory_resource &r; }; // refused
struct Mine : std::pmr::memory_resource { void *do_allocate(std::size_t, std::size_t) override; void do_deallocate(void *, std::size_t, std::size_t) override; bool do_is_equal(const std::pmr::memory_resource &) const noexcept override; }; // refused
int e1() { std::pmr::polymorphic_allocator<int> a; return 0; } // refused
std::array<V, 1> e2() { A arena; return {V(&arena)}; } // refused
void e6(A &a) { V v(&a); } // refused
void e8() { auto a = std::make_unique<A>(); V v(a.get()); } // refused
void e9() { A a; std::pmr::memory_resource *r = &a; V v(r); } // refused
void f2() { A a; V v(&a); std::vector<V> o; o.emplace_back(&a); } // refused
void f4() { A a; std::map<int, V> o; o[1] = V(&a); } // refused
void f5() { A a; std::map<int, V> o; o.emplace(1, V(&a)); } // refused
void f6() { A a; std::pmr::string s(&a), t; s.swap(t); std::swap(s, t); } // refused
V g1() { A a; V v(&a); V &r = v; return std::move(r); } // refused
std::pmr::string g2() { A a; std::pmr::string s("a", &a); return s + "b"; } // refused
std::pmr::string g3() { A a; std::pmr::string s("a", &a); return s.substr(0); } // refused
std::pmr::string g4() { A a; std::pmr::string s("a", &a); return std::move(s) + "b"; } // refused
std::vector<V> h1() { std::vector<V> o; return o; } // refused
void h3(const std::vector<V> &o) {} // refused
struct H4 { std::vector<V> o; }; // refused
void h5() { std::optional<V> o; std::pair<V, int> p; std::map<int, V> m; std::unique_ptr<V> q; std::array<V, 2> a; } // refused
void h6(std::vector<V> o) {} // refused
void h7() { std::optional<V> o; } // refused
void h8() { std::map<int, V> m; } // refused
void h9() { std::unique_ptr<V> m; } // refused
void i1() { std::array<V, 2> a; } // refused
void i2() { std::pair<V, int> p; } // refused
void i3() { std::tuple<V, int> p; } // refused
std::optional<V> i4() { return V(); } // refused
