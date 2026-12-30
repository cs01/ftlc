// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <queue>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>
#include <expected>
#include <iostream>
using S = std::string; using SV = std::string_view; using VI = std::vector<int>; using VS = std::vector<std::string>;
struct H { S s; int n = 0; H(SV a) : s(a) {} H(SV a, int b) : s(a), n(b) {} }; struct G { S s; int n = 0; };
void a3() { std::pair<int, SV> p{1, "a"}; } // refused
void a9() { std::map<int, S> m; m.insert_or_assign(1, "a"); } // refused
void a12() { std::vector<std::pair<int, S>> v; v.emplace_back(1, "a"); } // refused
void a17() { auto p = std::make_unique<H>("a"); } // refused
void a18() { auto p = std::make_unique<H>("a", 1); } // refused
void a19() { std::vector<H> v; v.emplace_back("a", 1); } // refused
void a27() { std::variant<int, S> v(std::in_place_type<S>, "a"); } // refused
void a30() { std::tuple<int, SV> t(1, "a"); } // refused
void a33() { auto o = std::make_optional<S>("a"); } // refused
void a34() { std::queue<S> q; q.emplace("a"); } // refused
void a41() { std::vector<std::tuple<int, S>> v; v.emplace_back(1, "a"); } // refused
void a42() { auto t = std::make_pair("a", 1); } // refused
void a43() { std::pair<SV, int> t = {"a", 1}; } // refused
void a46() { std::array<SV, 2> a{"x", "y"}; std::vector<SV> v{"a"}; } // refused
void a47() { std::map<SV, int> v{{"a", 1}}; } // refused
int b9(int a, int b) { auto [lo, hi] = std::minmax(a, b); return lo + hi; } // refused
S b13() { const char *h = std::getenv("X"); return h ? h : ""; } // refused
bool b17() { if (std::getenv("X")) return true; return false; } // refused
bool b18() { return std::getenv("X"); } // refused
int c11() { std::array<int, 2> a{1, 2}; auto it = a.begin(); a = {3, 4}; return it != a.end() ? *it : 0; } // refused
struct Q { S s; SV get() const { return s; } SV g2() const [[clang::lifetimebound]] { return s; } void set(S x) { s = std::move(x); } const S &r() const { return s; } int n() const { return 1; } };
int c18() { Q q; const S &v = q.r(); q = Q{"b"}; return (int)v.size(); } // refused
int c19() { Q q; const S &v = q.r(); Q p; q = p; return (int)v.size(); } // refused
int c22() { Q q; SV v = q.get(); Q p = std::move(q); return (int)v.size(); } // refused
int c23() { std::vector<Q> q(2); SV v = q[0].get(); q[1].s = "b"; return (int)v.size(); } // refused
int c27() { VS v{"a"}; SV w = v[0]; if (!v.empty()) v.pop_back(); return (int)w.size(); } // refused
int c28() { VS v{"a"}; if (v.empty()) return 0; SV w = v.back(); v.pop_back(); return (int)w.size(); } // refused
int c30() { VI v{1}; int &w = v[0]; std::ranges::fill(v, 2); return w; } // refused
int c32() { VS v{"a"}; SV w = v[0]; std::ranges::reverse(v); return (int)w.size(); } // refused
int c33() { VS v{"a"}; SV w = v[0]; std::ranges::for_each(v, [](S &x) { x = "b"; }); return (int)w.size(); } // refused
int c34() { VS v{"a"}; SV w = v[0]; std::ranges::for_each(v, [](const S &x) { (void)x; }); return (int)w.size(); } // refused
int c35() { VS v{"a"}; SV w = v[0]; int n = (int)std::ranges::count(v, "a"); return (int)w.size() + n; } // refused
int c37() { VS v{"a"}; SV w = v[0]; std::ranges::unique(v); return (int)w.size(); } // refused
int c38() { VS v{"a"}; SV w = v[0]; auto it = std::ranges::find(v, "a"); return (int)w.size() + (it == v.end()); } // refused
