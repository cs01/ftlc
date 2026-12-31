// A library of its own that annotates its classes, and not what their methods keep.
#pragma once
#include <string>
#include <string_view>
#include <vector>
namespace Keeps {
class [[gsl::Pointer]] Ref {
    const std::string *s_;
    int n_ = 0;
public:
    explicit Ref(const std::string &s) : s_(&s) {}
    void reset(const std::string &s) { s_ = &s; }
    Ref &operator<<=(const std::string &s) { s_ = &s; return *this; }
    void skip(int n) { n_ = n; }
    char first() const { return (*s_)[n_]; }
};
class [[gsl::Owner(char)]] Cache {
    std::vector<std::string_view> keys_;
    char last_ = 0;
public:
    void remember(std::string_view k) { keys_.push_back(k); }
    void add(char c) { last_ = c; }
    char first() const { return keys_.empty() ? last_ : keys_[0][0]; }
};
}
inline int operator~(std::vector<int> &v) { return v[0]; }
