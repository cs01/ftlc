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
using S = std::string; using SV = std::string_view; using VI = std::vector<int>; using VS = std::vector<std::string>;
#include <condition_variable>
#include <future>
#include <iostream>
#include <sstream>
struct T { int n = 0; S s; void set(int x) { n = x; } int get() const { return n; } };
int f5(VI &v) { auto f = [&v] { v.push_back(1); }; f(); return v[0]; } // refused
auto f8(int &x) { return [&x] { return x; }; } // refused
auto f12(SV x) { return [x] { return x.size(); }; } // refused
int f32(int (T::*m)(int), T &t) { return 0; } // refused
struct U { int n = 0; auto a() { return [this] { return n; }; } auto b() const { return [this] { return n; }; } auto c() { return [*this] { return n; }; } }; // refused
struct U1 { int n = 0; int a() { auto f = [this] { return n; }; return f(); } }; // refused
void f41(int x) { std::jthread t([&x] { (void)x; }); } // refused
void f45(S x) { std::jthread t([](SV y) { (void)y; }, SV(x)); } // refused
void f46(std::shared_ptr<int> p) { std::jthread t([p] { (void)*p; }); } // refused
struct M { std::mutex m; int n = 0; int get() { std::lock_guard l(m); return n; } }; // refused
struct M1 { std::mutex m; int n = 0; int get() { return n; } }; // refused
struct M2 { std::mutex m; VI v; const VI &get() { std::lock_guard l(m); return v; } }; // refused
class M4 { std::mutex m; int n = 0; public: int get() { int k = n; std::lock_guard l(m); return k; } }; // refused
class M5 { std::mutex m; VI v; public: const VI &get() { std::lock_guard l(m); return v; } }; // refused
class M7 { std::mutex m, m2; int n = 0; public: void b() { std::lock_guard l(m); ++n; } }; // refused
class M9 { std::mutex m; std::condition_variable c; int n = 0; public: void b() { std::unique_lock l(m); ++n; c.wait(l); } }; // refused
void f64() { S x; std::cin >> x; } // refused
int g27(std::set<int> v) { VI w(v.begin(), v.end()); return w[0]; } // refused
int g33(std::map<int, S> v) { auto [it, ok] = v.insert({1, "a"}); return ok; } // refused
int g43(std::vector<bool> v) { v[0] = true; return v[0]; } // refused
void g69(std::vector<VI> &a) { a[0] = std::move(a[1]); } // refused
SV &g76(SV &v) { return v; } // refused
int g85(std::initializer_list<SV> l) { return (int)l.size(); }
int g86() { return g85({"a", "b"}); } // refused
int g100(S s) { for (int i = 0; i < 2; ++i) { S t = std::move(s); } return 0; } // refused
int g106(T t) { T u = std::move(t); return t.n; } // refused
