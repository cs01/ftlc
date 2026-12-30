// Two borrows of one container, one inside the other, and what a const method can write through a view it holds.
#include <algorithm>
#include <array>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
struct Node { std::vector<Node> children; int value = 42; };
using V = std::span<Node>; using C = std::vector<V>; using VN = std::vector<Node>;
class One { std::span<Node> a; public: explicit One(std::span<Node> x) : a(x) {} void use(std::span<Node> b) const; void touch() const; void mut(); int plain(std::span<const Node> b) const; int num(int k) const; int cr(const VN &k) const; };
void sink(C views); int count(const C &views); void one(V a); int rd(std::span<const Node> a);
void t1(VN &a) { C d; d.push_back(V(a[0].children)); C c; c.push_back(V(a)); std::swap(c, d); } // refused
void t2(VN &a) { C d; d.push_back(V(a[0].children)); C c; c.push_back(V(a)); (void)std::exchange(c, d); } // refused
int t3(VN &a) { C d; d.push_back(V(a[0].children)); C c; c.push_back(V(a)); c.clear(); return count(d); } // accepted
int t4(VN &a) { C d; d.push_back(V(a[0].children)); one(V(a)); return count(d); } // refused
int t5(VN &a) { C d; d.push_back(V(a[0].children)); C c; c.push_back(V(a)); sink(c); return count(d); } // refused
void t6(VN &r) { One o{V(r)}; o.use(V(r[0].children)); } // refused
void t6b(VN &r) { One o{V(r)}; V x(r[0].children); o.use(x); } // refused
int t6c(VN &r) { One o{V(r)}; return o.plain(r[0].children); } // refused
void t6d(VN &r, VN &s) { One o{V(r)}; o.use(V(s[0].children)); } // accepted
void t7(VN &v) { v.push_back(v[0].children[0]); } // refused
void t8(VN &a) { C v; v.emplace_back(a); v.emplace_back(a); } // refused
void t8b(VN &a) { C v; v.push_back(a); v.push_back(a); } // refused
void t8c(VN &a) { std::deque<V> v; v.emplace_back(a); v.emplace_back(a); } // refused
void t8d(VN &a) { std::deque<V> v; v.emplace_front(a); v.emplace_front(a); } // refused
void t8e(VN &a) { C v; v.emplace_back(a.begin(), a.end()); v.emplace_back(a); } // refused
void t8f(VN &a, VN &b) { C v; v.emplace_back(a); v.emplace_back(b); } // accepted
void t8g(VN &a) { std::vector<std::span<const Node>> v; v.emplace_back(a); v.emplace_back(a); } // accepted
void t8h(VN &a) { C v; v.emplace(v.begin(), a); v.emplace(v.begin(), a); } // refused
void t9(std::array<Node, 1> &r) { std::array<V, 2> x{V(r), V(r[0].children)}; (void)x; } // refused
void t9b(std::array<Node, 1> &r) { (void)std::array<V, 2>{V(r), V(r[0].children)}; } // refused
void t9c(VN &r) { (void)std::array<V, 2>{V(r), V(r[0].children)}; } // refused
void t9d(VN &r, VN &s) { (void)std::array<V, 2>{V(r), V(s[0].children)}; } // accepted
void t9e(VN &r) { (void)std::array<V, 2>{r, r}; } // refused
void t10(std::vector<VN> &g) { C v; for (auto &x : g) { v.push_back(V(x)); g.push_back(VN()); } } // refused
void t10b(std::vector<VN> &g) { C v; for (auto &x : g) v.push_back(V(x)); } // accepted
void t10c(std::vector<VN> &g) { C v; for (std::size_t i = 0; i < g.size(); ++i) { v.push_back(V(g[i])); } } // refused
void t10d(std::vector<VN> &g) { C v; for (std::size_t i = 0; i < 3; ++i) { g.push_back(VN()); v.push_back(V(g[i])); } } // refused
class Rd { std::span<const Node> a; public: explicit Rd(std::span<const Node> x) : a(x) {} void touch() const; int plain(std::span<const Node> b) const; };
struct Ref { Node &n; explicit Ref(Node &x [[clang::lifetimebound]]) : n(x) {} void touch() const; int len(const Node &o) const; };
int k1(VN &r) { V x(r[0].children); One o{V(r)}; o.touch(); return x[0].value; } // refused
int k2(VN &r) { V x(r[0].children); One o{V(r)}; o.mut(); return x[0].value; } // refused
int k3(VN &r) { V x(r[0].children); One o{V(r)}; return o.plain(x); } // refused
int k4(VN &r) { One o{V(r)}; return o.plain(r); } // refused
int k5(VN &r) { One o{V(r)}; return o.num(r[0].value); } // accepted
int k6(VN &r) { One o{V(r)}; return o.cr(r); } // refused
int k7(VN &r) { One o{V(r)}; return o.cr(r[0].children); } // refused
int k8(VN &r) { Rd o{r}; return o.plain(r[0].children); } // accepted
int k9(VN &r) { V x(r[0].children); Rd o{r}; o.touch(); return x[0].value; } // accepted
int m1(Node &r) { V x(r.children); Ref o(r); o.touch(); return x[0].value; } // refused
int m2(Node &r) { Ref o(r); return o.len(r); } // refused
int m3(Node &r) { Ref o(r); return o.len(r.children[0]); } // refused
int m4(Node &r, Node &s) { Ref o(r); return o.len(s); } // accepted
void p1(VN &v) { v.push_back(v[0].children[0]); } // refused
void p2(VN &v) { v.push_back(v[0]); } // accepted
void p3(VN &v) { v.push_back(v.back()); } // accepted
void p4(VN &v) { v.push_back(v.back().children.front()); } // refused
void p5(VN &v, VN &w) { v.push_back(w[0].children[0]); } // accepted
void p6(VN &v) { v.insert(v.begin(), v[0].children[0]); } // refused
void p7(VN &v) { v.emplace_back(v[0].children[0]); } // refused
void p8(std::deque<Node> &v) { v.push_back(v[0].children[0]); } // refused
struct P { std::string s; int n = 0; };
void p9(std::vector<P> &v, std::vector<std::string> &o) { o.push_back(v[0].s); } // accepted
void p10(std::vector<std::vector<std::string>> &v) { v[0].push_back(v[1][0]); } // accepted
void p11(std::vector<std::vector<std::string>> &v) { v[0].push_back(v[0][0]); } // accepted
struct T { std::string s; std::vector<std::string> v; };
void p12(T &t) { t.v.push_back(t.s); } // accepted
void p13(VN &v) { v[0].children.push_back(v[0]); } // refused
void p14(VN &v) { v[0].children.push_back(v[0].children[0].children[0]); } // refused
void r1(VN &a, VN &b) { std::vector<std::span<const Node>> v; v.push_back(a); v.push_back(a[0].children); v.emplace_back(b); } // accepted
