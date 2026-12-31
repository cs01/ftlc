// A const object leads to what the view in it can write to, and two of those in a pair cannot be told apart.
#include <span>
#include <string_view>
#include <utility>
#include <vector>
struct [[gsl::Pointer]] VR {
    std::vector<int> &v_;
    VR(std::vector<int> &v) : v_(v) {}
    void push(int x) const { v_.push_back(x); }
    int one() const { const int &r = v_[0]; [this] { push(1); }(); return r; } // refused
    int two() const { const int &r = v_[0]; auto f = [this] { push(1); }; f(); return r; } // refused
    int three() const { [this] { push(1); }(); return v_[0]; } // accepted
};
void p1(std::pair<std::span<int>, int> p) {} // refused
void p2(std::pair<std::span<const int>, int> p) {} // accepted
void p3(const std::pair<std::span<int>, int> &p) {} // refused
void p4(std::span<int> p, int n) {} // accepted
void p5(std::vector<int> &v) { std::pair<std::span<int>, int> p{v, 1}; } // refused
void p6(std::vector<int> &v) { std::pair<std::span<const int>, int> p{v, 1}; } // accepted
