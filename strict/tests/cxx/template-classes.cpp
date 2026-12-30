// The rules on a class hold for a class made from a template, and report in the template.
#include <condition_variable>
#include <mutex>
#include <string>
#include <vector>
template <class T> class Raw { T *p = nullptr; public: int n = 0; }; // refused
int raw(const Raw<int> &r) { return r.n; }
template <class T> struct Good { T t{}; std::string s; std::vector<T> v; }; // accepted
int good(const Good<int> &g) { return g.t; }
template <class T> class Guarded {
  std::mutex m_;
  T v_{};
public:
  T bad() { return v_; } // refused
  T fine() { std::lock_guard<std::mutex> l(m_); return v_; } // accepted
};
int guarded(Guarded<int> &g) { return g.bad() + g.fine(); }
template <class T> struct Unset { T t; }; // refused
int unset() { Unset<int> u{3}; return u.t; }
template <class T> struct Outer { struct In { T *q = nullptr; int n = 0; }; In i; }; // refused
int outer(const Outer<int> &o) { return o.i.n; }
template <class T> struct Spec { T t{}; }; // accepted
template <class T> struct Spec<T *> { T *t = nullptr; int n = 0; }; // refused
int spec(const Spec<int *> &s) { return s.n; } // refused
template <class T> class Holder { // refused
  T *p = nullptr; // refused
public:
  Holder() {}
  ~Holder() { p = nullptr; }
};
void hold() { Holder<int> h; (void)h; }
class Looper {
  std::mutex m_;
  int id_ = 0;
public:
  bool other(int self) {
    std::scoped_lock<std::mutex> g(m_);
    Looper &l = *this;
    return l.id_ == self; // refused
  }
  bool own(int self) { std::scoped_lock<std::mutex> g(m_); return this->id_ == self; } // accepted
};
