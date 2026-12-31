// Objects whose destructor reads what they borrow, and what co_await hands back (sys/noted/wait.h).
#include <array>
#include <memory>
#include <mutex>
#include <noted/wait.h>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>
int count(std::string_view v);
struct [[clang::lifetime_params(a)]] W { std::string_view v [[clang::lifetime(a)]]; explicit W(std::string_view x [[clang::lifetimebound]]) : v(x) {} W(const W &) = default; W &operator=(const W &) = default; ~W() { count(v); } }; // refused
struct [[clang::lifetime_params(a)]] P { std::string_view v [[clang::lifetime(a)]]; explicit P(std::string_view x [[clang::lifetimebound]]) : v(x) {} };
void a1(const std::string &s) { W w(s); { std::string t = "x"; w = W(t); } } // refused
void a2(const std::string &s) { W w(s); std::string t = "x"; w = W(t); } // refused
void a3(const std::string &s) { W w(s); { std::string t = "x"; w = W(t); w = W(s); } } // refused
void a4(const std::string &s) { P w(s); { std::string t = "x"; w = P(t); } } // accepted
void a5(const std::string &s) { P w(s); std::string t = "x"; w = P(t); } // accepted
void a6(const std::string &s) { std::string t = "x"; W w(t); } // accepted
void a7(const std::string &s) { W w(std::string("abcdefgh")); } // refused
void a8(const std::string &s) { P w(std::string("abcdefgh")); } // accepted
void a9(const std::string &s) { std::vector<W> w; std::string t = "x"; w.push_back(W(t)); } // refused
void a10(const std::string &s) { std::vector<P> w; std::string t = "x"; w.push_back(P(t)); } // accepted
void a11(const std::string &s) { std::vector<std::string_view> w; std::string t = "x"; w.push_back(t); } // accepted
void a12(const std::string &s) { std::optional<W> w; std::string t = "x"; w = W(t); } // refused
void a14(const std::string &s) { W w(s); const std::string &t = std::string("x"); w = W(t); } // refused
void a15(const std::string &s) { { W w(s); std::string t = "x"; w = W(t); w = W(s); } } // refused
void a16(int n) { std::string t = "x"; for (int i = 0; i < n; ++i) { W w(t); w = W(t); } } // accepted
void b1() { std::unique_ptr<W> w; std::string t = "x"; w = std::make_unique<W>(t); } // refused
void b5(std::mutex &a) { std::unique_lock<std::mutex> l(a); std::mutex m; l = std::unique_lock<std::mutex>(m); } // refused
void b6(std::mutex &a) { std::lock_guard<std::mutex> l(a); std::string t = "x"; count(t); } // accepted
void b7(const std::string &s) { std::optional<W> w; std::string t = "x"; w.emplace(t); w.reset(); } // refused
void b8(const std::string &s) { std::string t = "x"; std::optional<W> w; w.emplace(t); w.reset(); } // accepted
void b9(const std::string &s) { std::vector<W> w; for (int i = 0; i < 2; ++i) { std::string t = "x"; w.push_back(W(t)); w.clear(); } } // refused
void b10(const std::string &s) { std::vector<std::string_view> w; for (int i = 0; i < 2; ++i) { std::string t = "x"; w.push_back(t); w.clear(); } } // accepted
void b11(const std::string &s) { std::pair<int, W> w(1, W(s)); std::string t = "x"; w = std::pair<int, W>(1, W(t)); } // refused
void b12(const std::string &s) { std::array<W, 1> w{W(s)}; std::string t = "x"; w[0] = W(t); } // refused
void b13(const std::string &s) { W w(s); if (count(s)) { std::string t = "x"; w = W(t); w = W(s); } } // refused
void b14(const std::string &s) { W a(s); W b(s); a = b; } // accepted
void b15(const std::string &s) { W a(s); std::string t = "x"; W b(t); b = a; } // accepted
void b16(const std::string &s) { W a(s); std::string t = "x"; W b(t); a = b; } // refused
later::task c1(std::shared_ptr<later::lock> m) { auto h = co_await m->take(); co_return; } // accepted
later::task c2(later::lock &m) { auto h = co_await m.take(); co_return; } // accepted
later::task c3(later::lock &m) { later::lock a; auto h = co_await a.take(); co_return; } // accepted
later::task c4(later::lock &m) { auto h = co_await m.take(); { later::lock a; h = co_await a.take(); } co_return; } // refused
later::task c5(later::lock &m) { auto h = co_await m.take(); later::lock a; h = co_await a.take(); co_return; } // refused
later::task c7(later::lock &m) { auto s = co_await m.read(); co_return; } // refused
later::task c8(later::lock &m) { auto s = co_await m.read(); int n = s.size(); (void)n; co_return; } // refused
later::task c9(later::lock &m) { std::string s(co_await m.read()); int n = s.size(); (void)n; co_return; } // refused
later::task c10(later::lock &m) { int n = (co_await m.read()).size(); (void)n; co_return; } // refused
void c11(later::lock &m) { later::held h(m); { later::lock a; h = later::held(a); } } // refused
void c12(later::lock &m) { later::held h(m); later::lock a; later::held g(a); } // accepted
void c13(later::lock &m) { later::held h(m); later::lock a; h = later::held(a); h = later::held(m); } // refused
