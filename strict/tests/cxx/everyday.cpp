// Correct code, one function a line.
#include <algorithm>
#include <any>
#include <array>
#include <atomic>
#include <bitset>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <expected>
#include <filesystem>
#include <format>
#include <forward_list>
#include <fstream>
#include <functional>
#include <future>
#include <iomanip>
#include <iostream>
#include <list>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <optional>
#include <queue>
#include <random>
#include <ranges>
#include <regex>
#include <set>
#include <shared_mutex>
#include <span>
#include <sstream>
#include <stack>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>
#include <variant>
#include <vector>

int e1(std::vector<int> &v) { int t = 0; while (!v.empty()) { t += v.back(); v.pop_back(); } return t; } // accepted
int e2(std::queue<int> &v) { int t = 0; while (!v.empty()) { t += v.front(); v.pop(); } return t; } // accepted
int e3(std::priority_queue<int> &v) { int t = 0; while (v.size() > 1) { int a = v.top(); v.pop(); if (!v.empty()) { t += a + v.top(); v.pop(); } } return t; } // accepted
int e4() { std::stack<int> s; s.push(1); s.pop(); return (int)s.size(); } // accepted
int e5() { std::vector<int> s; s.push_back(1); s.pop_back(); return (int)s.size(); } // accepted
void e6(std::vector<int> &v) { for (auto it = v.begin(); it != v.end();) { if (*it == 1) it = v.erase(it); else ++it; } } // accepted
std::string_view e7(std::string_view s) { while (!s.empty() && s.front() == ' ') s.remove_prefix(1); return s; } // accepted
void e8(std::string &s) { while (!s.empty() && s.back() == ' ') s.pop_back(); } // accepted
void e9(std::vector<int> &v) { std::erase_if(v, [](int x) { return x == 1; }); std::ranges::sort(v); std::sort(v.begin(), v.end()); } // accepted
void e10(std::vector<int> &v) { if (!v.empty()) v.erase(v.begin()); } // accepted
void e11(std::deque<int> &v) { if (v.size() >= 3) v.pop_front(); } // accepted
void e12(std::list<int> &v) { if (v.empty()) return; v.pop_front(); } // accepted
void e13(std::vector<int> &v, int x) { v.insert(v.begin(), x); v.insert(v.end(), x); } // accepted
void e14(std::vector<int> &v, const std::vector<int> &w) { v.insert(v.end(), w.begin(), w.end()); } // accepted
int e15(const std::vector<int> &v) { int best = v.at(0); for (std::size_t i = 1; i < v.size(); ++i) if (v[i] > best) best = v[i]; return best; } // accepted
int e16(const std::vector<int> &v) { auto it = std::max_element(v.begin(), v.end()); return it == v.end() ? 0 : *it; } // accepted
int e17(const std::vector<int> &v) { auto it = std::find(v.begin(), v.end(), 3); if (it != v.end()) return *it; return 0; } // accepted
int e18(const std::map<std::string, int> &m) { int t = 0; for (const auto &[k, v] : m) t += v + (int)k.size(); return t; } // accepted
void e19(std::vector<std::vector<int>> &v) { for (auto &r : v) if (!r.empty()) r.pop_back(); } // accepted
struct S { std::vector<int> st; int pop() { if (st.empty()) return 0; int x = st.back(); st.pop_back(); return x; } };
int e21(S &s) { while (!s.st.empty()) s.st.pop_back(); return 0; } // accepted
int e22(std::vector<int> v) { std::vector<int> w(v.begin(), v.end()); std::reverse(w.begin(), w.end()); return (int)w.size(); } // accepted
int e23(std::vector<int> v) { std::vector<int> w; std::copy(v.begin(), v.end(), std::back_inserter(w)); return (int)w.size(); } // accepted
int e24(std::vector<int> v) { std::vector<int> w; std::transform(v.begin(), v.end(), std::back_inserter(w), [](int x) { return x * 2; }); return (int)w.size(); } // accepted
std::string h1(int x) { return std::to_string(x) + "a" + std::string("b"); } // accepted
std::string h2(const std::string &a) { std::string r; for (char c : a) r += c; r.append("abc"); r.push_back('x'); return r; } // accepted
std::string h3(const std::string &a) { return a.substr(1) + a.substr(0, 1); } // accepted
bool h4(const std::string &a) { return a.starts_with("x") || a.ends_with("y") || a.find('c') != std::string::npos || a == "z" || a < "b"; } // accepted
std::string h6(int x) { return std::format("{} {}", x, "a"); } // accepted
std::string h7() { std::ostringstream os; os << 1 << "a"; return os.str(); } // accepted
int h8(const std::string &s) { std::istringstream is(s); int a = 0, b = 0; is >> a >> b; return a + b; } // accepted
std::vector<std::string> h9(const std::string &s) { std::vector<std::string> r; std::istringstream is(s); std::string w; while (is >> w) r.push_back(w); return r; } // accepted
std::vector<std::string> h10(std::string_view s, char d) { std::vector<std::string> r; std::size_t at = 0; while (at <= s.size()) { std::size_t e = s.find(d, at); if (e == std::string_view::npos) e = s.size(); r.emplace_back(s.substr(at, e - at)); at = e + 1; } return r; } // accepted
int h11() { std::map<std::string, int> m; m["a"] = 1; ++m["a"]; m.insert({"b", 2}); m.erase("a"); return m.contains("b") ? m.at("b") : 0; } // accepted
int h12() { std::unordered_map<std::string, std::vector<int>> m; m["a"].push_back(1); int t = 0; for (const auto &[k, v] : m) for (int x : v) t += x; return t; } // accepted
int h13() { std::set<int> s{1, 2}; s.insert(3); int t = 0; for (int x : s) t += x; return t + (int)s.count(1); } // accepted
int h15() { std::unique_ptr<int> p = std::make_unique<int>(3); *p = 4; auto q = std::move(p); return *q; } // accepted
int h16() { std::shared_ptr<const int> p = std::make_shared<const int>(3); auto q = p; return *q + (int)p.use_count(); } // accepted
std::optional<int> h17(int x) { if (x > 0) return x; return std::nullopt; } // accepted
int h18(int x) { if (auto r = h17(x)) return *r; return h17(x).value_or(3); } // accepted
int h19(const std::variant<int, std::string> &v) { if (std::holds_alternative<int>(v)) return std::get<int>(v); return (int)std::get<std::string>(v).size(); } // accepted
int h20(const std::variant<int, std::string> &v) { return std::visit([](const auto &x) { if constexpr (std::is_same_v<std::decay_t<decltype(x)>, int>) return x; else return (int)x.size(); }, v); } // accepted
int h21() { std::array<int, 3> a{1, 2, 3}; std::ranges::sort(a); int t = 0; for (int x : a) t += x; return t + a[0] + (int)a.size(); } // accepted
int h22(std::span<const int> s) { int t = 0; for (std::size_t i = 0; i < s.size(); ++i) t += s[i]; for (int x : s.subspan(0)) t += x; return t; } // accepted
int h23() { std::vector<int> v{1, 2}; return h22(v) + h22(std::array<int, 2>{1, 2}); } // accepted
int h24() { std::pair<int, std::string> p{1, "a"}; auto [a, b] = p; return a + (int)b.size() + p.first; } // accepted
std::tuple<int, std::string> h25() { return {1, "a"}; } // accepted, refused by Safe C++
int h27() { std::function<int(int)> f = [](int x) { return x + 1; }; return f(1); } // accepted
int h28() { std::mutex m; std::lock_guard<std::mutex> l(m); return 1; } // accepted
int h29() { std::atomic<int> a{0}; a++; a.fetch_add(2); return a.load(); } // accepted
int h30(std::vector<int> &v) { std::ranges::sort(v, std::greater<>{}); return std::accumulate(v.begin(), v.end(), 0); } // accepted
int h32() { std::vector<std::vector<int>> g(3, std::vector<int>(4, 0)); g[1][2] = 5; return g[1][2]; } // accepted
int h34() { std::ifstream f("a"); std::string l; int n = 0; while (std::getline(f, l)) n += (int)l.size(); return n; } // accepted
int h36() { std::queue<int> q; q.push(1); while (!q.empty()) { int x = q.front(); q.pop(); if (x < 3) q.push(x + 1); } return 0; } // accepted
int h37() { std::priority_queue<std::pair<int, int>> q; q.emplace(1, 2); auto [a, b] = q.top(); return a + b; } // accepted
int h38() { std::list<int> l{1, 2}; l.push_back(3); l.push_front(0); return l.front() + l.back() + (int)l.size(); } // accepted
int h39(const std::vector<int> &v) { return (int)std::count_if(v.begin(), v.end(), [](int x) { return x > 0; }) + std::ranges::max(v); } // accepted
int h40() { auto t = std::chrono::steady_clock::now(); return (int)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t).count(); } // accepted
int h41() { std::mt19937 g(1); std::uniform_int_distribution<int> d(0, 3); return d(g); } // accepted
int h42() { std::bitset<8> b; b.set(1); return (int)b.count(); } // accepted
bool h43(const std::string &s) { return std::filesystem::exists(s); } // accepted
int h44() { std::expected<int, std::string> e = 1; if (e) return *e; return 0; } // accepted, refused by Safe C++
int h45(const std::string &s) { return std::stoi(s); } // accepted
std::string h46(std::string s) { std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)std::tolower(c); }); return s; } // accepted
std::string h47(std::string s) { for (char &c : s) c = (char)std::tolower((unsigned char)c); std::reverse(s.begin(), s.end()); return s; } // accepted
int h48() { std::vector<std::unique_ptr<int>> v; v.push_back(std::make_unique<int>(1)); int t = 0; for (const auto &p : v) if (p) t += *p; return t; } // accepted
struct Node { int v = 0; std::unique_ptr<Node> next; };
int h49(const Node &n) { int t = n.v; if (n.next) t += h49(*n.next); return t; } // accepted
void h50(std::vector<std::string> &v, std::string s) { v.push_back(std::move(s)); v.emplace_back(3, 'c'); v.resize(10); v.reserve(20); std::swap(v[0], v[1]); } // accepted
