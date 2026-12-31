// What a constructor keeps of its arguments: one field for each, and under the lifetime it says.
#include <span>
#include <string>
#include <string_view>
#include <vector>
struct Both {
    std::vector<int> &v;
    std::span<int> s;
    Both(std::vector<int> &a) : v(a), s(a) {} // refused
    Both(std::vector<int> &a, std::vector<int> &b) : v(a), s(b) {} // accepted
};
template <class T> struct Made {
    T &v;
    std::span<int> s;
    explicit Made(T &a) : v(a), s(a) {} // refused
};
int a1(std::vector<int> &v) { Made<std::vector<int>> m(v); return int(sizeof m); }
struct [[clang::lifetime_params(key, val)]] Entry {
    [[clang::lifetime(key)]] std::string_view k;
    [[clang::lifetime(val)]] std::string_view v;
    [[clang::lifetimes(key = a)]] Entry(std::string_view a, std::string_view b) : k(a), v(b) {} // refused
    [[clang::lifetimes(key = a, val = b)]] Entry(std::string_view a, std::string_view b, int) : k(a), v(b) {} // accepted
    Entry(int, std::string_view a, std::string_view b) : k(a), v(b) {} // accepted
};
