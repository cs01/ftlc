// Loops, throws, iterators from structured bindings and algorithms over spans.
#include <algorithm>
#include <map>
#include <memory>
#include <numeric>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

struct N { int v = 0; std::unique_ptr<N> l; std::unique_ptr<N> r; };
std::string_view trim(std::string_view s) { return s; }
std::optional<int> num(std::string_view s) { return (int)s.size(); }
int t1(std::istringstream &in) { std::string line; int n = 0; while (std::getline(in, line)) { if (trim(line).empty()) continue; ++n; } return n; } // accepted
int t2(std::istringstream &in) { std::string line; int n = 0; while (std::getline(in, line)) { if (auto x = num(line)) n += *x; } return n; } // accepted
int t3(std::istringstream &in) { std::string line; int n = 0; while (std::getline(in, line)) { n += (int)trim(line).size(); } return n; } // accepted
int t4(std::istringstream &in) { std::string line; int n = 0; while (std::getline(in, line)) { std::string_view w = line; n += (int)w.size(); } return n; } // accepted
int t5() { std::string line; int n = 0; for (int i = 0; i < 4; ++i) { line += "x"; if (trim(line).empty()) continue; ++n; } return n; } // accepted
int t6(std::span<const int> s) { return std::accumulate(s.begin(), s.end(), 0); } // accepted
int t7(std::span<const int> s) { return std::accumulate(s.begin(), s.end(), 0, [](int a, int b) { return a + b; }); } // accepted
int t8(std::span<const int> s) { return (int)std::count(s.begin(), s.end(), 0); } // accepted
int t9(const N &n) { return n.l->l->v; } // accepted
int t10(const N &n) { return n.l->v; } // accepted
int t11(const N &n) { if (!n.l) return 0; return n.l->v; } // accepted
int t12(const N &n) { if (!n.l || !n.r) return 0; return n.l->v + n.r->v; } // accepted
int t13(const N &n) { if (!n.l || !n.r) return 0; return t11(*n.l) + t11(*n.r); } // accepted
int t14(const N &n) { if (!n.l || !n.r) return 0; const int a = t11(*n.l), b = t11(*n.r); return a + b; } // accepted
int t15(const N &n) { if (!n.l || !n.r) throw std::runtime_error("x"); return n.l->v + n.r->v; } // accepted
int t16(const N &n) { if (n.l && n.r) return n.l->v + n.r->v; return 0; } // accepted
int t17() { std::map<int, std::string> m; auto [it, ok] = m.try_emplace(1, "a"); return (int)it->second.size(); } // refused
int t18() { std::map<int, std::string> m; auto [it, ok] = m.try_emplace(1, "a"); m.clear(); return (int)it->second.size(); } // refused
int t19() { std::map<int, std::string> m; auto [it, ok] = m.try_emplace(1, "a"); ++it; return (int)it->second.size(); } // refused
int t20() { std::map<int, std::string> m; auto p = m.try_emplace(1, "a"); ++p.first; return (int)p.first->second.size(); } // refused
int t21(std::span<const int> s, std::span<const int> t) { return (int)std::count(s.begin(), t.end(), 0); } // refused
int t22(std::span<const int> s, std::span<const int> t) { return std::inner_product(s.begin(), s.end(), t.begin(), 0); } // refused
void t23(std::span<const int> s, std::span<int> t) { std::copy(s.begin(), s.end(), t.begin()); } // refused
int t24(std::span<const int> s) { return (int)std::count(s.end(), s.begin(), 0); } // refused
int t25(std::span<int> s) { auto b = s.begin(); auto e = s.end(); return (int)std::count(b, e, 0); } // refused
int t26(std::span<int> s) { return (int)std::count(s.begin(), s.begin() + 9, 0); } // refused
int t27() { std::string a = "x"; std::string_view w = a; a = "yyyyyyyyyyyyyyyyyyyyyyyyyyy"; w = a; return (int)w.size(); } // accepted
int t28() { std::string a = "x", b = "z"; std::string_view w = a; w = b; a = "yyyyyyyyyyyyyyyyyyyyyyyyyyy"; return (int)w.size(); } // accepted
int t29() { std::string a = "x", b = "z"; std::string_view w = a; w = b; b = "yyyyyyyyyyyyyyyyyyyyyyyyyyy"; return (int)w.size(); } // refused
int t30(bool c) { std::string a = "x", b = "z"; std::string_view w = a; if (c) w = b; a = "yyyyyyyyyyyyyyyyyyyyyyyyyyy"; return (int)w.size(); } // refused
int t31(const std::unique_ptr<int> &p) { try { if (!p) throw 1; } catch (int) { return *p; } return *p; } // refused, stricter than Safe C++
int t32() { std::string s = "a"; std::string_view w = s; try { s += "bbbbbbbbbbbbbbbbbbbbbbbbb"; throw 1; } catch (int) { return (int)w.size(); } return 0; } // refused
int t33(bool c) { std::string s = "a"; std::string_view w = s; try { if (c) { s += "bbbbbbbbbbbbbbbbbbbbbbbbb"; throw 1; } } catch (int) { return (int)w.size(); } return 0; } // refused
int t34(std::optional<int> o) { return o ? *o : throw 1; } // accepted
int t35(std::unique_ptr<int> p, bool c) { int x = c ? throw 1 : 2; return x + *p; } // accepted
