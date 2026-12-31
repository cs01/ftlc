// -std=c++23
// What an operand borrows is used after the operands that follow it have run: the object, the arguments before, an indexed container.
#include <array>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
using S = std::vector<std::string>;
struct A { int n = 1; int add(int k) const { return n + k; } int f(std::unique_ptr<A> p); };
int clr(std::vector<A> &v); std::string cls(S &v); int cln(S &v); int cls1(std::string &s);
int look(const S &v); int two(const std::string &a, int n);
int o1() { std::vector<A> v(1); return v[0].add(clr(v)); } // refused
int o2() { S v{"a"}; return v[0] == cls(v); } // refused
int o3() { S v{"a"}; std::map<std::string, int> m; m.emplace(v[0], cln(v)); return m.size(); } // refused
int o4(std::unique_ptr<std::array<int, 3>> v) { auto c = [](std::unique_ptr<std::array<int, 3>> &p) { p = std::make_unique<std::array<int, 3>>(); return 0; }; return v ? (*v)[c(v)] : 0; } // refused
int o5() { std::vector<std::function<int(std::string)>> v(1); auto c = [](std::vector<std::function<int(std::string)>> &w) { w.clear(); return std::string(); }; return v[0](c(v)); } // refused
int o6() { std::string s = "abc"; std::pair<std::string_view, int> a{std::string_view(s), cls1(s)}; return a.first[0]; } // refused
int o7() { S v{"a"}; std::string_view w = v[0]; return std::string(w.substr(cln(v))).size(); } // refused
int o8() { auto p = std::make_unique<A>(); return p->f(std::move(p)); } // refused
int o9() { S v{"a"}; return two(v[0], cln(v)); } // refused
int o10() { S v{"a"}; return v[cln(v)].size(); } // accepted
int p1() { S v{"a"}; return v[0] == std::string("x") && two(v[0], look(v)) && v[0].substr(look(v)).size(); } // accepted
int p2() { S v{"a"}; v[0] = cls(v); return v.size(); } // accepted
int p3() { S v{"a"}; v.insert(v.begin(), v[0].substr(1)); std::erase(v, "a"); return v.size(); } // accepted
int p4() { auto p = std::make_unique<A>(); const int n = p->n; auto q = std::move(p); return q->add(n + q->add(1)); } // accepted
int p5(std::map<std::string, S> &m) { m["a"].push_back(std::to_string(m.size())); return m.at("a").at(m.size() - 1).size(); } // accepted
int o11() { std::vector<S> v(1, S{"a"}); auto c = [](std::vector<S> &w) { w.clear(); return 0; }; return v[0][c(v)].size(); } // refused
