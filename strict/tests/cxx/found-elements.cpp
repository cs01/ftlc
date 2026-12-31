// -std=c++23
// A smart pointer held by a container, pair, array, optional or variant is read unchecked, so an empty one is never made or stored there.
#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <iterator>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <span>
#include <stack>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>
using U = std::unique_ptr<int>;
using SP = std::shared_ptr<int>;
struct Slot { U _Nullable p; };
struct Holder { U p; explicit Holder(U q) : p(q ? std::move(q) : std::make_unique<int>(0)) {} };
U mk(); U _Nullable find(int k); SP _Nullable look(int k); void opt(U _Nullable &p);
int use(U p); int peek(const U &p); int maybe(U _Nullable p);
int def(U p = nullptr); // refused
void a1(std::vector<U> &v, std::vector<U> &w) { std::move(v.begin(), v.end(), std::back_inserter(w)); } // refused
void a2(std::vector<U> &v) { auto r = std::ranges::remove_if(v, [](const U &p) { return *p == 1; }); } // refused
void a3(std::vector<U> &v) { for (auto &x : v) x.reset(); } // refused
void a4(std::vector<U> &v) { for (auto &x : v) { U q = std::move(x); } } // refused
void a5(std::vector<U> &v) { auto &r = v[0]; r = nullptr; } // refused
void a6(std::vector<U> &v) { v.front() = find(1); } // refused
void a7(std::optional<U> &o) { if (o) *o = nullptr; } // refused
void a8(std::optional<U> &o) { if (o) o->reset(); } // refused
void a9(std::tuple<U, int> &t) { std::get<0>(t) = nullptr; } // refused
void b1(std::pair<int, U> &t) { auto &[a, b] = t; b = nullptr; } // refused
void b2(std::vector<U> &v) { U _Nullable n; v[0].swap(n); } // refused
std::pair<int, U> b3() { return {1, nullptr}; } // refused
void b4(std::vector<std::pair<int, U>> &v) { v.emplace_back(1, nullptr); } // refused
void b5(std::map<int, SP> &m) { m.insert({1, nullptr}); } // refused
void b6(std::vector<U> &v) { U n = find(1); v.push_back(std::move(n)); } // refused
void b7(std::vector<SP> &v, const std::weak_ptr<int> &w) { v.push_back(w.lock()); } // refused
void b8(std::vector<SP> &v) { std::generate(v.begin(), v.end(), [] { return SP(); }); } // refused
void b9(std::vector<SP> &v) { std::generate(v.begin(), v.end(), []() -> SP _Nullable { return look(1); }); } // refused
void c1(std::array<SP, 2> &a) { a.fill(nullptr); } // refused
void c2(std::vector<SP> &v) { v.insert(v.end(), 3, nullptr); } // refused
void c3(std::vector<SP> &v) { v.resize(5, nullptr); } // refused
void c4(std::queue<U> &q) { q.push(nullptr); } // refused
void c5(std::stack<U> &q) { q.emplace(); } // refused
int c6(const std::function<int(U)> &f) { return f(nullptr); } // refused
void c7(std::list<U> &v) { v.push_front(find(2)); } // refused
int c8() { std::variant<U, int> v = U(); return v.index(); } // refused
int c9() { std::tuple<U> t(find(1)); return *std::get<0>(t); } // refused
void d2(std::vector<U> &v) { opt(v[0]); } // refused
void d3(std::map<int, U> &m, int k) { peek(m[k]); } // refused
void d4(std::span<U> s) { s[0] = nullptr; } // refused
void d5(std::vector<U> &v) { std::vector<U> w(std::make_move_iterator(v.begin()), std::make_move_iterator(v.end())); } // refused
void d6(std::deque<U> &v) { v.resize(v.size() + 1); } // refused
int e1() { return use(nullptr); } // refused
int e2() { return use({}); } // refused
int e3() { return use(find(1)); } // refused
int e4(bool c) { return use(c ? mk() : nullptr); } // refused
int e5() { U e; return use(std::move(e)); } // refused
int e7() { Holder h(nullptr); return *h.p; } // refused
int e8() { auto a = std::make_unique<Holder>(find(1)); return *a->p; } // refused
int e9() { auto f = [](U p) { return *p; }; return f(nullptr); } // refused
int e6() { return def(); } // accepted, since the declaration is what is refused
void f3(std::vector<U> &v) { std::for_each(v.begin(), v.end(), [](U _Nullable &p) { p = nullptr; }); } // refused
void f4(std::vector<U> &v) { std::for_each(v.begin(), v.end(), [](U &p) { p = nullptr; }); } // refused
void f5(std::vector<U> &v) { std::for_each(v.begin(), v.end(), [](U &p) { p = mk(); }); } // accepted
int f6() { auto t = std::make_shared<std::vector<U>>(3); return t->size(); } // refused
int f7() { auto t = std::make_shared<std::vector<int>>(3); std::vector<std::vector<U>> w; w.emplace_back(); return t->size(); } // accepted
int f8() { std::vector<std::vector<U>> w; w.emplace_back(2); return w.size(); } // refused
U _Nullable &f1(std::vector<U> &v [[clang::lifetimebound]]) { return v[0]; } // refused
U &f2(std::vector<U> &v [[clang::lifetimebound]]) { return v[0]; } // accepted
int g1(const std::vector<U> &v) { int n = 0; for (const auto &p : v) n += *p; return n + (v.empty() ? 0 : *v[0] + peek(v[0])); } // accepted
int g2(std::vector<U> &v) { v[0] = mk(); v.push_back(mk()); v.emplace_back(mk()); v.insert(v.begin(), mk()); return *v.back(); } // accepted
int g3(std::map<int, U> &m) { m[1] = mk(); m.emplace(2, mk()); m.try_emplace(3, mk()); m.insert_or_assign(4, mk()); return *m.at(1); } // accepted
int g4(std::vector<U> &v) { U old = std::exchange(v[0], mk()); std::erase_if(v, [](const U &p) { return *p == 1; }); v.resize(0); return *old; } // accepted
int g5() { U p = find(1); std::vector<U> v; if (p) v.push_back(std::move(p)); return v.size(); } // accepted
int g6(std::vector<Slot> &v) { v.resize(3); v.emplace_back(); if (v[0].p) return 1; v[0].p = nullptr; return 0; } // accepted
int g7() { std::pair<int, U> t{1, mk()}; U q = std::move(t.second); return *q; } // accepted
int g8(bool c) { return use(mk()) + maybe(nullptr) + maybe(find(1)) + use(c ? mk() : std::make_unique<int>(2)); } // accepted
int g9() { if (U p = find(2)) return use(std::move(p)); return 0; } // accepted
int h1(U p) { return use(std::move(p)); } // accepted
int h2() { std::variant<int, U> v = 1; v.emplace<0>(2); v.emplace<1>(mk()); std::optional<U> o; o = mk(); o.emplace(mk()); return *o ? 1 : 0; } // accepted
int h3(std::vector<SP> &v, const SP &p) { v.assign(3, p); std::fill(v.begin(), v.end(), p); std::vector<SP> w(3, p); auto t = std::make_tuple(p, 1); return *v[0] + *w[0] + *std::get<0>(t); } // accepted
int h4(const std::vector<U> &v) { std::vector<SP> s; std::ranges::transform(v, std::back_inserter(s), [](const U &p) { return std::make_shared<int>(*p); }); return *s.at(0); } // accepted
