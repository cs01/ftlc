// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <string>
#include <string_view>
#include <span>
#include <vector>
using SV = std::string_view; using S = std::string;
struct [[clang::lifetime_params(a)]] A1 { SV v [[clang::lifetime(a)]]; };
struct [[gsl::Pointer]] A2 { SV v; };
struct A3 { SV v; };
struct A4 { SV v; int n = 0; };
struct [[clang::lifetime_params(a)]] A5 { SV v [[clang::lifetime(a)]]; int n = 0; };
int f1(const S &x) { A1 a{x}; return (int)a.v.size(); } // refused
int f2(const S &x) { A2 a{x}; return (int)a.v.size(); } // refused
int f3(const S &x) { A3 a{x}; return (int)a.v.size(); } // refused
int f4(const S &x) { A4 a{x, 1}; return (int)a.v.size(); } // refused
int f5(const S &x) { A5 a{x, 1}; return (int)a.v.size(); } // refused
int f6(const S &x) { A1 a = {x}; return (int)a.v.size(); } // refused
int f7(const S &x) { A1 a(x); return (int)a.v.size(); } // refused
int f8(const S &x) { return (int)A1{x}.v.size(); } // refused
int f9(SV x) { A1 a{x}; return (int)a.v.size(); } // refused
int f10() { A1 a{}; return (int)a.v.size(); } // refused
A1 f12(SV x) { return {x}; } // refused
A1 f13(SV x) { return A1{x}; } // refused
int f14(SV x) { A1 a{.v = x}; return (int)a.v.size(); } // refused
int f15() { A1 a{"lit"}; return (int)a.v.size(); } // refused
void g(A1 a);
void f16(SV x) { g({x}); } // refused
