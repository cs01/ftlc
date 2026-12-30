// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <algorithm>
#include <functional>
#include <iterator>
#include <memory>
#include <numeric>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>
using V = std::vector<int>; using S = std::string; using SV = std::string_view; using It = V::iterator; using CIt = V::const_iterator;
struct Node { std::vector<Node> kids; int value = 0; }; using NV = std::span<Node>; using NI = std::vector<Node>::iterator;
template <class I> struct Two { I a; I b; Two(I x, I y) : a(x), b(y) {} int first() const { return *a; } }; // refused
int c1(It a, It b) { Two<It> t(a, b); return t.first(); } // refused
int c4(std::vector<Node> &a, std::vector<Node> &b) { std::vector<NV> v{NV(a), NV(b)}; return (int)v.size(); } // refused
