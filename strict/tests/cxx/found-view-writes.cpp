// Views and iterators changed through a reference, by an algorithm, or by a function that was given a view of their container.
#include <algorithm>
#include <deque>
#include <iterator>
#include <optional>
#include <ranges>
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct Node { std::vector<Node> children; int value = 42; };
using V = std::span<Node>; using VN = std::vector<Node>; using VI = std::vector<int>;
void a1() { VI out; std::vector<std::span<int>> spans; spans.push_back(std::span<int>(out)); std::for_each(spans.begin(), spans.end(), [&](std::span<int> s) { out.push_back(s[0]); }); } // refused
void a2() { VI out; std::vector<std::span<int>> spans; spans.push_back(std::span<int>(out)); std::ranges::for_each(spans, [&](std::span<int> s) { out.push_back(s[0]); }); } // refused
void a3() { VI out, in; std::vector<std::span<int>> spans; spans.push_back(std::span<int>(in)); std::ranges::for_each(spans, [&](std::span<int> s) { out.push_back(s[0]); }); } // accepted
void b1(VI &v, VI &w) { auto it = v.begin(); std::ranges::advance(it, w.begin()); } // refused
void b2(VI &v) { auto it = v.begin(); std::ranges::advance(it, v.end()); } // refused
void b4(VI &v) { auto it = v.begin(); std::advance(it, 1); } // refused
void b5(VI &v) { auto it = v.begin(); std::ranges::advance(it, 1, v.end()); } // refused
void b6(VI &v, VI &w) { auto it = v.begin(); it = w.begin(); } // accepted
void b7(std::span<int> s, VI &w) { std::span<int> t = s; t = w; } // accepted
void c1(VN &b) { std::optional<V> o; std::optional<V> &r = o; std::move(r).value() = V(b); } // refused
void c2(VN &b) { std::optional<V> o; std::optional<V> &r = o; r.value() = V(b); } // refused
void c3(VN &b) { std::optional<V> o; std::move(o).value() = V(b); } // accepted
void c4(std::optional<V> &o, VN &b) { o.value() = V(b); } // refused
void c5(std::optional<V> &o, VN &b) { std::move(o).value() = V(b); } // refused
void c6(std::optional<V> &o, VN &b) { if (!o) return; *o = V(b); } // refused
void c7(std::optional<V> &o, VN &b) { if (!o) return; *std::move(o) = V(b); } // refused
void c8(std::vector<V> &o, VN &b) { o[0] = V(b); } // refused
void c9(std::vector<V> &o, VN &b) { o.at(0) = V(b); } // refused
void c10(std::vector<V> &o, VN &b) { std::move(o)[0] = V(b); } // refused
void c11(std::vector<V> &o, VN &b) { o.front() = V(b); } // refused
template <typename... T> int d1(T &&...v) { return sizeof...(v); } // refused
int d2(std::string_view a, std::string_view b) { return d1(a, b); } // accepted
template <typename... T> int d3(T &&...v) { return d1(std::forward<T>(v)...); } // accepted
int d4(std::string_view a, std::string_view b) { return d3(a, b); } // accepted
template <typename T> int d5(T &&v) { return d1(std::forward<T>(v)); } // refused
int d6(std::string_view a, std::string_view b) { return d5(a); } // accepted
int d7(std::string_view a, std::string_view b) { return d5(std::string_view(a)); } // accepted
template <typename... T> int d8(T &&...v) { return d1(std::forward<T>(v)...); } // refused
int d9(std::string_view a, std::string_view b) { return d8(std::string_view(a), std::string_view(b)); } // accepted
template <typename... T> int d10(T &&...v) { return d1(std::forward<T>(v)...); } // accepted
int d11(int a, int b) { return d10(a, b); } // accepted
template <typename... T> int d12(int n, T &&...v) { return n + d1(std::forward<T>(v)...); } // refused
int d13(std::string_view a, std::string_view b) { return d12(1, std::string("a"), std::string_view(b)); } // accepted
int q4(const std::string &s) { std::vector<std::string_view> o(1); o[0] = s; return o[0].size(); } // accepted
int q6(const std::string &s) { std::vector<std::string_view> o(1); const std::vector<std::string_view> &r = o; return r[0].size(); } // accepted
int q10(const std::string &s) { std::optional<std::string_view> o; o = s; return o ? 1 : 0; } // accepted
void put(std::span<std::string_view> out, const std::string &a [[clang::lifetime_capture_by(out)]]);
int p1(const std::string &k) { std::vector<std::string_view> v(1); { std::string t = "x"; put(v, t); } return v[0].size(); } // refused
int p2(const std::string &k) { std::vector<std::string_view> v(1); std::string t = "x"; { put(v, t); } return v[0].size(); } // accepted
int p3(const std::string &k) { std::vector<std::string_view> v(1); std::string t = "x"; put(v, t); t.clear(); return v[0].size(); } // refused
// The next element is read after the lambda has changed what the elements view.
void late1() { std::vector<int> out;
  std::vector<std::span<int>> spans;
  spans.push_back(std::span<int>(out)); // refused
  std::ranges::for_each(spans, [&](std::span<int> s) { out.push_back(s[0]); }); } // refused
void late2() { std::vector<int> to, in;
  std::vector<std::span<int>> parts;
  parts.push_back(std::span<int>(in));
  std::ranges::for_each(parts, [&](std::span<int> s) { to.push_back(s[0]); }); }
int r1() { std::vector<std::string_view> o(1); { std::string s; std::vector<std::string_view> &r = o; r[0] = s; } return o[0].size(); } // refused
int r2() { std::vector<std::string_view> o(1); { std::string s; std::vector<std::string_view> &r = o; r.push_back(s); } return o[0].size(); } // refused
int r3() { std::vector<std::string_view> o(1); { std::string s; std::vector<std::string_view> &r = o; r.at(0) = s; } return o[0].size(); } // refused
int r7() { std::vector<std::string_view> o(1); { std::string s; auto &r = o[0]; r = s; } return o[0].size(); } // refused
int r8() { std::vector<std::string_view> o(1); { std::string s; for (std::string_view &r : o) r = s; } return o[0].size(); } // refused
int r13() { std::vector<std::vector<std::string_view>> o(1); { std::string s; o[0][0] = s; } return o[0][0].size(); } // refused
int r14() { std::vector<std::vector<std::string_view>> o(1); { std::string s; o[0].push_back(s); } return o[0][0].size(); } // refused
int r15() { std::vector<std::vector<std::string_view>> o(1); { std::string s; auto &r = o[0]; r.push_back(s); } return o[0][0].size(); } // refused
int r16() { std::vector<std::vector<std::string_view>> o(1); { std::string s; for (auto &r : o) r.push_back(s); } return o[0][0].size(); } // refused
int r17() { std::vector<std::vector<std::string_view>> o(1); { std::string s; for (auto &r : o) for (auto &q : r) q = s; } return o[0][0].size(); } // refused
int r18(int c) { std::vector<std::string_view> o(1), p(1); { std::string s; std::vector<std::string_view> &r = c ? o : p; r.push_back(s); } return o[0].size(); } // refused
int r19(int c) { std::vector<std::string_view> o(1), p(1); { std::string s; std::vector<std::string_view> &r = c ? o : p; r.push_back(s); } return p[0].size(); } // refused
int r20(int c) { std::vector<std::string_view> o(1), p(1); { std::string s; std::vector<std::string_view> *r = &o; r = &p; (*r).push_back(s); } return p[0].size(); } // refused
int r21() { std::optional<std::string_view> o; { std::string s; auto f = [&] { o = s; }; f(); } return o->size(); } // refused
int r22() { std::vector<std::string_view> o; { std::string s; auto f = [&o](const std::string &x) { o.push_back(x); }; f(s); } return o[0].size(); } // refused
struct [[gsl::Pointer]] Grower {
    std::vector<int>& v;
    Grower(std::vector<int>& x) : v(x) {}
    int& first() const { return v.front(); }
    std::vector<int>& all() const { return v; }
    void grow() const { v.push_back(1); }
    int size() const { return int(v.size()); }
};
int grown_through_another() {
    std::vector<int> v(1, 7);
    Grower g(v);
    const int& r = v.front(); // refused
    g.grow();
    return r;
}
int grown_through_itself() {
    std::vector<int> v(1, 7);
    Grower g(v); // refused
    int& r = g.first();
    g.grow();
    return r;
}
int grown_through_result() {
    std::vector<int> v(1, 7);
    Grower g(v); // refused
    std::vector<int>& all = g.all();
    int& r = g.first();
    all.push_back(1);
    return r;
}
int grower_lives_on() {
    std::vector<int> v(1, 7);
    Grower g(v);
    g.grow(); // accepted
    g.grow();
    return g.size();
}
