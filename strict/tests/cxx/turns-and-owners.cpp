// -std=c++23
// What threads may share, what an owner's own methods keep true, and how long a loop's range lives.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <iostream>
#include <memory>
#include <mutex>
#include <new>
#include <span>
#include <string>
#include <thread>
#include <vector>
struct Plain { int n = 0; };
class Queue {
    std::mutex mu_;
    std::condition_variable cv_;
    std::unique_ptr<std::chrono::milliseconds> pause_ = std::make_unique<std::chrono::milliseconds>(5);
    int n_ = 0;
public:
    Queue() {}
    explicit Queue(std::shared_ptr<Queue> o) : n_(o->n_) {} // refused
    ~Queue() {}
    void put() { std::scoped_lock l(mu_); ++n_; cv_.notify_one(); }
    int take() {
        std::unique_lock<std::mutex> l(mu_);
        cv_.wait_for(l, *pause_); // refused
        return n_;
    }
    int take_copy() {
        std::unique_lock<std::mutex> l(mu_);
        cv_.wait_for(l, std::chrono::milliseconds(5)); // accepted
        return n_;
    }
    void nap(std::shared_ptr<Queue> o) {
        std::unique_lock l(o->mu_); // refused
    }
};
class Leaving {
    std::mutex mu_;
    std::condition_variable_any cv_;
    int n_ = 0;
public:
    ~Leaving() { cv_.wait_for(mu_, std::chrono::microseconds(1)); } // refused
    void add() { std::scoped_lock l(mu_); ++n_; }
};
void a1(std::shared_ptr<Queue> q) { q->put(); } // accepted
void a2(std::shared_ptr<std::atomic<int>> n) { *n = 4; } // accepted
void a3(std::shared_ptr<Plain> p) { p->n = 4; } // accepted
void a4(std::shared_ptr<int> p) { *p = 4; } // accepted

template <class T, std::size_t N> class [[gsl::Owner(T)]] Fixed {
protected:
    union { T e_[N]; }; // accepted
    std::size_t n_ = 0;
public:
    Fixed() {}
    Fixed(const Fixed &) = delete;
    Fixed &operator=(const Fixed &) = delete;
    __unsafe ~Fixed() { while (n_) e_[--n_].~T(); }
    __unsafe void push_back(const T &x) { if (n_ == N) __builtin_trap(); new (&e_[n_]) T(x); ++n_; }
    __unsafe T &operator[](std::size_t i) [[clang::lifetimebound]] { if (i >= n_) __builtin_trap(); return e_[i]; }
    __unsafe const T &operator[](std::size_t i) const [[clang::lifetimebound]] { if (i >= n_) __builtin_trap(); return e_[i]; }
    std::size_t size() const { return n_; } // accepted
    friend std::size_t count(const Fixed &f) { return f.n_; } // accepted
    void odd() {}
};
template <> void Fixed<long, 2>::odd() { n_ = 2; } // refused
struct Grows : Fixed<int, 4> {
    void grow() { n_ = 100; } // refused
};
int b1() { Fixed<int, 4> f; f.push_back(1); f.push_back(2); int &a = f[0]; int &b = f[1]; return a + b; } // accepted
int b2() { Fixed<int, 4> f; f.push_back(1); int &a = f[0]; f.push_back(2); return a; } // refused

std::vector<std::string> make();
std::span<const std::string> tail(const std::vector<std::string> &v) { return std::span<const std::string>(v).subspan(1); }
int c1() { int n = 0; for (const std::string &s : tail(make())) n += int(s.size()); return n; } // accepted
int c2() { int n = 0; for (char c : make()[0]) n += c; return n; } // accepted
int c3() { std::span<const std::string> t = tail(make()); return int(t.size()); } // refused
void c4(std::vector<int> &v) { std::rotate(v.begin(), v.begin(), v.end()); } // accepted
void c5(std::vector<int> &v, std::vector<int> &w) { std::rotate(v.begin(), w.begin(), v.end()); } // refused
int c6() { std::vector<int> a{-1, +2}; return a[0]; } // accepted

int main(int argc, char **argv) {
    std::span<char *> a(argv, argc); // accepted
    return int(a.size());
}
