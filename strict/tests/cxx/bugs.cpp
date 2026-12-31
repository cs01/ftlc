// One bug a line, written with the built-in library.
#include <algorithm>
#include <array>
#include <deque>
#include <functional>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <variant>
#include <vector>

int k1() { std::string_view w; std::string s = "a"; auto f = [&] { w = s; }; f(); s = "bbbb"; return (int)w.size(); } // refused
struct A { std::vector<int> v; int &first() { return v[0]; } const std::string &nm() const { return name; } std::string name; void grow() { v.push_back(1); } };
int k2() { A a; a.grow(); int &r = a.first(); a.grow(); return r; } // refused
int k3() { A a; const std::string &r = a.nm(); a = A(); return (int)r.size(); } // refused
const std::string &k4() { A a; return a.nm(); } // refused
int k5(std::vector<A> &v) { int &r = v[0].v[0]; v[0].v.push_back(1); return r; } // refused
int k6(std::vector<A> &v) { A &r = v[0]; v.push_back(A()); return r.v[0]; } // refused
int k7(std::map<std::string, std::vector<int>> &m) { auto &r = m["a"]; m.clear(); r.push_back(1); return 0; } // refused
int k8(std::unordered_map<std::string, int> &m) { for (auto &[k, v] : m) if (v) m[k + "x"] = 1; return 0; } // refused
int k10(std::vector<int> &v) { for (int &x : v) if (x) { v.clear(); x = 1; break; } return 0; } // refused
void helper(std::vector<int> &v, const int &x) { v.push_back(x); }
int k11(std::vector<int> &v) { helper(v, v[0]); return 0; } // refused
int k16(std::vector<std::string> &v) { v.resize(10, v[0]); return 0; } // refused
int k17(std::vector<int> &v) { v.assign(10, v[0]); return 0; } // refused
int k18(std::vector<std::string> &v) { v.erase(v.begin()); return 0; } // refused, stricter than Safe C++
std::string_view k19(const std::string &a, bool b) { return b ? std::string_view(a) : std::string_view("x"); }
std::string_view k20(const std::string &a, bool b) { return b ? a : std::string("x"); } // refused
int k21() { std::string_view w = k19("abc", true); return (int)w.size(); } // refused
int k22() { std::string_view w = k19(std::string("abc"), true); return (int)w.size(); } // refused
struct P { std::unique_ptr<int> p; };
int k23(P &a) { int &r = *a.p; a.p = nullptr; return r; } // refused
int k24(P a) { P b = std::move(a); return *a.p; } // refused
int k25(std::vector<std::unique_ptr<int>> v) { auto p = std::move(v[0]); return *v[0]; } // refused
int k26(std::unique_ptr<int> p) { auto q = std::move(p); if (p) return *p; return *q; } // refused
int k27() { std::weak_ptr<int> w; { auto p = std::make_shared<int>(1); w = p; } auto q = w.lock(); return *q; } // refused
int k29() { const int &r = *std::make_shared<const int>(1); return r; } // refused
int k30() { const std::string &r = std::string("a").append("b"); return (int)r.size(); } // refused
std::vector<int> mk();
struct H { std::vector<int> d; const std::vector<int> &get() const { return d; } }; H mh();
int k34() { for (int x : mh().get()) if (x) return 1; return 0; } // accepted
int k35() { std::vector<int> v{1}; std::span<const int> s{v.data(), 10}; return s[5]; } // refused
int k36() { std::string_view w("abc", 10); return w[5]; } // refused
int k38() { int a[3] = {1, 2, 3}; return *(std::begin(a) + 5); } // refused
int k39() { std::array<int, 3> a{}; int *p = a.data(); return p[5]; } // refused
int k40() { std::vector<int> v{1}; auto [it, x] = std::pair(v.begin(), 1); v.clear(); return x; } // refused
int k41() { std::set<int> s; auto [it, ok] = s.insert(1); s.clear(); return *it; } // refused
int k42() { std::list<int> l{1}; auto it = l.begin(); l.clear(); return it == l.end(); } // refused
int k43() { std::vector<int> v{1}; auto f = [r = std::span<int>(v)] { return r[0]; }; v.push_back(2); return f(); } // refused
int k44() { std::vector<std::function<int()>> v; for (int i = 0; i < 3; ++i) v.push_back([&i] { return i; }); return v[0](); } // refused
int k45() { std::string s = "x"; std::optional<std::string_view> o = s; s = "yy"; return (int)o->size(); } // refused
int k46() { std::string s = "x"; std::optional<std::string_view> o; o.emplace(s); s = "yy"; return (int)o->size(); } // refused
int k47() { std::vector<std::optional<std::string_view>> v; { std::string s = "x"; v.push_back(s); } return v[0] ? (int)v[0]->size() : 0; } // refused
int k48() { std::array<std::string_view, 2> a; { std::string s = "x"; a[0] = s; } return (int)a[0].size(); } // refused
int k49() { std::array<std::string_view, 2> a; { std::string s = "x"; a.fill(s); } return (int)a[0].size(); } // refused
int k50() { std::map<std::string_view, int> m; { std::string s = "x"; m.emplace(s, 1); } return (int)m.begin()->first.size(); } // refused
int k51() { std::map<std::string_view, int> m; { std::string s = "x"; m.try_emplace(s, 1); } int t = 0; for (auto &[k, v] : m) t += (int)k.size(); return t; } // refused
int k52() { std::vector<std::pair<std::string_view, int>> m; { std::string s = "x"; m.push_back({s, 1}); } return (int)m[0].first.size(); } // refused
int k53() { std::vector<std::pair<std::string_view, int>> m; { std::string s = "x"; m.emplace_back(s, 1); } return (int)m[0].first.size(); } // refused
int k54() { std::variant<int, std::string_view> m; { std::string s = "x"; m = std::string_view(s); } return m.index() == 1 ? (int)std::get<1>(m).size() : 0; } // refused
int k55() { std::shared_ptr<std::string_view> m; { std::string s = "x"; m = std::make_shared<std::string_view>(s); } return (int)m->size(); } // refused
int k56() { std::unique_ptr<std::string_view> m; { std::string s = "x"; m = std::make_unique<std::string_view>(s); } return (int)m->size(); } // refused
int k57() { std::vector<std::vector<std::string_view>> m(1); { std::string s = "x"; m[0].push_back(s); } return (int)m[0][0].size(); } // refused
int k58() { std::vector<std::string_view> a, b; { std::string s = "x"; a.push_back(s); b = a; } return (int)b[0].size(); } // refused
int k59() { std::vector<std::string_view> b; { std::string s = "x"; std::vector<std::string_view> a{s}; b.insert(b.end(), a.begin(), a.end()); } return (int)b[0].size(); } // refused
int k60() { std::vector<std::string_view> b; { std::string s = "x"; std::vector<std::string_view> a{s}; std::swap(a, b); } return (int)b[0].size(); } // refused
int k61() { std::vector<std::string_view> b; { std::string s = "x"; std::vector<std::string_view> a{s}; a.swap(b); } return (int)b[0].size(); } // refused
int k62() { std::vector<std::string_view> b; { std::string s = "x"; std::vector<std::string_view> a{s}; std::copy(a.begin(), a.end(), std::back_inserter(b)); } return (int)b[0].size(); } // refused
int n1() { std::string s = "abc"; auto it = s.begin(); s += "x"; return *it; } // refused
int n2() { std::string s = "abc"; auto it = std::find(s.begin(), s.end(), 'b'); s.clear(); if (it != s.end()) return *it; return 0; } // refused
int n3() { std::vector<int> v{1}; int *p = &v.front(); v.reserve(100); return *p; } // refused
int n4() { std::vector<int> v{1}, w{2}; auto it = v.begin(); if (it != w.end()) return *it; return 0; } // refused, stricter than Safe C++
int n5() { std::vector<int> v{1}; auto it = v.begin(); auto e = v.end(); if (it != e) { ++it; return *it; } return 0; } // refused, stricter than Safe C++
int n6() { std::vector<int> v{1}; auto it = v.begin(); if (it != v.end()) { it++; it++; return *it; } return 0; } // refused, stricter than Safe C++
int n7() { std::vector<int> v{1}; auto it = v.end(); --it; return *it; } // refused, stricter than Safe C++
int n8() { std::vector<int> v{1}; auto it = v.begin(); if (it != v.end()) { v.push_back(1); return *it; } return 0; } // refused
void bump(std::vector<int>::iterator &it) { ++it; } // refused
int n9() { std::vector<int> v{1}; auto it = v.begin(); if (it != v.end()) { bump(it); return *it; } return 0; } // refused, stricter than Safe C++
int n10() { std::vector<int> v{1}; auto it = v.begin(); if (it != v.end()) { auto f = [&] { ++it; }; f(); return *it; } return 0; } // refused
int n11() { std::vector<int> v{1}; auto it = v.begin(); if (it != v.end()) { std::advance(it, 5); return *it; } return 0; } // refused
int n12() { std::vector<int> v{1}; if (!v.empty()) { v.pop_back(); v.pop_back(); } return 0; } // refused, stricter than Safe C++
int n13() { std::vector<int> v{1}; if (!v.empty()) { v.clear(); v.pop_back(); } return 0; } // refused, stricter than Safe C++
int n14() { std::vector<int> v{1}; if (!v.empty()) { std::erase(v, 1); v.pop_back(); } return 0; } // refused, stricter than Safe C++
int n15() { std::vector<int> v{1}; if (!v.empty()) { v = {}; v.pop_back(); } return 0; } // refused, stricter than Safe C++
int n16() { std::vector<int> v{1}; if (!v.empty()) { auto w = std::move(v); v = std::vector<int>(); v.pop_back(); } return 0; } // refused, stricter than Safe C++
void eat(std::vector<int> &v) { v.clear(); }
int n17() { std::vector<int> v{1}; if (!v.empty()) { eat(v); v.pop_back(); } return 0; } // refused, stricter than Safe C++
int n18(std::vector<int> &v, int n) { while (n--) v.pop_back(); return 0; } // refused, stricter than Safe C++
int n19(std::vector<int> &v, bool b) { if (b || !v.empty()) v.pop_back(); return 0; } // refused, stricter than Safe C++
int n20(std::vector<int> &v, int i) { if (i < (int)v.size()) v.pop_back(); return 0; } // refused, stricter than Safe C++
int n21(std::vector<int> &v) { if (v.size() >= 0) v.pop_back(); return 0; } // refused, stricter than Safe C++
int n22(std::vector<int> &v) { if (v.size() != 3) v.pop_back(); return 0; } // refused, stricter than Safe C++
int n23(std::vector<int> &v) { if (v.size() < 5) v.pop_back(); return 0; } // refused, stricter than Safe C++
int n24(std::vector<int> &v) { v.resize(0); v.pop_back(); return 0; } // refused, stricter than Safe C++
int n25(std::string &v) { v.assign(""); v.pop_back(); return 0; } // refused, stricter than Safe C++
int n26() { std::string v = "a"; v = ""; v.pop_back(); return 0; } // refused, stricter than Safe C++
int n27() { std::vector<int> v(0); v.pop_back(); return 0; } // refused, stricter than Safe C++
int n28(std::queue<int> &q) { if (q.empty()) q.pop(); return 0; } // refused, stricter than Safe C++
int n29(std::string_view w) { if (!w.empty()) { w.remove_prefix(1); w.remove_prefix(1); } return (int)w.size(); } // accepted: the run-time check stops the second
int n30(std::string_view w) { if (!w.empty()) { w = w.substr(1); w.remove_prefix(1); } return (int)w.size(); } // accepted, as above
std::vector<std::string_view> n32() { std::string s = "x"; std::vector<std::string_view> v; v.push_back(s); return v; } // refused
std::map<std::string, std::string_view> n33() { std::string s = "x"; std::map<std::string, std::string_view> v; v["a"] = s; return v; } // refused
std::optional<std::string_view> n34() { std::string s = "x"; return s; } // refused
std::optional<std::string_view> n35() { std::string s = "x"; return std::string_view(s); } // refused
std::pair<std::string_view, int> n36() { std::string s = "x"; return {s, 1}; } // refused
std::variant<int, std::string_view> n37() { std::string s = "x"; return std::string_view(s); } // refused
std::unique_ptr<std::string_view> n38() { std::string s = "x"; return std::make_unique<std::string_view>(s); } // refused
std::function<int()> n39() { std::string s = "x"; std::string_view w = s; return [w] { return (int)w.size(); }; } // refused
int n40() { std::string s = "x"; std::vector<std::span<char>> v; v.push_back(s); s.clear(); return v[0].empty(); } // refused
struct Q { std::string_view w; void set(const std::string &s) { w = s; } }; // refused
struct R { std::string s; std::string_view w; void set() { w = s; } }; // refused
int n43() { std::vector<std::string> v{"a"}; std::unordered_set<std::string_view> seen; for (auto &s : v) seen.insert(s); v.clear(); return (int)seen.size(); } // refused
int n44() { std::unordered_set<std::string_view> seen; for (int i = 0; i < 2; ++i) { std::string s = std::to_string(i); if (seen.contains(s)) return 1; seen.insert(s); } return 0; } // refused
int n45() { std::vector<int> v{1}; int &r = v[0]; std::vector<int> w; w = std::move(v); w.push_back(1); return r; } // refused
int n46() { std::vector<std::vector<int>> v; v.push_back({1}); auto &r = v.back(); v.push_back({2}); return r[0]; } // refused
int n47() { std::vector<int> v{1}; for (auto it = v.begin(); it != v.end(); ++it) { if (*it == 1) v.insert(v.begin(), 0); } return 0; } // refused
int n48() { std::map<int, int> m{{1, 1}}; for (auto it = m.begin(); it != m.end(); ++it) m.erase(it->first); return 0; } // refused
int n49() { std::string a = "x"; std::string_view w = a.empty() ? "none" : a; a = "yyyyyyyyyyyyyyyyyyyyyyyyyy"; return (int)w.size(); } // refused
int n50() { std::string a = "x"; const char *p = a.c_str(); a += "y"; std::string b(p); return (int)b.size(); } // refused
int m1(std::span<const int> s) { std::span<const int, 4> f(s); return f[3]; } // refused, stricter than Safe C++
int m2() { auto p = std::make_unique<int[]>(4); return p[9]; } // refused
int m3() { auto p = std::make_shared<int[]>(4); return p[9]; } // refused
int m4() { std::array<int, 0> a; return a.front(); } // refused
int m5() { std::wstring s = L"a"; const wchar_t &c = s[0]; s += L"bbbbbbbbbbbbbbb"; return c; } // refused
void m6() { std::string s = "a"; throw std::string_view(s); } // refused
int m7(std::span<int> s) { auto t = s.first<4>(); return t[3]; } // refused, stricter than Safe C++
int m8() { std::deque<int> d{1}; int &r = d.front(); d.clear(); return r; } // refused
int m9() { std::list<int> d{1}; int &r = d.front(); d.pop_front(); return r; } // refused
int m10() { std::set<int> d{1}; const int &r = *d.begin(); d.clear(); return r; } // refused
int m11() { std::array<std::string, 2> a{"x", "y"}; std::string_view w = a[0]; a[0] = "zzzzzzzzzzzzzzzzzzzzzzzzz"; return (int)w.size(); } // refused
int m12() { std::vector<int> v{1}; auto s = std::span(v).subspan(0); v.push_back(2); return s[0]; } // refused
int m13() { std::vector<int> v{1}; std::reference_wrapper<int> r = v[0]; v.push_back(2); return r.get(); } // refused
int m14() { std::vector<int> v{1}; auto r = std::ref(v[0]); v.push_back(2); return r; } // refused
int m15() { std::vector<int> v{1}; auto t = std::tie(v[0]); v.push_back(2); return std::get<0>(t); } // refused
int m16() { std::string s = "a"; auto t = std::make_tuple(std::string_view(s), 1); s = "bbbbbbbbbbbbbbbbbbbbbbbbb"; return (int)std::get<0>(t).size(); } // refused
int m17() { std::map<int, std::string> m{{1, "a"}}; auto [k, v] = *m.begin(); m.clear(); return k + (int)v.size(); } // refused
int m18() { std::map<int, std::string> m{{1, "a"}}; int n = 0; for (auto &[k, v] : m) { m.clear(); n += (int)v.size(); } return n; } // refused
int m19() { std::map<int, std::string> m{{1, "a"}}; std::string &r = m.at(1); m.erase(1); return (int)r.size(); } // refused
int m20() { std::unordered_map<int, std::string> m{{1, "a"}}; std::string &r = m[1]; m[2] = "b"; return (int)r.size(); } // refused
int m21() { std::unordered_map<int, std::string> m{{1, "a"}}; std::string &r = m[1]; m.clear(); return (int)r.size(); } // refused
int m22() { std::map<int, std::string> m{{1, "a"}}; std::string &r = m.try_emplace(2, "b").first->second; m.clear(); return (int)r.size(); } // refused
int m23() { std::optional<std::string> o = "a"; std::string &r = o.value(); o.reset(); return (int)r.size(); } // refused
int m24() { std::optional<std::string> o = "a"; std::string &r = o.value(); o = std::nullopt; return (int)r.size(); } // refused
int m25() { std::optional<std::string> o = "a"; std::string &r = o.value(); o.emplace("c"); return (int)r.size(); } // refused
int m26() { auto p = std::make_unique<int>(1); int &r = *p; p.reset(); return r; } // refused
int m27() { auto p = std::make_unique<int>(1); int &r = *p; p = nullptr; return r; } // refused
int m28() { auto p = std::make_unique<int>(1); int &r = *p; auto q = std::move(p); q.reset(); return r; } // refused
int m29() { auto p = std::make_shared<int>(1); int &r = *p; p.reset(); return r; } // refused
int m30() { std::weak_ptr<int> w; { auto p = std::make_shared<int>(1); w = p; } return *w.lock(); } // refused
int m32() { int *r = nullptr; { auto p = std::make_unique<int>(1); r = p.get(); } return *r; } // refused
int m33() { std::unique_ptr<int> p; return *p; } // refused
int m34() { std::shared_ptr<int> p; return *p; } // refused
int m35() { std::optional<int> o; return *o; } // refused
int m36() { std::optional<int> o = 1; if (o) { o.reset(); return *o; } return 0; } // refused
int m37() { std::string s = "abc"; s.erase(s.begin()); auto it = s.begin(); s.insert(0, "x"); return *it; } // refused
int m38() { std::vector<int> v{1, 2}; std::sort(v.begin(), v.end(), [&](int a, int b) { v.push_back(1); return a < b; }); return 0; } // refused
int m39() { std::vector<int> v{1, 2}; std::for_each(v.begin(), v.end(), [&](int a) { v.push_back(a); }); return 0; } // refused
int m40() { std::vector<int> v{1, 2}, w; std::copy(v.begin(), v.end(), w.begin()); return 0; } // refused
int m41() { std::vector<int> v{1, 2}, w; return std::equal(v.begin(), v.end(), w.begin()); } // refused
int m42() { std::vector<int> v{1, 2}, w; return std::inner_product(v.begin(), v.end(), w.begin(), 0); } // refused
int m43() { std::vector<int> v(3); std::fill_n(v.begin(), 10, 1); return 0; } // refused
int m44() { std::vector<int> v(3); std::iota(v.begin(), v.end() + 1, 1); return 0; } // refused
int m45() { std::string s(3, 'a'); char *p = s.data(); p[7] = 'x'; return 0; } // refused
int m46() { std::string s(3, 'a'); return s.c_str()[7]; } // refused
int m49() { char b[3] = {'a', 'b', 'c'}; std::string_view s(b); return (int)s.size(); } // refused
int m50() { char b[3] = {'a', 'b', 'c'}; std::string s = b; return (int)s.size(); } // refused
int m51() { std::string_view w = "abc"; std::string s(w.data()); return (int)s.size(); } // refused
int m52() { std::vector<int> v{1}; auto f = [&v]() -> int & { return v[0]; }; int &r = f(); v.push_back(1); return r; } // refused
int m53() { std::vector<int> v{1}; std::function<int()> f = [&r = v[0]] { return r; }; v.push_back(1); return f(); } // refused
int m54() { std::vector<int> v{1}; auto &r = std::as_const(v)[0]; v.push_back(1); return r; } // refused
int m55() { std::vector<int> v{1}; const auto &r = std::max(v[0], v[0]); v.push_back(1); return r; } // refused
int m56() { std::string a = "a"; auto w = std::string_view(a).substr(0, 1); a.clear(); return (int)w.size(); } // refused
int m57() { std::vector<std::unique_ptr<int>> v; v.push_back(std::make_unique<int>(1)); int &r = *v[0]; v.clear(); return r; } // refused
int m58() { std::vector<int> v{1}; auto r = v.rbegin(); v.push_back(1); if (r != v.rend()) return *r; return 0; } // refused
int m60() { std::vector<int> a{1}, b{2}; int &r = a[0]; std::swap(a, b); b.push_back(1); return r; } // refused
int m61() { std::string s = "a"; std::string_view w; w = s; s.append("bbbbbbbbbbbbbbbbbbbbbbbbbb"); return (int)w.size(); } // refused
const std::string &m62(const std::map<int, std::string> &m, const std::string &d) { auto it = m.find(1); return it == m.end() ? d : it->second; } // refused
std::string_view m63(std::string s) { return s; } // refused
struct R0 { std::string s; std::string_view w; void set() { w = s; } }; // refused
struct R2 { std::vector<std::string> s; std::vector<std::string_view> w; void set(std::string x) { s.push_back(x); w.push_back(s.back()); } }; // refused
struct R3 { std::string s; std::string_view w; R3(std::string a) : s(std::move(a)), w(s) {} }; // refused
struct R4 { std::string s; std::vector<std::string> v; void go() { v.push_back(s); s = v.back(); } };
struct R5 { std::vector<int> v; int at = 0; int next() { const int &r = v[0]; at = r; v.push_back(at); return at; } };
struct R6 { std::map<std::string, std::string_view> m; void set(std::string x) { auto &k = m[x]; k = "a"; } }; // refused
struct R7 { std::string s; std::string_view w; }; // refused
int s7() { R7 r; r.s = "a"; r.w = r.s; R7 q = r; r.s = "bbbbbbbbbbbbbbbbbbbb"; return (int)q.w.size(); } // refused
R7 s8() { R7 r; r.s = "a"; r.w = r.s; return r; } // refused
