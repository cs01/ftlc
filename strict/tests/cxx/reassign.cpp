// Moving a struct, giving it a new value, and using it again.
#include <memory>
#include <string>
#include <utility>
#include <vector>

struct P { std::string s; std::vector<int> v; int n = 0; };
int q1(P a) { P b = std::move(a); a = P{}; return a.n + b.n + (int)a.s.size(); } // accepted
int q2(P a, std::vector<P> &v) { v.push_back(std::move(a)); a = P{"x", {}, 1}; return a.n; } // accepted
int q3(P a) { P b = std::move(a); return (int)a.s.size(); } // refused
int q4(P a) { std::vector<P> v; for (int i = 0; i < 3; ++i) { a.n = i; v.push_back(std::move(a)); a = P{}; } return (int)v.size(); } // accepted
int q5(P a) { P b = std::move(a); P c; a = c; return a.n; } // accepted
int q6(P a) { P b = std::move(a); a.n = 1; return a.n + (int)a.s.size(); } // refused
int q7(P a) { std::string t = std::move(a.s); a.s = "x"; return (int)a.s.size() + a.n; } // accepted
