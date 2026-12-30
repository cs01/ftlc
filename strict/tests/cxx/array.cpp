// std::array of strings.
#include <array>
#include <string>
#include <string_view>
#include <vector>

using S = std::string;
int g1() { std::array<S, 2> t{S("a"), S("b")}; std::string_view r = t[0]; t[1] = "x"; return (int)r.size(); } // refused
int g2() { std::array<S, 2> t{S("a"), S("b")}, u; std::string_view r = t[0]; u = t; return (int)r.size() + (int)u.size(); } // accepted
int g3() { std::array<S, 2> t{S("a"), S("b")}, u; std::string_view r = t[0]; t = u; return (int)r.size(); } // refused
int g4() { std::array<int, 2> t{1, 2}, u{3, 4}; int &r = t[0]; t = u; return r; } // accepted, refused by Safe C++
int g5() { std::array<S, 2> t{S("a"), S("b")}; auto u = std::move(t); t = std::array<S, 2>{}; return (int)t[0].size() + (int)u.size(); } // accepted
int g6(std::vector<std::array<S, 2>> v) { v.push_back({S("a"), S("b")}); for (auto &a : v) for (S &s : a) s += "x"; return (int)v.size(); } // accepted
int g7() { S t[2] = {S("a"), S("b")}; std::string_view r = t[0]; t[0] = "bbb"; return (int)r.size(); } // refused
