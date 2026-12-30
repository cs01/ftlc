#include <deque>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
int b1() { std::vector<int> v{1}; int &r = v[0]; v.push_back(2); return r; }
std::string_view b2() { std::string s = "x"; return s; }
int b3() { std::vector<int> v{1}; for (int x : v) v.push_back(x); return 0; }
int b4() { std::string_view w = std::string("abc"); return static_cast<int>(w.size()); }
const int &b5() { int x = 1; return x; }
int b6() { auto p = std::make_unique<int>(1); auto q = std::move(p); return *p; }
int b7() { std::string s = "a"; const char &c = s[0]; s += "bbbbbbbbbbbbbbbbbbbbbbb"; return c; }
int b8() { std::map<int, int> m{{1, 2}}; int &r = m[1]; m.clear(); return r; }
int b9() { std::optional<int> o; return *o; }
int b10() { std::vector<int> v{1}; std::span<int> s(v); v.resize(100); return s[0]; }
int b11() { std::vector<int> v{1}; auto it = v.begin(); v.clear(); return *it; }
int b12(int *p) { return p[1]; }
int b13() { std::string_view w; { std::string s = "q"; w = s; } return static_cast<int>(w.size()); }
