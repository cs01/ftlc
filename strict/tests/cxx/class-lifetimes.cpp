// A method that says for which of its class's lifetimes its result borrows: callers keep only that alive, and the body has to agree.
#include <string>
#include <string_view>
struct [[clang::lifetime_params(key, val)]] Entry {
    [[clang::lifetime(key)]] std::string_view k;
    [[clang::lifetime(val)]] std::string_view v;
    [[clang::lifetimes(key = a, val = b)]] Entry(std::string_view a, std::string_view b) : k(a), v(b) {}
    [[clang::lifetimes(return = key)]] std::string_view key() const { return k; } // accepted
    [[clang::lifetimes(return = val)]] std::string_view value() const { return v; } // accepted
    [[clang::lifetimes(return = key)]] std::string_view wrong() const { return v; } // refused
    [[clang::lifetimes(return = key)]] std::string_view chain() const { return value(); } // refused
    [[clang::lifetimes(key = val, val = key)]] Entry swapped() const { return Entry(v, k); } // accepted
    [[clang::lifetimes(key = key, val = val)]] Entry same() const { return Entry(v, k); } // refused
};
size_t m1(const std::string &owner) { std::string_view k; { std::string val = "v"; Entry e(owner, val); k = e.key(); } return k.size(); } // accepted
size_t m2(const std::string &owner) { std::string_view k; { std::string val = "v"; Entry e(owner, val); k = e.value(); } return k.size(); } // refused
void each([[clang::noescape]] const auto &g) { g(1); }
void kept(const auto &g) { g(1); }
int n1() { int n = 0; auto add = [&](int a) { n += a; }; each(add); return n; } // accepted
int n2() { int n = 0; auto add = [&](int a) { n += a; }; kept(add); return n; } // refused
