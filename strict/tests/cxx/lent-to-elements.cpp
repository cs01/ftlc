// What the elements of a container are left referring to: a temporary of the call, the call's copy of a lambda, or something that dies before a container nobody shows.
#include <algorithm>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>
#if __has_cpp_attribute(clang::lifetimebound) && __has_cpp_attribute(clang::lifetime_params)
#define LENT [[clang::lifetimebound]]
#else
#define LENT
#endif
class __unsafe Watch {
    const int *p_;
public:
    __unsafe Watch(const int &x LENT) : p_(&x) {}
    __unsafe int get() const { return *p_; }
};
int w1() { std::vector<short> vs(1, 5); std::vector<Watch> v(vs.begin(), vs.end()); return v[0].get(); } // refused
int w2() { std::vector<int> vs(1, 5); std::vector<Watch> v(vs.begin(), vs.end()); return v[0].get(); } // accepted
int w3() { Watch w(5); return w.get(); } // refused
class __unsafe S {
    const int *p;
public:
    __unsafe S() : p(nullptr) {}
    __unsafe void set(const int &x) { p = &x; }
    __unsafe int get() const { return p ? *p : -1; }
};
int f1() { std::vector<S> v(1); std::span<S> sp(v); { int x = 1; std::for_each(sp.begin(), sp.end(), [&](S &s) { s.set(x); }); } return v[0].get(); } // refused
int f2(std::span<S> sp) { int x = 1; std::for_each(sp.begin(), sp.end(), [&](S &s) { s.set(x); }); return 1; } // refused
int f3() { int x = 1; std::vector<S> v(1); std::for_each(v.begin(), v.end(), [&](S &s) { s.set(x); }); return v[0].get(); } // accepted
class __unsafe Bag {
    std::vector<S> r_;
public:
    Bag() = default;
    template <class F> __unsafe void each(F f) { for (S &e : r_) f(e); }
    __unsafe int first() const { return r_.empty() ? 0 : r_[0].get(); }
};
int b1() { Bag b; b.each([t = std::vector<int>(4, 1)](auto &e) { e.set(t[0]); }); return b.first(); } // refused
// One side of '?:' lends to the variable what it was made from.
class __unsafe B { public: B() = default; B(const B &) = delete; B &operator=(const B &) = delete; __unsafe virtual ~B() = default; };
class __unsafe D : public B {
    std::string *s_;
    D(const D &) = delete;
    D &operator=(const D &) = delete;
public:
    __unsafe explicit D(std::string &s) : s_(&s) {}
    __unsafe ~D() override { s_->clear(); s_->shrink_to_fit(); }
};
char c1(int n) { std::string s(40, 'x'); std::string_view sv; { std::unique_ptr<B> u = n > 5 ? std::make_unique<B>() : std::unique_ptr<B>(std::make_unique<D>(s)); sv = s; } return sv[0]; } // refused
char c2(int n) { std::string s(40, 'x'); { std::unique_ptr<B> u = n > 5 ? std::make_unique<B>() : std::unique_ptr<B>(std::make_unique<D>(s)); } return s.empty() ? 'e' : s[0]; } // accepted
