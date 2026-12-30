// Library calls that make an object without being given one, whose pointers are then empty. Safe C++ reports the class N,
// once for all of them (so cxx-diff.sh lists that line); --strict reports each call.
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

struct N { int v = 0; std::unique_ptr<N> l; };
void x5(std::vector<N> &v) { v.resize(3); } // refused, stricter than Safe C++
void x6(std::vector<N> &v) { v.emplace_back(); } // refused, stricter than Safe C++
void x7() { std::vector<N> v(3); } // refused, stricter than Safe C++
void x8(std::map<int, N> &m) { m[3].v = 1; } // refused, stricter than Safe C++
void x11(std::optional<N> &m) { m.emplace(); } // refused, stricter than Safe C++
struct P2 { std::string s; int n = 0; };
void x16(std::vector<P2> &v, std::map<int, P2> &m) { v.resize(3); v.emplace_back(); m[1].n = 2; m.try_emplace(1); auto p = std::make_unique<P2>(); std::vector<P2> w(3); } // accepted
void x17(std::vector<N> &v, N n) { v.push_back(std::move(n)); } // accepted
void x18(std::vector<N> &v, N n) { v.emplace_back(std::move(n)); } // accepted
void x19() { auto p = std::make_unique<N>(); } // refused, stricter than Safe C++
void x20(N n) { auto p = std::make_unique<N>(std::move(n)); } // accepted
struct N3 { std::unique_ptr<int> p = std::make_unique<int>(1); };
void x21() { auto p = std::make_unique<N3>(); std::vector<N3> v(3); } // accepted
struct N4 { std::unique_ptr<int> p; N4() : p(std::make_unique<int>(1)) {} };
void x22() { auto p = std::make_unique<N4>(); std::vector<N4> v(3); } // accepted
struct N5 { std::optional<std::unique_ptr<int>> p; };
void x23() { auto p = std::make_unique<N5>(); std::vector<N5> v(3); } // accepted
struct N6 { N n; };
void x24() { auto p = std::make_unique<N6>(); } // refused, stricter than Safe C++
