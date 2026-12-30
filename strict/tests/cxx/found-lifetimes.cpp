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
int a1() { const int &r = std::max(1, 2); return r; } // refused
int a2() { const char *h = std::getenv("HOME"); return h != nullptr; } // refused
bool a5() { return std::getenv("HOME") != nullptr; } // refused
int a11() { const auto &[lo, hi] = std::minmax(1, 2); return lo + hi; } // refused
int a12() { auto p = std::minmax(1, 2); return p.first; } // refused
int a38() { std::array<int, 2> a{1, 2}, b{3, 4}; int &r = a[0]; a = b; return r; } // refused
int a42() { std::tuple<int, int> a{1, 2}; int &r = std::get<0>(a); a = std::tuple<int, int>{3, 4}; return r; } // refused
int a57() { VS v{"a"}; SV w = v[0]; v.pop_back(); return (int)w.size(); } // refused
int a59() { VS v{"a"}; S &w = v[0]; std::ranges::sort(v); return (int)w.size(); } // refused
int a60() { VI v{1}; int &w = v[0]; std::ranges::reverse(v); return w; } // refused
const S &a69(const S &a [[clang::lifetimebound]], const S &b) { return a.empty() ? a : b; } // refused
struct Q { S s; SV get() const { return s; } SV get2() const [[clang::lifetimebound]] { return s; } const S &get3() const { return s; } const S &get4() const [[clang::lifetimebound]] { return s; } };
int a86() { Q q; SV v = q.get2(); q = Q{"b"}; return (int)v.size(); } // refused
int a87() { Q q; SV v = q.get(); q.s = "b"; return (int)v.size(); } // refused
int a100() { auto t = std::make_tuple(1, 2); int &r = std::get<0>(t); t = std::make_tuple(3, 4); return r; } // refused
int a101() { auto t = std::tuple<int, S>(1, "a"); return std::get<0>(t); } // refused
std::tuple<int, S> a102() { return {1, "a"}; } // refused
std::tuple<int, S> a104() { return std::make_tuple(1, "a"); } // refused
std::pair<int, S> a106() { return std::make_pair(1, "a"); } // refused
int a111() { auto p = std::make_unique<S>("a"); return 0; } // refused
int a112() { auto p = std::make_shared<S>("a"); return 0; } // refused
int a114() { std::optional<S> v; v.emplace("a"); return 0; } // refused
int a115() { std::variant<int, S> v; v.emplace<S>("a"); return 0; } // refused
int a116() { std::variant<int, S> v = "a"; return 0; } // refused
int a120() { std::vector<std::tuple<int, S>> v; v.push_back({1, "a"}); return 0; } // refused
