// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>
using SV = std::string_view; using S = std::string; using V = std::vector<int>; using SP = std::span<int>;
void s1(SV a, SV b) { std::swap(a, b); } // refused
void s2(SP a, SP b) { std::swap(a, b); } // refused
void s4(const S &x, const S &y) { SV a = x, b = y; std::swap(a, b); } // refused
void s5(SP a, SP b) { using std::swap; swap(a, b); } // refused
void s6(V &v) { auto i = v.begin(), j = v.begin(); std::swap(i, j); } // refused
void s8(SV a, SV b) { a = std::exchange(b, a); } // refused
void s9(SV a, SV b) { std::ranges::swap(a, b); } // refused
void s17(std::pair<SV, int> a, std::pair<SV, int> b) { std::swap(a, b); } // refused
void s18(std::reference_wrapper<int> a, std::reference_wrapper<int> b) { std::swap(a, b); } // refused
void s19(SV a) { std::exchange(a, SV("x")); } // refused
struct A1 { int x; }; struct A2 { A1 a; }; struct A3 { A2 a; }; struct A4 { A3 a; }; struct A5 { A4 a; }; struct A6 { A5 a; }; struct A7 { A6 a; }; struct A8 { A7 a; }; struct A9 { A8 a; }; struct A10 { A9 a; }; struct A11 { A10 a; }; // refused
using L1 = std::vector<std::vector<std::vector<std::vector<std::vector<std::vector<std::vector<std::vector<SV>>>>>>>>;
struct Holds { L1 v; }; // refused
using P1 = std::vector<std::vector<std::vector<std::vector<std::vector<std::vector<std::vector<std::vector<std::shared_ptr<int>>>>>>>>>;
int deep4(P1 p) { std::jthread t([p] { (void)p; }); return 0; } // refused
