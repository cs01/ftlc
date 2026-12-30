// Borrows across every kind of container, wrapper and callable.
#include <algorithm>
#include <array>
#include <atomic>
#include <bitset>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <variant>
#include <vector>

using S = std::string; using V = std::vector<int>;
void c1(std::unique_ptr<int> &q) { std::unique_ptr<int> p(q.get()); } // refused
void c2(std::unique_ptr<int> &p, std::unique_ptr<int> &q) { p.reset(q.get()); } // refused
void c3(std::unique_ptr<int> p, std::unique_ptr<int> q) { p.reset(q.release()); } // refused
void c4(int &x) { std::shared_ptr<int> p(&x); } // refused
void c5(const S &s) { char b[2] = {}; s.copy(b, 9); } // refused
void c6(V &v) { std::memset(v.data(), 0, 100); } // refused
void c7(V &v, V &w) { std::memcpy(v.data(), w.data(), 100); } // refused
int c8(const S &s) { return (int)std::strlen(s.data()); } // accepted, refused by Safe C++
int c9(std::unordered_map<int, S> &m) { const S &r = m.at(1); for (int i = 0; i < 9; ++i) m[i] = "x"; return (int)r.size(); } // refused
int c10(std::map<int, S> &m) { for (auto &[k, v] : m) m.erase(k + 1); return 0; } // refused
int c11(std::map<int, S> &m) { for (auto &[k, v] : m) if (k == 1) m[k + 1] = v; return 0; } // refused
int c12(std::set<S> &s) { for (const S &x : s) s.insert(x + "a"); return 0; } // refused
int c13(std::deque<int> &d) { int &r = d[0]; d.push_back(1); return r; } // accepted
int c14(std::list<int> &d) { int &r = d.front(); d.push_back(1); return r; } // accepted
int c15(std::queue<S> &q) { const S &r = q.front(); q.pop(); return (int)r.size(); } // refused
int c16(std::priority_queue<S> &q) { const S &r = q.top(); q.push("a"); return (int)r.size(); } // refused
int c17(std::variant<int, S> &v) { S &r = std::get<S>(v); v = 1; return (int)r.size(); } // refused
int c18() { std::tuple<S, int> t{S("a"), 1}; S &r = std::get<0>(t); t = std::tuple<S, int>{S("bbbbbbbbbbbbbbbbbbbbbbbb"), 2}; return (int)r.size(); } // accepted, refused by Safe C++
int c19() { std::function<std::string_view()> f = [] { S s = "a"; return std::string_view(s); }; return (int)f().size(); } // refused
std::function<int()> c20() { int x = 1; return [&] { return x; }; } // refused
int c21() { std::vector<std::function<int()>> f; { int x = 1; f.push_back([&] { return x; }); } return f[0](); } // refused
int c22(std::bitset<4> b) { return b[9]; } // refused
int c23(std::shared_ptr<V> p) { int &r = (*p)[0]; p->push_back(1); return r; } // refused
int c24(std::unique_ptr<V> p) { int &r = (*p)[0]; p->push_back(1); return r; } // refused
int c25(std::vector<V> &v) { V &r = v[0]; v.erase(v.begin()); return r[0]; } // refused
int c26(std::optional<V> &o) { int &r = (*o)[0]; o->push_back(1); return r; } // refused
struct A { V v; int &first() { return v[0]; } void grow() { v.push_back(1); } };
int c27() { A a; a.grow(); int &r = a.first(); a.grow(); return r; } // refused
int c28(A &a) { auto &v = a.v; int &r = v[0]; a.grow(); return r; } // refused
std::string_view c29(const S &a, const S &b) { return a.size() > b.size() ? a : b; } // accepted
int c30() { std::string_view w = c29(S("a"), S("b")); return (int)w.size(); } // refused
std::string_view c31(std::string_view k) { static std::map<S, S> m; return m[S(k)]; } // refused
S &c32() { static S s; return s; } // refused
const S &c33(const std::vector<S> &v) { return *std::max_element(v.begin(), v.end()); } // refused, stricter than Safe C++
int c34() { V v{1, 2, 3}; auto s = std::span(v).first(2); v = V{}; return s[0]; } // refused
int c35() { S s = "abc"; auto f = [w = std::string_view(s)] { return (int)w.size(); }; s = "ddddddddddddddddddddddddddddd"; return f(); } // refused
int c36() { V v{1}; V &a = v; V &b = v; int &r = a[0]; b.push_back(1); return r; } // refused
int c37(V &a, V &b) { int &r = a[0]; b.push_back(1); return r; } // accepted
int c38(V &a) { return c37(a, a); } // refused
void c39(V &v, const int &x) { v.push_back(1); if (x) v.push_back(x); } // accepted
void c40(V &v) { c39(v, v[0]); } // refused
