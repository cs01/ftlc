// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <functional>
#include <string>
#include <string_view>
#include <span>
#include <vector>
#include <map>
using SV = std::string_view; using S = std::string;
struct F1 { std::function<SV()> f; }; // refused
int f1() { std::function<SV(const S &)> f = [](const S &x) -> SV { return x; }; return (int)f("x").size(); } // refused
int f2(const std::function<int &(int)> &f) { return f(1); } // refused
int f3(std::function<const S &()> f) { return (int)f().size(); } // refused
int f5() { std::vector<std::function<SV()>> v; return (int)v.size(); } // refused
int f6(const std::function<std::span<int>()> &f) { return f()[0]; } // refused
int f7(const std::function<std::vector<SV>()> &f) { return (int)f().size(); } // refused
int f8(const std::function<int *()> &f) { return f() != nullptr; } // refused
int f11(const S &s) { return (int)std::function<SV(const S &)>([](const S &x) -> SV { return x; })(s).size(); } // refused
int f12() { auto f = std::function<SV()>([] { return SV("x"); }); return (int)f().size(); } // refused
int f13(const std::map<int, std::function<SV()>> &m) { return (int)m.size(); } // refused
int f16(const std::function<SV()> &g) { return 1; } // refused
