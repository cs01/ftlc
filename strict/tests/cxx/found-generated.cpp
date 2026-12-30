// Reduced from programs that strict/gen-cxx.ts made: one per line, each with its correct twin.
#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

template <class T> void sink(const T &) {}
template <class T> void eat(T) {}
bool flip();
using Str = std::string;
using View = std::string_view;
using Ints = std::vector<int>;

// Members of a class template nothing calls, in an explicit instantiation, and lambdas in member initializers.
namespace g1 { template <class T> struct C { T z{}; const Str &f() { Str s = "a"; return s; } }; template struct C<int>; } // refused
namespace g2 { template <class T> struct C { T z{}; Str f() { Str s = "a"; return s; } }; template struct C<int>; } // accepted
namespace g3 { struct C { int n = [] { Ints v{1}; int &r = v[0]; v.push_back(2); return r; }(); }; } // refused
namespace g4 { struct C { int n = [] { Ints v{1}; v.push_back(2); return v[0]; }(); }; } // accepted

// A function-try-block, in each way it can be written.
namespace g5 { struct C { int z = 0; ~C() try { } catch (...) { } }; } // refused
namespace g6 { struct C { int z = 0; C() try : z(1) { } catch (...) { } }; } // refused
namespace g7 { struct C { int z = 0; C(); }; C::C() try { } catch (...) { } } // refused
namespace g8 { struct C { int z = 0; C() { try { z = 1; } catch (...) { } } }; } // accepted

// A lock whose scope ends before the method does, and one handed on.
namespace g9 { class C { std::mutex m_; int x_{}; public: void f() { { std::lock_guard<std::mutex> g(m_); } ++x_; } }; } // refused
namespace g10 { class C { std::mutex m_; int x_{}; public: void f(); }; void C::f() { { std::lock_guard<std::mutex> g(m_); } ++x_; } } // refused
namespace g11 { class C { std::mutex m_; int x_{}; public: void f(); }; void C::f() { std::lock_guard<std::mutex> g(m_); ++x_; } } // accepted
namespace g12 { class C { std::mutex m_; int x_{}; public: void f() { std::unique_lock<std::mutex> g(m_); { auto g2 = std::move(g); } ++x_; } }; } // refused
namespace g13 { class C { std::mutex m_; int x_{}; public: void f() { std::unique_lock<std::mutex> g(m_); { int g2 = x_; sink(g2); } ++x_; } }; } // accepted

// std::move and std::forward of a raw pointer.
namespace g14 { void f(int *p) { int *q = std::move(p); sink(*q); } } // refused
namespace g15 { void f(int *p) { eat(std::forward<int *>(p)); } } // refused
namespace g16 { void f(int *p) { int *q = p; sink(*q); } } // accepted
namespace g17 { template <class T> T id(T &&t) { return std::forward<T>(t); } int g() { return id(3); } } // accepted

// Library classes that are not on the list.
namespace g18 { void f() { int x = 1; std::reference_wrapper<int> r = x; sink(r.get()); } } // refused
namespace g19 { void f(std::reference_wrapper<int> r) { sink(r.get()); } } // refused
namespace g20 { void f(int &r) { sink(r); } } // accepted

// A class template made for a borrowing type, whose fields hold none.
namespace g21 { template <class T> struct C { int z = 0; }; void f(const C<int *> &c) { sink(c.z); } } // refused
namespace g22 { template <class T> struct C { int z = 0; }; void f() { C<View> c; sink(c.z); } } // refused
namespace g23 { template <class T> struct C { int z = 0; }; void f(const C<int> &c) { sink(c.z); } } // accepted
namespace g24 { template <class T> struct C { int z = 0; }; void f(const C<int (*)(int)> &c) { sink(c.z); } } // accepted

// A default argument that is a temporary.
namespace g25 { int f(const Str &s = "a") { return (int)s.size(); } } // refused
namespace g26 { int f(const Str &s = {}) { return (int)s.size(); } } // refused
namespace g27 { int f(const int &s = 3) { return s; } } // refused
namespace g28 { template <class T> int f(const T &s = T{}) { return (int)s.size(); } int g() { return f<Str>(); } } // refused
namespace g29 { const Str kd = "a"; int f(const Str &s = kd) { return (int)s.size(); } } // accepted
namespace g30 { int f(View s = "a") { return (int)s.size(); } } // accepted
namespace g31 { int f(std::span<const int> s = {}) { return (int)s.size(); } } // accepted

// A view of a temporary, given back by reference, and what a lambda called where it is written returns.
namespace g32 { void f() { Str o{"abc"}; auto p = std::make_pair(1, View(o)); sink(p.second.size()); } } // refused
namespace g33 { View mk(const View &x) { return x; } void f() { Str o{"abc"}; auto p = mk(View(o)); sink(p.size()); } } // refused
namespace g34 { void f() { Str o{"abc"}; View v = o; auto p = std::make_pair(1, v); sink(p.second.size()); } } // accepted
namespace g35 { void f() { const Str o{"abc"}; auto b = [&] { return View(o); }(); sink(b.size()); } } // refused
namespace g36 { void f() { const Str o{"abc"}; auto g = [&] { return View(o); }; auto b = g(); sink(b.size()); } } // accepted
namespace g37 { void f() { const Str o{"abc"}; sink([&] { return View(o); }().size()); } } // accepted

// What a named lambda may capture by reference, and one called where it is written.
namespace g38 { void f() { Str b; const Str &o = b; auto h = [&] { sink(o); }; h(); } } // refused
namespace g39 { void f() { std::pair<int, int> b{1, 2}; auto [o, z] = b; auto h = [&] { sink(o); }; h(); } } // refused
namespace g40 { void f() { Str b; auto h = [&b, n = 3] { sink(b); sink(n); }; h(); } } // refused
namespace g41 { void f() { Str b; auto h = [b, n = 3] { sink(b); sink(n); }; h(); } } // accepted
namespace g42 { void f(const Str &b) { auto h = [&b] { sink(b); }; h(); } } // accepted
namespace g43 { void f() { Str b; [&b] { sink(b); }(); } } // refused
namespace g44 { void f() { const Str b; [&b] { sink(b); }(); } } // accepted
namespace g45 { void f() { int b = 0; [&b] { ++b; }(); } } // accepted
namespace g46 { void f() { Str b; auto h = [&b] { sink(b); }; std::pair p(h, 1); sink(p.second); } } // refused
namespace g47 { void f() { Ints l{1}; int b = 0; std::erase_if(l, [&b](int x) { return x == b; }); std::ranges::for_each(l, [&](int x) { b += x; }); } } // accepted

// A capture that is moved from and used again.
namespace g48 { void f() { Str o{"abc"}; auto run = [&o] { eat(std::move(o)); sink(o); }; run(); } } // refused
namespace g49 { void f() { Str o{"abc"}; auto run = [&o] { eat(std::move(o)); o = "k"; sink(o); }; run(); } } // accepted
namespace g50 { void f() { auto run = [o = Str{"some"}]() mutable { auto g = [x = std::move(o)] { sink(x); }; g(); sink(o); }; run(); } } // refused
namespace g51 { void f() { auto r = [o = std::make_unique<int>(3)]() mutable { auto m = std::move(o); sink(o == nullptr); sink(m == nullptr); }; r(); } } // refused
namespace g52 { void f() { auto r = [o = std::make_unique<int>(3)]() mutable { auto m = std::move(o); sink(m == nullptr); }; r(); } } // accepted

// A thread built inside a container.
namespace g53 { void f() { std::vector<std::jthread> ts; int x = 0; ts.emplace_back([&x] { sink(x); }); } } // refused
namespace g54 { void f() { std::vector<std::jthread> ts; int x = 0; ts.emplace_back([x] { sink(x); }); } } // accepted

// A std::function inside another library object, in a field.
namespace g55 { struct A { std::vector<std::function<void()>> v; }; } // refused
namespace g56 { struct A { std::function<void()> v; }; } // accepted

// Replaced by itself.
namespace g57 { void f() { Ints o{1}; eat(std::exchange(o, std::move(o))); } } // refused
namespace g58 { void f() { Ints o{1}; eat(std::exchange(o, Ints{2})); } } // accepted

// Specializations are given what the use says, not what their pattern found in it.
namespace g59 { template <class T> struct C { }; template <class T> struct C<T *> { int z = 0; }; void f(C<int *> &c) { sink(c.z); } } // refused
namespace g60 { template <class T> struct C { }; template <> struct C<int *> { int z = 0; }; void f(C<int *> &c) { sink(c.z); } } // refused
namespace g61 { template <class T> struct C { }; template <> struct C<int> { int z = 0; }; void f(C<int> &c) { sink(c.z); } } // accepted

// A smart pointer moved through a second name for it.
namespace g62 { void f() { std::unique_ptr<int> b = std::make_unique<int>(3); auto &o = b; auto m = std::move(o); sink(m == nullptr); } } // refused
namespace g63 { void f() { std::unique_ptr<int> b = std::make_unique<int>(3); auto m = std::move(b); sink(m == nullptr); } } // accepted

// A copy parameter that is moved from as the object of a call.
namespace g64 { int f(std::optional<Str> e) { Str s = std::move(e).value(); return (int)e->size(); } } // refused
namespace g65 { int f(std::optional<Str> e) { if (!e) return 0; Str s = std::move(e).value(); return (int)s.size(); } } // accepted

// A generic lambda's body, which is checked with what its captures refer to.
namespace g66 { void f() { Ints o{1}; auto h = [&](auto) { int &r = o[0]; o.push_back(2); sink(r); }; h(1); } } // refused
namespace g67 { void f() { Ints o{1}; auto h = [&](auto) { o.push_back(2); int &r = o[0]; sink(r); }; h(1); } } // accepted
namespace g68 { void f() { Ints o{1}; auto h = [&](auto) { auto m = std::move(o); sink(m); sink(o.size()); }; h(1); } } // refused
namespace g69 { void f() { Ints o{1}; auto h = [&](auto) { auto m = std::move(o); o = {}; sink(m); sink(o.size()); }; h(1); } } // accepted
namespace g70 { void f() { Ints o{1}; auto h = [o](auto) mutable { auto m = std::move(o); sink(m); sink(o.size()); }; h(1); } } // refused

// A lambda that copies a pointer, and one that refers to another's init-capture.
namespace g71 { void f() { Str s = "a"; auto a = s.c_str(); auto g = [a] { return *a; }; sink(g()); } } // refused
namespace g72 { void f() { auto run = [o = Str{"text"}]() mutable { auto lg = [&] { sink(o); }; lg(); }; run(); } } // refused

// An index before its array.
namespace g73 { void f(int *p) { sink(1[p]); } } // refused

// A raw pointer out of a shared one.
namespace g74 { void f() { std::shared_ptr<int> o = std::make_shared<int>(3); auto b = o.get(); sink(b == nullptr); } } // refused
namespace g75 { void f() { std::shared_ptr<const int> o = std::make_shared<const int>(3); auto b = o.get(); sink(*b); } } // accepted

// An iterator that does not know its end: compared and assigned, nothing else.
namespace g76 { void f(std::map<int, int> &o) { auto i = o.find(1); ++i; sink(i == o.end()); } } // refused
namespace g77 { void f(std::map<int, int> &o) { auto i = o.find(1); auto j = std::move(i); sink(j == o.end()); } } // refused
namespace g78 { void f(std::map<int, int> &o) { auto i = o.find(1); sink(i == o.end()); } } // accepted
namespace g79 { void f(Ints &o) { auto i = o.begin(); ++i; sink(i == o.end()); } } // accepted

// An element given to a library class that keeps it.
namespace g80 { void f() { std::optional<std::unique_ptr<int>> u{std::make_unique<int>(3)}; eat(std::tuple<std::unique_ptr<int>>(std::move(u.value()))); } } // refused
namespace g81 { void f() { std::unique_ptr<int> u = std::make_unique<int>(3); eat(std::tuple<std::unique_ptr<int>>(std::move(u))); } } // accepted

// What other owners of a std::shared_ptr may change is reached one number or method at a time.
namespace g82 { void f(std::shared_ptr<std::map<int, int>> o) { eat(std::move(*o)); } } // refused
namespace g83 { void f(std::shared_ptr<std::string> o) { sink(*o); } } // refused
namespace g84 { void f(std::shared_ptr<std::string> o) { std::string_view v = *o; sink(v); } } // refused
namespace g85 { struct D { std::string s; }; void f(std::shared_ptr<D> o) { sink(o->s); } } // refused
namespace g86 { void f(std::shared_ptr<std::vector<int>> o) { for (int x : *o) sink(x); } } // refused
namespace g87 { void f(std::shared_ptr<std::vector<int>> o) { sink(o->at(0)); } } // refused
namespace g88 { void f(std::shared_ptr<std::map<int, int>> o) { sink(o->at(1)); } } // refused
namespace g89 { void f(std::shared_ptr<const std::string> o) { sink(*o); } } // accepted
namespace g90 { void f(std::shared_ptr<std::vector<int>> o) { sink(o->size()); } } // accepted
namespace g91 { struct D { int n = 1; }; void f(std::shared_ptr<D> o) { int x = o->n; sink(x); } } // accepted

// _Nullable on a function template, on a result used where it is called, and in one arm of a condition.
namespace g92 { template <class T> void f(T *_Nullable o) { sink(*o); } template void f<int>(int *_Nullable o); } // refused
namespace g93 { template <class T> void f(T *_Nullable o) { if (o) sink(*o); } template void f<int>(int *_Nullable o); } // accepted
namespace g94 { template <class T> T *_Nullable k(T *o) { return o; } void f(int *p) { sink(*k(p)); } } // refused
namespace g95 { int *_Nullable k(int *o); void f(int *p) { const int &x = *k(p); sink(x); } } // refused
namespace g96 { int *k(int *o); void f(int *p) { const int &x = *k(p); sink(x); } } // accepted
namespace g97 { void f(bool b, int *_Nullable p, int *q) { sink(*(b ? p : q)); } } // refused
namespace g98 { void f(bool b, int *p, int *q) { sink(*(b ? p : q)); } } // accepted

// What a function of the unit returns can be anywhere in its argument, at any depth; so can what a lambda returns.
namespace g99 { char &h(std::vector<std::string> &v [[clang::lifetimebound]]); void f(std::vector<std::string> &v) { auto &b = h(v); v[0].clear(); sink(b); } } // refused
namespace g100 { char &h(std::vector<std::string> &v [[clang::lifetimebound]]); void f(std::vector<std::string> &v) { v[0].clear(); auto &b = h(v); sink(b); } } // accepted
namespace g101 { void f(std::optional<Ints> o) { if (!o) return; auto g = [&]() -> auto & { return o.value().front(); }; auto &b = g(); o.value().clear(); sink(b); } } // refused
namespace g102 { void f(std::array<Str, 2> o) { auto g = [&]() -> auto & { return o.front().front(); }; auto &b = g(); o = {}; sink(b); } } // refused
namespace g103 { void f(std::array<Str, 2> o) { auto g = [&]() -> auto & { return o.front().front(); }; o = {}; auto &b = g(); sink(b); } } // accepted

// The deduced result of a generic lambda.
namespace g104 { void f() { auto l = [](auto w, Str o) { sink(w); View r = o; return r; }; (void)l(1, Str("a")); } } // refused
namespace g105 { void f() { auto l = [](auto w) { sink(w); Str o = "a"; View r = o; return r; }; (void)l(1); } } // refused
namespace g106 { void f() { auto l = [](auto w, Str o) { sink(w); return o; }; (void)l(1, Str("a")); } } // accepted
