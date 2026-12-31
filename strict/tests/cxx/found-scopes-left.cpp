// -std=c++23
// Where the life of a variable or a temporary ends: at every way out of its scope, and at the end of every full expression.
#include <array>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>
std::array<int, 3> mk();
int brk1() { std::span<const int> w; while (true) { std::array<int, 3> s{1, 2, 3}; w = s; break; } return w[0]; } // refused
int brk2(int n) { std::span<const int> w; do { std::array<int, 3> s{1, 2, 3}; w = s; if (n) continue; w = {}; } while (w[0] != 1); return 0; } // refused
int brk3(int n) { std::string_view w = "a"; switch (n) { case 1: { std::string s = "b"; w = s; break; } default: break; } return w.size(); } // refused
int brk4(int n) { std::string_view w = "a"; for (int i = 0; i < n; ++i) { std::string s = "b"; if (i) { w = s; { break; } } } return w.size(); } // refused
int brk5(int n) { std::string out; for (int i = 0; i < n; ++i) { std::string s = "b"; std::string_view w = s; if (w.size()) { out = std::string(w); break; } } return out.size(); } // accepted
int brk6(const std::string &a, int n) { std::string_view w = "a"; while (n) { std::string s = "b"; w = a; if (s.size()) break; --n; } return w.size(); } // accepted
int brk7(std::unique_ptr<int> p, int n) { for (int i = 0; i < n; ++i) { if (!p) continue; auto q = std::move(p); p = std::make_unique<int>(*q); if (*p) break; } return n; } // accepted
int cond1() { std::span<const int> v; if ((v = mk()).size()) return v[0]; return 0; } // refused
int cond2() { std::span<const int> v; int n = 0; while ((v = mk()).size() > std::size_t(n)) n += v[0]; return n; } // refused
int cond3() { std::span<const int> v; switch ((v = mk()).size()) { case 3: return v[0]; } return 0; } // refused
int cond4() { int t = 0, i = 0; for (std::span<const int> v; i < 3; ++i, v = mk()) if (i) t += v[0]; return t; } // refused
int cond5() { std::array<int, 3> a = mk(); std::span<const int> v; if ((v = a).size()) return v[0]; return 0; } // accepted
int cond6() { if (const auto &a = mk(); a[0]) return a[1]; return 0; } // accepted
int cond7(const std::vector<std::string> &v) { int n = 0; for (std::size_t i = 0; i < v.size() && std::string_view(v[i]).size() > 1; ++i) n += v[i][0]; return n; } // accepted
int sw1(int c) { switch (c) { int x; case 0: x = 1; return x; case 1: return x + 1; } return 0; } // refused
int sw2(int c) { switch (c) { case 0: int x; x = 1; return x; case 1: return x; } return 0; } // refused
int sw3(int c) { switch (c) { case 0: int x; x = 1; return x; case 1: x = 2; return x; } return 0; } // accepted
int sw4(int c) { switch (c) { std::array<int, 3> a; case 0: return a[0]; } return 0; } // refused
int duff(int n, std::unique_ptr<int> p) { switch (n) { case 0: if (p) { case 1: return *p; } } return 0; } // refused
int sw5(int n) { int r = 0; switch (n) { case 0: { r = 1; } case 1: { switch (r) { case 1: r = 2; break; default: break; } break; } default: r = 3; } return r; } // accepted
