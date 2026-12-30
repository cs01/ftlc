// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <array>
#include <algorithm>
#include <functional>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <memory>
#include <vector>
using SV = std::string_view; using S = std::string; using V = std::vector<int>; using SP = std::span<int>;
struct [[clang::lifetime_params(a)]] Ref { SV v [[clang::lifetime(a)]]; int n = 0; Ref(SV s [[clang::lifetimebound]]) : v(s) {} };
void u1(Ref a, Ref b) { std::swap(a, b); } // refused
void u2(std::tuple<SV, int> a, std::tuple<SV, int> b) { std::swap(a, b); } // refused
void u5(std::pair<SV, int> a, std::pair<SV, int> b) { a.swap(b); } // refused
void u10(const char *a, const char *b) { std::swap(a, b); } // refused
void u11(int *a, int *b) { std::swap(a, b); } // refused
void u12(std::vector<SV> &a) { if (a.size() > 1) std::swap(a[0], a[1]); } // refused
void u13(std::array<SV, 2> &a) { std::swap(a[0], a[1]); } // refused
void u15(SV a) { std::invoke([](SV &x) { x = "q"; }, a); } // refused
void u20(std::span<SV> a) { if (a.size() > 1) std::swap(a[0], a[1]); } // refused
