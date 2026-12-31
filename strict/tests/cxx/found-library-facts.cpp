// -std=c++23
// What the library checks of an iterator, a character, a range and a stream's text, and which names are the library's.
#include <algorithm>
#include <cctype>
#include <memory>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
int a1() { std::stringstream s; s << "a"; std::string_view w = s.view(); s << "b"; return w[0]; } // refused
int a2() { std::ostringstream s; s << "a"; std::string_view w = s.view(); s << "b"; return w[0]; } // refused
int a3() { std::stringstream s; s << "a"; std::string_view w = s.view(); std::ostream &o = s; o << "b"; return w[0]; } // refused
int a4() { std::vector<int> v; return std::ranges::max(v); } // refused
int a5(const std::vector<std::string> &v) { return std::ranges::min(v).size(); } // refused
int a6() { std::vector<std::vector<int>> g{{}, {1, 2}}; auto it = g[0].begin(); if (it != g[1].end()) return *it; return 0; } // refused
int a7() { std::vector<int> v{1}; auto it = v.begin(); ++it; ++it; if (it != v.end()) return *it; return 0; } // refused
int a8() { std::vector<int> v{1}; auto it = v.begin(); --it; if (it != v.end()) return *it; return 0; } // refused
int a9(std::vector<int> &v) { auto it = v.begin(); it += 9; if (it != v.end()) return *it; return 0; } // refused
int b1(std::vector<int> &v) { auto it = std::next(v.begin(), 9); if (it != v.end()) return *it; return 0; } // refused
int b2(int c) { return std::isalpha(c); } // refused
int b3(const std::string &s) { int n = 0; for (char c : s) n += std::isdigit(c) != 0; return n; } // refused
std::string b4(std::string s) { std::transform(s.begin(), s.end(), s.begin(), ::toupper); return s; } // refused
struct Node : std::enable_shared_from_this<Node> { std::string s = "a"; std::shared_ptr<const Node> self() const { return shared_from_this(); } void set() { s = "b"; } };
int b5() { auto n = std::make_shared<Node>(); auto t = n->self(); std::string_view w = t->s; n->set(); return w[0]; } // refused
const int __g = 1; // refused, stricter than Safe C++: the checks trust these names
void __ftl_put_char(std::vector<int> &v) { v.clear(); }
void b6(std::vector<int> &v) { __ftl_put_char(v); } // refused, stricter than Safe C++: the checks trust these names
struct Hidden { int __n = 0; }; // refused, stricter than Safe C++: the checks trust these names
int b7() { int __n = 1; return __n; } // refused, stricter than Safe C++: the checks trust these names
namespace safe { template <class T> class guarded { T v{}; public: void set(T x) { v = std::move(x); } }; }
int b8() { auto m = std::make_shared<safe::guarded<std::string>>(); std::jthread t([m] { m->set("a"); }); return 0; } // refused
int g1() { std::stringstream s; s << "a"; std::string_view w = s.view(); const int c = w[0]; s << "b"; return c + int(s.view().size()); } // accepted
int g2(const std::vector<int> &v) { if (v.empty()) return 0; return std::ranges::max(v) + std::ranges::max({1, 2}) + std::ranges::max(1, 2); } // accepted
int g3(std::vector<std::vector<int>> &g) { int n = 0; for (auto &r : g) for (auto it = r.begin(); it != r.end(); ++it) n += *it; return n; } // accepted
int g4(std::vector<int> &v) { auto it = v.begin(); if (it != v.end()) ++it; if (it != v.end()) return *it; return 0; } // accepted
int g5(std::vector<int> &v) { for (auto it = v.begin(); it != v.end();) { if (*it == 1) it = v.erase(it); else ++it; } return 0; } // accepted
int g6(std::vector<std::vector<int>> &g) { auto &r = g[0]; auto it = std::find(r.begin(), r.end(), 1); if (it == r.end()) return 0; return *it; } // accepted
int g7(const std::string &s) { int n = 0; for (unsigned char c : s) n += std::isalpha(c) != 0; for (char c : s) n += std::isdigit(static_cast<unsigned char>(c)) != 0; return n + std::isalpha('a') + std::toupper(std::tolower((unsigned char)s[0])); } // accepted
std::string g8(std::string s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::toupper(c); }); return s; } // accepted
int g9() { auto n = std::make_shared<Node>(); n->set(); return 0; } // refused
int h1() { auto n = std::make_shared<const Node>(); return n->self()->s.size(); } // accepted
