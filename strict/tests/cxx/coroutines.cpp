// Coroutines: what a task may take, and what may be alive while it waits.
#include <functional>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <task.hpp>
using T = safe::task<int>; using S = std::string; using SV = std::string_view;
T one() { co_return 1; }
T len(const S &s) { co_return (int)s.size(); }
T lsv(SV s) { co_return (int)s.size(); }
int m1() { auto t = len("abc"); return safe::sync_wait(t); } // refused
int m2() { S s; auto t = len(s); s = "xxxxxxxxxxxxxxxxxxxxxxxxxxxxxx"; return safe::sync_wait(t); } // refused
T m4() { S s; return len(s); } // refused
T m5(const S &s) { return len(s); } // accepted
T m6(S s) { return len(s); } // refused
T m7(S &s) { s += "x"; co_return 1; } // refused
T m8(std::vector<int> &v) { co_return v[0]; } // refused
T m9(SV s) { int n = co_await one(); co_return n + (int)s.size(); } // accepted
T m10(std::unique_ptr<int> p) { if (!p) co_return 0; int n = co_await one(); co_return n + *p; } // accepted
T m11() { S s = "x"; auto t = len(s); s += "y"; co_return co_await t; } // refused
T m12() { std::mutex m; std::lock_guard<std::mutex> g(m); co_return co_await one(); } // refused
T m13(std::function<int()> f) { co_return f(); } // refused
int m14() { S s; auto f = [&s]() -> T { co_return (int)s.size(); }; return safe::sync_wait(f()); } // refused
int m15() { auto f = [](const S &s) -> T { co_return (int)s.size(); }; S s; return safe::sync_wait(f(s)); } // accepted
struct C { std::vector<int> v; T a() const { co_return (int)v.size(); } T b() { v.push_back(1); co_return 1; } }; // refused
int m16() { T t = C().a(); return safe::sync_wait(t); } // refused
int m17() { C c; T t = c.a(); c.v.clear(); return safe::sync_wait(t); } // refused
T m24() { T t = one(); int a = co_await t; co_return a + co_await t; } // accepted
T m26(int &&x) { co_return x; } // refused
T m27(const int &x) { co_await one(); co_return x; } // accepted
int m28() { return safe::sync_wait(m27(3)); } // refused
int m29() { auto t = m27(3); return safe::sync_wait(t); } // refused
safe::task<S> m32(S s) { co_return s; }
T m33(int *p) { co_return *p; } // refused
T m34(std::shared_ptr<int> p) { co_return 1; } // refused
T m35(std::shared_ptr<const int> p) { if (!p) co_return 0; co_return *p; } // accepted
T m36(std::weak_ptr<int> p) { co_return 1; } // refused
T k1(const std::vector<int> &v) { int n = 0; for (int x : v) n += x + co_await one(); co_return n; } // refused
T k2(std::vector<int> v) { int n = 0; for (int x : v) n += x + co_await one(); co_return n; } // refused
T k2b(std::vector<int> v) { int n = 0; for (int x : v) if (x) n += x; else n += co_await one(); co_return n; } // refused
T k3(std::vector<int> v) { auto it = v.begin(); int n = co_await one(); (void)it; co_return n; } // refused
T k4(std::vector<int> v) { std::span<int> s = v; int n = co_await one(); co_return n + s[0]; } // accepted
T k5(std::string v) { std::string_view s = v; int n = co_await one(); co_return n + (int)s.size(); } // accepted
T k6(std::vector<int> v) { int &s = v[0]; int n = co_await one(); co_return n + s; } // accepted
T k7(std::list<int> v) { int n = 0; for (int x : v) n += x + co_await one(); co_return n; } // refused
T k8(std::map<int, int> v) { int n = 0; for (auto &x : v) n += x.second + co_await one(); co_return n; } // refused
T k9(std::vector<int> v) { int n = 0; for (int x : v) n += x; n += co_await one(); co_return n; } // accepted
T k10(std::vector<int> v) { int n = 0; for (std::size_t i = 0; i < v.size(); ++i) n += v[i] + co_await one(); co_return n; } // accepted
T k11(std::span<const int> v) { int n = 0; for (int x : v) n += x + co_await one(); co_return n; } // refused
T k12(std::string v) { int n = 0; for (char x : v) n += x + co_await one(); co_return n; } // refused
T k13() { std::shared_ptr<int> p; int n = co_await one(); co_return n; } // refused
T k14() { std::unique_ptr<int> p; int n = co_await one(); co_return n; } // accepted
T k15() { int n = 0; for (int x : {1, 2, 3}) n += x + co_await one(); co_return n; } // refused
T k17() { std::set<int> s; auto it = s.find(1); int n = co_await one(); co_return n + (it != s.end()); } // refused
int n1() { return safe::sync_wait(m27(3)); } // refused
int n2() { return safe::sync_wait(len("abc")); } // accepted
int n3() { return safe::sync_wait(len(S("abc"))); } // accepted
int n4() { int k = 3; return safe::sync_wait(m27(k)); } // accepted
int n5() { int r = safe::sync_wait(m27(3)); return r; } // refused
T n6() { co_return co_await m27(3); } // refused
T n7() { int r = co_await m27(3); co_return r; } // refused
int n8() { auto t = len(S("abc")); return 0; } // refused
int n9() { auto t = m27(3); return 0; } // refused
int n10() { auto t = m27(3 + 4); return safe::sync_wait(t); } // refused
