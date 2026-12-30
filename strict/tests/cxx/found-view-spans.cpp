// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <array>
using SV = std::string_view; using S = std::string;
void kd(std::span<SV> s, const S &l [[clang::lifetime_capture_by(s)]]);
void ks(std::span<SV> s);
void kit(std::vector<SV>::iterator s);
int b1() { std::vector<SV> v(1); std::span<SV> s = v; ks(s); return 0; } // refused
int b3() { std::vector<SV> v(1); auto it = v.begin(); kit(it); return 0; } // refused
int b4() { std::vector<SV> v(1); kit(v.begin()); return 0; } // refused
int b11() { std::vector<SV> v(1); std::span<SV> s = v; ks(s.first(1)); return 0; } // refused
int b12() { std::vector<SV> v(1); S l; std::span<SV> s = v; kd(s, l); return 0; } // refused
int b13() { std::vector<std::vector<SV>> v(1); ks(v[0]); return 0; } // refused
int b14(std::span<SV> s) { ks(s.first(1)); return 0; } // refused
int b15() { std::vector<SV> v(1); ks(std::span(v).first(1)); return 0; } // refused
int b17() { std::vector<SV> v(1); std::vector<SV> &r = v; ks(r); return 0; } // refused
struct H { std::span<SV> s; int f() { ks(s); return 0; } }; // refused
