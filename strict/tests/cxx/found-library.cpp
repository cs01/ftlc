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
#include <iostream>
#include <forward_list>
#include <unordered_set>
#include <bitset>
using S = std::string; using SV = std::string_view; using VI = std::vector<int>; using VS = std::vector<std::string>; using VV = std::vector<SV>;
void a3() { std::tuple<SV> p{SV("a")}; } // refused
void a4() { std::map<SV, int> p; } // refused
void a5() { std::map<int, SV> p; } // refused
void a6() { std::unordered_map<SV, int> p; } // refused
void a7() { std::set<SV> p; } // refused
void a8() { std::unordered_set<SV> p; } // refused
void a9() { std::list<SV> p; } // refused
void a13() { std::variant<int, SV> p; } // refused
void a14() { std::queue<SV> p; } // refused
void a15() { std::unique_ptr<SV> p; } // refused
void a20() { std::multimap<SV, int> p; } // refused
void a21() { std::multiset<SV> p; } // refused
void a22() { std::priority_queue<SV> p; } // refused
void a23() { std::vector<const int *> p; } // refused
void a24() { std::vector<std::reference_wrapper<int>> p; } // refused
void a25() { std::pair<int *, int> p; } // refused
void a26() { std::array<int *, 2> p{}; } // refused
void a27() { std::forward_list<SV> p; } // refused
void a30() { std::map<int, VV> p; } // refused
void a31() { std::shared_ptr<SV> p; } // refused
void a32() { std::pair<const int &, int> p(1, 2); } // refused
void b2(std::map<SV, int> p) {} // refused
void b3(const std::map<SV, int> &p) {} // refused
void b4(std::tuple<SV> p) {} // refused
void b5(std::unordered_set<SV> &p) {} // refused
void b6(std::variant<int, SV> p) {} // refused
std::map<SV, int> b8() { return {}; } // refused
std::tuple<SV> b9(SV a) { return {a}; } // refused
struct Z1 { std::pair<SV, int> p; }; // refused
struct Z2 { std::map<SV, int> p; }; // refused
void c1() { VV v{SV("a"), SV("b")}; } // refused
void c2() { VV v = {SV("a"), SV("b")}; } // refused
void c3() { VV v; v = {SV("a")}; } // refused
void c6(VV v) {} void c7() { c6({"a"}); } // refused
void c10() { std::set<SV> v{"a"}; } // refused
void c12() { for (SV x : {"a", "b"}) (void)x; } // refused
void c13() { for (SV x : {SV("a"), SV("b")}) (void)x; } // refused
void c15() { for (const char *x : {"a", "b"}) (void)x; } // refused
SV c19(SV a, SV b) { return std::max(a, b); } // refused
void c20() { std::vector<std::pair<SV, int>> v{{"a", 1}}; } // refused
void c21() { std::optional<SV> v = "a"; } // refused
void c23() { std::optional<SV> v; v.emplace("a"); } // refused
void c25() { VV v; v.emplace_back("a"); } // refused
void c26() { std::deque<SV> v; v.emplace_back("a"); } // refused
void c27(VI &v) { auto p = std::make_unique<VI>(v.begin(), v.end()); } // refused
int d1(std::set<int> v) { VI w(v.begin(), v.end()); return w[0]; } // refused
int d3(std::list<int> v) { VI w(v.begin(), v.end()); return w[0]; } // refused
int d5(std::deque<int> v) { VI w(v.begin(), v.end()); return w[0]; } // refused
int d8(std::map<int, S> v) { std::vector<std::pair<int, S>> w(v.begin(), v.end()); return 0; } // refused
int d12(std::unordered_set<int> v) { VI w{v.begin(), v.end()}; return w[0]; } // refused
int d13(std::set<int> v) { S w(v.begin(), v.end()); return 0; } // refused
int e1(std::map<int, S> v) { auto [it, ok] = v.insert({1, "a"}); return ok; } // refused
int e2(std::map<int, S> v) { auto [it, ok] = v.try_emplace(1, "a"); return ok; } // refused
int e4(std::map<int, S> v) { auto r = v.insert({1, "a"}); return r.second; } // refused
int e5(std::set<int> v) { auto [it, ok] = v.insert(1); return ok; } // refused
int e7(std::map<int, S> v) { if (auto [it, ok] = v.insert({1, "a"}); ok) return 1; return 0; } // refused
int e8(std::map<int, int> v) { auto [lo, hi] = v.equal_range(1); return lo == hi; } // refused
int f1(std::vector<bool> v) { v[0] = true; return 0; } // refused
int f2(std::vector<bool> v) { return v[0]; } // refused
int f3(std::vector<bool> v) { auto b = v[0]; return b; } // refused
int f4(const std::vector<bool> &v) { return v[0]; } // refused
int f6(std::vector<bool> v) { bool b = v[0]; return b; } // refused
int f8(std::vector<bool> v) { v.at(0) = true; return v.back(); } // refused
