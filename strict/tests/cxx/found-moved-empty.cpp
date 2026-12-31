// -std=c++23
// What a move left behind has empty pointers: in a destructor, an assignment, a lambda called again, a range and a variant.
#include <algorithm>
#include <cstdio>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>
struct S { std::unique_ptr<int> p = std::make_unique<int>(1); int n = 0; int get() const { return *p; } };
int show(const S &s);
struct D1 { S s; D1() = default; D1(D1 &&) = default; ~D1() { std::printf("%d", *s.p); } }; // refused
struct D2 { S s; D2() = default; D2(D2 &&) = default; ~D2() { std::printf("%d", s.get()); } }; // refused
struct D3 { S s; D3() = default; D3(D3 &&) = default; ~D3() { std::printf("%d", show(s)); } }; // refused
struct D4 { S s; D4() = default; D4(D4 &&) = default; ~D4() { if (s.p) std::printf("%d", *s.p); } }; // accepted
struct D5 { S s; std::string t; D5() = default; D5(D5 &&) = default; ~D5() { std::printf("%d", s.n + int(t.size())); } }; // accepted
struct A1 { std::unique_ptr<int> p = std::make_unique<int>(1); A1() = default; A1(A1 &&) = default; A1 &operator=(int n) noexcept { *p = n; return *this; } };
int a1() { A1 a; A1 b = std::move(a); a = 5; return *b.p; } // refused
int a2() { A1 a; a = 5; return *a.p; } // accepted
struct A2 { std::unique_ptr<int> p = std::make_unique<int>(1); int n = 0; A2() = default; A2(A2 &&) = default; [[clang::reinitializes]] void reset() { n = 0; } };
int a3() { A2 a; A2 b = std::move(a); a.reset(); return *b.p; } // refused
int a4() { A2 a; a.reset(); return *a.p; } // accepted
int a5() { S a; S b = std::move(a); a = S(); return a.get() + *b.p; } // accepted
int l1() { auto f = [s = std::make_unique<int>(1)]() mutable { auto t = std::move(s); return *t; }; return f(); } // refused
int l2() { auto f = [s = std::make_unique<int>(1)]() mutable { auto t = std::move(s); return t ? *t : 0; }; f(); return f(); } // accepted
int l3() { auto f = [s = std::make_unique<int>(1)]() mutable { return *s += 1; }; f(); return f(); } // accepted
int l4() { auto f = [s = std::make_unique<int>(1)]() mutable { auto t = std::exchange(s, std::make_unique<int>(2)); return *t; }; f(); return f(); } // accepted
int v1() { std::vector<S> v(2), w; std::move(v.begin(), v.end(), std::back_inserter(w)); return *v[0].p; } // refused
int v2() { std::vector<S> v(2); std::vector<S> w = std::move(v); return *w[0].p; } // accepted
int v3() { std::vector<std::string> v(2), w; std::move(v.begin(), v.end(), std::back_inserter(w)); return w[0].size(); } // accepted
int o1() { std::variant<S, int> o = S{}; auto t = std::move(o); return *std::get<S>(o).p; } // refused
int o2() { std::variant<S, int> o = S{}; auto t = std::move(o); return *std::get<S>(t).p; } // accepted
int o3() { std::variant<S, int> o = S{}; auto t = std::move(o); o = S{}; return *std::get<S>(o).p + *std::get<S>(t).p; } // accepted
int o4() { std::pair<S, int> o{S{}, 1}; auto t = std::move(o); return o.first.get(); } // refused
int o5() { std::optional<S> o = S{}; auto t = std::move(o); return o->get(); } // refused
