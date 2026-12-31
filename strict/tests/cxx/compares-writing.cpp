// What the library compares two elements with must not write through either: both can be one element.
#include <algorithm>
#include <memory>
#include <set>
#include <span>
#include <vector>
struct Node { std::vector<Node> kids; int value = 0; };
struct Cmp { bool operator()(Node &a, Node &b) const { a.kids.clear(); return b.value < 0; } };
struct Ok { bool operator()(const Node &a, const Node &b) const { return a.value < b.value; } };
bool swaps(Node &a, Node &b) { std::swap(a, b); return true; }
struct Base { operator decltype(&swaps)() const { return swaps; } };
struct Converts : Base {};
void s1() { std::set<Node, Cmp> s; } // refused
void s2() { std::set<Node, Ok> s; } // accepted
void s3() { using Q = std::set<Node, Cmp>; Q().clear(); } // refused
void s4() { auto p = std::make_unique<std::set<Node, Cmp>>(); } // refused
struct F1 { std::set<Node, Cmp> f; }; // refused
struct F2 { std::set<Node, Ok> f; }; // accepted
void g1(std::vector<Node> &r) { std::sort(r.begin(), r.end(), [](auto &x, auto &y) { return x.value < y.value; }); } // refused
void g2(std::vector<Node> &r) { std::sort(r.begin(), r.end(), [](const auto &x, const auto &y) { return x.value < y.value; }); } // accepted
void g3(std::vector<std::span<Node>> &r) { std::sort(r.begin(), r.end(), [](auto x, auto y) { return x[0].value < y[0].value; }); } // refused
void g4(std::vector<std::span<const int>> &r) { std::sort(r.begin(), r.end(), [](auto x, auto y) { return x[0] < y[0]; }); } // accepted
void g5(std::vector<int> &r) { std::sort(r.begin(), r.end(), [](auto x, auto y) { return x < y; }); } // accepted
void c1(std::vector<Node> &r) { std::sort(r.begin(), r.end(), Converts{}); } // refused
void c2(std::vector<Node> &r) { std::sort(r.begin(), r.end(), Ok{}); } // accepted
// Taking out a view that can free what it refers to leaves two of another one.
void e1(std::vector<std::span<Node>> &r) { std::erase_if(r, [](std::span<Node> a) { return a.empty(); }); } // refused
void e2(std::vector<std::span<int>> &r) { std::erase_if(r, [](std::span<int> a) { return a.empty(); }); } // accepted
