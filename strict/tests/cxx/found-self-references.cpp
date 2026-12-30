// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <span>
#include <string>
#include <string_view>
#include <vector>
#include <functional>
#include <optional>
#include <array>
using SV = std::string_view; using S = std::string; using V = std::vector<int>;
struct Node { std::vector<Node> kids; int value = 0; }; using NV = std::span<Node>;
class [[gsl::Pointer]] Vw { SV s; public: explicit Vw(SV x [[clang::lifetimebound]]) : s(x) {} const Vw &self() const [[clang::lifetimebound]] { return *this; } Vw &inc() [[clang::lifetimebound]] { s = s.substr(1); return *this; } Vw &operator++() [[clang::lifetimebound]] { return *this; } }; // refused
const Vw &p1(Vw v) { return ++v; } // refused
const Vw &p2(Vw v) { return v.self(); } // refused
const Vw &p3(Vw v) { return v.inc(); } // refused
void put4(std::vector<SV> &out, const S &a, const S &b);
unsigned p11(const S &keep) { std::vector<SV> v(1); { S t = "x"; put4(v, t, keep); } return v[0].size(); } // refused
unsigned long p16(const S &s) { return std::function<SV(const S &)>([](const S &x) -> SV { return x; })(s).size(); } // refused
void p20(std::vector<Node> &a) { std::vector<NV> d; d.push_back(NV(a[0].kids)); std::vector<NV> c; c.push_back(NV(a)); std::swap(c, d); } // refused
std::size_t p26(const S &s) { std::vector<SV> v{s}; std::vector<SV> w{s}; std::swap(v, w); return v.size(); } // refused
