// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
using S = std::string; using SV = std::string_view; using VI = std::vector<int>;
int a4(int &x) { auto f = [&] { return x; }; return f(); } // refused
int a5(int &x) { auto f = [&x] { return x; }; return f(); } // refused
int a8(VI &v) { auto f = [&] { v.push_back(1); }; f(); return v[0]; } // refused
int a9(VI &v) { auto f = [&](int x) { return x < v[0]; }; return f(1); } // refused
int a10(SV v) { auto f = [v] { return v.size(); }; return (int)f(); } // refused
int a12(int x) { auto f = [&] { return x; }; auto g = f; return g(); } // refused
int a15(VI &v) { [&] { v.push_back(1); }(); return v[0]; } // refused
struct U { int n = 0; VI v; int a() { auto f = [this] { return n; }; return f(); } int b() { auto f = [&] { return n; }; return f(); } int c() { auto f = [=, this] { return n; }; return f(); } // refused
 int d(int k) { return (int)std::count_if(v.begin(), v.end(), [&](int x) { return x < k + n; }); } // refused
 int e(int k) { return (int)std::count_if(v.begin(), v.end(), [this](int x) { return x < n; }); } }; // refused
int a27(int x) { auto &&f = [&] { return x; }; return f(); } // refused
auto r4(const S &x) { return [&x] { return x.size(); }; } // refused
auto r5(const S &x [[clang::lifetimebound]]) { return [&x] { return x.size(); }; } // refused
