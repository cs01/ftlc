// -std=c++23
// What is not lent, freed or read past its end: a number given by value, an owner of values to a function that calls itself, and a write through a view that only reads.
#include <algorithm>
#include <cstdio>
#include <expected>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>
#include <utility>
#include <system_error>
#include <vector>
struct Node { std::vector<Node> children; int n = 0; };
const Node &at(const Node &root, const std::vector<std::size_t> &path) { // accepted
    if (path.empty()) return root;
    std::vector<std::size_t> rest(path.size() - 1);
    return at(root.children[path[0]], rest); // accepted
}
const Node &last(const Node &root, const Node &other) { if (root.n) return root; Node local; return last(root, local); } // refused
std::expected<int, std::string> half(int v) { if (v % 2) return std::unexpected(std::string("odd")); return v / 2; } // accepted
void put(std::vector<std::string_view> &out, std::string_view s [[clang::lifetime_capture_by(out)]]) { out.push_back(s); }
size_t c1() { std::string a = "abc"; std::vector<std::string_view> v; put(v, a); put(v, a); return v.size(); } // accepted
size_t c2() { std::string a = "abc"; std::vector<std::string_view> v; put(v, a); a.clear(); return v.size(); } // refused
size_t f1(const std::string &s) { std::vector<std::string> v; v.push_back(s); return v.begin()->size(); } // accepted
size_t f2(const std::string &s) { std::vector<std::string> v; v.push_back(s); v.clear(); return v.begin()->size(); } // refused
struct Link { std::unique_ptr<Link> _Nullable next; };
void pop(std::unique_ptr<Link> _Nullable &h) { if (h) h = std::move(h->next); } // accepted
struct [[clang::lifetime_params(key, val)]] Entry {
    [[clang::lifetime(key)]] std::string_view k;
    [[clang::lifetime(val)]] std::string_view v;
    [[clang::lifetimes(key = a, val = b)]] Entry(std::string_view a, std::string_view b) : k(a), v(b) {}
};
[[clang::lifetimes(key = a, val = b)]] Entry make(const std::string &a, const std::string &b) { return Entry(a, b); }
size_t l1(const std::string &o) { Entry e = make(o, std::string("a")); Entry c = e, d = make(o, o); d = c; return d.k.size(); } // accepted
size_t l2(const std::string &o) { Entry e = make(o, std::string("a")); Entry c = e, d = make(o, o); d = c; return d.v.size(); } // refused
int t1() { const char text[] = "hello"; return std::puts(text); } // accepted
int t2() { const char text[] = {'a', 'b'}; return std::puts(text); } // refused
int t3() { char text[] = "ab"; text[2] = 'c'; return std::puts(text); } // refused
void i1(std::vector<std::string> &v) { v.emplace(v.begin(), "b"); } // accepted
void i2(std::vector<std::string> &v) { const char text[] = {'a', 'b'}; v.emplace(v.begin(), text); } // refused
bool b1(std::optional<std::string> a, std::string x) { return !a || (a->size() == 1 && a->substr(0) != "b" && a->size() < x.size()); } // accepted
bool b2(std::optional<std::string> a, std::string x) { return (a || x.substr(1) != "b") && a->size() < x.size(); } // refused
struct Fd { int n = -1; explicit Fd(int k) : n(k) {} Fd(Fd &&o) : n(std::exchange(o.n, -1)) {} ~Fd() {} };
void v1(std::vector<Fd> &v) { for (int i = 0; i < 4; ++i) v.push_back(Fd(i)); } // accepted
int v2(std::vector<Fd> &v) { Fd &r = v[0]; v.push_back(Fd(1)); return r.n; } // refused
void v3(std::vector<Fd> &v) { for (int i = 0; i < 4; ++i) v.push_back(std::move(v[0])); } // refused
int g1(int n) { auto il = {n, n, n}; int t = 0; for (int x : il) t += x; return t; } // accepted
int g2(int n) { std::initializer_list<int> il; il = {n, n, n}; return int(il.size()); } // refused
int g3(int n) { std::initializer_list<int> il; { std::initializer_list<int> in = {n, n}; il = in; } return int(il.size()); } // refused
std::unexpected<std::string_view> why(const std::string &s);
std::expected<int, std::string_view> u1(const std::string &s) { return why(s); } // accepted
std::expected<int, std::string_view> u2() { std::string s = "a"; return why(s); } // refused
size_t w1(std::string s) { std::string_view a = s; std::optional<std::string_view> o; o = s; return a.size() + o->size(); } // accepted
size_t w2(std::string s) { std::string_view a = s; std::optional<std::string> o; o = std::move(s); return a.size() + o->size(); } // refused
// Found in argparse.
bool c3(std::string_view s) { auto cut = [=](std::string_view t) { return t.substr(1); }; auto end = [=](std::string_view t) { return t.size() && cut(cut(t)).empty(); }; if (s.size()) s = cut(s); return end(s); } // accepted
size_t c4(std::string s) { std::string_view a = s; auto cut = [=](std::string_view t) { return t.substr(1); }; a = cut(a); s.clear(); return a.size(); } // refused
std::string y1(bool b, std::ostream &o) { o << (b ? "" : "x"); auto w = o.width(); o.width(w); return b ? "1" : "0"; } // accepted
std::string y2(bool b, const char *p) { return b ? "1" : p; } // refused
struct Act { int n = 0; int operator()(int k) { return n += k; } };
void f3(std::vector<Act> &v) { v.push_back(Act{1}); } // accepted
void f4() { std::function<int(int)> f = Act{1}; } // refused
struct Part { std::string a; std::optional<std::string> o; std::vector<Part> v; std::map<std::string, int> m; ~Part() = default; };
void m1(std::vector<Part> &v, const Part &p) { Part c = p; v.push_back(std::move(c)); } // accepted
void m2(std::vector<Part> &v, const Part &p) { Part c = p; for (int i = 0; i < 2; ++i) v.push_back(std::move(c)); } // refused
void both(Part a, Part b) {}
void m3(const Part &p) { Part c = p; both(std::move(c), c); } // refused
void m4(const std::vector<std::string> &in, std::vector<std::string> &s) { for (const auto &x : in) { std::string o = x.substr(0, 1); if (o.size()) { s.push_back(std::move(o)); continue; } } } // accepted
// Positions named by what they come from.
void p1(std::unique_ptr<std::vector<int>> &g) { std::sort(g->begin(), g->end()); } // accepted
void p0(std::vector<std::vector<int>> &g, size_t i) { std::sort(g[i].begin(), g[i].end()); } // refused
void p2(std::vector<std::vector<int>> &g, size_t i) { std::sort(g[i].begin(), g[0].end()); } // refused
void p3(std::vector<std::vector<int>> &g, size_t i) { std::sort(g[i++].begin(), g[i].end()); } // refused
void p4(std::vector<int> &v) { v.insert(std::ranges::next(v.begin(), 1, v.end()), 5); } // accepted
void p5(std::vector<int> &v, std::vector<int> &w) { v.insert(std::ranges::next(v.begin(), 1, w.end()), 5); } // refused
void p6(std::vector<int> &v) { v.erase(std::ranges::next(v.begin(), 1, v.end())); } // refused
// A number copied into the part of the class that holds numbers.
std::expected<int, std::error_code> n1(int v) { return v / 2; } // accepted
std::expected<int, std::string_view> n2(int v, std::string_view why) { if (v % 2) return std::unexpected(why); return v / 2; } // accepted
std::expected<int, std::string_view> n3(int v) { std::string s = "odd"; if (v % 2) return std::unexpected(std::string_view(s)); return v / 2; } // refused
