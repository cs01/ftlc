// Cases --strict accepted and Safe C++ 0.5.32 refused, when they were first compared (strict/cxx-diff.sh).
#include <algorithm>
#include <functional>
#include <string>
#include <vector>
struct Node { std::vector<Node> children; int value = 0; };
struct D0 { bool operator()(Node &n) const { n.children.clear(); return true; } };
struct D1 : D0 {};
bool fnc(Node &n);
struct F1 { bool operator()(Node &a, const Node &b) const { a.children.clear(); return false; } };
bool fn2(Node &a, const Node &b);
int q1(std::vector<Node> &r) { Node &k = r[0].children[0]; (void)std::all_of(r.begin(), r.end(), D0{}); return k.value; } // refused
int q2(std::vector<Node> &r) { Node &k = r[0].children[0]; (void)std::all_of(r.begin(), r.end(), [](Node &n) { n.children.clear(); return true; }); return k.value; } // refused
int q3(std::vector<Node> &r) { Node &k = r[0].children[0]; (void)std::all_of(r.begin(), r.end(), fnc); return k.value; } // refused
int q4(std::vector<Node> &r) { Node &k = r[0].children[0]; std::for_each(r.begin(), r.end(), D1{}); return k.value; } // refused
int q5(std::vector<Node> &r) { Node &k = r[0].children[0]; std::ranges::for_each(r, D1{}); return k.value; } // refused
int q6(std::vector<Node> &r) { D1 d; Node &k = r[0].children[0]; (void)std::any_of(r.begin(), r.end(), d); return k.value; } // refused
void q9(std::vector<Node> &r) { std::sort(r.begin(), r.end(), F1{}); } // refused
void q10(std::vector<Node> &r) { (void)std::is_sorted(r.begin(), r.end(), fn2); } // refused
int q14(std::vector<Node> &r) { Node &k = r[0].children[0]; (void)std::all_of(r.begin(), r.end(), [](auto &n) { n.children.clear(); return true; }); return k.value; } // refused
std::size_t s4(std::vector<std::string> &v) { std::string_view k = v[0]; std::for_each(v.begin(), v.end(), [](std::string &x) { x.clear(); }); return k.size(); } // refused
std::size_t s6(std::vector<std::string> &v) { std::string &k = v[0]; std::ranges::for_each(v, [](std::string &x) { x.clear(); }); return k.size(); } // refused
std::size_t s7(std::vector<std::string> &v) { std::string_view k = v[0]; std::ranges::for_each(v, [](std::string &x) { x.clear(); }); return k.size(); } // refused
