// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <algorithm>
#include <array>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct Node { std::vector<Node> children; int value = 0; void mutate(); };
struct Two { std::deque<int> a = std::deque<int>(4, 1); std::deque<int> b = std::deque<int>(4, 2); };
using V = std::span<Node>; using SV = std::string_view; using S = std::string; using It = std::vector<int>::const_iterator;
struct D0 { bool operator()(Node &n) const { n.children.clear(); return true; } };
struct D1 : D0 {}; struct D2 : D1 {}; struct D3 : D2 {}; struct D4 : D3 {}; struct D5 : D4 {}; struct D6 : D5 {}; struct D7 : D6 {}; struct D8 : D7 {}; struct D9 : D8 {}; struct D10 : D9 {};
int a2(std::vector<Node> &r) { Node &k = r[0].children[0]; std::all_of(r.begin(), r.end(), D10{}); return k.value; } // refused
int a2b(std::vector<Node> &r) { Node &k = r[0].children[0]; (void)std::all_of(r.begin(), r.end(), D1{}); return k.value; } // refused
struct str_refs { str_refs(); void add(SV s [[clang::lifetime_capture_by_this]]); int count() const; };
int a3() { str_refs r; { S a = "x"; r.add(a); } return r.count(); } // refused
struct A { std::vector<int> m; }; using AIt = std::vector<A>::iterator; using RIt = std::reverse_iterator<AIt>;
void mixed(AIt a, RIt b);
void a11(std::vector<A> &v) { RIt rv = v.rbegin(); mixed(v.begin(), rv); } // refused
std::optional<S> getv(int);
unsigned long a12(int n, bool c) { std::optional<S> o = c ? std::optional<S>(S{}) : getv(n); return o->size(); } // refused
void keep_decl(std::span<SV> s, const S &l [[clang::lifetime_capture_by(s)]]);
unsigned long a14() { std::vector<SV> v(1); std::span<SV> s = v; S l = "x"; keep_decl(s, l); return v[0].size(); } // refused
const Node &child(const Node &acc [[clang::lifetimebound]], const Node &x);
void a15(std::vector<Node> &v, Node init) { (void)std::accumulate(v.begin(), v.end(), init, child); } // refused
bool cmpW(V a, V b);
void a16(const std::vector<V> &v) { (void)std::equal(v.begin(), v.end(), v.begin(), v.end(), cmpW); } // refused
struct Pair { V a, b; Pair(V x [[clang::lifetimebound]], V y [[clang::lifetimebound]]) : a(x), b(y) {} };
void a19(std::vector<Node> &r) { V a(r); std::optional<Pair> o(std::in_place, a, V(r[0].children)); } // refused
struct G { const char *n; int k; }; struct GS { static const G member[]; }; const G GS::member[] = {{"x", 2}}; // refused
namespace mine { std::deque<int>::iterator begin(Two &t) { return t.a.begin(); } std::deque<int>::iterator end(Two &t) { return t.b.end(); } }
