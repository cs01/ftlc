// A function declared more than once: callers went by the first declaration, so a later one may not say something else.
#include <string>
#include <string_view>
#include <vector>
int a1(double);
__unsafe int a1(double) { int *p = new int(1); delete p; return *p; } // refused
__unsafe int a2(double);
__unsafe int a2(double) { int *p = new int(1); delete p; return *p; } // accepted
template <class T> int b1(T x);
template <class T> __unsafe int b1(T x) { std::vector<int> v(1, 5); int &r = v[0]; v.resize(1000); return r + int(x); } // refused
int b1_call() { return b1(1); } // accepted
template <class T> __unsafe int b2(T x);
template <class T> __unsafe int b2(T x) { std::vector<int> v(1, 5); int &r = v[0]; v.resize(1000); return r + int(x); } // accepted
int b2_call() { return b2(1); } // accepted
template <class T> class Box { public: Box(); int f(T x); __unsafe int g(T x); };
template <class T> __unsafe int Box<T>::f(T x) { int *p = new int(1); delete p; return *p + int(x); } // refused
template <class T> __unsafe int Box<T>::g(T x) { int *p = new int(1); delete p; return *p + int(x); } // accepted
int b3_call(Box<int> &b) { return b.f(1) + b.g(2); } // accepted
class Made { public: Made(); ~Made(); __unsafe int h(); private: int n_ = 0; };
__unsafe Made::Made() { int *p = new int(1); delete p; n_ = *p; } // refused
__unsafe Made::~Made() { int *p = new int(1); delete p; n_ = *p; } // refused
__unsafe int Made::h() { int *p = new int(1); delete p; return *p; } // accepted
int c1(int n);
int c1(int n) { auto get = [&] { __unsafe { return n; } }; return get(); } // accepted
int c2(int n);
int c2(int n) { __unsafe { return n; } } // accepted
__unsafe std::string_view d1(const std::string &a [[clang::lifetimebound]], const std::string &b);
std::string_view d1(const std::string &a, const std::string &b [[clang::lifetimebound]]) { return b; } // refused
std::string_view d2(const std::string &a [[clang::lifetimebound]], const std::string &b);
std::string_view d2(const std::string &a [[clang::lifetimebound]], const std::string &b) { return a; } // accepted
std::string_view d3(const std::string &a [[clang::lifetimebound]], const std::string &b);
std::string_view d3(const std::string &a, const std::string &b) { return a; } // accepted
std::string_view d4(const std::string &a);
std::string_view d4(const std::string &a [[clang::lifetimebound]]) { return a; } // refused
class Name { public: std::string_view get() const [[clang::lifetimebound]]; std::string_view both(const std::string &o) const [[clang::lifetimebound]]; private: std::string s_; };
std::string_view Name::get() const [[clang::lifetimebound]] { return s_; } // accepted
std::string_view Name::both(const std::string &o [[clang::lifetimebound]]) const { return o; } // refused
