// -std=c++23
// Which object two expressions name, and what a class that is not checked may keep.
#include <algorithm>
#include <deque>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
void a0(std::size_t);
struct Row { std::vector<int> v; };
void a1() { auto up = std::make_unique<std::vector<int>>(3, 1); std::sort(up->begin(), up->end()); } // accepted
void a2(std::vector<std::vector<int>> &g) { std::sort(g[0].begin(), g[0].end()); } // refused
void a3(std::vector<std::vector<int>> &g) { std::sort(g[0].begin(), g[1].end()); } // refused
void a4(std::vector<Row> &g, std::size_t i) { std::sort(g[i].v.begin(), g[i].v.end()); } // refused
void a5(Row &x, Row &y) { std::sort(x.v.begin(), y.v.end()); } // refused
void a6(std::vector<std::string> &v, std::size_t i, std::size_t j) {
    if (i < v.size() && j < v.size()) std::iter_swap(v.begin() + long(i), v.begin() + long(j)); // accepted
}
void a7(std::vector<int> &v, std::size_t i) { std::iter_swap(v.begin(), v.begin() + long(i)); } // refused
int a8(std::deque<int> &d) { int x = d.front(); d.pop_front(); return x; } // accepted
void a9(std::deque<int> &d) { d.pop_front(); } // refused

using It = std::vector<int>::const_iterator;
int sum(It b, It e);
int merge(It a, It b, It c, It d);
int b1(const std::vector<int> &x) { return sum(x.begin(), x.end()); } // accepted
int b2(const std::vector<int> &x, const std::vector<int> &y) { return sum(x.begin(), y.end()); } // refused
int b3(const std::vector<int> &x, const std::vector<int> &y) { return merge(x.begin(), x.end(), y.begin(), y.end()); } // accepted
int b4(const std::vector<int> &x, const std::vector<int> &y) { return merge(x.begin(), x.end(), y.begin(), x.end()); } // refused

const std::string &pick(const std::string &a, const std::string &b) { return a; } // accepted
static const std::string &first(const std::string &a, const std::string &b) { return a; } // accepted
int c1() { std::string keep = "x"; const std::string &r = first(keep, std::string("tmp")); return int(r.size()); } // accepted
int c2() { std::string keep = "x"; const std::string &r = first(std::string("tmp"), keep); return int(r.size()); } // refused

class __unsafe Watch { // reads what it keeps when it ends
    const std::string *p_;
public:
    __unsafe explicit Watch(const std::string &s) : p_(&s) {}
    __unsafe Watch(const Watch &o) : p_(o.p_) {}
    __unsafe Watch &operator=(const Watch &o) { p_ = o.p_; return *this; }
    __unsafe Watch(Watch &&o) : p_(o.p_) {}
    __unsafe Watch &operator=(Watch &&o) { p_ = o.p_; return *this; }
    __unsafe ~Watch() { volatile char c = (*p_)[0]; (void)c; }
};
void d1(Watch w, const std::string &s) { w = Watch(s); } // refused
void d2(std::vector<Watch> w) {} // refused
void d3(const Watch &w) {} // accepted
void d4() { std::string s = "x"; Watch w(s); } // accepted
void d5() { std::optional<Watch> w; std::string s = "x"; w.emplace(s); } // refused
class [[gsl::Pointer]] Twice {
    std::string &s; std::string_view v;
public:
    Twice(std::string &a) : s(a), v(a) {} // refused
};
class [[gsl::Pointer]] Two {
    const std::string &s; std::string &e;
public:
    Two(const std::string &a, std::string &b) : s(a), e(b) {} // accepted
};
__unsafe std::string_view f1(std::string s [[clang::lifetimebound]]) { return std::string_view(s); } // refused
__unsafe std::string_view f2(const std::string &s [[clang::lifetimebound]]) { return std::string_view(s); } // accepted
class Turn {
    std::mutex mu_; std::condition_variable_any cv_; bool ready_ = false;
public:
    void wait() { std::scoped_lock l(mu_); while (!ready_) cv_.wait(mu_); } // accepted
    void until() { std::unique_lock l(mu_); cv_.wait(l, [this] { return ready_; }); } // accepted
};
std::pair<int, std::string_view> g1(std::string_view s [[clang::lifetimebound]]) { return std::pair<int, std::string_view>(7, s.substr(0, 1)); } // accepted
static bool both(std::vector<int> &a, std::vector<int> &b) { b.reserve(10); return a.empty(); }
static bool same(const std::vector<int> &a, const std::vector<int> &b) { return a == b; }
struct Writes { operator decltype(&both)() const { return both; } };
struct Reads { operator decltype(&same)() const { return same; } };
bool h1(std::vector<std::vector<int>> &v) { return std::equal(v.begin(), v.end(), v.begin(), v.end(), Writes{}); } // refused
bool h2(std::vector<std::vector<int>> &v) { return std::equal(v.begin(), v.end(), v.begin(), v.end(), Reads{}); } // accepted
void i1(std::string &o) { auto [b, n] = std::pair(std::string_view(o), 1); a0(b.size()); o.clear(); } // accepted, looser than Safe C++: the first half borrows
void i2(std::string &o) { auto [b, n] = std::pair(std::string_view(o), 1); o.clear(); a0(b.size()); } // refused
