// Taking a value out of a const owner, a borrow in a temporary pair, tables declared without a value, free begin() and end(), and a memory resource the caller gives.
#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <memory_resource>
#include <set>
#include <string>
#include <string_view>
#include <vector>
struct Node { int n = 0; std::string s; };
Node b1(const std::unique_ptr<Node> &p) { if (!p) return {}; return std::move(*p); } // refused
Node b2(const std::unique_ptr<Node> &p) { if (!p) return {}; return *p; } // accepted
Node b3(const std::unique_ptr<const Node> &p) { if (!p) return {}; return *p; } // accepted
Node b4(std::unique_ptr<Node> &p) { if (!p) return {}; return std::move(*p); } // accepted
std::string b5(const std::unique_ptr<std::string> &p) { if (!p) return {}; return std::move(*p); } // refused
std::string b6(const std::unique_ptr<Node> &p) { if (!p) return {}; return std::move(p->s); } // refused
std::string b7(const std::unique_ptr<Node> &p) { if (!p) return {}; std::string t = std::move(p->s); return t; } // refused
void b8(const std::unique_ptr<std::string> &p, std::vector<std::string> &v) { if (!p) return; v.push_back(std::move(*p)); } // refused
std::vector<int> b9(const std::unique_ptr<std::vector<int>> &p) { if (!p) return {}; std::vector<int> v; v = std::move(*p); return v; } // refused
Node b10(const std::shared_ptr<Node> &p) { if (!p) return {}; return std::move(*p); } // refused
struct Own { std::unique_ptr<Node> p; Node take() const { if (!p) return {}; return std::move(*p); } Node copy() const { if (!p) return {}; return *p; } }; // refused
void d1(std::map<int, std::string> &m, int k, std::string v) { auto it = m.insert({k, v}).first; (void)it; } // refused
void d2(std::map<int, std::string> &m, int k, std::string v) { bool in = m.insert({k, v}).second; (void)in; } // accepted
void d3(std::map<int, std::string> &m, int k, std::string v) { auto it = m.try_emplace(k, v).first; (void)it; } // refused
void d4(std::set<int> &m, int k) { auto it = m.insert(k).first; (void)it; } // refused
void d5(std::set<int> &m, int k) { auto it = m.insert(k); (void)it; } // refused
void d6(std::map<int, std::string> &m, int k) { m.insert({k, "x"}); } // accepted
int d7(std::set<int> &m, int k) { auto it = m.insert(k).first; m.clear(); return *it; } // refused
int d8(std::set<int> &m, int k) { return *m.insert(k).first; } // refused
void d9(std::map<int, std::string> &m, int k) { m.emplace(k, "x").first->second += "y"; } // refused
bool d10(std::map<int, std::string> &m, int k) { return m.emplace(k, "x").second; } // refused
void d11(std::map<int, std::string> &m, int k) { if (auto r = m.emplace(k, "x"); r.second) k = 1; } // refused
std::pair<std::string_view, int> pr(const std::string &s [[clang::lifetimebound]]);
int d12(const std::string &s) { std::string_view v = pr(s).first; return v.size(); } // accepted
int d13(const std::string &s) { return pr(s).second; } // accepted
int d14(std::vector<int> &v) { auto m = std::minmax_element(v.begin(), v.end()).first; return m == v.end(); } // refused
struct G { static const std::string_view m[]; static constexpr std::string_view c = "x"; static const int n[]; }; // refused
const std::string_view G::m[] = {"x"};
const int G::n[] = {1};
struct G2 { static const std::string_view m; }; // refused
const std::string_view G2::m = "x";
struct G3 { static const std::string_view m[]; }; // refused
extern const std::string_view gg[]; // refused
const std::string_view gg[] = {"x"};
extern const std::string_view g2; // refused
const std::string_view g2 = "x";
extern const int g3[];
const int g3[] = {1};
namespace free_ends {
struct Two { std::deque<int> a, b; };
std::deque<int>::iterator begin(Two &t) { return t.a.begin(); } // accepted
std::deque<int>::iterator end(Two &t) { return t.b.end(); } // accepted
struct One { std::deque<int> a, b; };
std::deque<int>::iterator begin(One &t) { return t.a.begin(); } // accepted
std::deque<int>::iterator end(One &t) { return t.a.end(); } // accepted
}
void e1() { free_ends::Two t; std::ranges::fill(t, 7); } // refused
void e3() { free_ends::Two t; for (int &x : t) x = 7; } // refused
void e4() { free_ends::One t; for (int &x : t) x = 7; } // refused
void e5() { free_ends::Two t; std::ranges::sort(t); } // refused
std::pmr::vector<int> f1(std::pmr::memory_resource *r [[clang::lifetimebound]]) { std::pmr::vector<int> v(r); return v; } // accepted
std::pmr::vector<int> f2(std::pmr::memory_resource *r) { std::pmr::vector<int> v; v.push_back(1); return v; } // accepted
std::pmr::vector<int> f3(std::pmr::memory_resource *r) { // refused
  std::pmr::vector<int> v(r); v.push_back(1); return v; } // refused
std::pmr::string f4(std::pmr::memory_resource *r) { // refused
  std::pmr::string v(r); v += "z"; return v; } // refused
std::pmr::vector<int> f5(int n, std::pmr::memory_resource *r) { // refused
  return std::pmr::vector<int>(n, 0, r); } // refused
std::pmr::vector<int> f6(std::pmr::memory_resource *r) {
  std::pmr::vector<int> v(r); v.push_back(2); std::pmr::vector<int> w; w.push_back(v[0]); return w; } // refused
